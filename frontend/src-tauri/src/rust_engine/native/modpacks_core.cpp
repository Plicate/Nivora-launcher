#include "modpacks_core.h"
#include "niv_json.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <unordered_set>

using nivj::V;
using nivj::T;

// ------------------------------------------------------------- константы ---
static const char* LOADER_MANAGED_ROOTS[4] = {"versions", "libraries", "natives", "bin"};
static const char* MODPACK_ROOT_PREFIXES[4] = {"overrides", "client-overrides", ".minecraft", "minecraft"};
static const char* MODPACK_METADATA_FILES[7] = {
    "manifest.json", "modrinth.index.json", "modlist.html", "minecraftinstance.json",
    ".technicpack", "mmc-pack.json", "instance.cfg",
};
static const char* CURSEFORGE_MANIFEST_NAME = "manifest.json";
static const size_t MAX_MODPACK_ENTRIES = 20000;
static const unsigned long long MAX_MODPACK_UNCOMPRESSED_BYTES = 2ULL * 1024 * 1024 * 1024;

static bool in_list(const char* const* list, size_t n, const std::string& value) {
    for (size_t i = 0; i < n; i++) if (value == list[i]) return true;
    return false;
}

// ------------------------------------------------------------ rust-стиль ---
static bool rust_ws(uint32_t c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == 0x0B || c == 0x0C ||
           c == 0x85 || c == 0xA0 || c == 0x1680 ||
           (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 ||
           c == 0x202F || c == 0x205F || c == 0x3000;
}

static size_t utf8_next(const std::string& s, size_t i, uint32_t& cp) {
    unsigned char c = (unsigned char)s[i];
    if (c < 0x80) { cp = c; return i + 1; }
    if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) {
        cp = ((c & 0x1F) << 6) | ((unsigned char)s[i+1] & 0x3F); return i + 2;
    }
    if ((c & 0xF0) == 0xE0 && i + 2 < s.size()) {
        cp = ((c & 0x0F) << 12) | (((unsigned char)s[i+1] & 0x3F) << 6) | ((unsigned char)s[i+2] & 0x3F);
        return i + 3;
    }
    if ((c & 0xF8) == 0xF0 && i + 3 < s.size()) {
        cp = ((c & 0x07) << 18) | (((unsigned char)s[i+1] & 0x3F) << 12) |
             (((unsigned char)s[i+2] & 0x3F) << 6) | ((unsigned char)s[i+3] & 0x3F);
        return i + 4;
    }
    cp = 0xFFFD; return i + 1;
}

static void utf8_push(std::string& s, uint32_t cp) {
    if (cp < 0x80) s.push_back((char)cp);
    else if (cp < 0x800) { s.push_back((char)(0xC0 | (cp >> 6))); s.push_back((char)(0x80 | (cp & 0x3F))); }
    else if (cp < 0x10000) {
        s.push_back((char)(0xE0 | (cp >> 12))); s.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
        s.push_back((char)(0x80 | (cp & 0x3F)));
    } else {
        s.push_back((char)(0xF0 | (cp >> 18))); s.push_back((char)(0x80 | ((cp >> 12) & 0x3F)));
        s.push_back((char)(0x80 | ((cp >> 6) & 0x3F))); s.push_back((char)(0x80 | (cp & 0x3F)));
    }
}

static std::string rust_trim(const std::string& s) {
    size_t start = 0, end = s.size();
    while (start < s.size()) {
        uint32_t cp; size_t n = utf8_next(s, start, cp);
        if (!rust_ws(cp)) break;
        start = n;
    }
    while (end > start) {
        // walk backwards to char start
        size_t b = end - 1;
        while (b > start && ((unsigned char)s[b] & 0xC0) == 0x80) b--;
        uint32_t cp; utf8_next(s, b, cp);
        if (!rust_ws(cp)) break;
        end = b;
    }
    return s.substr(start, end - start);
}

static uint32_t lower_cp(uint32_t c) {
    if (c >= 'A' && c <= 'Z') return c + 32;
    if (c >= 0xC0 && c <= 0xDE && c != 0xD7) return c + 32;
    if (c >= 0x391 && c <= 0x3A9 && c != 0x3A2) return c + 32;
    if (c >= 0x400 && c <= 0x40F) return c + 80;
    if (c >= 0x410 && c <= 0x42F) return c + 32;
    if (c >= 0x400 && c <= 0x40F) return c + 80;
    return c;
}

static std::string rust_lowercase(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    size_t i = 0;
    while (i < s.size()) {
        uint32_t cp; size_t n = utf8_next(s, i, cp);
        utf8_push(out, lower_cp(cp));
        i = n;
    }
    return out;
}

static bool eq_ignore_ascii_case(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); i++) {
        char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x += 32;
        if (y >= 'A' && y <= 'Z') y += 32;
        if (x != y) return false;
    }
    return true;
}

static bool parse_i64_strict(const std::string& s, long long& out) {
    if (s.empty()) return false;
    size_t i = 0;
    bool neg = false;
    if (s[0] == '+' || s[0] == '-') { neg = s[0] == '-'; i = 1; }
    if (i >= s.size()) return false;
    unsigned long long limit = neg ? 9223372036854775808ULL : 9223372036854775807ULL;
    unsigned long long acc = 0;
    for (; i < s.size(); i++) {
        char c = s[i];
        if (c < '0' || c > '9') return false;
        unsigned long long digit = (unsigned long long)(c - '0');
        if (acc > (limit - digit) / 10) return false;
        acc = acc * 10 + digit;
        if (acc > limit) return false;
    }
    if (neg) out = (acc == 9223372036854775808ULL) ? (-9223372036854775807LL - 1) : -(long long)acc;
    else out = (long long)acc;
    return true;
}

static long long sat_i64_from_double(double d) {
    if (d != d) return 0; // NaN
    if (d >= 9223372036854775807.0) return 9223372036854775807LL;
    if (d <= -9223372036854775808.0) return (-9223372036854775807LL - 1);
    return (long long)d;
}

static unsigned long long sat_u64_from_double(double d) {
    if (d != d) return 0;
    if (d >= 18446744073709551615.0) return 18446744073709551615ULL;
    if (d <= 0.0) return 0;
    return (unsigned long long)d;
}

static std::string i64_to_str(long long v) {
    char buf[32];
    snprintf(buf, sizeof buf, "%lld", v);
    return buf;
}

static std::string u64_to_str(unsigned long long v) {
    char buf[32];
    snprintf(buf, sizeof buf, "%llu", v);
    return buf;
}

static std::string join_parts(const std::vector<std::string>& parts, const std::string& sep) {
    std::string out;
    for (size_t i = 0; i < parts.size(); i++) {
        if (i) out += sep;
        out += parts[i];
    }
    return out;
}

// ------------------------------------------------------------- утилиты ----
static std::string text_value(const V& value);

static std::string text_value(const V& value) {
    switch (value.t) {
        case T::Str: return rust_trim(value.s);
        case T::Obj: {
            const V* found = value.get("name");
            if (!found) found = value.get("displayName");
            if (!found) found = value.get("text");
            if (!found) found = value.get("url");
            static const V null_value;
            return text_value(found ? *found : null_value);
        }
        case T::Arr: {
            std::string out;
            bool first = true;
            for (const V& item : value.arr) {
                std::string part = text_value(item);
                if (part.empty()) continue;
                if (!first) out += ", ";
                first = false;
                out += part;
            }
            return out;
        }
        case T::Int: return i64_to_str(value.i);
        case T::UInt: return u64_to_str(value.u);
        case T::Double: {
            std::string out;
            nivj::format_double(value.d, out);
            return out;
        }
        case T::Bool: return value.b ? "True" : "False";
        case T::Null: return "";
    }
    return "";
}

static long long int_value(const V& value) {
    long long parsed = 0;
    if (value.t == T::Int) parsed = value.i;
    else if (value.t == T::UInt) {
        if (value.u <= 9223372036854775807ULL) parsed = (long long)value.u;
        else parsed = sat_i64_from_double((double)value.u);
    } else if (value.t == T::Double) parsed = sat_i64_from_double(value.d);
    else if (value.t == T::Str) {
        std::string t = rust_trim(value.s);
        long long v = 0;
        parsed = parse_i64_strict(t, v) ? v : 0;
    }
    return parsed > 0 ? parsed : 0;
}

static bool optional_int(const V& value, unsigned long long& out) {
    if (value.t == T::Null) return false;
    if (value.t == T::Int) { if (value.i < 0) { out = 0; return true; } out = (unsigned long long)value.i; return true; }
    if (value.t == T::UInt) { out = value.u; return true; }
    if (value.t == T::Double) { out = sat_u64_from_double(value.d); return true; }
    if (value.t == T::Str) {
        std::string t = rust_trim(value.s);
        long long v = 0;
        if (!parse_i64_strict(t, v)) return false;
        out = v < 0 ? 0 : (unsigned long long)v;
        return true;
    }
    return false;
}

static void game_versions(const V& value, std::vector<std::string>& out) {
    const V* candidates = value.get("game_versions");
    if (!candidates) candidates = value.get("gameVersions");
    if (!candidates) candidates = value.get("minecraftVersions");
    if (!candidates) candidates = value.get("minecraft_versions");
    if (!candidates) candidates = value.get("minecraft");
    if (!candidates) return;
    if (candidates->t == T::Str) {
        std::string t = rust_trim(candidates->s);
        if (!t.empty()) out.push_back(t);
        return;
    }
    if (candidates->t == T::Arr) {
        for (const V& item : candidates->arr) {
            std::string t = text_value(item);
            if (!t.empty()) out.push_back(t);
        }
    }
}

static std::string field_text(const V& item, const char* const* keys, size_t count) {
    for (size_t i = 0; i < count; i++) {
        const V* found = item.get(keys[i]);
        static const V null_value;
        std::string text = text_value(found ? *found : null_value);
        if (!text.empty()) return text;
    }
    return "";
}

static std::string field_text_or(const V& item, const char* const* keys, size_t count, const char* fallback) {
    std::string value = field_text(item, keys, count);
    return value.empty() ? std::string(fallback) : value;
}

static void take_chars(const std::string& s, size_t chars, std::string& out) {
    size_t i = 0, count = 0;
    while (i < s.size() && count < chars) {
        uint32_t cp; i = utf8_next(s, i, cp);
        count++;
    }
    out = s.substr(0, i);
}

static std::string safe_archive_name(const std::string& value) {
    std::string normalized;
    for (char c : value) normalized.push_back(c == '\\' ? '/' : c);
    size_t pos = normalized.rfind('/');
    std::string name = (pos == std::string::npos) ? normalized : normalized.substr(pos + 1);
    if (name.empty() || name == "." || name == ".." || name != normalized) {
        return "modpack.zip";
    }
    std::string out;
    take_chars(name, 160, out);
    return out;
}

static std::vector<std::string> split_char(const std::string& s, char sep) {
    std::vector<std::string> parts;
    size_t start = 0;
    for (size_t i = 0; i <= s.size(); i++) {
        if (i == s.size() || s[i] == sep) {
            parts.push_back(s.substr(start, i - start));
            start = i + 1;
        }
    }
    return parts;
}

static std::string replace_all(const std::string& s, char from, char to) {
    std::string out = s;
    for (char& c : out) if (c == from) c = to;
    return out;
}

static void trim_end_char(std::string& s, char c) {
    while (!s.empty() && s.back() == c) s.pop_back();
}

static void trim_matches_char(std::string& s, char c) {
    size_t b = 0, e = s.size();
    while (b < e && s[b] == c) b++;
    while (e > b && s[e - 1] == c) e--;
    s = s.substr(b, e - b);
}

static void strip_prefix_into(const std::string& s, const std::string& prefix, std::string& out, bool& ok) {
    if (s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0) {
        out = s.substr(prefix.size());
        ok = true;
    } else {
        out = s;
        ok = false;
    }
}

/// отклоняет абсолютные пути и компоненты `.` или `..`
struct AR { bool ok; std::string value; std::string error; };

static AR archive_name(const std::string& value) {
    std::string normalized = replace_all(value, '\\', '/');
    std::string trimmed = normalized;
    trim_end_char(trimmed, '/');
    if (trimmed.find('\0') != std::string::npos || (!trimmed.empty() && trimmed[0] == '/')) {
        return {false, "", "Модпак содержит небезопасный путь"};
    }
    for (const std::string& part : split_char(trimmed, '/')) {
        if (part.empty() || part == "." || part == "..") {
            return {false, "", "Модпак содержит небезопасный путь"};
        }
    }
    return {true, trimmed, ""};
}

static std::string archive_prefix(const std::vector<std::string>& names) {
    if (names.empty()) return "";
    std::unordered_set<std::string> first_parts;
    for (const std::string& value : names) {
        if (value.empty()) continue;
        first_parts.insert(split_char(value, '/')[0]);
    }
    std::string prefix;
    if (first_parts.size() == 1) prefix = *first_parts.begin();
    if (!prefix.empty()) {
        std::string with_slash = prefix + "/";
        for (const std::string& value : names) {
            std::string rest;
            bool ok;
            strip_prefix_into(value, with_slash, rest, ok);
            if (ok && (rest == "modrinth.index.json" || rest == "manifest.json")) {
                return with_slash;
            }
        }
    }
    return "";
}

static std::string strip_modpack_prefix(const std::string& value) {
    AR ar = archive_name(value);
    std::string normalized;
    if (!ar.ok) {
        normalized = replace_all(value, '\\', '/');
    } else {
        normalized = ar.value;
    }
    std::vector<std::string> parts = split_char(normalized, '/');
    while (!parts.empty()) {
        std::string lowered = rust_lowercase(parts[0]);
        if (in_list(MODPACK_ROOT_PREFIXES, 4, lowered)) {
            parts.erase(parts.begin());
        } else {
            break;
        }
    }
    return join_parts(parts, "/");
}

static bool loader_managed_path(const std::string& value) {
    std::string stripped = strip_modpack_prefix(value);
    std::string first = split_char(stripped, '/')[0];
    return !stripped.empty() && in_list(LOADER_MANAGED_ROOTS, 4, first);
}

static std::string join_parts2(const std::vector<std::string>& parts) {
    return join_parts(parts, "/");
}

static AR archive_destination(const std::string& value) {
    AR ar = archive_name(value);
    if (!ar.ok) return ar;
    std::vector<std::string> parts = split_char(ar.value, '/');
    for (const std::string& part : parts) {
        if (eq_ignore_ascii_case(part, "server-overrides")) {
            return {true, "", ""};
        }
    }
    while (!parts.empty()) {
        std::string lowered = rust_lowercase(parts[0]);
        if (in_list(MODPACK_ROOT_PREFIXES, 4, lowered)) {
            parts.erase(parts.begin());
        } else {
            break;
        }
    }
    if (parts.empty()) return {true, "", ""};
    for (const std::string& part : parts) {
        if (part.rfind(".trial-launcher", 0) == 0) {
            return {false, "", "Модпак не может заменять служебные файлы лаунчера"};
        }
    }
    if (in_list(MODPACK_METADATA_FILES, 7, parts[0])) return {true, "", ""};
    if (in_list(LOADER_MANAGED_ROOTS, 4, parts[0])) return {true, "", ""};
    return {true, join_parts2(parts), ""};
}

static bool is_server_override(const std::string& value) {
    AR ar = archive_name(value);
    if (!ar.ok) return false;
    for (const std::string& part : split_char(ar.value, '/')) {
        if (eq_ignore_ascii_case(part, "server-overrides")) return true;
    }
    return false;
}

// ------------------------------------------------------------- хеши -------
static void publisher_hashes(const V& value, V& out) {
    struct Algo { const char* name; size_t length; };
    static const Algo lengths[3] = {{"sha1", 40}, {"sha256", 64}, {"sha512", 128}};
    out.t = T::Arr;
    for (const Algo& algo : lengths) {
        static const V null_value;
        const V* found = value.get(algo.name);
        std::string digest = text_value(found ? *found : null_value);
        std::string lowered = rust_lowercase(digest);
        bool valid = lowered.size() == algo.length;
        if (valid) {
            for (char c : lowered) {
                bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
                if (!hex) { valid = false; break; }
            }
        }
        if (valid) {
            V item; item.t = T::Str; item.s = lowered;
            out.arr.push_back(std::move(item));
        } else {
            out.arr.push_back(V());
        }
    }
}

// ---------------------------------------------------------- результат -----
static void modpack_result_dict(const char* source, const std::string& project_id,
                                const std::string& title, const std::string& description,
                                const std::string& author, const std::string& icon_url,
                                long long downloads, const std::string& version,
                                const std::string& download_url, const std::string& file_name,
                                const std::vector<std::string>& game_versions_list,
                                long long released_at, long long updated_at, V& out) {
    out.t = T::Obj;
    auto push = [&out](const char* key, V value) {
        out.obj.emplace_back(key, std::move(value));
    };
    auto push_str = [&](const char* key, const std::string& s) {
        V item; item.t = T::Str; item.s = s; push(key, std::move(item));
    };
    push_str("source", source);
    push_str("project_id", project_id);
    push_str("title", title);
    push_str("description", description);
    push_str("author", author);
    push_str("icon_url", icon_url);
    { V item; item.t = T::Int; item.i = downloads; push("downloads", std::move(item)); }
    push_str("version", version);
    push_str("download_url", download_url);
    push_str("file_name", file_name);
    { V arr; arr.t = T::Arr; for (const std::string& s : game_versions_list) { V item; item.t = T::Str; item.s = s; arr.arr.push_back(std::move(item)); } push("game_versions", std::move(arr)); }
    push_str("project_type", "modpack");
    (void)released_at; (void)updated_at;
}

static void result_with_timestamps(V dict, long long released_at, long long updated_at, V& out) {
    out.t = T::Obj;
    V r; r.t = T::Int; r.i = released_at;
    V u; u.t = T::Int; u.i = updated_at;
    out.obj.emplace_back("result", std::move(dict));
    out.obj.emplace_back("released_at", std::move(r));
    out.obj.emplace_back("updated_at", std::move(u));
}

// --------------------------------------------------------- поиск архивов --
static bool find_archive(const V& value, V& out);

static bool find_archive(const V& value, V& out) {
    out.t = T::Obj;
    if (value.t != T::Obj) return false;
    static const char* direct_keys[6] = {"download_url", "downloadUrl", "download", "archive_url", "archiveUrl", "url"};
    for (const char* key : direct_keys) {
        const V* found = value.get(key);
        if (found && found->t == T::Str) {
            std::string lowered = rust_lowercase(found->s);
            if (lowered.size() >= 4 && lowered.compare(lowered.size() - 4, 4, ".zip") == 0) {
                // ok
            } else if (lowered.size() >= 7 && lowered.compare(lowered.size() - 7, 7, ".mrpack") == 0) {
                // ok
            } else {
                continue;
            }
            out.t = T::Obj;
            V url_item; url_item.t = T::Str; url_item.s = found->s;
            out.obj.emplace_back("url", std::move(url_item));
            static const char* hash_names[4] = {"sha1", "sha256", "sha512", "size"};
            for (const char* name : hash_names) {
                const V* item = value.get(name);
                if (item) out.obj.emplace_back(name, *item);
            }
            return true;
        }
    }
    static const char* nested_keys[5] = {"files", "downloads", "artifacts", "builds", "versions"};
    for (const char* key : nested_keys) {
        const V* found = value.get(key);
        if (!found) continue;
        if (found->t == T::Arr) {
            for (const V& row : found->arr) {
                V found2;
                if (find_archive(row, found2) && !found2.obj.empty()) { out = std::move(found2); return true; }
            }
        } else if (found->t == T::Obj) {
            V found2;
            if (find_archive(*found, found2) && !found2.obj.empty()) { out = std::move(found2); return true; }
        }
    }
    return false;
}

static bool pick_version(const std::vector<V>& rows, const std::string& game_version,
                         const std::string& version, V& out) {
    if (!version.empty()) {
        static const char* keys[3] = {"id", "version_id", "version"};
        for (const V& row : rows) {
            if (field_text(row, keys, 3) == version) { out = row; return true; }
        }
    }
    if (!game_version.empty()) {
        for (const V& row : rows) {
            std::vector<std::string> versions;
            game_versions(row, versions);
            bool any = false;
            for (const std::string& item : versions) if (item == game_version) { any = true; break; }
            if (any) { out = row; return true; }
        }
    }
    if (!rows.empty()) { out = rows[0]; return true; }
    out = V();
    out.t = T::Obj;
    return false;
}

static long long timestamp_value(const V& value) {
    long long parsed = 0;
    if (value.t == T::Int) parsed = value.i;
    else if (value.t == T::UInt) { if (value.u <= 9223372036854775807ULL) parsed = (long long)value.u; }
    else if (value.t == T::Str) {
        std::string t = rust_trim(value.s);
        long long v = 0;
        if (parse_i64_strict(t, v)) parsed = v;
    }
    // UInt больше i64 не распознаётся as_i64, как и в Rust
    return parsed > 0 ? parsed : 0;
}

static void ftb_game_versions(const V& item, std::vector<std::string>& out) {
    game_versions(item, out);
    const V* releases = item.get("versions");
    if (releases && releases->t == T::Arr) {
        for (const V& release : releases->arr) {
            const V* targets = release.get("targets");
            if (!targets || targets->t != T::Arr) continue;
            for (const V& target : targets->arr) {
                static const V null_value;
                const V* name = target.get("name");
                if (!name) name = target.get("platform");
                std::string platform = rust_lowercase(text_value(name ? *name : null_value));
                const V* type = target.get("type");
                std::string target_type = (type && type->t == T::Str) ? rust_lowercase(type->s) : "";
                if (platform == "minecraft" || target_type == "game") {
                    const V* version = target.get("version");
                    std::string version_text = text_value(version ? *version : null_value);
                    if (!version_text.empty()) {
                        bool present = false;
                        for (const std::string& existing : out) if (existing == version_text) { present = true; break; }
                        if (!present) out.push_back(version_text);
                    }
                }
            }
        }
    }
}

static long long technic_update_timestamp(const V& item) {
    const V* feed = item.get("feed");
    if (!feed || feed->t != T::Arr || feed->arr.empty()) return 0;
    long long best = 0;
    bool first = true;
    for (const V& entry : feed->arr) {
        static const V null_value;
        const V* date = entry.get("date");
        long long value = timestamp_value(date ? *date : null_value);
        if (first || value > best) { best = value; first = false; }
    }
    return first ? 0 : best;
}

static void ftb_result(const V& item, V& out) {
    V archive;
    find_archive(item, archive);
    static const char* k_id[3] = {"id", "project_id", "slug"};
    static const char* k_name[3] = {"name", "title", "displayName"};
    static const char* k_desc[3] = {"synopsis", "description", "summary"};
    static const char* k_author[2] = {"author", "authors"};
    static const char* k_icon[4] = {"icon", "logo", "logoUrl", "icon_url"};
    static const char* k_version[3] = {"version", "version_id", "latestVersion"};
    static const char* k_url[2] = {"url", "download_url"};
    static const char* k_fname[2] = {"file_name", "filename"};
    static const char* k_downloads[4] = {"downloads", "downloadCount", "installs", "install_count"};
    std::vector<std::string> versions;
    ftb_game_versions(item, versions);
    static const V null_value;
    const V* dl = item.get("downloads");
    if (!dl) dl = item.get("downloadCount");
    if (!dl) dl = item.get("installs");
    if (!dl) dl = item.get("install_count");
    V dict;
    modpack_result_dict(
        "ftb",
        field_text_or(item, k_id, 3, ""),
        field_text_or(item, k_name, 3, "FTB Modpack"),
        field_text(item, k_desc, 3),
        field_text(item, k_author, 2),
        field_text(item, k_icon, 4),
        int_value(dl ? *dl : null_value),
        field_text(item, k_version, 3),
        field_text(archive, k_url, 2),
        safe_archive_name(field_text_or(archive, k_fname, 2, "ftb-modpack.zip")),
        versions,
        timestamp_value(item.get("released") ? *item.get("released") : null_value),
        timestamp_value(item.get("updated") ? *item.get("updated") : null_value),
        dict);
    result_with_timestamps(std::move(dict),
                           timestamp_value(item.get("released") ? *item.get("released") : null_value),
                           timestamp_value(item.get("updated") ? *item.get("updated") : null_value), out);
}

static void technic_result(const V& item, V& out) {
    V archive;
    find_archive(item, archive);
    static const char* k_id[3] = {"slug", "id", "name"};
    static const char* k_name[3] = {"displayName", "display_name", "name"};
    static const char* k_desc[2] = {"description", "synopsis"};
    static const char* k_author[3] = {"author", "username", "user"};
    static const char* k_icon[5] = {"iconUrl", "icon_url", "logoUrl", "icon", "logo"};
    static const char* k_version[3] = {"version", "build", "recommendedBuild"};
    static const char* k_url[2] = {"url", "download_url"};
    static const char* k_fname[2] = {"file_name", "filename"};
    static const char* k_downloads[3] = {"downloads", "downloadCount", "installs"};
    std::vector<std::string> versions;
    game_versions(item, versions);
    static const V null_value;
    const V* dl = item.get("downloads");
    if (!dl) dl = item.get("downloadCount");
    if (!dl) dl = item.get("installs");
    V dict;
    modpack_result_dict(
        "technic",
        field_text_or(item, k_id, 3, ""),
        field_text_or(item, k_name, 3, "Technic Modpack"),
        field_text(item, k_desc, 2),
        field_text(item, k_author, 3),
        field_text(item, k_icon, 5),
        int_value(dl ? *dl : null_value),
        field_text(item, k_version, 3),
        field_text(archive, k_url, 2),
        safe_archive_name(field_text_or(archive, k_fname, 2, "technic-modpack.zip")),
        versions,
        0,
        technic_update_timestamp(item),
        dict);
    result_with_timestamps(std::move(dict), 0, technic_update_timestamp(item), out);
}

static void ftb_manifest_files(const V& value, V& out) {
    out.t = T::Arr;
    const V* files = value.get("files");
    if (!files || files->t != T::Arr) return;
    for (const V& item : files->arr) {
        if (item.t == T::Obj) out.arr.push_back(item);
    }
}

static AR ftb_manifest_destination(const V& entry) {
    static const V null_value;
    const V* path = entry.get("path");
    std::string path_text = text_value(path ? *path : null_value);
    path_text = replace_all(path_text, '\\', '/');
    path_text = rust_trim(path_text);
    static const char* k_name[3] = {"name", "file_name", "filename"};
    std::string name = field_text(entry, k_name, 3);
    name = replace_all(name, '\\', '/');
    name = rust_trim(name);
    std::string combined;
    if (!name.empty() && !path_text.empty()) {
        std::string p = path_text;
        trim_end_char(p, '/');
        combined = p + "/" + name;
    } else {
        combined = path_text + name;
    }
    while (combined.size() >= 2 && combined[0] == '.' && combined[1] == '/') {
        combined = combined.substr(2);
    }
    if (name.empty() && !combined.empty() && combined.back() == '/') {
        return {true, "", ""};
    }
    return archive_destination(combined);
}

// ------------------------------------------------------------- каталог ----
static V str_v(const std::string& s) { V v; v.t = T::Str; v.s = s; return v; }
static V int_v(long long n) { V v; v.t = T::Int; v.i = n; return v; }

static std::string form_urlencode_value(const std::string& value) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char byte : value) {
        if ((byte >= 'A' && byte <= 'Z') || (byte >= 'a' && byte <= 'z') ||
            (byte >= '0' && byte <= '9') || byte == '.' || byte == '-' || byte == '_' || byte == '~') {
            out.push_back((char)byte);
        } else if (byte == ' ') {
            out.push_back('+');
        } else {
            out.push_back('%');
            out.push_back(hex[byte >> 4]);
            out.push_back(hex[byte & 0xF]);
        }
    }
    return out;
}

static std::string form_urlencode(const std::vector<std::pair<std::string, std::string>>& params) {
    std::string out;
    for (size_t i = 0; i < params.size(); i++) {
        if (i) out.push_back('&');
        out += form_urlencode_value(params[i].first);
        out.push_back('=');
        out += form_urlencode_value(params[i].second);
    }
    return out;
}

static std::string trim_end_matches(const std::string& s, char c) {
    size_t e = s.size();
    while (e > 0 && s[e - 1] == c) e--;
    return s.substr(0, e);
}

struct SR { bool ok; std::string value; std::string error; };

static SR modpack_sort_mode(const std::string& sort_by) {
    std::string key = rust_lowercase(rust_trim(sort_by));
    if (key.empty() || key == "relevance") return {true, "relevance", ""};
    if (key == "downloads") return {true, "downloads", ""};
    if (key == "newest") return {true, "newest", ""};
    if (key == "updated") return {true, "updated", ""};
    return {false, "", "Неизвестный порядок сортировки модпаков: " + key};
}

static SR modrinth_sort_index(const std::string& sort_by) {
    SR mode = modpack_sort_mode(sort_by);
    if (!mode.ok) {
        size_t pos = mode.error.find("порядок сортировки модпаков");
        return {false, "", "Неизвестный порядок сортировки Modrinth: " + rust_lowercase(rust_trim(sort_by))};
        return mode;
    }
    return mode;
}

static SR validate_provider_sort(const std::string& kind, const std::string& sort_by) {
    if (kind == "technic" && sort_by == "newest") {
        return {false, "", "Каталог Technic не предоставляет дату создания модпака для сортировки по новизне"};
    }
    return {true, "", ""};
}

static SR ftb_search_url(const std::string& base_url, const std::string& query, long long limit) {
    std::string base = trim_end_matches(base_url, '/');
    long long bounded = limit > 1 ? limit : 1;
    std::vector<std::pair<std::string, std::string>> params;
    params.emplace_back("term", rust_trim(query));
    return {true, base + "/modpack/search/" + i64_to_str(bounded) + "?" + form_urlencode(params), ""};
}

static SR ftb_listing_url(const std::string& base_url, const std::string& sort_by, long long limit) {
    std::string base = trim_end_matches(base_url, '/');
    std::string route;
    if (sort_by == "downloads") route = "modpack/popular/installs";
    else if (sort_by == "updated") route = "modpack/updated";
    else if (sort_by == "relevance") route = "modpack/featured";
    else if (sort_by == "newest") return {false, "", "FTB API не предоставляет полный каталог, отсортированный по дате создания"};
    else return {false, "", "Неизвестный порядок сортировки модпаков FTB: " + sort_by};
    long long bounded = limit > 1 ? limit : 1;
    return {true, base + "/" + route + "/" + i64_to_str(bounded), ""};
}

static void ftb_pack_ids(const V& value, std::vector<std::string>& out) {
    const V* packs = value.get("packs");
    if (!packs || packs->t != T::Arr) return;
    for (const V& item : packs->arr) {
        std::string id = text_value(item);
        if (!id.empty()) out.push_back(id);
    }
}

// `null` когда список не короче запрошенного количества
static V ftb_search_total(const V& value, long long requested) {
    std::vector<std::string> ids;
    ftb_pack_ids(value, ids);
    if ((long long)ids.size() < requested) return int_v((long long)ids.size());
    return V();
}

static void page_slice(const V& items, long long offset, long long limit, V& out) {
    long long start = offset > 0 ? offset : 0;
    long long count = limit > 0 ? limit : 0;
    out.t = T::Arr;
    size_t index = 0;
    for (const V& item : items.arr) {
        if ((long long)index >= start && (long long)index < start + count) out.arr.push_back(item);
        index++;
    }
}

// ----------------------------------------------- совместимость манифестов --
static void compatibility_payload(const std::string& minecraft, const std::string& loader,
                                  const std::string& loader_version,
                                  const std::vector<std::string>& issues, V& out) {
    out.t = T::Obj;
    out.obj.emplace_back("minecraft", str_v(minecraft));
    out.obj.emplace_back("loader", str_v(loader));
    out.obj.emplace_back("loader_version", str_v(loader_version));
    out.obj.emplace_back("compatible", nivj::V{T::Bool, issues.empty(), 0, 0, 0.0, ""});
    V issues_arr; issues_arr.t = T::Arr;
    for (const std::string& issue : issues) issues_arr.arr.push_back(str_v(issue));
    out.obj.emplace_back("issues", std::move(issues_arr));
}

// настоящая реализация ниже (validate_curseforge_compatibility_full)
static void validate_curseforge_compatibility_full(const V& manifest, const std::string& game_version,
                                                   const std::string& loader, const std::string& loader_version,
                                                   bool strict, SR& outcome, V& payload_out) {
    const V* minecraft = manifest.get("minecraft");
    if (!minecraft || minecraft->t != T::Obj) {
        compatibility_payload("", "", "", {}, payload_out);
        outcome = {true, "", ""};
        return;
    }
    static const V null_value;
    const V* version_field = minecraft->get("version");
    std::string required_game = text_value(version_field ? *version_field : null_value);
    std::string selected_game = rust_trim(game_version);

    static const char* loader_labels[5] = {"forge", "fabric", "fabric-loader", "quilt", "neoforge"};
    std::string required_loader;
    std::string required_loader_version;
    const V* mod_loaders = minecraft->get("modLoaders");
    if (mod_loaders && mod_loaders->t == T::Arr) {
        const V* primary = nullptr;
        for (const V& item : mod_loaders->arr) {
            if (item.t != T::Obj) continue;
            const V* flag = item.get("primary");
            bool on = flag && flag->t == T::Bool && flag->b;
            if (on) { primary = &item; break; }
        }
        if (!primary) {
            for (const V& item : mod_loaders->arr) {
                if (item.t == T::Obj) { primary = &item; break; }
            }
        }
        if (primary) {
            const V* id_field = primary->get("id");
            std::string identifier = text_value(id_field ? *id_field : null_value);
            std::string family;
            std::string version;
            size_t dash = identifier.find('-');
            if (dash != std::string::npos) {
                family = rust_lowercase(rust_trim(identifier.substr(0, dash)));
                version = rust_trim(identifier.substr(dash + 1));
            } else {
                family = rust_lowercase(rust_trim(identifier));
            }
            bool known = false;
            for (const char* label : loader_labels) if (family == label) { known = true; break; }
            if (!known) {
                std::string message = "Модпак требует незнакомый загрузчик «" + identifier + "»";
                if (strict) { outcome = {false, "", message}; return; }
                compatibility_payload(required_game, "", "", {message}, payload_out);
                outcome = {true, "", ""};
                return;
            }
            required_loader = (family == "fabric-loader") ? "fabric" : family;
            required_loader_version = version;
        }
    }

    std::vector<std::string> mismatches;
    if (!required_game.empty() && !selected_game.empty() && required_game != selected_game) {
        mismatches.push_back("Модпак требует Minecraft " + required_game + "; выбран Minecraft " + selected_game);
    }
    std::string selected_loader = rust_lowercase(rust_trim(loader));
    if (!required_loader.empty() && !selected_loader.empty() && selected_loader != required_loader) {
        std::string version_detail = required_loader_version.empty() ? "" : " версии " + required_loader_version;
        mismatches.push_back("Модпак требует загрузчик " + required_loader + version_detail + "; выбран " + selected_loader);
    } else if (!required_loader_version.empty()) {
        std::string selected = loader_version;
        if (!rust_trim(selected).empty()) {
            if (rust_trim(selected) != required_loader_version) {
                mismatches.push_back("Модпак требует " + required_loader + " " + required_loader_version + "; выбран " + selected);
            }
        }
    }
    compatibility_payload(required_game, required_loader, required_loader_version, mismatches, payload_out);
    outcome = {true, "", ""};
}

static void validate_mrpack_compatibility_full(const V& index, const std::string& game_version,
                                               const std::string& loader, bool has_lv, const std::string& loader_version,
                                               bool strict, SR& outcome, V& payload_out) {
    const V* dependencies = index.get("dependencies");
    if (!dependencies || dependencies->t != T::Obj) {
        compatibility_payload("", "", "", {}, payload_out);
        outcome = {true, "", ""};
        return;
    }
    static const V null_value;
    const V* mc = dependencies->get("minecraft");
    std::string required_game = text_value(mc ? *mc : null_value);
    std::string selected_game = rust_trim(game_version);
    std::vector<std::string> mismatches;
    if (!required_game.empty() && !selected_game.empty() && required_game != selected_game) {
        mismatches.push_back("Модпак требует Minecraft " + required_game + "; выбран Minecraft " + selected_game);
    }

    struct Dep { const char* dependency; const char* family; const char* label; };
    static const Dep dependency_loaders[4] = {
        {"fabric-loader", "fabric", "Fabric"},
        {"forge", "forge", "Forge"},
        {"neoforge", "neoforge", "NeoForge"},
        {"quilt-loader", "quilt", "Quilt"},
    };
    std::vector<std::pair<std::string, std::pair<std::string, std::string>>> required;
    for (const Dep& dep : dependency_loaders) {
        const V* value = dependencies->get(dep.dependency);
        if (!value) continue;
        std::string version = text_value(*value);
        if (!version.empty()) {
            required.emplace_back(dep.family, std::make_pair(std::string(dep.label), version));
        }
    }
    if (required.size() > 1) {
        std::string message = "Манифест модпака требует несколько несовместимых загрузчиков";
        if (strict) { outcome = {false, "", message}; return; }
        compatibility_payload(required_game, "", "", {message}, payload_out);
        outcome = {true, "", ""};
        return;
    }
    std::string required_loader, loader_label, required_loader_version;
    if (!required.empty()) {
        required_loader = required[0].first;
        loader_label = required[0].second.first;
        required_loader_version = required[0].second.second;
    }
    std::string selected_loader = rust_lowercase(rust_trim(loader));
    if (!required_loader.empty() && !selected_loader.empty() && selected_loader != required_loader) {
        std::string version_detail = required_loader_version.empty() ? "" : " версии " + required_loader_version;
        mismatches.push_back("Модпак требует загрузчик " + required_loader + version_detail + "; выбран " + selected_loader);
    }
    if (!required_loader_version.empty() && has_lv) {
        std::string selected = loader_version;
        if (rust_trim(selected).empty()) {
            mismatches.push_back("Модпак требует " + loader_label + " версии " + required_loader_version + "; версия загрузчика не выбрана");
        } else if (rust_trim(selected) != required_loader_version) {
            mismatches.push_back("Модпак требует " + loader_label + " версии " + required_loader_version + "; выбрана версия " + selected);
        }
    }
    if (!mismatches.empty() && strict) {
        outcome = {false, "", join_parts2(mismatches)}; // разделитель "; "
        return;
    }
    compatibility_payload(required_game, required_loader, required_loader_version, mismatches, payload_out);
    outcome = {true, "", ""};
}

// ------------------------------------------- выборка записей архива --------
static SR plan_selection(const V& names_in, const V& is_dir_in, const V& modes_in, V& out) {
    (void)modes_in;
    std::vector<std::string> names;
    std::vector<bool> is_dir;
    for (const V& item : names_in.arr) names.push_back(item.t == T::Str ? item.s : "");
    for (const V& item : is_dir_in.arr) is_dir.push_back(item.t == T::Bool && item.b);
    std::vector<std::string> checked;
    for (const std::string& raw : names) {
        AR ar = archive_name(raw);
        if (!ar.ok) return {false, "", ar.error};
        checked.push_back(ar.value);
    }
    std::unordered_set<std::string> unique;
    for (const std::string& name : checked) {
        if (!unique.insert(name).second) {
            return {false, "", "Модпак содержит повторные пути"};
        }
    }
    // символьные ссылки по unix-режиму проверяются в Rust (нужен режим из ZIP)
    std::string prefix = archive_prefix(checked);
    std::string index_name;
    std::string manifest_name;
    for (const std::string& name : checked) {
        std::string rest;
        bool ok;
        strip_prefix_into(name, prefix, rest, ok);
        if (!ok) rest = name;
        if (rest == "modrinth.index.json") { index_name = name; break; }
    }
    for (const std::string& name : checked) {
        std::string rest;
        bool ok;
        strip_prefix_into(name, prefix, rest, ok);
        if (!ok) rest = name;
        if (rest == CURSEFORGE_MANIFEST_NAME) { manifest_name = name; break; }
    }
    std::unordered_set<std::string> destinations;
    V selected; selected.t = T::Arr;
    V skipped; skipped.t = T::Arr;
    for (size_t position = 0; position < checked.size(); position++) {
        const std::string& name = checked[position];
        std::string relative;
        bool ok;
        strip_prefix_into(name, prefix, relative, ok);
        if (!ok) relative = name;
        bool dir = position < is_dir.size() ? is_dir[position] : false;
        if (relative.empty() || dir || relative == index_name || relative == manifest_name) {
            continue;
        }
        AR dest = archive_destination(relative);
        if (!dest.ok) return {false, "", dest.error};
        if (dest.value.empty()) {
            if (loader_managed_path(relative) && skipped.arr.size() < 100) {
                skipped.arr.push_back(str_v(strip_modpack_prefix(relative)));
            }
            continue;
        }
        if (!destinations.insert(dest.value).second) {
            return {false, "", "Модпак содержит повторный путь: " + dest.value};
        }
        V row; row.t = T::Obj;
        V pos; pos.t = T::UInt; pos.u = position;
        row.obj.emplace_back("position", std::move(pos));
        row.obj.emplace_back("destination", str_v(dest.value));
        selected.arr.push_back(std::move(row));
    }
    out.t = T::Obj;
    out.obj.emplace_back("selected", std::move(selected));
    out.obj.emplace_back("skipped_loader", std::move(skipped));
    return {true, "", ""};
}

// ------------------------------------------------ планы загрузок ----------
static bool verdict_check(const V& verdicts, const std::string& url, SR& outcome) {
    if (url.empty()) return true; // validate_archive_url("") даёт ошибку парсинга URL — через вердикт
    const V* verdict = verdicts.get(url);
    if (!verdict) return true;
    const V* ok = verdict->get("ok");
    if (ok && ok->t == T::Bool && !ok->b) {
        const V* err = verdict->get("error");
        outcome = {false, "", err && err->t == T::Str ? err->s : ""};
        return false;
    }
    return true;
}

static void staged_file(const std::string& destination, const std::string& url,
                        const V& hashes_arr, bool has_size, unsigned long long size,
                        bool trusted, const std::string& preview_name, bool optional, V& out) {
    out.t = T::Obj;
    out.obj.emplace_back("destination", str_v(destination));
    out.obj.emplace_back("url", str_v(url));
    out.obj.emplace_back("hashes", std::move(hashes_arr));
    if (has_size) {
        V s; s.t = T::UInt; s.u = size;
        out.obj.emplace_back("size", std::move(s));
    } else {
        out.obj.emplace_back("size", V());
    }
    out.obj.emplace_back("trusted", nivj::V{T::Bool, trusted, 0, 0, 0.0, ""});
    out.obj.emplace_back("preview_name", str_v(preview_name));
    out.obj.emplace_back("optional", nivj::V{T::Bool, optional, 0, 0, 0.0, ""});
}

static SR modrinth_plan(const V& index, bool confirm, const V& verdicts, V& out) {
    out.t = T::Arr;
    const V* files_field = index.get("files");
    if (!files_field || files_field->t == T::Null) return {true, "", ""};
    if (files_field->t != T::Arr) {
        return {false, "", "Индекс модпака содержит слишком много файлов"};
    }
    const V& entries = *files_field;
    if (entries.arr.empty()) return {true, "", ""};
    if (entries.arr.size() > MAX_MODPACK_ENTRIES) {
        return {false, "", "Индекс модпака содержит слишком много файлов"};
    }
    std::unordered_set<std::string> destinations;
    static const V null_value;
    for (const V& entry : entries.arr) {
        if (entry.t != T::Obj) {
            return {false, "", "Индекс модпака содержит некорректный файл"};
        }
        const V* path = entry.get("path");
        std::string raw_path = text_value(path ? *path : null_value);
        if (is_server_override(raw_path)) continue;
        if (loader_managed_path(raw_path)) continue;
        AR ar = archive_destination(raw_path);
        if (!ar.ok) return {false, "", ar.error};
        std::string relative = ar.value;
        const V* downloads = entry.get("downloads");
        if (!downloads || downloads->t != T::Arr) {
            return {false, "", "Индекс модпака содержит небезопасный или неполный файл"};
        }
        if (relative.empty() || downloads->arr.empty()) {
            return {false, "", "Индекс модпака содержит небезопасный или неполный файл"};
        }
        if (!destinations.insert(relative).second) {
            return {false, "", "Индекс модпака содержит повторный путь: " + relative};
        }
        std::string url = text_value(downloads->arr[0]);
        SR outcome;
        if (!verdict_check(verdicts, url, outcome)) return outcome;
        const V* hashes = entry.get("hashes");
        static const V empty_obj = [](){ V v; v.t = T::Obj; return v; }();
        const V& hashes_ref = (hashes && hashes->t == T::Obj) ? *hashes : empty_obj;
        V hashes_arr;
        publisher_hashes(hashes_ref, hashes_arr);
        bool trusted = false;
        for (const V& item : hashes_arr.arr) if (item.t == T::Str) { trusted = true; break; }
        if (!trusted && !confirm) {
            return {false, "", "[unverified-download] Файл модпака не имеет доверенного хеша. Подтвердите скачивание явно."};
        }
        const V* size_field = entry.get("fileSize");
        unsigned long long size = 0;
        bool has_size = optional_int(size_field ? *size_field : null_value, size);
        if (has_size && size > MAX_MODPACK_UNCOMPRESSED_BYTES) {
            return {false, "", "Распакованный модпак слишком большой"};
        }
        V item;
        staged_file(relative, url, hashes_arr, has_size, size, trusted, "", false, item);
        out.arr.push_back(std::move(item));
    }
    return {true, "", ""};
}

static SR manifest_plan(const V& entries_in, bool confirm, const V& verdicts, V& out) {
    out.t = T::Arr;
    if (entries_in.t != T::Arr) return {true, "", ""};
    const V& entries = entries_in;
    if (entries.arr.empty()) return {false, "", "Манифест модпака не содержит файлов"};
    if (entries.arr.size() > MAX_MODPACK_ENTRIES) {
        return {false, "", "Манифест модпака содержит слишком много файлов"};
    }
    std::unordered_set<std::string> destinations;
    static const V null_value;
    static const V empty_obj = [](){ V v; v.t = T::Obj; return v; }();
    for (const V& entry : entries.arr) {
        const V* serveronly = entry.get("serveronly");
        if (serveronly && serveronly->t == T::Bool && serveronly->b) continue;
        AR ar = ftb_manifest_destination(entry);
        if (!ar.ok) return {false, "", ar.error};
        std::string destination = ar.value;
        static const char* k_url[3] = {"url", "download_url", "downloadUrl"};
        std::string url = field_text(entry, k_url, 3);
        if (destination.empty() || url.empty()) {
            std::string p1 = rust_trim(replace_all(text_value(entry.get("path") ? *entry.get("path") : null_value), '\\', '/'));
            std::string p1t = p1; trim_matches_char(p1t, '/');
            static const char* k_name[3] = {"name", "file_name", "filename"};
            std::string p2 = rust_trim(replace_all(field_text(entry, k_name, 3), '\\', '/'));
            std::string p2t = p2; trim_matches_char(p2t, '/');
            std::vector<std::string> parts;
            if (!p1t.empty()) parts.push_back(p1t);
            if (!p2t.empty()) parts.push_back(p2t);
            std::string raw_path = join_parts2(parts);
            if (loader_managed_path(raw_path)) continue;
            return {false, "", "Манифест FTB содержит неполный файл"};
        }
        if (!destinations.insert(destination).second) {
            return {false, "", "Манифест FTB содержит повторный путь: " + destination};
        }
        SR outcome;
        if (!verdict_check(verdicts, url, outcome)) return outcome;
        const V* raw_hashes = entry.get("hashes");
        const V& raw_ref = (raw_hashes && raw_hashes->t == T::Obj) ? *raw_hashes : empty_obj;
        V combined; combined.t = T::Obj;
        static const char* hash_keys[3] = {"sha1", "sha256", "sha512"};
        for (const char* key : hash_keys) {
            const V* rh = raw_ref.get(key);
            V value;
            if (rh && rh->t != T::Null) value = *rh;
            else {
                const V* top = entry.get(key);
                value = top ? *top : V();
            }
            combined.obj.emplace_back(key, std::move(value));
        }
        V hashes_arr;
        publisher_hashes(combined, hashes_arr);
        bool trusted = false;
        for (const V& item : hashes_arr.arr) if (item.t == T::Str) { trusted = true; break; }
        if (!trusted && !confirm) {
            return {false, "", "[unverified-download] Файл манифеста FTB не имеет доверенного хеша. Подтвердите скачивание явно."};
        }
        const V* size_field = entry.get("size");
        if (!size_field) size_field = entry.get("fileSize");
        unsigned long long size = 0;
        bool has_size = optional_int(size_field ? *size_field : null_value, size);
        if (has_size && size > MAX_MODPACK_UNCOMPRESSED_BYTES) {
            return {false, "", "Распакованный модпак слишком большой"};
        }
        static const char* k_name[3] = {"name", "file_name", "filename"};
        std::string preview_name = field_text(entry, k_name, 3);
        if (preview_name.empty()) {
            std::vector<std::string> parts = split_char(destination, '/');
            preview_name = parts.empty() ? "" : parts.back();
        }
        V item;
        staged_file(destination, url, hashes_arr, has_size, size, trusted, preview_name, false, item);
        out.arr.push_back(std::move(item));
    }
    return {true, "", ""};
}

static std::string cf_file_name(const std::string& url, const std::string& display, long long file_id) {
    std::vector<std::string> parts = split_char(url, '/');
    std::string file_name = parts.empty() ? "" : parts.back();
    if (file_name.empty()) file_name = display;
    std::string lowered = rust_lowercase(file_name);
    bool jar = lowered.size() >= 4 && lowered.compare(lowered.size() - 4, 4, ".jar") == 0;
    if (!jar) {
        std::string fallback = display.empty() ? i64_to_str(file_id) : display;
        file_name = fallback + ".jar";
    }
    return file_name;
}

static const V& null_v() { static const V v; return v; }

static std::vector<V> rows_of(const V& value, const char* const* keys, size_t count) {
    std::vector<V> out;
    if (value.t == T::Arr) {
        for (const V& item : value.arr) if (item.t == T::Obj) out.push_back(item);
        return out;
    }
    if (value.t != T::Obj) return out;
    for (size_t i = 0; i < count; i++) {
        const V* found = value.get(keys[i]);
        if (found && found->t == T::Arr) {
            for (const V& item : found->arr) if (item.t == T::Obj) out.push_back(item);
            return out;
        }
    }
    return out;
}

// -------------------------------------------------- сборка результатов ----
static SR resolve_modrinth_assemble(const V& versions_value, const V& metadata_in,
                                    const std::string& project_id_raw, const std::string& version,
                                    V& out) {
    std::string project_id = rust_trim(project_id_raw);
    std::vector<V> versions;
    if (versions_value.t == T::Arr) {
        for (const V& item : versions_value.arr) versions.push_back(item);
    }
    V selected;
    bool have = false;
    if (!version.empty()) {
        for (const V& item : versions) {
            const V* number = item.get("version_number");
            std::string text = (number && number->t == T::Str) ? number->s : "";
            if (text == version) { selected = item; have = true; break; }
        }
        if (!have && !versions.empty()) { selected = versions[0]; have = true; }
    } else if (!versions.empty()) {
        selected = versions[0];
        have = true;
    }
    if (!have) selected = V(); // Value::default() = Null
    const V* files_field = selected.get("files");
    V primary;
    bool have_primary = false;
    if (files_field && files_field->t == T::Arr) {
        for (const V& item : files_field->arr) {
            const V* flag = item.get("primary");
            if (flag && flag->t == T::Bool && flag->b) { primary = item; have_primary = true; break; }
        }
        if (!have_primary && !files_field->arr.empty()) { primary = files_field->arr[0]; have_primary = true; }
    }
    const V* hashes_field = primary.get("hashes");
    V hashes;
    if (hashes_field && hashes_field->t == T::Obj) hashes = *hashes_field;
    else { hashes.t = T::Obj; }
    const V& metadata = (metadata_in.t == T::Obj) ? metadata_in : null_v();
    std::vector<std::string> game_versions_list;
    const V* gv_field = selected.get("game_versions");
    if (gv_field && gv_field->t == T::Arr) {
        for (const V& item : gv_field->arr) {
            if (item.t == T::Str && !item.s.empty()) game_versions_list.push_back(item.s);
        }
    }
    std::string file_name = text_value(primary.get("filename") ? *primary.get("filename") : null_v());
    if (file_name.empty()) file_name = project_id + ".mrpack";
    const V* title_field = metadata.get("title");
    if (!title_field) title_field = metadata.get("name");
    std::string title = text_value(title_field ? *title_field : null_v());
    if (title.empty()) title = project_id;
    const V* icon_field = metadata.get("icon_url");
    if (!icon_field) icon_field = metadata.get("icon");
    const V* dl_field = metadata.get("downloads");
    const V* ver_field = selected.get("version_number");
    const V* url_field = primary.get("url");
    V dict;
    modpack_result_dict(
        "modrinth", project_id, title,
        text_value(metadata.get("description") ? *metadata.get("description") : null_v()),
        text_value(metadata.get("author") ? *metadata.get("author") : null_v()),
        text_value(icon_field ? *icon_field : null_v()),
        int_value(dl_field ? *dl_field : null_v()),
        text_value(ver_field ? *ver_field : null_v()),
        text_value(url_field ? *url_field : null_v()),
        safe_archive_name(file_name),
        game_versions_list, 0, 0, dict);
    result_with_timestamps(std::move(dict), 0, 0, out);
    V hash_map; hash_map.t = T::Obj;
    static const char* keys[3] = {"sha1", "sha256", "sha512"};
    for (const char* key : keys) {
        const V* found = hashes.get(key);
        hash_map.obj.emplace_back(key, str_v(text_value(found ? *found : null_v())));
    }
    out.obj.emplace_back("hashes", std::move(hash_map));
    unsigned long long size = 0;
    const V* size_field = primary.get("size");
    if (optional_int(size_field ? *size_field : null_v(), size)) {
        V s; s.t = T::UInt; s.u = size;
        out.obj.emplace_back("size", std::move(s));
    } else {
        out.obj.emplace_back("size", V());
    }
    return {true, "", ""};
}

static std::string ftb_pick(const V& item_in, const std::string& game_version, const std::string& version) {
    const V& item = (item_in.t == T::Obj) ? item_in : null_v();
    static const char* keys[3] = {"versions", "releases", "builds"};
    std::vector<V> versions = rows_of(item, keys, 3);
    V selected;
    pick_version(versions, game_version, version, selected);
    const V& selected_ref = (selected.t == T::Obj) ? selected : null_v();
    static const char* k_id[3] = {"id", "version_id", "version"};
    std::string version_id = field_text(selected_ref, k_id, 3);
    if (version_id.empty()) {
        const V* found = item.get("version_id");
        version_id = text_value(found ? *found : null_v());
    }
    return version_id;
}

static SR ftb_assemble(const V& item_in, const V& detail_in, const std::string& project_id_raw,
                       const std::string& version_id, V& out) {
    std::string project_id = rust_trim(project_id_raw);
    const V& item = (item_in.t == T::Obj) ? item_in : null_v();
    const V& detail = (detail_in.t == T::Obj) ? detail_in : null_v();
    V archive;
    find_archive(detail, archive);
    V merged = item;
    for (const auto& kv : detail.obj) {
        const V* existing = merged.get(kv.first);
        if (existing) *const_cast<V*>(existing) = kv.second;
        else merged.obj.emplace_back(kv.first, kv.second);
    }
    { V v = str_v(project_id); const V* e = merged.get("id"); if (e) *const_cast<V*>(e) = v; else merged.obj.emplace_back("id", std::move(v)); }
    { V v = str_v(version_id); const V* e = merged.get("version"); if (e) *const_cast<V*>(e) = v; else merged.obj.emplace_back("version", std::move(v)); }
    for (const auto& kv : archive.obj) {
        const V* existing = merged.get(kv.first);
        if (existing) *const_cast<V*>(existing) = kv.second;
        else merged.obj.emplace_back(kv.first, kv.second);
    }
    V result;
    ftb_result(merged, result);
    out = std::move(result);
    V hash_map; hash_map.t = T::Obj;
    static const char* keys[3] = {"sha1", "sha256", "sha512"};
    for (const char* key : keys) {
        const V* found = archive.get(key);
        hash_map.obj.emplace_back(key, str_v(text_value(found ? *found : null_v())));
    }
    out.obj.emplace_back("hashes", std::move(hash_map));
    unsigned long long size = 0;
    const V* size_field = archive.get("size");
    if (optional_int(size_field ? *size_field : null_v(), size)) {
        V s; s.t = T::UInt; s.u = size;
        out.obj.emplace_back("size", std::move(s));
    } else {
        out.obj.emplace_back("size", V());
    }
    return {true, "", ""};
}

static SR resolve_technic(const V& item_in, const std::string& project_id_raw,
                          const std::string& game_version, const std::string& version, V& out) {
    std::string project_id = rust_trim(project_id_raw);
    const V& item = (item_in.t == T::Obj) ? item_in : null_v();
    static const char* keys[3] = {"builds", "versions", "releases"};
    std::vector<V> builds = rows_of(item, keys, 3);
    V selected;
    pick_version(builds, game_version, version, selected);
    const V& selected_ref = (selected.t == T::Obj) ? selected : null_v();
    V detail = item;
    for (const auto& kv : selected_ref.obj) {
        const V* existing = detail.get(kv.first);
        if (existing) *const_cast<V*>(existing) = kv.second;
        else detail.obj.emplace_back(kv.first, kv.second);
    }
    V archive;
    find_archive(detail, archive);
    for (const auto& kv : archive.obj) {
        const V* existing = detail.get(kv.first);
        if (existing) *const_cast<V*>(existing) = kv.second;
        else detail.obj.emplace_back(kv.first, kv.second);
    }
    { V v = str_v(project_id); const V* e = detail.get("slug"); if (e) *const_cast<V*>(e) = v; else detail.obj.emplace_back("slug", std::move(v)); }
    V result;
    technic_result(detail, result);
    out = std::move(result);
    V hash_map; hash_map.t = T::Obj;
    static const char* hkeys[3] = {"sha1", "sha256", "sha512"};
    for (const char* key : hkeys) {
        const V* found = archive.get(key);
        hash_map.obj.emplace_back(key, str_v(text_value(found ? *found : null_v())));
    }
    out.obj.emplace_back("hashes", std::move(hash_map));
    unsigned long long size = 0;
    const V* size_field = archive.get("size");
    if (optional_int(size_field ? *size_field : null_v(), size)) {
        V s; s.t = T::UInt; s.u = size;
        out.obj.emplace_back("size", std::move(s));
    } else {
        out.obj.emplace_back("size", V());
    }
    return {true, "", ""};
}

static void modrinth_hit(const V& item, V& out) {
    static const char* k_id[3] = {"project_id", "id", "slug"};
    static const char* k_name[2] = {"title", "name"};
    static const char* k_desc[1] = {"description"};
    static const char* k_author[1] = {"author"};
    static const char* k_icon[2] = {"icon_url", "icon"};
    static const V null_value;
    const V* dl = item.get("downloads");
    std::vector<std::string> versions;
    game_versions(item, versions);
    V dict;
    modpack_result_dict(
        "modrinth",
        field_text_or(item, k_id, 3, ""),
        field_text_or(item, k_name, 2, "Modpack"),
        field_text(item, k_desc, 1),
        field_text(item, k_author, 1),
        field_text(item, k_icon, 2),
        int_value(dl ? *dl : null_value),
        "", "", "",
        versions, 0, 0, dict);
    result_with_timestamps(std::move(dict), 0, 0, out);
}

static SR details_merge(const std::string& kind, const V& fields, V& out) {
    if (fields.t != T::Obj) return {true, "", ""};
    V result;
    if (kind == "ftb") ftb_result(fields, result);
    else technic_result(fields, result);
    // result = {result: dict, released_at, updated_at}
    const V* dict = result.get("result");
    V merged = fields;
    if (dict) {
        for (const auto& kv : dict->obj) {
            const V* existing = merged.get(kv.first);
            if (existing) *const_cast<V*>(existing) = kv.second;
            else merged.obj.emplace_back(kv.first, kv.second);
        }
    }
    out = std::move(merged);
    return {true, "", ""};
}

static void merge_objects(const V& base, const V& overlay, V& out) {
    out = base;
    if (overlay.t != T::Obj) return;
    for (const auto& kv : overlay.obj) {
        const V* existing = out.get(kv.first);
        if (existing) *const_cast<V*>(existing) = kv.second;
        else out.obj.emplace_back(kv.first, kv.second);
    }
}

static std::string envelope(bool ok, const V* payload, const std::string& error) {
    std::string out = ok ? "{\"ok\":true,\"v\":" : "{\"ok\":false,\"e\":";
    if (ok && payload) {
        nivj::write(*payload, out);
    } else {
        nivj::write(str_v(error), out);
    }
    out.push_back('}');
    return out;
}

static int mp_heap_out(const std::string& value, unsigned char** out, size_t* out_len) {
    *out = (unsigned char*)malloc(value.size() + 1);
    if (!*out) return 2;
    if (!value.empty()) memcpy(*out, value.data(), value.size());
    (*out)[value.size()] = 0;
    *out_len = value.size();
    return 0;
}

static int mp_string_abi(bool ok, const std::string& value, const std::string& error,
                         unsigned char** out, size_t* out_len, unsigned char** err, size_t* err_len) {
    if (ok) return mp_heap_out(value, out, out_len);
    int code = mp_heap_out(error, err, err_len);
    return code == 2 ? 2 : 1;
}

extern "C" int niv_mp_safe_archive_name(const unsigned char* input, size_t len, unsigned char** out,
                                        size_t* out_len, unsigned char** err, size_t* err_len) {
    return mp_string_abi(true, safe_archive_name(std::string((const char*)input, len)), "", out,
                         out_len, err, err_len);
}

extern "C" int niv_mp_archive_name(const unsigned char* input, size_t len, unsigned char** out,
                                   size_t* out_len, unsigned char** err, size_t* err_len) {
    AR ar = archive_name(std::string((const char*)input, len));
    return mp_string_abi(ar.ok, ar.value, ar.error, out, out_len, err, err_len);
}

extern "C" int niv_mp_strip_modpack_prefix(const unsigned char* input, size_t len, unsigned char** out,
                                           size_t* out_len, unsigned char** err, size_t* err_len) {
    return mp_string_abi(true, strip_modpack_prefix(std::string((const char*)input, len)), "", out,
                         out_len, err, err_len);
}

extern "C" int niv_mp_archive_destination(const unsigned char* input, size_t len, unsigned char** out,
                                          size_t* out_len, unsigned char** err, size_t* err_len) {
    AR ar = archive_destination(std::string((const char*)input, len));
    return mp_string_abi(ar.ok, ar.value, ar.error, out, out_len, err, err_len);
}

extern "C" int niv_mp_loader_managed_path(const unsigned char* input, size_t len) {
    return loader_managed_path(std::string((const char*)input, len)) ? 1 : 0;
}

extern "C" int niv_mp_is_server_override(const unsigned char* input, size_t len) {
    return is_server_override(std::string((const char*)input, len)) ? 1 : 0;
}

extern "C" char* niv_mp_call(const char* request, size_t len) {
    V req;
    std::string err;
    if (!nivj::parse(std::string(request, len), req, err) || req.t != T::Obj) {
        std::string out = envelope(false, nullptr, err.empty() ? "bad request" : err);
        char* buf = (char*)malloc(out.size() + 1);
        memcpy(buf, out.c_str(), out.size() + 1);
        return buf;
    }
    const V* cmd = req.get("cmd");
    std::string command = (cmd && cmd->t == T::Str) ? cmd->s : "";
    V payload;
    SR sr{true, "", ""};
    bool have_sr = false;
    auto args_str = [&](const char* key) -> std::string {
        const V* found = req.get(key);
        return (found && found->t == T::Str) ? found->s : "";
    };
    auto args_v = [&](const char* key) -> const V& {
        static const V empty;
        const V* found = req.get(key);
        return found ? *found : empty;
    };
    auto args_bool = [&](const char* key) -> bool {
        const V* found = req.get(key);
        return found && found->t == T::Bool && found->b;
    };
    auto args_i64 = [&](const char* key) -> long long {
        const V* found = req.get(key);
        long long out = 0;
        if (found) found->as_i64(out);
        return out;
    };

    if (command == "text_value") {
        payload = str_v(text_value(args_v("v")));
    } else if (command == "int_value") {
        payload = int_v(int_value(args_v("v")));
    } else if (command == "optional_int") {
        unsigned long long out = 0;
        if (optional_int(args_v("v"), out)) {
            V v; v.t = T::UInt; v.u = out;
            payload = std::move(v);
        }
    } else if (command == "game_versions") {
        std::vector<std::string> list;
        game_versions(args_v("v"), list);
        payload.t = T::Arr;
        for (const std::string& s : list) payload.arr.push_back(str_v(s));
    } else if (command == "field_text") {
        const V* keys = req.get("keys");
        std::vector<std::string> key_list;
        if (keys && keys->t == T::Arr) {
            for (const V& k : keys->arr) if (k.t == T::Str) key_list.push_back(k.s);
        }
        std::vector<const char*> ptrs;
        for (const std::string& k : key_list) ptrs.push_back(k.c_str());
        payload = str_v(field_text(args_v("item"), ptrs.data(), ptrs.size()));
    } else if (command == "safe_archive_name") {
        payload = str_v(safe_archive_name(args_str("s")));
    } else if (command == "publisher_hashes") {
        publisher_hashes(args_v("v"), payload);
    } else if (command == "archive_name") {
        AR ar = archive_name(args_str("s"));
        have_sr = true; sr = {ar.ok, ar.value, ar.error};
    } else if (command == "archive_prefix") {
        std::vector<std::string> names;
        const V& arr = args_v("names");
        if (arr.t == T::Arr) for (const V& k : arr.arr) if (k.t == T::Str) names.push_back(k.s);
        payload = str_v(archive_prefix(names));
    } else if (command == "strip_modpack_prefix") {
        payload = str_v(strip_modpack_prefix(args_str("s")));
    } else if (command == "loader_managed_path") {
        payload = nivj::V{T::Bool, loader_managed_path(args_str("s")), 0, 0, 0.0, ""};
    } else if (command == "archive_destination") {
        AR ar = archive_destination(args_str("s"));
        have_sr = true; sr = {ar.ok, ar.value, ar.error};
    } else if (command == "is_server_override") {
        payload = nivj::V{T::Bool, is_server_override(args_str("s")), 0, 0, 0.0, ""};
    } else if (command == "rows") {
        const V* keys = req.get("keys");
        std::vector<std::string> key_list;
        if (keys && keys->t == T::Arr) {
            for (const V& k : keys->arr) if (k.t == T::Str) key_list.push_back(k.s);
        }
        std::vector<const char*> ptrs;
        for (const std::string& k : key_list) ptrs.push_back(k.c_str());
        std::vector<V> list = rows_of(args_v("v"), ptrs.data(), ptrs.size());
        payload.t = T::Arr;
        for (V& item : list) payload.arr.push_back(std::move(item));
    } else if (command == "find_archive") {
        V out;
        find_archive(args_v("v"), out);
        payload = std::move(out);
    } else if (command == "pick_version") {
        std::vector<V> rows;
        const V& rows_in = args_v("rows");
        if (rows_in.t == T::Arr) for (const V& k : rows_in.arr) if (k.t == T::Obj) rows.push_back(k);
        V out;
        pick_version(rows, args_str("game_version"), args_str("version"), out);
        payload = std::move(out);
    } else if (command == "timestamp_value") {
        payload = int_v(timestamp_value(args_v("v")));
    } else if (command == "ftb_game_versions") {
        std::vector<std::string> list;
        ftb_game_versions(args_v("item"), list);
        payload.t = T::Arr;
        for (const std::string& s : list) payload.arr.push_back(str_v(s));
    } else if (command == "technic_update_timestamp") {
        payload = int_v(technic_update_timestamp(args_v("item")));
    } else if (command == "ftb_result") {
        ftb_result(args_v("item"), payload);
    } else if (command == "technic_result") {
        technic_result(args_v("item"), payload);
    } else if (command == "modrinth_hit") {
        modrinth_hit(args_v("item"), payload);
    } else if (command == "ftb_manifest_files") {
        ftb_manifest_files(args_v("v"), payload);
    } else if (command == "ftb_manifest_destination") {
        AR ar = ftb_manifest_destination(args_v("entry"));
        have_sr = true; sr = {ar.ok, ar.value, ar.error};
    } else if (command == "merge_objects") {
        merge_objects(args_v("base"), args_v("overlay"), payload);
    } else if (command == "modpack_sort_mode") {
        sr = modpack_sort_mode(args_str("sort_by")); have_sr = true;
        payload = str_v(sr.value);
    } else if (command == "modrinth_sort_index") {
        sr = modrinth_sort_index(args_str("sort_by")); have_sr = true;
        payload = str_v(sr.value);
    } else if (command == "validate_provider_sort") {
        sr = validate_provider_sort(args_str("kind"), args_str("sort_by")); have_sr = true;
    } else if (command == "ftb_search_url") {
        sr = ftb_search_url(args_str("base_url"), args_str("query"), args_i64("limit")); have_sr = true;
        payload = str_v(sr.value);
    } else if (command == "ftb_listing_url") {
        sr = ftb_listing_url(args_str("base_url"), args_str("sort_by"), args_i64("limit")); have_sr = true;
        payload = str_v(sr.value);
    } else if (command == "ftb_pack_ids") {
        std::vector<std::string> ids;
        ftb_pack_ids(args_v("v"), ids);
        payload.t = T::Arr;
        for (const std::string& s : ids) payload.arr.push_back(str_v(s));
    } else if (command == "ftb_search_total") {
        payload = ftb_search_total(args_v("v"), args_i64("requested"));
    } else if (command == "page_slice") {
        page_slice(args_v("items"), args_i64("offset"), args_i64("limit"), payload);
    } else if (command == "validate_curseforge_compatibility") {
        SR outcome; V pl;
        validate_curseforge_compatibility_full(args_v("manifest"), args_str("game_version"),
                                               args_str("loader"), args_str("loader_version"),
                                               args_bool("strict"), outcome, pl);
        have_sr = true; sr = outcome;
        if (outcome.ok) payload = std::move(pl);
    } else if (command == "validate_mrpack_compatibility") {
        SR outcome; V pl;
        const V* lv = req.get("loader_version");
        bool has_lv = lv && lv->t != T::Null;
        validate_mrpack_compatibility_full(args_v("index"), args_str("game_version"),
                                           args_str("loader"), has_lv,
                                           has_lv ? lv->s : std::string(),
                                           args_bool("strict"), outcome, pl);
        have_sr = true; sr = outcome;
        if (outcome.ok) payload = std::move(pl);
    } else if (command == "plan_selection") {
        sr = plan_selection(args_v("names"), args_v("is_dir"), args_v("modes"), payload); have_sr = true;
    } else if (command == "modrinth_plan") {
        sr = modrinth_plan(args_v("index"), args_bool("confirm"), args_v("verdicts"), payload); have_sr = true;
    } else if (command == "manifest_plan") {
        sr = manifest_plan(args_v("entries"), args_bool("confirm"), args_v("verdicts"), payload); have_sr = true;
    } else if (command == "cf_file_name") {
        payload = str_v(cf_file_name(args_str("url"), args_str("display"), args_i64("file_id")));
    } else if (command == "resolve_modrinth_assemble") {
        sr = resolve_modrinth_assemble(args_v("versions"), args_v("metadata"),
                                       args_str("project_id"), args_str("version"), payload); have_sr = true;
    } else if (command == "ftb_pick") {
        payload = str_v(ftb_pick(args_v("item"), args_str("game_version"), args_str("version")));
    } else if (command == "ftb_assemble") {
        sr = ftb_assemble(args_v("item"), args_v("detail"), args_str("project_id"),
                          args_str("version_id"), payload); have_sr = true;
    } else if (command == "resolve_technic") {
        sr = resolve_technic(args_v("item"), args_str("project_id"), args_str("game_version"),
                             args_str("version"), payload); have_sr = true;
    } else if (command == "details_merge") {
        sr = details_merge(args_str("kind"), args_v("fields"), payload); have_sr = true;
    } else {
        have_sr = true;
        sr = {false, "", "unknown command"};
    }

    std::string out;
    if (have_sr) {
        if (payload.t == T::Null) payload = str_v(sr.value);
        out = envelope(sr.ok, sr.ok ? &payload : nullptr, sr.error);
    } else out = envelope(true, &payload, "");
    char* buf = (char*)malloc(out.size() + 1);
    if (!buf) return nullptr;
    memcpy(buf, out.c_str(), out.size() + 1);
    return buf;
}

extern "C" void niv_mp_free(char* p) {
    free(p);
}
