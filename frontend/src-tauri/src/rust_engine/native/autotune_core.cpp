#include "autotune_core.h"
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <map>
#include <vector>

namespace {

// ---- константы autotune.rs ----
const int64_t MIN_HEAP_MIB = 1024;
const int64_t VANILLA_HEAP_MIB = 2048;
const int64_t HEAP_PER_MOD_MIB = 24;
const int64_t HEAP_PER_1000_CLASSES_MIB = 12;
const int64_t SHADER_HEAP_MIB = 512;
const int64_t MAX_HEAP_MIB = 32768;
const double SYSTEM_MEMORY_SHARE = 0.75;
const double MOBILE_SYSTEM_MEMORY_SHARE = 0.65;
const int64_t HEAP_STEP_MIB = 512;
const int64_t MOBILE_TOTAL_MIB = 6144;
const int64_t MOBILE_HEAP_STEP_MIB = 256;
const int64_t RENDER_DISTANCE_FREE = 12;
const int64_t RENDER_DISTANCE_HEAP_STEP_MIB = 48;
const int64_t SIMULATION_DISTANCE_FREE = 10;
const int64_t SIMULATION_DISTANCE_HEAP_STEP_MIB = 32;

const char* PERF_MOD_IDS[] = {
    "sodium","rubidium","embeddium","xenon","vulkanmod","lithium","phosphor",
    "starlight","krypton","ferritecore","modernfix","immediatelyfast",
    "entityculling","cullleaves","memoryleakfix","lazydfu","smoothboot",
    "chunky","modmenu",
};
const char* SHADER_MOD_IDS[] = {"iris","oculus","optifine"};
const char* WORLDGEN_MOD_IDS[] = {
    "terralith","tectonic","biomesoplenty","biomes_o_plenty",
    "oh_the_biomes_youll_go","byg","regions_unexplored","wythers",
    "continents","nullscape","incendium",
};
const char* HEAVY_CONTENT_MOD_IDS[] = {
    "create","mekanism","gregtech","gtceu","thermal","immersiveengineering",
    "botania","appliedenergistics2","ae2","rftools","twilightforest",
    "iceandfire","ad_astra",
};

// ---- Rust-совместимые примитивы ----
bool rust_i64_parse(const char* text, int64_t* out) {
    const unsigned char* p = (const unsigned char*)text;
    if (!*p) return false;
    bool neg = false;
    if (*p == '+' || *p == '-') { neg = (*p == '-'); p++; }
    if (!(*p >= '0' && *p <= '9')) return false;
    uint64_t acc = 0;
    const uint64_t limit = neg ? 9223372036854775808ULL : 9223372036854775807ULL;
    while (*p >= '0' && *p <= '9') {
        uint64_t d = (uint64_t)(*p - '0');
        if (acc > limit / 10 || (acc == limit / 10 && d > limit % 10)) return false;
        acc = acc * 10 + d;
        p++;
    }
    if (*p) return false;
    if (neg) {
        *out = (acc == 9223372036854775808ULL)
            ? INT64_MIN
            : -(int64_t)acc;
    } else {
        *out = (int64_t)acc;
    }
    return true;
}

bool is_ascii_digit(char c) { return c >= '0' && c <= '9'; }

bool ascii_digits_only(const std::string& s) {
    if (s.empty()) return false;
    for (char c : s) if (!is_ascii_digit(c)) return false;
    return true;
}

bool ascii_digits_all(const std::string& s) {
    for (char c : s) if (!is_ascii_digit(c)) return false;
    return true;
}

// str::trim: Rust режет unicode-пробелы, здесь ASCII-набор (совпадает для ASCII-входа)
bool is_ws(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
}

std::string trim_ascii(const char* s) {
    std::string t(s);
    size_t b = 0, e = t.size();
    while (b < e && is_ws(t[b])) b++;
    while (e > b && is_ws(t[e - 1])) e--;
    return t.substr(b, e - b);
}

// f64::from_str: без hex-форм и nan(...), остальное как strtod с полным потреблением
bool rust_f64_parse(const char* text, double* out) {
    const char* p = text;
    if (!*p) return false;
    if (*p == '+' || *p == '-') p++;
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) return false;
    if ((p[0]=='n'||p[0]=='N') && (p[1]=='a'||p[1]=='A') && (p[2]=='n'||p[2]=='N') && p[3]=='(') return false;
    errno = 0;
    char* end = nullptr;
    double v = strtod(text, &end);
    if (end == text || *end) return false;
    (void)errno;
    *out = v;
    return true;
}

// f64 -> i64 как в Rust: насыщающее приведение
int64_t sat_i64(double v) {
    if (v != v) return 0;
    if (v >= 9223372036854775808.0) return INT64_MAX;
    if (v <= -9223372036854775808.0) return INT64_MIN;
    return (int64_t)v;
}

// ---- версия Minecraft: regex 1\.(\d+)(?:\.(\d+))? без якоря, левое совпадение ----
bool version_parse(const std::string& s, int64_t* major, int64_t* minor) {
    for (size_t i = 0; i + 2 < s.size(); i++) {
        if (s[i] != '1' || s[i + 1] != '.' || !is_ascii_digit(s[i + 2])) continue;
        size_t j = i + 2;
        std::string digits;
        while (j < s.size() && is_ascii_digit(s[j])) { digits.push_back(s[j]); j++; }
        int64_t m = 0;
        if (!rust_i64_parse(digits.c_str(), &m)) return false; // переполнение => None
        int64_t n = 0;
        if (j < s.size() && s[j] == '.' && j + 1 < s.size() && is_ascii_digit(s[j + 1])) {
            std::string d2;
            size_t k = j + 1;
            while (k < s.size() && is_ascii_digit(s[k])) { d2.push_back(s[k]); k++; }
            if (!rust_i64_parse(d2.c_str(), &n)) n = 0;
        }
        if (major) *major = m;
        if (minor) *minor = n;
        return true;
    }
    return false;
}

// ---- JSON-вывод, совместимый с serde_json ----
void json_escape_to(std::string* out, const std::string& s) {
    out->push_back('"');
    for (unsigned char c : s) {
        switch (c) {
            case '"': *out += "\\\""; break;
            case '\\': *out += "\\\\"; break;
            case '\b': *out += "\\b"; break;
            case '\f': *out += "\\f"; break;
            case '\n': *out += "\\n"; break;
            case '\r': *out += "\\r"; break;
            case '\t': *out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    *out += buf;
                } else {
                    out->push_back((char)c);
                }
        }
    }
    out->push_back('"');
}

// ---- classify_mods ----
std::string normalize_mod(const std::string& s) {
    std::string r;
    for (char ch : s) {
        if (ch >= 'A' && ch <= 'Z') ch = (char)(ch - 'A' + 'a');
        r.push_back((ch == '-' || ch == ' ') ? '_' : ch);
    }
    return r;
}

bool contains_token(const std::string& probe, const char** tokens, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (probe.find(tokens[i]) != std::string::npos) return true;
    }
    return false;
}

// ---- option-хелперы ----
const NivAtPair* find_pair(const NivAtPair* pairs, size_t n, const std::string& key) {
    for (size_t i = 0; i < n; i++) {
        if (at_view(pairs[i].key) == key) return &pairs[i];
    }
    return nullptr;
}

int64_t stat_i64(const NivAtPair* pairs, size_t n, const std::string& key) {
    const NivAtPair* p = find_pair(pairs, n, key);
    if (!p || p->kind != 2) return 0;
    return p->ival;
}

int64_t option_i64(const NivAtPair* pairs, size_t n, const std::string& key) {
    const NivAtPair* p = find_pair(pairs, n, key);
    if (!p) return 0;
    if (p->kind == 2) return p->ival;
    if (p->kind == 4) {
        std::string t = trim_ascii(std::string(at_view(p->sval)).c_str());
        if (t.empty()) return 0;
        int64_t v = 0;
        if (!rust_i64_parse(t.c_str(), &v)) return 0;
        return v;
    }
    return 0;
}

bool option_text(const NivAtPair* pairs, size_t n, const std::string& key, std::string* out) {
    const NivAtPair* p = find_pair(pairs, n, key);
    if (!p || p->kind != 4) return false;
    *out = trim_ascii(std::string(at_view(p->sval)).c_str());
    return true;
}

bool bounded_numeric(const NivAtPair* pairs, size_t n, const std::string& key,
                     int64_t lo, int64_t hi, int64_t* out) {
    std::string raw;
    if (!option_text(pairs, n, key, &raw)) return false;
    if (raw.empty() || !ascii_digits_all(raw)) return false;
    int64_t v = 0;
    if (!rust_i64_parse(raw.c_str(), &v)) return false;
    if (v < lo || v > hi) return false;
    *out = v;
    return true;
}

bool bounded_float(const NivAtPair* pairs, size_t n, const std::string& key,
                   double lo, double hi, double* out) {
    std::string raw;
    if (!option_text(pairs, n, key, &raw)) return false;
    double v = 0;
    if (!rust_f64_parse(raw.c_str(), &v)) return false;
    if (!(v == v) || v == INFINITY || v == -INFINITY) return false;
    if (v < lo || v > hi) return false;
    *out = v;
    return true;
}

void push_text_change(std::map<std::string, std::string>* changes,
                      const NivAtPair* options, size_t options_n,
                      const std::string& key, const std::string& value) {
    std::string current;
    if (option_text(options, options_n, key, &current) && current == value) return;
    (*changes)[key] = value;
}

std::string i64_to_string(int64_t v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%lld", (long long)v);
    return std::string(buf);
}

std::string format_option_float(double value) {
    char one[64], two[64];
    std::snprintf(one, sizeof(one), "%.1f", value);
    double back = 0;
    if (!rust_f64_parse(one, &back)) back = value;
    double eps = 2.220446049250313e-16;
    if (back == value || (back - value >= 0 ? back - value : value - back) < eps) {
        return std::string(one);
    }
    std::snprintf(two, sizeof(two), "%.2f", value);
    std::string s(two);
    while (!s.empty() && s[s.size() - 1] == '0') s.pop_back();
    return s;
}

void set_numeric(std::map<std::string, std::string>* changes,
                 const NivAtPair* options, size_t options_n,
                 const std::string& key, int64_t lo, int64_t hi, int64_t target) {
    int64_t current = 0;
    if (!bounded_numeric(options, options_n, key, lo, hi, &current)) return;
    if (current != target) (*changes)[key] = i64_to_string(target);
}

void set_float(std::map<std::string, std::string>* changes,
               const NivAtPair* options, size_t options_n,
               const std::string& key, double lo, double hi, double target) {
    double current = 0;
    if (!bounded_float(options, options_n, key, lo, hi, &current)) return;
    std::string text = format_option_float(target);
    std::string cur;
    if (option_text(options, options_n, key, &cur) && cur == text) return;
    (*changes)[key] = text;
}

// ---- value_kind_for / integer_limit / allowed_tokens ----
int value_kind_for(const std::string& key) {
    if (key == "renderDistance" || key == "simulationDistance" || key == "maxFps"
        || key == "mipmapLevels" || key == "biomeBlendRadius" || key == "guiScale"
        || key == "chatLineSpacing" || key == "chatHeightFocused" || key == "glDebugVerbosity")
        return 1; // Integer
    if (key == "ao" || key == "entityShadows" || key == "vsync" || key == "enableVsync"
        || key == "pauseOnLostFocus" || key == "renderClouds")
        return 2; // Boolean
    if (key == "entityDistanceScaling" || key == "chatOpacity"
        || key == "textBackgroundOpacity" || key == "screenEffectScale")
        return 3; // Float
    if (key == "particles" || key == "graphicsMode" || key == "cloudStatus" || key == "clouds")
        return 4; // Enum
    return 0;
}

int64_t integer_limit(const std::string& key) {
    if (key == "renderDistance" || key == "simulationDistance") return 32;
    if (key == "maxFps") return 10000;
    if (key == "mipmapLevels") return 4;
    if (key == "biomeBlendRadius") return 7;
    if (key == "guiScale") return 4;
    if (key == "chatLineSpacing" || key == "chatHeightFocused") return 2;
    if (key == "glDebugVerbosity") return 5;
    return 1000000;
}

const char* const* allowed_tokens(const std::string& key, size_t* count) {
    static const char* particles[] = {"0","1","2","minimal","decreased","all"};
    static const char* graphics[] = {"0","1","2","fast","fancy","fabulous"};
    static const char* cloud_status[] = {"0","1","2","3","true","false","fast"};
    static const char* clouds[] = {"true","false","fast"};
    if (key == "particles") { *count = 6; return particles; }
    if (key == "graphicsMode") { *count = 6; return graphics; }
    if (key == "cloudStatus") { *count = 7; return cloud_status; }
    if (key == "clouds") { *count = 3; return clouds; }
    *count = 0;
    return nullptr;
}

bool token_in(const char* value, const char* const* tokens, size_t n) {
    for (size_t i = 0; i < n; i++) if (!std::strcmp(tokens[i], value)) return true;
    return false;
}

// ---- методы HardwareProfile, нужные порт ----
int64_t render_distance_ceiling(uint8_t gpu_class) {
    static const int64_t v[5] = {4, 8, 12, 18, 24};
    return v[gpu_class];
}

int64_t render_distance_target(uint8_t gpu_class, int64_t cpu_cores) {
    int64_t by_cpu;
    if (cpu_cores <= 3) by_cpu = 6;
    else if (cpu_cores <= 5) by_cpu = 8;
    else if (cpu_cores <= 7) by_cpu = 10;
    else if (cpu_cores <= 11) by_cpu = 12;
    else if (cpu_cores <= 15) by_cpu = 16;
    else by_cpu = 20;
    return by_cpu < render_distance_ceiling(gpu_class) ? by_cpu : render_distance_ceiling(gpu_class);
}

int64_t simulation_distance_ceiling(int64_t cpu_cores) {
    if (cpu_cores <= 3) return 5;
    if (cpu_cores <= 5) return 6;
    if (cpu_cores <= 7) return 8;
    if (cpu_cores <= 11) return 10;
    return 12;
}

int64_t fps_target(int64_t display_hz, bool* some) {
    if (display_hz <= 0) { *some = false; return 0; }
    *some = true;
    int64_t v = display_hz;
    if (v < 30) v = 30;
    if (v > 480) v = 480;
    return v;
}

int64_t gui_scale(int64_t display_width, int64_t display_height) {
    if (display_width <= 0 || display_height <= 0) return 0;
    int64_t height = display_height;
    if (height >= 2000) return 4;
    if (height >= 1400) return 3;
    if (height >= 1000) return 2;
    return 1;
}

// ---- память ----
void memory_profile(int64_t system_total_kib, uint8_t gpu_class, uint8_t tier,
                    int gpu_discrete, double* share, int64_t* step) {
    int64_t total_mib = system_total_kib / 1024;
    bool low_memory = total_mib > 0 && total_mib <= MOBILE_TOTAL_MIB;
    bool shared_memory = !gpu_discrete || gpu_class <= 1;
    if (low_memory || tier == 0 || shared_memory) {
        *share = MOBILE_SYSTEM_MEMORY_SHARE;
        *step = MOBILE_HEAP_STEP_MIB;
    } else {
        *share = SYSTEM_MEMORY_SHARE;
        *step = HEAP_STEP_MIB;
    }
}

int64_t system_reserve_mib(int gpu_discrete, int64_t total_mib) {
    if (total_mib <= 0) return 0;
    if (gpu_discrete) {
        int64_t a = 2048, b = total_mib / 4;
        return a < b ? a : b;
    }
    int64_t q = total_mib / 4;
    int64_t inner = q < 4096 ? q : 4096;
    int64_t sum = 2048 + inner;
    int64_t half = total_mib / 2;
    return sum < half ? sum : half;
}

int64_t clamp_i64(int64_t v, int64_t lo, int64_t hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

// ---- parse_memory_kib / format_memory_kib / java_memory_value ----
bool eq_ignore_ascii_case(const std::string& s, const char* other) {
    if (s.size() != std::strlen(other)) return false;
    for (size_t i = 0; i < s.size(); i++) {
        char a = s[i], b = other[i];
        if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = (char)(b - 'B' + 'a');
        if (a != b) return false;
    }
    return true;
}

bool parse_memory_kib(const char* raw_in, int64_t default_kib, int64_t* out) {
    std::string raw = trim_ascii(raw_in);
    if (raw.empty() || eq_ignore_ascii_case(raw, "auto") || eq_ignore_ascii_case(raw, "automatic")) {
        *out = default_kib;
        return true;
    }
    // ^(\d+(?:\.\d+)?)\s*([kmgt]i?b?|b)?$ без якоря начала, с якорем конца, регистр любой
    size_t i = 0;
    size_t int_digits = 0;
    while (i < raw.size() && is_ascii_digit(raw[i])) { i++; int_digits++; }
    if (int_digits == 0) return false;
    size_t num_end = i;
    if (i < raw.size() && raw[i] == '.') {
        size_t j = i + 1;
        size_t frac = 0;
        while (j < raw.size() && is_ascii_digit(raw[j])) { j++; frac++; }
        if (frac > 0) num_end = j;
    }
    std::string number_text = raw.substr(0, num_end);
    i = num_end;
    while (i < raw.size() && is_ws(raw[i])) i++;
    std::string unit = "m";
    if (i < raw.size()) {
        char c = (char)(raw[i] | 0x20);
        if (c == 'b') {
            unit = "b";
            i++;
        } else if (c == 'k' || c == 'm' || c == 'g' || c == 't') {
            unit = std::string(1, c);
            i++;
            if (i < raw.size() && (raw[i] | 0x20) == 'i') { unit += "i"; i++; }
            if (i < raw.size() && (raw[i] | 0x20) == 'b') { unit += "b"; i++; }
        } else {
            return false;
        }
    }
    if (i != raw.size()) return false;
    double number = 0;
    if (!rust_f64_parse(number_text.c_str(), &number)) return false;
    if (!(number == number) || number == INFINITY || number == -INFINITY || number <= 0.0) return false;
    double factor = 1.0;
    if (unit == "b") factor = 1.0 / 1024.0;
    else if (unit == "k" || unit == "kb" || unit == "kib") factor = 1.0;
    else if (unit == "m" || unit == "mb" || unit == "mib") factor = 1024.0;
    else if (unit == "g" || unit == "gb" || unit == "gib") factor = 1024.0 * 1024.0;
    else if (unit == "t" || unit == "tb" || unit == "tib") factor = 1024.0 * 1024.0 * 1024.0;
    else factor = 1.0;
    int64_t kib = sat_i64(number * factor);
    if (kib < 1) return false;
    *out = kib;
    return true;
}

std::string format_memory_kib(int64_t value) {
    int64_t kib = value < 1 ? 1 : value;
    if (kib % (1024 * 1024) == 0) return i64_to_string(kib / (1024 * 1024)) + "GiB";
    if (kib % 1024 == 0) return i64_to_string(kib / 1024) + "MiB";
    return i64_to_string(kib) + "KiB";
}

std::string java_memory_value(const char* value, int64_t default_kib) {
    int64_t kib = 0;
    if (!parse_memory_kib(value, default_kib, &kib)) return std::string();
    if (kib % (1024 * 1024) == 0) return i64_to_string(kib / (1024 * 1024)) + "G";
    if (kib % 1024 == 0) return i64_to_string(kib / 1024) + "M";
    return i64_to_string(kib) + "K";
}

// clamped_xms_argument: Some("-Xms...") или None
bool clamp_one_impl(const char* argument, int64_t max_heap_kib, int64_t default_kib,
                    std::string* out) {
    if (std::strncmp(argument, "-Xms", 4) != 0) return false;
    int64_t initial = 0;
    if (!parse_memory_kib(argument + 4, default_kib, &initial)) return false;
    if (initial <= max_heap_kib) return false;
    std::string max_heap = format_memory_kib(max_heap_kib);
    std::string value = java_memory_value(max_heap.c_str(), default_kib);
    if (value.empty()) return false;
    *out = "-Xms" + value;
    return true;
}

int emit_buffer(char* out, size_t cap, const std::string& text) {
    if (text.size() + 1 > cap) return -1;
    std::memcpy(out, text.c_str(), text.size() + 1);
    return 0;
}

int64_t mode_delta(uint8_t mode) {
    if (mode == 1) return 2;  // quality
    if (mode == 2) return -4; // performance
    return 0;
}

int safe_impl(const NivAtPair* options, size_t options_n,
    const std::string& key, const std::string& value) {
    int kind = value_kind_for(key);
    if (kind == 0) return 0;
    std::string current;
    if (!option_text(options, options_n, key, &current)) return 0;
    switch (kind) {
        case 1: {
            if (!ascii_digits_only(value) || !ascii_digits_only(current)) return 0;
            int64_t new_v = 0, old_v = 0;
            if (!rust_i64_parse(value.c_str(), &new_v) || !rust_i64_parse(current.c_str(), &old_v)) return 0;
            int64_t limit = integer_limit(key);
            int64_t hi = limit > old_v ? limit : old_v;
            return (new_v >= 0 && new_v <= hi) ? 1 : 0;
        }
        case 2: {
            bool v_ok = value == "true" || value == "false";
            bool c_ok = current == "true" || current == "false";
            return (v_ok && c_ok) ? 1 : 0;
        }
        case 3: {
            double new_v = 0, old_v = 0;
            if (!rust_f64_parse(value.c_str(), &new_v) || !rust_f64_parse(current.c_str(), &old_v)) return 0;
            bool new_finite = new_v == new_v && new_v != INFINITY && new_v != -INFINITY;
            bool old_finite = old_v == old_v && old_v != INFINITY && old_v != -INFINITY;
            return (new_finite && new_v >= 0.0 && new_v <= 5.0 && old_finite) ? 1 : 0;
        }
        default: {
            size_t n = 0;
            const char* const* allowed = allowed_tokens(key, &n);
            if (n == 0) return 0;
            bool same = ascii_digits_only(current) == ascii_digits_only(value);
            return (same && token_in(value.c_str(), allowed, n) && token_in(current.c_str(), allowed, n)) ? 1 : 0;
        }
    }
}

} // namespace

// ---- экспорт ----

int64_t niv_at_version_major(NivAtStr version) {
    std::string s(at_view(version));
    int64_t major = 0;
    if (!version_parse(s, &major, nullptr)) return -1;
    return major;
}

void niv_at_memory_profile(int64_t system_total_kib, uint8_t gpu_class,
    uint8_t tier, int gpu_discrete, double* share, int64_t* step) {
    memory_profile(system_total_kib, gpu_class, tier, gpu_discrete, share, step);
}

int niv_at_allowed_tokens(NivAtStr key, char* out, size_t cap) {
    size_t n = 0;
    const char* const* tokens = allowed_tokens(std::string(at_view(key)), &n);
    std::string json = "[";
    for (size_t i = 0; i < n; i++) {
        if (i) json += ",";
        json_escape_to(&json, tokens[i]);
    }
    json += "]";
    return emit_buffer(out, cap, json);
}

int niv_at_format_option_float(double value, char* out, size_t cap) {
    return emit_buffer(out, cap, format_option_float(value));
}

int64_t niv_at_required_java(NivAtStr version) {
    std::string s(at_view(version));
    int64_t major = 0, minor = 0;
    if (!version_parse(s, &major, &minor)) return 17;
    if (major >= 21 || (major == 20 && minor >= 5)) return 21;
    if (major >= 18) return 17;
    if (major == 17) return 16;
    return 8;
}

int niv_at_classify(const NivAtMod* mods, size_t count, char* out, size_t cap) {
    std::vector<std::string> perf, shader, worldgen, heavy;
    for (size_t i = 0; i < count; i++) {
        std::string mod_id = normalize_mod(std::string(at_view(mods[i].mod_id)));
        std::string name = normalize_mod(std::string(at_view(mods[i].name)));
        std::string probe = mod_id + " " + name;
        std::string label = mod_id.empty() ? name : mod_id;
        if (contains_token(probe, PERF_MOD_IDS, 19)) perf.push_back(label);
        if (contains_token(probe, SHADER_MOD_IDS, 3)) shader.push_back(label);
        if (contains_token(probe, WORLDGEN_MOD_IDS, 11)) worldgen.push_back(label);
        if (contains_token(probe, HEAVY_CONTENT_MOD_IDS, 13)) heavy.push_back(label);
    }
    std::string json = "{\"perf\":[";
    for (size_t i = 0; i < perf.size(); i++) {
        if (i) json += ",";
        json_escape_to(&json, perf[i]);
    }
    json += "],\"shader\":[";
    for (size_t i = 0; i < shader.size(); i++) {
        if (i) json += ",";
        json_escape_to(&json, shader[i]);
    }
    json += "],\"worldgen\":[";
    for (size_t i = 0; i < worldgen.size(); i++) {
        if (i) json += ",";
        json_escape_to(&json, worldgen[i]);
    }
    json += "],\"heavy\":[";
    for (size_t i = 0; i < heavy.size(); i++) {
        if (i) json += ",";
        json_escape_to(&json, heavy[i]);
    }
    json += "]}";
    return emit_buffer(out, cap, json);
}

int64_t niv_at_estimate_heap(const NivAtPair* stats, size_t stats_n,
    int64_t total_kib, int has_mods, const NivAtMod* mods, size_t mods_n,
    int has_options, const NivAtPair* options, size_t options_n,
    uint8_t gpu_class, uint8_t tier, int gpu_discrete) {
    int64_t mods_count = stat_i64(stats, stats_n, "mod_count");
    int64_t classes = stat_i64(stats, stats_n, "class_count");
    int64_t shaders = stat_i64(stats, stats_n, "shader_count");
    uint64_t heap = (uint64_t)VANILLA_HEAP_MIB;
    heap += (uint64_t)(int64_t)mods_count * (uint64_t)HEAP_PER_MOD_MIB;
    heap += (uint64_t)(int64_t)(classes / 1000) * (uint64_t)HEAP_PER_1000_CLASSES_MIB;
    if (shaders > 0) heap += (uint64_t)SHADER_HEAP_MIB;
    switch (gpu_class) {
        case 0: heap += 512; break;
        case 1: case 2: heap += 256; break;
        case 3: heap += 384; break;
        default: heap += 512; break;
    }
    if (has_mods && mods) {
        size_t worldgen_n = 0, heavy_n = 0;
        for (size_t i = 0; i < mods_n; i++) {
            std::string mod_id = normalize_mod(std::string(at_view(mods[i].mod_id)));
            std::string name = normalize_mod(std::string(at_view(mods[i].name)));
            std::string probe = mod_id + " " + name;
            if (contains_token(probe, WORLDGEN_MOD_IDS, 11)) worldgen_n++;
            if (contains_token(probe, HEAVY_CONTENT_MOD_IDS, 13)) heavy_n++;
        }
        heap += (uint64_t)(worldgen_n > 4 ? 4 : worldgen_n) * 256;
        heap += (uint64_t)(heavy_n > 4 ? 4 : heavy_n) * 384;
    }
    if (has_options && options) {
        int64_t render_distance = option_i64(options, options_n, "renderDistance");
        if (render_distance > RENDER_DISTANCE_FREE) {
            heap += (uint64_t)(render_distance - RENDER_DISTANCE_FREE)
                * (uint64_t)RENDER_DISTANCE_HEAP_STEP_MIB;
        }
        int64_t simulation_distance = option_i64(options, options_n, "simulationDistance");
        if (simulation_distance > SIMULATION_DISTANCE_FREE) {
            heap += (uint64_t)(simulation_distance - SIMULATION_DISTANCE_FREE)
                * (uint64_t)SIMULATION_DISTANCE_HEAP_STEP_MIB;
        }
    }
    double share = 0;
    int64_t step = 0;
    memory_profile(total_kib, gpu_class, tier, gpu_discrete, &share, &step);
    int64_t total_mib = total_kib / 1024;
    int64_t h = (int64_t)heap;
    if (total_mib > 0) {
        int64_t share_cap = sat_i64((double)total_mib * share);
        int64_t reserve_cap = total_mib - system_reserve_mib(gpu_discrete, total_mib);
        int64_t cap = share_cap < reserve_cap ? share_cap : reserve_cap;
        int64_t floor_cap = cap > MIN_HEAP_MIB ? cap : MIN_HEAP_MIB;
        if (h > floor_cap) h = floor_cap;
    }
    h = clamp_i64(h, MIN_HEAP_MIB, MAX_HEAP_MIB);
    return ((h + step - 1) / step) * step;
}

int niv_at_options(const NivAtPair* options, size_t options_n,
    uint8_t gpu_class, int64_t cpu_cores, int64_t display_hz,
    int64_t display_w, int64_t display_h, int64_t shader_packs,
    int64_t fps_cap, NivAtStr version, uint8_t mode,
    char* out, size_t cap) {
    int64_t major = 0, minor_unused = 0;
    if (!version_parse(std::string(at_view(version)), &major, &minor_unused)) {
        return emit_buffer(out, cap, "{}");
    }
    bool weak = gpu_class <= 1;
    bool software = gpu_class == 0;
    bool strong = gpu_class >= 3;
    bool shaders = shader_packs > 0;
    bool quality = mode == 1;
    bool perf = mode == 2;
    std::map<std::string, std::string> changes;

    if (major >= 5) {
        int64_t target = render_distance_target(gpu_class, cpu_cores) + mode_delta(mode);
        if (quality && !shaders) {
            int64_t ceiling = render_distance_ceiling(gpu_class);
            ceiling -= weak ? 1 : 0;
            if (target < ceiling) target = ceiling;
        }
        if (shaders) target -= perf ? 4 : 2;
        int64_t hi = render_distance_ceiling(gpu_class) > 4 ? render_distance_ceiling(gpu_class) : 4;
        target = clamp_i64(target, 4, hi);
        if (target < 4) target = 4;
        int64_t current = 0;
        if (bounded_numeric(options, options_n, "renderDistance", 2, 1024, &current)) {
            if (current > target) {
                push_text_change(&changes, options, options_n, "renderDistance", i64_to_string(target));
            } else if (current < target) {
                int64_t raised = current + 4;
                if (raised > target) raised = target;
                push_text_change(&changes, options, options_n, "renderDistance", i64_to_string(raised));
            }
        }
    }

    int64_t render_after = render_distance_target(gpu_class, cpu_cores);
    {
        auto it = changes.find("renderDistance");
        bool done = false;
        if (it != changes.end()) {
            int64_t parsed = 0;
            if (rust_i64_parse(it->second.c_str(), &parsed)) {
                render_after = parsed;
                done = true;
            }
        }
        if (!done) {
            int64_t from_options = 0;
            if (bounded_numeric(options, options_n, "renderDistance", 2, 1024, &from_options)) {
                render_after = from_options;
            }
        }
    }
    if (major >= 18) {
        int64_t target = simulation_distance_ceiling(cpu_cores) + mode_delta(mode);
        int64_t hi = render_after > 4 ? render_after : 4;
        target = clamp_i64(target, 4, hi);
        int64_t current = 0;
        if (bounded_numeric(options, options_n, "simulationDistance", 2, 1024, &current)) {
            if (current > target) {
                push_text_change(&changes, options, options_n, "simulationDistance", i64_to_string(target));
            } else if (current < target) {
                int64_t raised = current + 4;
                if (raised > target) raised = target;
                push_text_change(&changes, options, options_n, "simulationDistance", i64_to_string(raised));
            }
        }
    }
    if (major < 5) {
        std::string json = "{";
        bool first = true;
        for (const auto& entry : changes) {
            if (!first) json += ",";
            first = false;
            json_escape_to(&json, entry.first);
            json += ":";
            json_escape_to(&json, entry.second);
        }
        json += "}";
        return emit_buffer(out, cap, json);
    }

    int64_t refresh = 0;
    if (fps_cap > 0) {
        refresh = clamp_i64(fps_cap, 24, 480);
    } else {
        bool some = false;
        refresh = fps_target(display_hz, &some);
        if (!some) refresh = 0;
    }
    if (refresh > 0) {
        int64_t current = 0;
        if (bounded_numeric(options, options_n, "maxFps", 0, 10000, &current)) {
            if (current == 0 && (weak || perf)) {
                push_text_change(&changes, options, options_n, "maxFps", i64_to_string(refresh));
            } else if (current > refresh) {
                push_text_change(&changes, options, options_n, "maxFps", i64_to_string(refresh));
            }
        }
    }

    set_numeric(&changes, options, options_n, "mipmapLevels", 0, 4, 4);

    {
        std::string current;
        if (option_text(options, options_n, "graphicsMode", &current)) {
            if (current == "fabulous" && (perf || gpu_class <= 2)) {
                push_text_change(&changes, options, options_n, "graphicsMode", "fancy");
            } else if (current == "fast" && quality && strong) {
                push_text_change(&changes, options, options_n, "graphicsMode", "fancy");
            } else if (current == "fancy" && perf && weak) {
                push_text_change(&changes, options, options_n, "graphicsMode", "fast");
            }
        }
    }

    {
        std::string current;
        if (option_text(options, options_n, "ao", &current)) {
            if (current == "false" && quality && !weak) {
                push_text_change(&changes, options, options_n, "ao", "true");
            } else if (current == "true" && (perf || software)) {
                push_text_change(&changes, options, options_n, "ao", "false");
            }
        }
    }

    {
        int64_t current = 0;
        if (bounded_numeric(options, options_n, "biomeBlendRadius", 0, 7, &current)) {
            int64_t target = 0;
            if (perf) {
                target = gpu_class == 0 ? 0 : (gpu_class == 1 ? 1 : 2);
            } else if (quality) {
                if (gpu_class == 0) target = 0;
                else if (gpu_class == 1) target = 2;
                else if (gpu_class == 2) target = 4;
                else target = 7;
            } else {
                if (gpu_class == 0) target = 0;
                else if (gpu_class == 1) target = 2;
                else if (gpu_class == 2) target = 4;
                else target = 5;
            }
            if (current > target) {
                push_text_change(&changes, options, options_n, "biomeBlendRadius", i64_to_string(target));
            } else if (current < target && (quality || !weak)) {
                push_text_change(&changes, options, options_n, "biomeBlendRadius", i64_to_string(target));
            }
        }
    }

    {
        double entity_target = 0;
        if (perf) {
            entity_target = (gpu_class == 0 || gpu_class == 1) ? 0.5 : 0.75;
        } else if (quality) {
            if (gpu_class == 0) entity_target = 0.75;
            else if (gpu_class == 1) entity_target = 1.0;
            else if (gpu_class == 2) entity_target = 1.5;
            else entity_target = cpu_cores >= 8 ? 2.0 : 1.5;
        } else {
            if (gpu_class == 0) entity_target = 0.5;
            else if (gpu_class == 1) entity_target = 0.75;
            else if (gpu_class == 2 && cpu_cores <= 6) entity_target = 1.0;
            else entity_target = 1.25;
        }
        double current = 0;
        if (bounded_float(options, options_n, "entityDistanceScaling", 0.5, 5.0, &current)) {
            double diff = current - entity_target;
            if (diff < 0) diff = -diff;
            if (diff > 0.01) {
                double target = entity_target;
                if (shaders && quality) {
                    target = target < 1.5 ? target : 1.5;
                }
                push_text_change(&changes, options, options_n, "entityDistanceScaling", format_option_float(target));
            }
        }
    }

    {
        std::string current;
        if (option_text(options, options_n, "entityShadows", &current)) {
            if (current == "true" && (perf || weak)) {
                push_text_change(&changes, options, options_n, "entityShadows", "false");
            } else if (current == "false" && quality && strong) {
                push_text_change(&changes, options, options_n, "entityShadows", "true");
            }
        }
    }

    {
        std::string current;
        if (option_text(options, options_n, "particles", &current)) {
            const char* numeric = nullptr;
            if (mode == 2) numeric = gpu_class == 0 ? "0" : "1";
            else if (mode == 1) numeric = (gpu_class == 0 || gpu_class == 1) ? "1" : "2";
            else numeric = gpu_class == 0 ? "0" : (gpu_class == 1 ? "1" : nullptr);
            const char* legacy = nullptr;
            if (mode == 2) legacy = "decreased";
            else if (mode == 1) legacy = (gpu_class == 0 || gpu_class == 1) ? "decreased" : "all";
            else legacy = gpu_class == 0 ? "minimal" : (gpu_class == 1 ? "decreased" : nullptr);
            const char* target = ascii_digits_all(current) ? numeric : legacy;
            if (target && current != target) {
                push_text_change(&changes, options, options_n, "particles", target);
            }
        }
    }

    {
        const char* cloud_keys[2] = {"cloudStatus", "clouds"};
        for (int k = 0; k < 2; k++) {
            std::string current;
            if (!option_text(options, options_n, cloud_keys[k], &current)) continue;
            const char* target = nullptr;
            if (perf) target = "false";
            else if (quality) target = strong ? "true" : "fast";
            else if (software) target = "false";
            else if (gpu_class == 1) target = "fast";
            if (target && current != target) {
                push_text_change(&changes, options, options_n, cloud_keys[k], target);
            }
        }
    }

    {
        int64_t maxfps_current = 0;
        bool has_limit = false;
        if (bounded_numeric(options, options_n, "maxFps", 0, 10000, &maxfps_current) && maxfps_current > 0) {
            has_limit = true;
        }
        if (changes.find("maxFps") != changes.end()) has_limit = true;
        const char* vsync_keys[2] = {"vsync", "enableVsync"};
        for (int k = 0; k < 2; k++) {
            std::string current;
            if (!option_text(options, options_n, vsync_keys[k], &current)) continue;
            if (current == "false" && !has_limit && (weak || perf)) {
                push_text_change(&changes, options, options_n, vsync_keys[k], "true");
            } else if (current == "true" && has_limit && quality) {
                push_text_change(&changes, options, options_n, vsync_keys[k], "false");
            }
        }
    }

    {
        std::string current;
        if (option_text(options, options_n, "pauseOnLostFocus", &current) && current == "true" && perf) {
            push_text_change(&changes, options, options_n, "pauseOnLostFocus", "false");
        }
    }

    set_float(&changes, options, options_n, "chatOpacity", 0.0, 1.0, quality ? 0.9 : 1.0);
    set_float(&changes, options, options_n, "textBackgroundOpacity", 0.0, 1.0, perf ? 0.3 : 0.5);
    set_float(&changes, options, options_n, "screenEffectScale", 0.0, 1.0, perf ? 0.5 : 1.0);
    set_numeric(&changes, options, options_n, "glDebugVerbosity", 0, 5, perf ? 0 : 1);
    set_numeric(&changes, options, options_n, "chatLineSpacing", 0, 2, 0);
    set_numeric(&changes, options, options_n, "chatHeightFocused", 0, 2, 1);

    {
        int64_t gui_target = gui_scale(display_w, display_h);
        if (gui_target > 0) {
            int64_t current = 0;
            if (bounded_numeric(options, options_n, "guiScale", 0, 4, &current)) {
                if (current != 0 && current < gui_target) {
                    push_text_change(&changes, options, options_n, "guiScale", i64_to_string(gui_target));
                }
            }
        }
    }

    if (major < 18) {
        std::string current;
        if (option_text(options, options_n, "renderClouds", &current)) {
            const char* target = nullptr;
            if (perf) target = "false";
            else if (quality) target = "true";
            if (target && current != target) {
                push_text_change(&changes, options, options_n, "renderClouds", target);
            }
        }
    }

    for (auto it = changes.begin(); it != changes.end();) {
        if (!safe_impl(options, options_n, it->first, it->second)) {
            it = changes.erase(it);
        } else {
            ++it;
        }
    }

    std::string json = "{";
    bool first = true;
    for (const auto& entry : changes) {
        if (!first) json += ",";
        first = false;
        json_escape_to(&json, entry.first);
        json += ":";
        json_escape_to(&json, entry.second);
    }
    json += "}";
    return emit_buffer(out, cap, json);
}

int niv_at_safe(const NivAtPair* options, size_t options_n,
    NivAtStr key_in, NivAtStr value_in) {
    return safe_impl(options, options_n, std::string(at_view(key_in)), std::string(at_view(value_in)));
}

int niv_at_clamp_one(NivAtStr argument, int64_t max_heap_kib,
    int64_t default_kib, char* out, size_t cap) {
    std::string result;
    if (!clamp_one_impl(std::string(at_view(argument)).c_str(), max_heap_kib, default_kib, &result)) return 0;
    std::string json;
    json_escape_to(&json, result);
    return emit_buffer(out, cap, json);
}

int niv_at_clamp_xms(const NivAtStr* args, size_t n, int64_t max_heap_kib,
    int64_t default_kib, char* out, size_t cap) {
    bool changed = false;
    std::string json = "[";
    for (size_t i = 0; i < n; i++) {
        std::string clamped;
        std::string value(at_view(args[i]));
        if (clamp_one_impl(value.c_str(), max_heap_kib, default_kib, &clamped)) {
            changed = true;
            value = clamped;
        }
        if (i) json += ",";
        json_escape_to(&json, value);
    }
    json += "]";
    if (!changed) return emit_buffer(out, cap, "null");
    return emit_buffer(out, cap, json);
}

