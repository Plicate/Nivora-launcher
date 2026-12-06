// server_core.cpp — decision core of rust_engine/server.rs ported 1:1 to C++
// Pure functions only: processes, threads and file IO stay in Rust.
#include "server_core.h"
#include "niv_json.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

using nivj::T;
using nivj::V;

namespace {

struct RSJ {
    bool ok = false;
    V value;
    std::string error;
};

V mknull() { return V(); }
V mkstr(const std::string& s) { V v; v.t = T::Str; v.s = s; return v; }
V mkint(long long i) { V v; v.t = T::Int; v.i = i; return v; }
V mkuint(unsigned long long u) { V v; v.t = T::UInt; v.u = u; return v; }
V mkdbl(double d) { V v; v.t = T::Double; v.d = d; return v; }
V mkbool(bool b) { V v; v.t = T::Bool; v.b = b; return v; }
void obj_set(V& o, const char* key, V v) { o.obj.emplace_back(key, std::move(v)); }

RSJ rsj_ok(V value) { RSJ r; r.ok = true; r.value = std::move(value); return r; }
RSJ rsj_err(std::string error) { RSJ r; r.error = std::move(error); return r; }

// ---------- UTF-8 and Rust string semantics ----------

uint32_t decode_cp(const std::string& s, size_t i, size_t* next) {
    unsigned char c = (unsigned char)s[i];
    if (c < 0x80) { *next = i + 1; return c; }
    uint32_t cp; int len;
    if ((c & 0xE0) == 0xC0) { cp = c & 0x1F; len = 2; }
    else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; len = 3; }
    else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; len = 4; }
    else { *next = i + 1; return 0xFFFD; }
    if (i + len > s.size()) { *next = i + 1; return 0xFFFD; }
    for (int k = 1; k < len; k++) {
        unsigned char cc = (unsigned char)s[i + k];
        if ((cc & 0xC0) != 0x80) { *next = i + 1; return 0xFFFD; }
        cp = (cp << 6) | (cc & 0x3F);
    }
    *next = i + (size_t)len;
    return cp;
}

void encode_cp(std::string& out, uint32_t cp) {
    if (cp < 0x80) { out.push_back((char)cp); }
    else if (cp < 0x800) { out.push_back((char)(0xC0 | (cp >> 6))); out.push_back((char)(0x80 | (cp & 0x3F))); }
    else if (cp < 0x10000) { out.push_back((char)(0xE0 | (cp >> 12))); out.push_back((char)(0x80 | ((cp >> 6) & 0x3F))); out.push_back((char)(0x80 | (cp & 0x3F))); }
    else { out.push_back((char)(0xF0 | (cp >> 18))); out.push_back((char)(0x80 | ((cp >> 12) & 0x3F))); out.push_back((char)(0x80 | ((cp >> 6) & 0x3F))); out.push_back((char)(0x80 | (cp & 0x3F))); }
}

// char::is_whitespace
bool rust_ws(uint32_t cp) {
    return cp == 0x09 || cp == 0x0A || cp == 0x0B || cp == 0x0C || cp == 0x0D ||
           cp == 0x20 || cp == 0x85 || cp == 0xA0 || cp == 0x1680 ||
           (cp >= 0x2000 && cp <= 0x200A) || cp == 0x2028 || cp == 0x2029 ||
           cp == 0x202F || cp == 0x205F || cp == 0x3000;
}

// char::is_control — Unicode Cc
bool rust_control(uint32_t cp) { return cp <= 0x1F || (cp >= 0x7F && cp <= 0x9F); }

bool ascii_digit(uint32_t cp) { return cp >= '0' && cp <= '9'; }
bool ascii_alnum(uint32_t cp) {
    return (cp >= '0' && cp <= '9') || (cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z');
}

size_t cp_count(const std::string& s) {
    size_t count = 0, i = 0;
    while (i < s.size()) { size_t n; decode_cp(s, i, &n); i = n; count++; }
    return count;
}

std::string rust_trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b) { size_t n; uint32_t cp = decode_cp(s, a, &n); if (!rust_ws(cp)) break; a = n; }
    while (b > a) {
        size_t k = b - 1;
        while (k > a && ((unsigned char)s[k] & 0xC0) == 0x80) k--;
        size_t n; uint32_t cp = decode_cp(s, k, &n);
        if (n != b) break;
        if (!rust_ws(cp)) break;
        b = k;
    }
    return s.substr(a, b - a);
}

// str::parse::<i64> — optional sign, digits, overflow-checked
bool parse_i64(const std::string& s, long long* out) {
    size_t i = 0;
    bool negative = false;
    if (i < s.size() && (s[i] == '+' || s[i] == '-')) { negative = s[i] == '-'; i++; }
    if (i >= s.size()) return false;
    unsigned long long acc = 0;
    const unsigned long long limit = negative ? 9223372036854775808ULL : 9223372036854775807ULL;
    for (; i < s.size(); i++) {
        if (s[i] < '0' || s[i] > '9') return false;
        if (acc > (limit - (unsigned long long)(s[i] - '0')) / 10) return false;
        acc = acc * 10 + (unsigned long long)(s[i] - '0');
    }
    *out = negative ? (long long)(0ULL - acc) : (long long)acc;
    return true;
}

bool parse_u32(const std::string& s, uint32_t* out) {
    if (s.empty()) return false;
    unsigned long long acc = 0;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
        if (acc > (4294967295ULL - (unsigned long long)(c - '0')) / 10) return false;
        acc = acc * 10 + (unsigned long long)(c - '0');
    }
    *out = (uint32_t)acc;
    return true;
}

// str::parse::<u128> — digits only, overflow-checked
bool parse_u128(const std::string& s, unsigned __int128* out) {
    if (s.empty()) return false;
    unsigned __int128 acc = 0;
    const unsigned __int128 umax = ~(unsigned __int128)0;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
        unsigned __int128 digit = (unsigned __int128)(c - '0');
        if (acc > (umax - digit) / 10) return false;
        acc = acc * 10 + digit;
    }
    *out = acc;
    return true;
}

// f64 as i64 — Rust saturating cast
long long f64_to_i64(double v) {
    if (std::isnan(v)) return 0;
    if (v >= 9223372036854775807.0) return 9223372036854775807LL;
    if (v <= -9223372036854775808.0) return (-9223372036854775807LL - 1);
    return (long long)v;
}

std::string num_to_string(const V& v) {
    char buf[48];
    if (v.t == T::Int) { std::snprintf(buf, sizeof(buf), "%lld", (long long)v.i); return buf; }
    if (v.t == T::UInt) { std::snprintf(buf, sizeof(buf), "%llu", (unsigned long long)v.u); return buf; }
    std::string out;
    nivj::format_double(v.d, out);
    return out;
}

std::string py_str(const V* value, const char* fallback) {
    if (!value) return fallback;
    if (value->t == T::Str) return value->s;
    if (value->t == T::Int || value->t == T::UInt || value->t == T::Double) return num_to_string(*value);
    return fallback;
}

std::string take_chars_impl(const std::string& value, size_t limit) {
    std::string out;
    size_t i = 0, taken = 0;
    while (i < value.size() && taken < limit) {
        size_t n; uint32_t cp = decode_cp(value, i, &n);
        encode_cp(out, cp);
        i = n; taken++;
    }
    return out;
}

std::string tail_chars_impl(const std::string& value, size_t limit) {
    size_t count = cp_count(value);
    if (count <= limit) return value;
    size_t i = 0, seen = 0, start = value.size();
    while (i < value.size()) {
        size_t n; decode_cp(value, i, &n);
        if (seen == count - limit) { start = i; break; }
        seen++; i = n;
    }
    return value.substr(start);
}

// ---------- commands ----------

static const V kNullV;
const V* fld(const V& o, const char* key) {
    const V* v = o.get(key);
    return v ? v : &kNullV;
}
std::string str_fld(const V& o, const char* key) {
    const V* v = o.get(key);
    return v && v->t == T::Str ? v->s : std::string();
}


RSJ validate_server_command(const std::string& command) {
    std::string trimmed = rust_trim(command);
    size_t count = cp_count(trimmed);
    if (count == 0 || count > 2000) {
        return rsj_err("Команда сервера пуста или слишком длинная");
    }
    size_t i = 0;
    while (i < trimmed.size()) {
        size_t n; uint32_t cp = decode_cp(trimmed, i, &n);
        if (rust_control(cp)) return rsj_err("Команда сервера не должна содержать управляющие символы");
        i = n;
    }
    return rsj_ok(mkstr(trimmed));
}

RSJ safe_server_name(const std::string& value) {
    std::string cleaned;
    cleaned.reserve(value.size());
    bool previous_invalid = false;
    std::string trimmed = rust_trim(value);
    size_t i = 0;
    while (i < trimmed.size()) {
        size_t n; uint32_t cp = decode_cp(trimmed, i, &n);
        if (ascii_alnum(cp) || cp == '.' || cp == '_' || cp == '-') {
            encode_cp(cleaned, cp);
            previous_invalid = false;
        } else if (!previous_invalid) {
            cleaned.push_back('-');
            previous_invalid = true;
        }
        i = n;
    }
    size_t a = 0, b = cleaned.size();
    while (a < b && (cleaned[a] == '.' || cleaned[a] == '-')) a++;
    while (b > a && (cleaned[b - 1] == '.' || cleaned[b - 1] == '-')) b--;
    cleaned = cleaned.substr(a, b - a);
    if (cleaned.empty()) return rsj_err("Имя сервера не может быть пустым");
    return rsj_ok(mkstr(take_chars_impl(cleaned, 64)));
}

const char* const SERVER_SOURCE_HOSTS[] = {
    "api.github.com", "api.leafmc.one", "api.papermc.io", "api.purpurmc.org",
    "ci.pufferfish.host", "fill-data.papermc.io", "fill.papermc.io", "github.com",
    "hub.spigotmc.org", "maven.minecraftforge.net", "meta.fabricmc.net",
    "objects.githubusercontent.com", "piston-meta.mojang.com", "raw.githubusercontent.com",
};

RSJ validate_server_source_url(const std::string& url) {
    // pragmatic port of url::Url::parse for the allowlist check
    size_t colon = url.find(':');
    if (colon == std::string::npos) return rsj_err("Некорректный адрес источника ядра");
    std::string scheme = url.substr(0, colon);
    if (scheme.empty()) return rsj_err("Некорректный адрес источника ядра");
    if (!((scheme[0] >= 'a' && scheme[0] <= 'z') || (scheme[0] >= 'A' && scheme[0] <= 'Z'))) {
        return rsj_err("Некорректный адрес источника ядра");
    }
    for (char c : scheme) {
        if (!(ascii_alnum((uint32_t)c) || c == '+' || c == '-' || c == '.')) {
            return rsj_err("Некорректный адрес источника ядра");
        }
    }
    std::string rest = url.substr(colon + 1);
    std::string host;
    if (rest.size() >= 2 && rest[0] == '/' && rest[1] == '/') {
        std::string authority = rest.substr(2);
        size_t end = authority.find_first_of("/?#");
        if (end != std::string::npos) authority = authority.substr(0, end);
        size_t at = authority.rfind('@');
        if (at != std::string::npos) authority = authority.substr(at + 1);
        if (!authority.empty() && authority[0] == '[') {
            size_t close = authority.find(']');
            if (close == std::string::npos) return rsj_err("Некорректный адрес источника ядра");
            host = authority.substr(0, close + 1);
        } else {
            size_t port_at = authority.find(':');
            if (port_at != std::string::npos) {
                std::string port = authority.substr(port_at + 1);
                for (char c : port) if (c < '0' || c > '9') return rsj_err("Некорректный адрес источника ядра");
                host = authority.substr(0, port_at);
            } else {
                host = authority;
            }
            if (host.empty() && scheme != "file") return rsj_err("Некорректный адрес источника ядра");
        }
    }
    std::string lowered;
    lowered.reserve(host.size());
    for (char c : host) lowered.push_back((char)std::tolower((unsigned char)c));
    while (!lowered.empty() && lowered.back() == '.') lowered.pop_back();
    for (const char* allowed : SERVER_SOURCE_HOSTS) {
        if (lowered == allowed) return rsj_ok(mknull());
    }
    std::string shown = lowered.empty() ? "неизвестный хост" : lowered;
    return rsj_err("Источник ядра не входит в официальный allowlist: " + shown);
}

RSJ server_java_requirement(const std::string& version) {
    std::string value = rust_trim(version);
    std::vector<std::string> parts;
    size_t start = 0;
    for (size_t i = 0; i <= value.size(); i++) {
        if (i == value.size() || value[i] == '.') {
            parts.push_back(value.substr(start, i - start));
            start = i + 1;
        }
    }
    auto zero = [] { V out; out.t = T::Obj; obj_set(out, "required", mkint(0)); obj_set(out, "component", mkstr("")); return out; };
    if (parts.size() != 2 && parts.size() != 3) return rsj_ok(zero());
    if (parts[0] != "1") return rsj_ok(zero());
    long long minor = 0, patch = 0;
    if (!parse_i64(parts[1], &minor)) return rsj_ok(zero());
    if (parts.size() == 3 && !parse_i64(parts[2], &patch)) return rsj_ok(zero());
    V out; out.t = T::Obj;
    if (minor > 20 || (minor == 20 && patch >= 5)) {
        obj_set(out, "required", mkint(21)); obj_set(out, "component", mkstr("java-runtime-delta"));
    } else if (minor >= 18) {
        obj_set(out, "required", mkint(17)); obj_set(out, "component", mkstr("java-runtime-gamma"));
    } else if (minor == 17) {
        obj_set(out, "required", mkint(16)); obj_set(out, "component", mkstr("java-runtime-alpha"));
    } else {
        obj_set(out, "required", mkint(8)); obj_set(out, "component", mkstr("jre-legacy"));
    }
    return rsj_ok(out);
}

RSJ initial_server_heap(const std::string& memory) {
    if (memory.size() < 2) return rsj_ok(mkstr(memory));
    char unit = memory[memory.size() - 1];
    unsigned long long factor = 0;
    if (unit == 'k' || unit == 'K') factor = 1024;
    else if (unit == 'm' || unit == 'M') factor = 1024ULL * 1024;
    else if (unit == 'g' || unit == 'G') factor = 1024ULL * 1024 * 1024;
    else return rsj_ok(mkstr(memory));
    std::string digits = memory.substr(0, memory.size() - 1);
    unsigned __int128 amount = 0;
    if (!parse_u128(digits, &amount)) return rsj_ok(mkstr(memory));
    const unsigned __int128 umax = ~(unsigned __int128)0;
    unsigned __int128 product = (amount > umax / factor) ? umax : amount * factor;
    if (product >= (unsigned __int128)512 * 1024 * 1024) return rsj_ok(mkstr("512M"));
    return rsj_ok(mkstr(memory));
}

// ---------- schedules ----------

RSJ parse_schedule_time(const std::string& value) {
    size_t colon = value.find(':');
    if (colon == std::string::npos) return rsj_ok(mknull());
    std::string hours = value.substr(0, colon);
    std::string minutes = value.substr(colon + 1);
    if (hours.empty() || hours.size() > 2) return rsj_ok(mknull());
    for (char c : hours) if (c < '0' || c > '9') return rsj_ok(mknull());
    if (minutes.size() != 2) return rsj_ok(mknull());
    for (char c : minutes) if (c < '0' || c > '9') return rsj_ok(mknull());
    long long h = 0, m = 0;
    if (!parse_i64(hours, &h) || !parse_i64(minutes, &m)) return rsj_ok(mknull());
    V out; out.t = T::Obj;
    obj_set(out, "hours", mkint(h));
    obj_set(out, "minutes", mkint(m));
    return rsj_ok(out);
}

// ^([01]?\d|2[0-3]):[0-5]\d\z
bool schedule_time_ok(const std::string& s) {
    size_t colon = s.find(':');
    if (colon == std::string::npos) return false;
    std::string h = s.substr(0, colon), m = s.substr(colon + 1);
    if (m.size() != 2 || !ascii_digit((uint32_t)m[0]) || m[0] > '5' || !ascii_digit((uint32_t)m[1])) return false;
    if (h.size() == 1) return ascii_digit((uint32_t)h[0]);
    if (h.size() == 2) {
        if (h[0] == '0' || h[0] == '1') return ascii_digit((uint32_t)h[1]);
        if (h[0] == '2') return h[1] >= '0' && h[1] <= '3';
    }
    return false;
}

// ^\d{4}-\d{2}-\d{2}\z
bool schedule_date_ok(const std::string& s) {
    if (s.size() != 10) return false;
    for (size_t i = 0; i < s.size(); i++) {
        if (i == 4 || i == 7) { if (s[i] != '-') return false; }
        else if (!ascii_digit((uint32_t)s[i])) return false;
    }
    return true;
}

RSJ normalize_restart_schedule(const V* raw) {
    const V* r = (raw && raw->t == T::Obj) ? raw : nullptr;
    auto field = [&](const char* key, const char* fallback) {
        const V* inner = r ? r->get(key) : nullptr;
        return py_str(inner, fallback);
    };
    std::string time_value = rust_trim(field("time", "04:00"));
    if (!schedule_time_ok(time_value)) time_value = "04:00";
    long long warn = 1;
    const V* wn = r ? r->get("warn_minutes") : nullptr;
    if (wn) {
        bool found = false;
        long long v = 0;
        if (wn->t == T::Int || wn->t == T::UInt) { found = wn->as_i64(v); }
        else if (wn->t == T::Str) { found = parse_i64(rust_trim(wn->s), &v); }
        else if (wn->t == T::Bool) { v = wn->b ? 1 : 0; found = true; }
        if (found) warn = v;
    }
    if (warn < 0) warn = 0;
    if (warn > 30) warn = 30;
    std::string last_run = take_chars_impl(field("last_run", ""), 10);
    if (!schedule_date_ok(last_run)) last_run.clear();
    bool enabled = false;
    const V* en = r ? r->get("enabled") : nullptr;
    if (en && en->t == T::Bool) enabled = en->b;
    V out; out.t = T::Obj;
    obj_set(out, "enabled", mkbool(enabled));
    obj_set(out, "time", mkstr(time_value));
    obj_set(out, "warn_minutes", mkint(warn));
    obj_set(out, "last_run", mkstr(last_run));
    return rsj_ok(out);
}

// ---------- metrics and logs ----------

struct MetricsCacheCpp {
    bool has_prev = false;
    double previous_cpu_seconds = 0.0;
    double previous_sample_at = 0.0;
    unsigned long long peak_ram_bytes = 0;
    double peak_cpu_percent = 0.0;
};


RSJ compute_metrics(const V& request) {
    const V* cache = fld(request, "cache");
    MetricsCacheCpp mc;
    if (cache && cache->t == T::Obj) {
        const V* prev = fld(*cache, "previous_cpu_seconds");
        if (prev && prev->t == T::Double) { mc.has_prev = true; mc.previous_cpu_seconds = prev->d; }
        else if (prev && prev->t == T::Int) { mc.has_prev = true; mc.previous_cpu_seconds = (double)prev->i; }
        const V* psa = fld(*cache, "previous_sample_at");
        if (psa) psa->as_f64(mc.previous_sample_at);
        fld(*cache, "peak_ram_bytes")->as_u64(mc.peak_ram_bytes);
        fld(*cache, "peak_cpu_percent")->as_f64(mc.peak_cpu_percent);
    }
    uint32_t pid = 0;
    { const V* p = fld(request, "pid"); if (p) { unsigned long long u = 0; if (p->as_u64(u)) pid = (uint32_t)u; } }
    double started_at = 0, tps = 0, now = 0;
    fld(request, "started_at")->as_f64(started_at);
    fld(request, "tps")->as_f64(tps);
    fld(request, "now")->as_f64(now);
    bool running = false;
    { const V* r = fld(request, "running"); if (r && r->t == T::Bool) running = r->b; }
    long long players = 0, max_players = 0;
    fld(request, "players")->as_i64(players);
    fld(request, "max_players")->as_i64(max_players);
    unsigned long long storage_bytes = 0;
    fld(request, "storage_bytes")->as_u64(storage_bytes);
    const V* cpu_sec = fld(request, "cpu_seconds");
    const V* ram = fld(request, "ram_bytes");
    bool alive = cpu_sec && cpu_sec->t == T::Double && ram && (ram->t == T::Int || ram->t == T::UInt);
    double cpu_percent = 0.0;
    unsigned long long ram_bytes = 0;
    if (alive) {
        ram->as_u64(ram_bytes);
        if (mc.has_prev) {
            double elapsed = now - mc.previous_sample_at;
            if (elapsed < 0.05) elapsed = 0.05;
            cpu_percent = (cpu_sec->d - mc.previous_cpu_seconds) / elapsed * 100.0;
            if (cpu_percent < 0.0) cpu_percent = 0.0;
            if (cpu_percent > 999.0) cpu_percent = 999.0;
        }
        mc.previous_cpu_seconds = cpu_sec->d;
        mc.previous_sample_at = now;
        mc.has_prev = true;
    }
    if (ram_bytes > mc.peak_ram_bytes) mc.peak_ram_bytes = ram_bytes;
    if (cpu_percent > mc.peak_cpu_percent) mc.peak_cpu_percent = cpu_percent;
    long long uptime = 0;
    if (started_at > 0.0) { uptime = f64_to_i64(now - started_at); if (uptime < 0) uptime = 0; }
    V metrics; metrics.t = T::Obj;
    obj_set(metrics, "timestamp", mkdbl(now));
    obj_set(metrics, "pid", alive ? mkint(pid) : mkint(0));
    obj_set(metrics, "running", mkbool(running && alive));
    obj_set(metrics, "uptime_seconds", mkint(uptime));
    obj_set(metrics, "peak_ram_bytes", mkuint(mc.peak_ram_bytes));
    obj_set(metrics, "peak_cpu_percent", mkdbl(std::round(mc.peak_cpu_percent * 100.0) / 100.0));
    obj_set(metrics, "ram_bytes", mkuint(ram_bytes));
    obj_set(metrics, "cpu_percent", mkdbl(std::round(cpu_percent * 100.0) / 100.0));
    obj_set(metrics, "storage_bytes", mkuint(storage_bytes));
    obj_set(metrics, "players", mkint(players > 0 ? players : 0));
    obj_set(metrics, "max_players", mkint(max_players > 0 ? max_players : 0));
    obj_set(metrics, "tps", mkdbl(std::round((tps < 0.0 ? 0.0 : tps) * 100.0) / 100.0));
    V cache_out; cache_out.t = T::Obj;
    if (mc.has_prev) obj_set(cache_out, "previous_cpu_seconds", mkdbl(mc.previous_cpu_seconds));
    else obj_set(cache_out, "previous_cpu_seconds", mknull());
    obj_set(cache_out, "previous_sample_at", mkdbl(mc.previous_sample_at));
    obj_set(cache_out, "peak_ram_bytes", mkuint(mc.peak_ram_bytes));
    obj_set(cache_out, "peak_cpu_percent", mkdbl(mc.peak_cpu_percent));
    V out; out.t = T::Obj;
    obj_set(out, "metrics", metrics);
    obj_set(out, "cache", cache_out);
    return rsj_ok(out);
}

RSJ log_response(const V& request) {
    long long since = 0, cursor = 0;
    fld(request, "since")->as_i64(since);
    fld(request, "cursor")->as_i64(cursor);
    bool running = false;
    { const V* r = fld(request, "running"); if (r && r->t == T::Bool) running = r->b; }
    std::vector<std::pair<unsigned long long, std::string>> entries;
    const V* arr = fld(request, "entries");
    if (arr && arr->t == T::Arr) {
        for (const V& item : arr->arr) {
            if (item.t != T::Arr || item.arr.size() != 2) continue;
            unsigned long long seq = 0;
            item.arr[0].as_u64(seq);
            if (item.arr[1].t != T::Str) continue;
            entries.emplace_back(seq, item.arr[1].s);
        }
    }
    bool fast = since != 0 && !entries.empty() &&
                (long long)entries[0].first - 1 <= since && since <= cursor;
    V lines; lines.t = T::Arr;
    if (fast) {
        for (const auto& entry : entries) {
            if ((long long)entry.first > since) lines.arr.push_back(mkstr(entry.second));
        }
    } else {
        for (const auto& entry : entries) lines.arr.push_back(mkstr(entry.second));
    }
    V out; out.t = T::Obj;
    obj_set(out, "lines", lines);
    obj_set(out, "running", mkbool(running));
    obj_set(out, "cursor", mkint(cursor));
    obj_set(out, "reset", mkbool(fast ? false : since != 0));
    return rsj_ok(out);
}

// ---------- console ----------

std::vector<std::string> split_keepends_impl(const std::string& text) {
    std::vector<std::string> parts;
    size_t start = 0;
    for (size_t i = 0; i < text.size(); i++) {
        if (text[i] == '\n') {
            parts.push_back(text.substr(start, i - start + 1));
            start = i + 1;
        }
    }
    if (start < text.size()) parts.push_back(text.substr(start));
    return parts;
}

// ^([ \t]*server-port[ \t]*(?:=|:|[ \t]+)[ \t]*).*$ on a body without trailing \r\n
bool match_port_line(const std::string& body, size_t* group1_end) {
    size_t p = 0;
    while (p < body.size() && (body[p] == ' ' || body[p] == '\t')) p++;
    if (body.compare(p, 11, "server-port") != 0) return false;
    p += 11;
    size_t ws = p;
    while (p < body.size() && (body[p] == ' ' || body[p] == '\t')) p++;
    // разделитель: '=', ':' или сам пробельный пропуск, затем необязательный пробельный пропуск
    if (p < body.size() && (body[p] == '=' || body[p] == ':')) {
        p++;
        while (p < body.size() && (body[p] == ' ' || body[p] == '\t')) p++;
        *group1_end = p;
        return true;
    }
    if (p > ws) {
        *group1_end = p;
        return true;
    }
    return false;
}

// (?m)^[ \t]*server-ip[ \t]*(?:=|:|[ \t]+)[^\r\n]* at a line start
bool match_ip_line(const std::string& content) {
    size_t p = 0;
    while (p < content.size() && (content[p] == ' ' || content[p] == '\t')) p++;
    if (content.compare(p, 9, "server-ip") != 0) return false;
    p += 9;
    size_t ws = p;
    while (p < content.size() && (content[p] == ' ' || content[p] == '\t')) p++;
    if (p < content.size() && (content[p] == '=' || content[p] == ':')) return true;
    return p > ws;
}

RSJ server_properties_with_port(const V& request) {
    std::string content = fld(request, "content")->s;
    long long port = 0;
    fld(request, "port")->as_i64(port);
    bool public_bind = false;
    { const V* r = fld(request, "public_bind"); if (r && r->t == T::Bool) public_bind = r->b; }
    std::string newline = content.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    std::string port_text = std::to_string(port);
    std::string updated;
    bool found = false;
    for (const std::string& line : split_keepends_impl(content)) {
        size_t body_end = line.size();
        while (body_end > 0 && (line[body_end - 1] == '\r' || line[body_end - 1] == '\n')) body_end--;
        std::string body = line.substr(0, body_end);
        std::string ending = line.substr(body_end);
        size_t group1_end = 0;
        if (match_port_line(body, &group1_end)) {
            updated += body.substr(0, group1_end) + port_text + ending;
            found = true;
        } else {
            updated += line;
        }
    }
    if (!found) {
        std::vector<std::string> parts = split_keepends_impl(content);
        if (!parts.empty()) {
            std::string last = parts.back();
            if (!last.empty() && last.back() != '\n' && last.back() != '\r') updated += newline;
        }
        updated += "server-port=" + port_text + newline;
    }
    std::string result = updated;
    if (public_bind) {
        size_t matched = 0;
        std::string rebuilt;
        for (const std::string& line : split_keepends_impl(result)) {
            size_t stop = line.find_first_of("\r\n");
            std::string body = stop == std::string::npos ? line : line.substr(0, stop);
            std::string tail = stop == std::string::npos ? std::string() : line.substr(stop);
            if (match_ip_line(body)) {
                rebuilt += "server-ip=" + tail;
                matched++;
            } else {
                rebuilt += line;
            }
        }
        result = rebuilt;
        if (matched == 0) {
            if (!result.empty() && result.back() != '\n' && result.back() != '\r') result += newline;
            result += "server-ip=" + newline;
        }
    }
    return rsj_ok(mkstr(result));
}

RSJ select_console_lines(const V& request) {
    std::vector<std::string> lines;
    const V* arr = fld(request, "lines");
    if (arr && arr->t == T::Arr) {
        for (const V& item : arr->arr) if (item.t == T::Str) lines.push_back(item.s);
    }
    std::vector<std::string> selected;
    long long remaining = 256 * 1024;
    size_t skip = lines.size() > 800 ? lines.size() - 800 : 0;
    for (size_t i = lines.size(); i-- > skip;) {
        std::string text = tail_chars_impl(lines[i], 2048);
        long long size = (long long)text.size() + 16;
        if (size > remaining) break;
        remaining -= size;
        selected.push_back(text);
    }
    std::reverse(selected.begin(), selected.end());
    V out; out.t = T::Arr;
    for (const std::string& line : selected) out.arr.push_back(mkstr(line));
    return rsj_ok(out);
}

// There are (\d+) of a max of (\d+) players online — leftmost match
bool match_players_line(const std::string& line, long long* players, long long* max_players, bool* has_players, bool* has_max) {
    static const std::string head = "There are ";
    static const std::string mid = " of a max of ";
    static const std::string tail = " players online";
    size_t pos = 0;
    while ((pos = line.find(head, pos)) != std::string::npos) {
        size_t p = pos + head.size();
        size_t d1 = p;
        while (d1 < line.size() && line[d1] >= '0' && line[d1] <= '9') d1++;
        if (d1 > p && line.compare(d1, mid.size(), mid) == 0) {
            size_t q = d1 + mid.size();
            size_t d2 = q;
            while (d2 < line.size() && line[d2] >= '0' && line[d2] <= '9') d2++;
            if (d2 > q && line.compare(d2, tail.size(), tail) == 0) {
                std::string a = line.substr(p, d1 - p);
                std::string b = line.substr(q, d2 - q);
                long long v1 = 0, v2 = 0;
                *has_players = parse_i64(a, &v1);
                if (*has_players) *players = v1;
                *has_max = parse_i64(b, &v2);
                if (*has_max) *max_players = v2;
                return true;
            }
        }
        pos += head.size();
    }
    return false;
}

// (?:TPS|tps)[:= ]+([0-9]+(?:\.[0-9]+)?) — leftmost match
bool match_tps_line(const std::string& line, double* tps, bool* has_tps) {
    size_t i = 0;
    while (i < line.size()) {
        bool hit = false;
        size_t p = 0;
        if (line.compare(i, 3, "TPS") == 0) { hit = true; p = i + 3; }
        else if (line.compare(i, 3, "tps") == 0) { hit = true; p = i + 3; }
        if (!hit) { i++; continue; }
        size_t s = p;
        while (s < line.size() && (line[s] == ':' || line[s] == '=' || line[s] == ' ')) s++;
        if (s == p) { i++; continue; }
        size_t d = s;
        while (d < line.size() && line[d] >= '0' && line[d] <= '9') d++;
        if (d == s) { i++; continue; }
        size_t end = d;
        if (end < line.size() && line[end] == '.') {
            size_t f = end + 1;
            while (f < line.size() && line[f] >= '0' && line[f] <= '9') f++;
            if (f > end + 1) end = f;
        }
        std::string value = line.substr(s, end - s);
        const char* text = value.c_str();
        char* stop = nullptr;
        double parsed = std::strtod(text, &stop);
        if (stop && *stop == '\0') { *tps = parsed; *has_tps = true; return true; }
        i++;
    }
    return false;
}

RSJ parse_server_line(const V& request) {
    long long players = 0, max_players = 0;
    fld(request, "players")->as_i64(players);
    fld(request, "max_players")->as_i64(max_players);
    double tps = 0;
    fld(request, "tps")->as_f64(tps);
    std::string line = fld(request, "line")->s;
    long long p1 = players, p2 = max_players;
    double t1 = tps;
    bool has_players = false, has_max = false, has_tps = false;
    match_players_line(line, &p1, &p2, &has_players, &has_max);
    match_tps_line(line, &t1, &has_tps);
    V out; out.t = T::Obj;
    obj_set(out, "players", mkint(has_players ? p1 : players));
    obj_set(out, "max_players", mkint(has_max ? p2 : max_players));
    obj_set(out, "tps", mkdbl(has_tps ? t1 : tps));
    return rsj_ok(out);
}

// ---------- core versions ----------

const size_t MAX_CORE_VERSIONS = 200;

// Vec<u32> lexicographic compare, descending
bool version_key_greater(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b) {
    size_t n = std::min(a.size(), b.size());
    for (size_t i = 0; i < n; i++) {
        if (a[i] != b[i]) return a[i] > b[i];
    }
    return a.size() > b.size();
}

bool minecraft_version_key(const std::string& version, std::vector<uint32_t>* out) {
    std::vector<uint32_t> parts;
    size_t start = 0;
    for (size_t i = 0; i <= version.size(); i++) {
        if (i == version.size() || version[i] == '.') {
            uint32_t value = 0;
            if (!parse_u32(version.substr(start, i - start), &value)) return false;
            parts.push_back(value);
            start = i + 1;
        }
    }
    if (parts.empty() || parts.size() > 3) return false;
    *out = parts;
    return true;
}

RSJ unique_core_versions(const V& request) {
    std::vector<std::string> values;
    const V* arr = fld(request, "values");
    if (arr && arr->t == T::Arr) {
        for (const V& item : arr->arr) if (item.t == T::Str) values.push_back(item.s);
    }
    std::unordered_set<std::string> seen;
    std::vector<std::pair<std::string, std::vector<uint32_t>>> result;
    for (const std::string& raw : values) {
        std::string version = rust_trim(raw);
        if (version.empty()) continue;
        if (!seen.insert(version).second) continue;
        std::vector<uint32_t> key;
        if (!minecraft_version_key(version, &key)) continue;
        result.emplace_back(version, key);
    }
    std::stable_sort(result.begin(), result.end(), [](const auto& a, const auto& b) {
        return version_key_greater(a.second, b.second);
    });
    if (result.size() > MAX_CORE_VERSIONS) result.resize(MAX_CORE_VERSIONS);
    V out; out.t = T::Arr;
    for (const auto& item : result) out.arr.push_back(mkstr(item.first));
    return rsj_ok(out);
}

RSJ versions_from_payload(const V& request) {
    V out; out.t = T::Arr;
    const V* payload = fld(request, "payload");
    const V* versions = payload ? payload->get("versions") : nullptr;
    if (!versions) return rsj_ok(out);
    if (versions->t == T::Arr) {
        for (const V& item : versions->arr) if (item.t == T::Str) out.arr.push_back(mkstr(item.s));
    } else if (versions->t == T::Obj) {
        for (const auto& group : versions->obj) {
            if (group.second.t != T::Arr) continue;
            for (const V& item : group.second.arr) if (item.t == T::Str) out.arr.push_back(mkstr(item.s));
        }
    }
    return rsj_ok(out);
}

RSJ github_branch_versions(const V& request) {
    V out; out.t = T::Arr;
    std::string prefix = fld(request, "prefix")->s;
    const V* payload = fld(request, "payload");
    if (!payload || payload->t != T::Arr) return rsj_ok(out);
    for (const V& branch : payload->arr) {
        const V* name = branch.get("name");
        if (!name || name->t != T::Str) continue;
        const std::string& value = name->s;
        if (value.size() < prefix.size() || value.compare(0, prefix.size(), prefix) != 0) continue;
        std::string rest = value.substr(prefix.size());
        size_t i = 0;
        while (i < rest.size() && rest[i] >= '0' && rest[i] <= '9') i++;
        if (i == 0) continue;
        // (\.\d+){1,2}: one group required, greedy second group first
        bool matched = false;
        std::string captured;
        if (i < rest.size() && rest[i] == '.') {
            size_t j = i + 1;
            while (j < rest.size() && rest[j] >= '0' && rest[j] <= '9') j++;
            if (j > i + 1) {
                size_t end1 = j;
                if (end1 < rest.size() && rest[end1] == '.') {
                    size_t k = end1 + 1;
                    while (k < rest.size() && rest[k] >= '0' && rest[k] <= '9') k++;
                    if (k > end1 + 1 && k == rest.size()) {
                        captured = rest.substr(0, k);
                        matched = true;
                    }
                }
                if (!matched && end1 == rest.size()) {
                    captured = rest.substr(0, end1);
                    matched = true;
                }
            }
        }
        if (matched) out.arr.push_back(mkstr(captured));
    }
    return rsj_ok(out);
}

// \b word-char test (Rust \b uses Unicode word chars; tags are ASCII here)
bool regex_word(uint32_t cp) {
    return ascii_alnum(cp) || cp == '_' || cp >= 0x80;
}

bool word_before(const std::string& s, size_t i) {
    if (i == 0) return false;
    size_t k = i - 1;
    while (k > 0 && ((unsigned char)s[k] & 0xC0) == 0x80) k--;
    size_t n; uint32_t cp = decode_cp(s, k, &n);
    if (n != i) return false;
    return regex_word(cp);
}

bool word_after(const std::string& s, size_t i) {
    if (i >= s.size()) return false;
    size_t n; uint32_t cp = decode_cp(s, i, &n);
    return regex_word(cp);
}

// \b\d+\.\d+(?:\.\d+)?\b over one string, pushing every capture
void scan_version_numbers(const std::string& text, V* out) {
    size_t i = 0;
    while (i < text.size()) {
        if (word_before(text, i) || !ascii_digit((uint32_t)text[i])) { i++; continue; }
        size_t j = i;
        while (j < text.size() && ascii_digit((uint32_t)text[j])) j++;
        bool matched = false;
        size_t match_end = 0;
        // depth-first backtracking: d1 longest first
        for (size_t d1 = j; d1 > i && !matched; d1--) {
            if (d1 >= text.size() || text[d1] != '.') continue;
            size_t k = d1 + 1;
            while (k < text.size() && ascii_digit((uint32_t)text[k])) k++;
            for (size_t d2 = k; d2 > d1 + 1 && !matched; d2--) {
                // optional (?:\.\d+)? greedy first
                if (d2 < text.size() && text[d2] == '.') {
                    size_t m = d2 + 1;
                    while (m < text.size() && ascii_digit((uint32_t)text[m])) m++;
                    for (size_t d3 = m; d3 > d2 + 1 && !matched; d3--) {
                        if (word_after(text, d3)) continue;
                        out->arr.push_back(mkstr(text.substr(i, d3 - i)));
                        match_end = d3;
                        matched = true;
                    }
                }
                if (!matched && word_after(text, d2)) continue;
                if (!matched) {
                    out->arr.push_back(mkstr(text.substr(i, d2 - i)));
                    match_end = d2;
                    matched = true;
                }
            }
        }
        i = matched ? match_end : i + 1;
    }
}

RSJ patina_release_versions(const V& request) {
    V out; out.t = T::Arr;
    const V* payload = fld(request, "payload");
    if (!payload || payload->t != T::Arr) return rsj_ok(out);
    for (const V& release : payload->arr) {
        const V* tag = release.get("tag_name");
        const V* name = release.get("name");
        std::string text = (tag && tag->t == T::Str ? tag->s : std::string()) + " " +
                           (name && name->t == T::Str ? name->s : std::string());
        scan_version_numbers(text, &out);
    }
    return rsj_ok(out);
}

RSJ mojang_release_versions(const V& request) {
    V raw; raw.t = T::Arr;
    const V* payload = fld(request, "payload");
    const V* versions = payload ? payload->get("versions") : nullptr;
    if (versions && versions->t == T::Arr) {
        for (const V& item : versions->arr) {
            const V* type = item.get("type");
            const V* id = item.get("id");
            if (type && type->t == T::Str && type->s == "release" && id && id->t == T::Str) {
                raw.arr.push_back(mkstr(id->s));
            }
        }
    }
    V args; args.t = T::Obj;
    obj_set(args, "values", raw);
    return unique_core_versions(args);
}

RSJ fabric_meta_versions(const V& request) {
    V out; out.t = T::Arr;
    const V* payload = fld(request, "payload");
    if (payload && payload->t == T::Arr) {
        for (const V& row : payload->arr) {
            const V* stable = row.get("stable");
            const V* version = row.get("version");
            if (stable && stable->t == T::Bool && stable->b && version && version->t == T::Str) {
                out.arr.push_back(mkstr(version->s));
            }
        }
    }
    return rsj_ok(out);
}

RSJ fabric_stable_version(const V& request) {
    const V* payload = fld(request, "payload");
    if (payload && payload->t == T::Arr && !payload->arr.empty()) {
        for (const V& row : payload->arr) {
            const V* stable = row.get("stable");
            const V* version = row.get("version");
            if (stable && stable->t == T::Bool && stable->b && version && version->t == T::Str) {
                return rsj_ok(mkstr(version->s));
            }
        }
        const V& first = payload->arr.front();
        const V* version = first.get("version");
        if (version && version->t == T::Str) return rsj_ok(mkstr(version->s));
    }
    return rsj_ok(mknull());
}

// ---------- forge ----------

// split on '.', '-', '+' — every part parses as i64 or falls back to 0
RSJ forge_version_key(const V& request) {
    std::string value = fld(request, "value")->s;
    V out; out.t = T::Arr;
    size_t start = 0;
    for (size_t i = 0; i <= value.size(); i++) {
        if (i == value.size() || value[i] == '.' || value[i] == '-' || value[i] == '+') {
            long long part = 0;
            parse_i64(value.substr(start, i - start), &part);
            out.arr.push_back(mkint(part));
            start = i + 1;
        }
    }
    return rsj_ok(out);
}

bool forge_key_greater(const std::vector<long long>& a, const std::vector<long long>& b) {
    size_t n = std::min(a.size(), b.size());
    for (size_t i = 0; i < n; i++) {
        if (a[i] != b[i]) return a[i] > b[i];
    }
    return a.size() > b.size();
}

RSJ forge_maven_versions(const V& request) {
    std::string text = fld(request, "text")->s;
    V out; out.t = T::Arr;
    size_t cursor = 0;
    while (true) {
        size_t start = text.find("<version>", cursor);
        if (start == std::string::npos) break;
        size_t after = start + 9;
        size_t end = text.find("</version>", after);
        if (end == std::string::npos) break;
        std::string value = rust_trim(text.substr(after, end - after));
        if (!value.empty()) out.arr.push_back(mkstr(value));
        cursor = end + 10;
    }
    if (out.arr.empty()) return rsj_err("Forge maven не вернул список версий");
    return rsj_ok(out);
}

// версии Minecraft, для которых есть сборки Forge (новые сверху)
RSJ forge_game_versions(const V& request) {
    std::vector<std::string> versions;
    const V* arr = fld(request, "versions");
    if (arr && arr->t == T::Arr) {
        for (const V& item : arr->arr) if (item.t == T::Str) versions.push_back(item.s);
    }
    std::vector<std::string> games;
    for (const std::string& version : versions) {
        size_t split = version.rfind('-');
        if (split == std::string::npos) continue;
        std::string game = version.substr(0, split);
        bool ok = !game.empty();
        for (char c : game) if (!ascii_digit((uint32_t)c) && c != '.') ok = false;
        if (!ok) continue;
        bool seen = false;
        for (const std::string& existing : games) if (existing == game) { seen = true; break; }
        if (!seen) games.push_back(game);
    }
    std::vector<std::pair<std::string, std::vector<long long>>> keyed;
    for (const std::string& game : games) {
        std::vector<long long> key;
        size_t start = 0;
        for (size_t i = 0; i <= game.size(); i++) {
            if (i == game.size() || game[i] == '.' || game[i] == '-' || game[i] == '+') {
                long long part = 0;
                parse_i64(game.substr(start, i - start), &part);
                key.push_back(part);
                start = i + 1;
            }
        }
        keyed.emplace_back(game, key);
    }
    std::stable_sort(keyed.begin(), keyed.end(), [](const auto& a, const auto& b) {
        return forge_key_greater(a.second, b.second);
    });
    V out; out.t = T::Arr;
    for (const auto& item : keyed) out.arr.push_back(mkstr(item.first));
    return rsj_ok(out);
}

RSJ forge_pick_version(const V& request) {
    std::vector<std::string> versions;
    const V* arr = fld(request, "versions");
    if (arr && arr->t == T::Arr) {
        for (const V& item : arr->arr) if (item.t == T::Str) versions.push_back(item.s);
    }
    std::string minecraft_version = fld(request, "minecraft_version")->s;
    std::string build = fld(request, "build")->s;
    std::string prefix = minecraft_version + "-";
    std::vector<std::string> candidates;
    for (const std::string& version : versions) {
        if (version.compare(0, prefix.size(), prefix) == 0) candidates.push_back(version);
    }
    if (candidates.empty()) {
        return rsj_err("Forge maven не нашёл сборки для " + minecraft_version);
    }
    std::string chosen;
    std::string trimmed = rust_trim(build);
    if (trimmed.empty()) {
        chosen = candidates.back();
    } else {
        std::string wanted = minecraft_version + "-" + trimmed;
        for (const std::string& candidate : candidates) {
            if (candidate == wanted) { chosen = candidate; break; }
        }
    }
    if (chosen.empty()) {
        return rsj_err("Forge maven не нашёл сборку " + minecraft_version + "-" + build);
    }
    V out; out.t = T::Obj;
    obj_set(out, "chosen", mkstr(chosen));
    obj_set(out, "forge_build", mkstr(chosen.size() >= prefix.size() ? chosen.substr(prefix.size()) : std::string()));
    return rsj_ok(out);
}

RSJ minecraft_version_key_json(const V& request) {
    std::vector<uint32_t> key;
    const V* version = request.get("version");
    if (version && version->t == T::Str &&
        minecraft_version_key(version->s, &key)) {
        V out; out.t = T::Arr;
        for (uint32_t value : key) out.arr.push_back(mkuint(value));
        return rsj_ok(out);
    }
    return rsj_ok(mknull());
}

// ---------- dispatcher ----------

} // namespace

extern "C" char* niv_server_call(const char* request, size_t len) {
    std::string response;
    {
        V parsed;
        std::string error;
        if (!nivj::parse(std::string(request ? request : "", len), parsed, error) || parsed.t != T::Obj) {
            response = "{\"ok\":false,\"e\":\"server_core: некорректный запрос\"}";
        } else {
            const V* cmd = parsed.get("cmd");
            RSJ result;
            bool handled = false;
            if (cmd && cmd->t == T::Str) {
                const std::string& name = cmd->s;
                if (name == "validate_server_command") {
                    result = validate_server_command(parsed.get("command") ? parsed.get("command")->s : std::string());
                    handled = true;
                } else if (name == "safe_server_name") {
                    result = safe_server_name(parsed.get("value") ? parsed.get("value")->s : std::string());
                    handled = true;
                } else if (name == "validate_server_source_url") {
                    result = validate_server_source_url(parsed.get("url") ? parsed.get("url")->s : std::string());
                    handled = true;
                } else if (name == "server_java_requirement") {
                    result = server_java_requirement(parsed.get("version") ? parsed.get("version")->s : std::string());
                    handled = true;
                } else if (name == "initial_server_heap") {
                    result = initial_server_heap(parsed.get("memory") ? parsed.get("memory")->s : std::string());
                    handled = true;
                } else if (name == "parse_schedule_time") {
                    result = parse_schedule_time(parsed.get("value") ? parsed.get("value")->s : std::string());
                    handled = true;
                } else if (name == "normalize_restart_schedule") {
                    result = normalize_restart_schedule(parsed.get("value"));
                    handled = true;
                } else if (name == "compute_metrics") {
                    result = compute_metrics(parsed);
                    handled = true;
                } else if (name == "log_response") {
                    result = log_response(parsed);
                    handled = true;
                } else if (name == "server_properties_with_port") {
                    result = server_properties_with_port(parsed);
                    handled = true;
                } else if (name == "select_console_lines") {
                    result = select_console_lines(parsed);
                    handled = true;
                } else if (name == "parse_server_line") {
                    result = parse_server_line(parsed);
                    handled = true;
                } else if (name == "unique_core_versions") {
                    result = unique_core_versions(parsed);
                    handled = true;
                } else if (name == "versions_from_payload") {
                    result = versions_from_payload(parsed);
                    handled = true;
                } else if (name == "github_branch_versions") {
                    result = github_branch_versions(parsed);
                    handled = true;
                } else if (name == "patina_release_versions") {
                    result = patina_release_versions(parsed);
                    handled = true;
                } else if (name == "mojang_release_versions") {
                    result = mojang_release_versions(parsed);
                    handled = true;
                } else if (name == "fabric_meta_versions") {
                    result = fabric_meta_versions(parsed);
                    handled = true;
                } else if (name == "fabric_stable_version") {
                    result = fabric_stable_version(parsed);
                    handled = true;
                } else if (name == "forge_maven_versions") {
                    result = forge_maven_versions(parsed);
                    handled = true;
                } else if (name == "forge_version_key") {
                    result = forge_version_key(parsed);
                    handled = true;
                } else if (name == "forge_game_versions") {
                    result = forge_game_versions(parsed);
                    handled = true;
                } else if (name == "forge_pick_version") {
                    result = forge_pick_version(parsed);
                    handled = true;
                } else if (name == "minecraft_version_key") {
                    result = minecraft_version_key_json(parsed);
                    handled = true;
                }
            }
            if (!handled) {
                response = "{\"ok\":false,\"e\":\"server_core: неизвестная команда\"}";
            } else {
                V envelope; envelope.t = T::Obj;
                if (result.ok) {
                    obj_set(envelope, "ok", mkbool(true));
                    obj_set(envelope, "v", result.value);
                } else {
                    obj_set(envelope, "ok", mkbool(false));
                    obj_set(envelope, "e", mkstr(result.error));
                }
                nivj::write(envelope, response);
            }
        }
    }
    char* out = (char*)std::malloc(response.size() + 1);
    if (!out) return nullptr;
    std::memcpy(out, response.c_str(), response.size());
    out[response.size()] = '\0';
    return out;
}

extern "C" void niv_server_free(char* p) {
    std::free(p);
}
