#include "niv_json.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>

namespace nivj {

static bool utf8_valid(const unsigned char* p, size_t n) {
    size_t i = 0;
    while (i < n) {
        unsigned char c = p[i];
        if (c < 0x80) { i++; continue; }
        if (c < 0xC2) return false;
        if (c < 0xE0) {
            if (i + 1 >= n || (p[i+1] & 0xC0) != 0x80) return false;
            i += 2; continue;
        }
        if (c < 0xF0) {
            if (i + 2 >= n || (p[i+1] & 0xC0) != 0x80 || (p[i+2] & 0xC0) != 0x80) return false;
            if (c == 0xE0 && p[i+1] < 0xA0) return false;
            if (c == 0xED && p[i+1] >= 0xA0) return false;
            i += 3; continue;
        }
        if (c < 0xF5) {
            if (i + 3 >= n || (p[i+1] & 0xC0) != 0x80 || (p[i+2] & 0xC0) != 0x80 || (p[i+3] & 0xC0) != 0x80) return false;
            if (c == 0xF0 && p[i+1] < 0x90) return false;
            if (c == 0xF4 && p[i+1] >= 0x90) return false;
            i += 4; continue;
        }
        return false;
    }
    return true;
}

static void utf8_encode(std::string& out, unsigned int cp) {
    if (cp < 0x80) out.push_back((char)cp);
    else if (cp < 0x800) {
        out.push_back((char)(0xC0 | (cp >> 6)));
        out.push_back((char)(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back((char)(0xE0 | (cp >> 12)));
        out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back((char)(0x80 | (cp & 0x3F)));
    } else {
        out.push_back((char)(0xF0 | (cp >> 18)));
        out.push_back((char)(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back((char)(0x80 | (cp & 0x3F)));
    }
}

struct Parser {
    const char* p;
    const char* end;
    std::string err;
    bool fail = false;

    void skip_ws() {
        while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) p++;
    }
    bool good() const { return !fail; }
    void error(const char* m) { if (!fail) { fail = true; err = m; } }

    bool eat(char c) {
        if (p < end && *p == c) { p++; return true; }
        return false;
    }

    void parse_value(V& out) {
        skip_ws();
        if (p >= end) { error("EOF while parsing a value"); return; }
        char c = *p;
        if (c == 'n') { literal("null"); out.t = T::Null; }
        else if (c == 't') { literal("true"); out.t = T::Bool; out.b = true; }
        else if (c == 'f') { literal("false"); out.t = T::Bool; out.b = false; }
        else if (c == '"') { out.t = T::Str; parse_string(out.s); }
        else if (c == '[') { out.t = T::Arr; parse_array(out); }
        else if (c == '{') { out.t = T::Obj; parse_object(out); }
        else if (c == '-' || (c >= '0' && c <= '9')) parse_number(out);
        else error("expected value");
    }

    void literal(const char* word) {
        for (const char* w = word; *w; w++) {
            if (p >= end || *p != *w) { error("expected literal"); return; }
            p++;
        }
    }

    void parse_string(std::string& out) {
        p++; // opening quote
        while (p < end) {
            unsigned char c = (unsigned char)*p;
            if (c == '"') { p++; return; }
            if (c == '\\') {
                p++;
                if (p >= end) { error("EOF in string escape"); return; }
                char e = *p++;
                switch (e) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        unsigned int cp = 0;
                        if (!hex4(cp)) return;
                        if (cp >= 0xD800 && cp <= 0xDBFF) {
                            if (p + 1 < end && p[0] == '\\' && p[1] == 'u') {
                                p += 2;
                                unsigned int lo = 0;
                                if (!hex4(lo)) return;
                                if (lo < 0xDC00 || lo > 0xDFFF) { error("unexpected end of hex escape"); return; }
                                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                            } else {
                                error("lone leading surrogate in hex escape");
                                return;
                            }
                        } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                            error("lone trailing surrogate in hex escape");
                            return;
                        }
                        utf8_encode(out, cp);
                        break;
                    }
                    default: error("invalid escape"); return;
                }
                continue;
            }
            if (c < 0x20) { error("control character while parsing a string"); return; }
            out.push_back((char)c);
            p++;
        }
        error("EOF while parsing a string");
    }

    bool hex4(unsigned int& out) {
        if (p + 4 > end) { error("unexpected end of hex escape"); return false; }
        unsigned int v = 0;
        for (int k = 0; k < 4; k++) {
            char h = p[k];
            v <<= 4;
            if (h >= '0' && h <= '9') v |= (unsigned)(h - '0');
            else if (h >= 'a' && h <= 'f') v |= (unsigned)(h - 'a' + 10);
            else if (h >= 'A' && h <= 'F') v |= (unsigned)(h - 'A' + 10);
            else { error("invalid hex escape"); return false; }
        }
        p += 4;
        out = v;
        return true;
    }

    void parse_number(V& out) {
        const char* start = p;
        if (p < end && *p == '-') p++;
        if (p >= end) { error("EOF while parsing a number"); return; }
        if (*p == '0') { p++; }
        else if (*p >= '1' && *p <= '9') { while (p < end && *p >= '0' && *p <= '9') p++; }
        else { error("invalid number"); return; }
        bool is_float = false;
        if (p < end && *p == '.') {
            is_float = true;
            p++;
            if (p >= end || *p < '0' || *p > '9') { error("invalid number"); return; }
            while (p < end && *p >= '0' && *p <= '9') p++;
        }
        if (p < end && (*p == 'e' || *p == 'E')) {
            is_float = true;
            p++;
            if (p < end && (*p == '+' || *p == '-')) p++;
            if (p >= end || *p < '0' || *p > '9') { error("invalid number"); return; }
            while (p < end && *p >= '0' && *p <= '9') p++;
        }
        std::string lit(start, (size_t)(p - start));
        out.s = lit;
        if (!is_float) {
            errno = 0;
            if (lit[0] == '-') {
                long long v = strtoll(lit.c_str(), nullptr, 10);
                if (errno != ERANGE) { out.t = T::Int; out.i = v; return; }
            } else {
                unsigned long long v = strtoull(lit.c_str(), nullptr, 10);
                if (errno != ERANGE) { out.t = T::UInt; out.u = v; return; }
            }
        }
        out.t = T::Double;
        out.d = strtod(lit.c_str(), nullptr);
    }

    void parse_array(V& out) {
        p++; // [
        skip_ws();
        if (eat(']')) return;
        while (true) {
            out.arr.emplace_back();
            parse_value(out.arr.back());
            if (!good()) return;
            skip_ws();
            if (eat(',')) { skip_ws(); continue; }
            if (eat(']')) return;
            error("expected `,` or `]`");
            return;
        }
    }

    void parse_object(V& out) {
        p++; // {
        skip_ws();
        if (eat('}')) return;
        while (true) {
            skip_ws();
            if (p >= end || *p != '"') { error("key must be a string"); return; }
            std::string key;
            parse_string(key);
            if (!good()) return;
            skip_ws();
            if (!eat(':')) { error("expected `:`"); return; }
            V value;
            parse_value(value);
            if (!good()) return;
            const V* existing = out.get(key);
            if (existing) {
                *const_cast<V*>(existing) = std::move(value);
            } else {
                out.obj.emplace_back(key, std::move(value));
            }
            skip_ws();
            if (eat(',')) continue;
            if (eat('}')) return;
            error("expected `,` or `}`");
            return;
        }
    }
};

bool parse(const std::string& text, V& out, std::string& err) {
    if (!utf8_valid((const unsigned char*)text.data(), text.size())) {
        err = "invalid utf-8";
        return false;
    }
    Parser ps;
    ps.p = text.data();
    ps.end = text.data() + text.size();
    ps.parse_value(out);
    if (!ps.fail) {
        ps.skip_ws();
        if (ps.p != ps.end) ps.error("trailing characters");
    }
    if (ps.fail) { err = ps.err; return false; }
    return true;
}

static void write_string(const std::string& s, std::string& out) {
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    snprintf(buf, sizeof buf, "\\u%04x", (unsigned)c);
                    out += buf;
                } else {
                    out.push_back((char)c);
                }
        }
    }
    out.push_back('"');
}

void write(const V& v, std::string& out) {
    switch (v.t) {
        case T::Null: out += "null"; break;
        case T::Bool: out += v.b ? "true" : "false"; break;
        case T::Int: {
            char buf[32];
            snprintf(buf, sizeof buf, "%lld", v.i);
            out += buf;
            break;
        }
        case T::UInt: {
            char buf[32];
            snprintf(buf, sizeof buf, "%llu", v.u);
            out += buf;
            break;
        }
        case T::Double: format_double(v.d, out); break;
        case T::Str: write_string(v.s, out); break;
        case T::Arr: {
            out.push_back('[');
            for (size_t k = 0; k < v.arr.size(); k++) {
                if (k) out.push_back(',');
                write(v.arr[k], out);
            }
            out.push_back(']');
            break;
        }
        case T::Obj: {
            out.push_back('{');
            for (size_t k = 0; k < v.obj.size(); k++) {
                if (k) out.push_back(',');
                write_string(v.obj[k].first, out);
                out.push_back(':');
                write(v.obj[k].second, out);
            }
            out.push_back('}');
            break;
        }
    }
}

void format_double(double v, std::string& out) {
    if (v == 0.0) {
        out += (1.0 / v < 0.0) ? "-0.0" : "0.0";
        return;
    }
    char buf[64];
    // shortest round-trip digits via %.<p>e
    for (int prec = 0; prec <= 16; prec++) {
        snprintf(buf, sizeof buf, "%.*e", prec, v);
        if (strtod(buf, nullptr) == v) break;
    }
    // buf: "d.dddde±XX" or "-d.dddde±XX"
    const char* s = buf;
    bool neg = (*s == '-');
    if (neg) s++;
    std::string digits;
    long exp10 = 0;
    const char* epos = strchr(s, 'e');
    digits.push_back(s[0]);
    for (const char* q = s + 1; q < epos; q++) if (*q != '.') digits.push_back(*q);
    exp10 = strtol(epos + 1, nullptr, 10);
    // strip trailing zeros of digits (printf never emits them for %.pe, safe anyway)
    while (digits.size() > 1 && digits.back() == '0') digits.pop_back();
    long kk = exp10 + 1; // decimal point position in "digits"
    std::string body;
    if (kk <= -5 || kk > 17) {
        // exponential: d[.ddd]e±X (serde_json style: e-7, e16, no plus, no padding)
        body = digits.substr(0, 1);
        if (digits.size() > 1) {
            body.push_back('.');
            body += digits.substr(1);
        }
        char eb[16];
        snprintf(eb, sizeof eb, "e%ld", exp10);
        body += eb;
    } else if (kk <= 0) {
        body = "0.";
        for (long z = 0; z < -kk; z++) body.push_back('0');
        body += digits;
    } else if ((long)digits.size() <= kk) {
        body = digits;
        for (long z = (long)digits.size(); z < kk; z++) body.push_back('0');
        body += ".0";
    } else {
        body = digits.substr(0, (size_t)kk);
        body.push_back('.');
        body += digits.substr((size_t)kk);
    }
    if (neg) out.push_back('-');
    out += body;
}

} // namespace nivj
