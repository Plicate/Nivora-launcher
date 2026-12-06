// разбор Java class-файлов для аудита модов; порт mod_audit.rs (parse_class_file)
#include "mod_audit.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include <set>

namespace {

const uint8_t CP_UTF8 = 1, CP_INTEGER = 3, CP_FLOAT = 4, CP_LONG = 5;
const uint8_t CP_DOUBLE = 6, CP_CLASS = 7, CP_STRING = 8, CP_FIELDREF = 9;
const uint8_t CP_METHODREF = 10, CP_INTERFACE_METHODREF = 11, CP_NAME_AND_TYPE = 12;
const uint8_t CP_METHODHANDLE = 15, CP_METHODTYPE = 16, CP_DYNAMIC = 17;
const uint8_t CP_INVOKEDYNAMIC = 18, CP_MODULE = 19, CP_PACKAGE = 20;
const uint8_t CLASS_MAGIC[4] = {0xCA, 0xFE, 0xBA, 0xBE};

const size_t AUDIT_MAX_REFS_PER_CLASS = 8192;
const size_t AUDIT_MAX_STRINGS_PER_CLASS = 4096;
const size_t AUDIT_MAX_STRING_CONSTANT = 1024;

const char* const E_TOO_SMALL = "Повреждённый class-файл: файл слишком мал";
const char* const E_NOT_CLASS = "Файл не является Java class-файлом";
const char* const E_EMPTY_POOL = "Повреждённый class-файл: пустой constant pool";
const char* const E_BAD_POOL = "Повреждённый class-файл: неверный constant pool";
const char* const E_TRUNCATED = "Повреждённый class-файл: неожиданный конец данных";
const char* const E_UNKNOWN_TAG_PREFIX = "Повреждённый class-файл: неизвестный тег ";

const char REPLACEMENT[3] = {(char)0xEF, (char)0xBF, (char)0xBD};

struct Reader {
    const uint8_t* d;
    size_t n;
    size_t pos;
    int take(size_t size, const uint8_t** out) {
        if (pos + size > n) return 6;
        *out = d + pos;
        pos += size;
        return 0;
    }
    int u1(uint8_t* v) {
        const uint8_t* p;
        int rc = take(1, &p);
        if (rc == 0) *v = p[0];
        return rc;
    }
    int u2(uint16_t* v) {
        const uint8_t* p;
        int rc = take(2, &p);
        if (rc == 0) *v = (uint16_t)((p[0] << 8) | p[1]);
        return rc;
    }
};

// String::from_utf8_lossy: U+FFFD на каждую максимальную невалидную подпоследовательность
void lossy_utf8(const uint8_t* p, size_t n, std::string* out) {
    size_t i = 0;
    while (i < n) {
        uint8_t b = p[i];
        size_t need;
        uint8_t lo = 0x80, hi = 0xBF;
        if (b < 0x80) {
            out->push_back((char)b);
            i++;
            continue;
        }
        if (b >= 0xC2 && b <= 0xDF) {
            need = 1;
        } else if (b == 0xE0) {
            need = 2; lo = 0xA0;
        } else if (b >= 0xE1 && b <= 0xEC) {
            need = 2;
        } else if (b == 0xED) {
            need = 2; hi = 0x9F;
        } else if (b >= 0xEE && b <= 0xEF) {
            need = 2;
        } else if (b == 0xF0) {
            need = 3; lo = 0x90;
        } else if (b >= 0xF1 && b <= 0xF3) {
            need = 3;
        } else if (b == 0xF4) {
            need = 3; hi = 0x8F;
        } else {
            out->append(REPLACEMENT, 3);
            i++;
            continue;
        }
        size_t j = 1;
        bool truncated = false;
        while (j <= need) {
            size_t idx = i + j;
            if (idx >= n) {
                truncated = true;
                break;
            }
            uint8_t c = p[idx];
            bool ok = (j == 1) ? (c >= lo && c <= hi) : (c >= 0x80 && c <= 0xBF);
            if (!ok) break;
            j++;
        }
        if (truncated) {
            out->append(REPLACEMENT, 3);
            i = n;
        } else if (j > need) {
            out->append((const char*)p + i, need + 1);
            i += need + 1;
        } else {
            // ошибка покрывает start + (j-1) уже валидных продолжений
            out->append(REPLACEMENT, 3);
            i += j;
        }
    }
}

std::string decode_mutf8(const uint8_t* raw, size_t len) {
    std::string s;
    lossy_utf8(raw, len, &s);
    return s;
}

// обрезка до max_chars кодпоинтов (строка уже валидный UTF-8)
std::string trunc_chars(const std::string& s, size_t max_chars) {
    size_t cp = 0, i = 0;
    while (i < s.size() && cp < max_chars) {
        uint8_t b = (uint8_t)s[i];
        size_t step = (b < 0x80) ? 1 : ((b & 0xE0) == 0xC0) ? 2 : ((b & 0xF0) == 0xE0) ? 3 : 4;
        i += step;
        cp++;
    }
    return s.substr(0, i);
}

}  // namespace

std::string ma_error_text(int code, int tag) {
    switch (code) {
        case 1: return E_TOO_SMALL;
        case 2: return E_NOT_CLASS;
        case 3: return E_EMPTY_POOL;
        case 4: return E_BAD_POOL;
        case 5: {
            char buf[32];
            snprintf(buf, sizeof(buf), "%d", tag);
            return std::string(E_UNKNOWN_TAG_PREFIX) + buf;
        }
        default: return E_TRUNCATED;
    }
}

int ma_parse_class(const uint8_t* data, size_t len, MaParseOut* out, int* err_code, int* err_tag) {
    if (len < 10) {
        *err_code = 1;
        return 1;
    }
    if (memcmp(data, CLASS_MAGIC, 4) != 0) {
        *err_code = 2;
        return 1;
    }
    Reader reader{data + 4, len - 4, 0};
    uint16_t minor = 0, major = 0, count = 0;
    int rc = reader.u2(&minor);
    if (rc == 0) rc = reader.u2(&major);
    if (rc == 0) rc = reader.u2(&count);
    if (rc != 0) {
        *err_code = rc;
        return 1;
    }
    if (count == 0) {
        *err_code = 3;
        return 1;
    }

    std::unordered_map<uint16_t, std::string> utf8;
    std::unordered_map<uint16_t, uint16_t> classes;
    std::unordered_map<uint16_t, std::pair<uint16_t, uint16_t>> name_and_type;
    std::vector<std::pair<uint16_t, uint16_t>> member_refs;  // (class_index, nat_index)
    std::vector<uint8_t> member_is_field;
    std::vector<uint16_t> string_refs;

    size_t index = 1;
    uint16_t a = 0, b = 0;
    while (index < count) {
        uint8_t tag = 0;
        rc = reader.u1(&tag);
        if (rc != 0) break;
        const uint8_t* p;
        switch (tag) {
            case CP_UTF8: {
                uint16_t length = 0;
                rc = reader.u2(&length);
                if (rc == 0) rc = reader.take(length, &p);
                if (rc == 0) utf8.emplace((uint16_t)index, decode_mutf8(p, length));
                break;
            }
            case CP_INTEGER:
            case CP_FLOAT:
                rc = reader.take(4, &p);
                break;
            case CP_LONG:
            case CP_DOUBLE:
                rc = reader.take(8, &p);
                if (rc == 0) {
                    index++;
                    if (index >= count) {
                        *err_code = 4;
                        return 1;
                    }
                }
                break;
            case CP_CLASS:
            case CP_STRING:
            case CP_METHODTYPE:
            case CP_MODULE:
            case CP_PACKAGE:
                rc = reader.u2(&a);
                if (rc == 0) {
                    if (tag == CP_CLASS) classes.emplace((uint16_t)index, a);
                    else if (tag == CP_STRING) string_refs.push_back(a);
                }
                break;
            case CP_FIELDREF:
            case CP_METHODREF:
            case CP_INTERFACE_METHODREF:
                rc = reader.u2(&a);
                if (rc == 0) rc = reader.u2(&b);
                if (rc == 0) {
                    member_refs.emplace_back(a, b);
                    member_is_field.push_back(tag == CP_FIELDREF ? 1 : 0);
                }
                break;
            case CP_NAME_AND_TYPE:
                rc = reader.u2(&a);
                if (rc == 0) rc = reader.u2(&b);
                if (rc == 0) name_and_type.emplace((uint16_t)index, std::make_pair(a, b));
                break;
            case CP_METHODHANDLE: {
                uint8_t kind = 0;
                rc = reader.u1(&kind);
                if (rc == 0) rc = reader.u2(&a);
                break;
            }
            case CP_DYNAMIC:
            case CP_INVOKEDYNAMIC:
                rc = reader.u2(&a);
                if (rc == 0) rc = reader.u2(&b);
                break;
            default:
                *err_code = 5;
                *err_tag = tag;
                return 1;
        }
        if (rc != 0) break;
        index++;
    }
    if (rc != 0) {
        *err_code = rc;
        return 1;
    }

    auto utf8_value = [&](uint16_t idx) -> std::string {
        auto it = utf8.find(idx);
        return it == utf8.end() ? std::string() : it->second;
    };
    auto class_name = [&](uint16_t idx) -> std::string {
        auto it = classes.find(idx);
        return it == classes.end() ? std::string() : utf8_value(it->second);
    };

    uint16_t flags = 0;
    rc = reader.u2(&flags);  // access_flags
    if (rc == 0) rc = reader.u2(&a);  // this_index
    if (rc == 0) rc = reader.u2(&b);  // super_index
    if (rc != 0) {
        *err_code = rc;
        return 1;
    }
    uint16_t this_index = a, super_index = b;
    out->name = class_name(this_index);
    if (out->name.empty()) out->name = "unknown/Unknown";
    out->super_name = class_name(super_index);
    out->major = major;
    out->minor = minor;

    uint16_t interfaces_count = 0;
    rc = reader.u2(&interfaces_count);
    if (rc != 0) {
        *err_code = rc;
        return 1;
    }
    size_t interface_limit = interfaces_count < 256 ? interfaces_count : 256;
    for (size_t k = 0; k < interface_limit; k++) {
        uint16_t idx = 0;
        rc = reader.u2(&idx);
        if (rc != 0) {
            *err_code = rc;
            return 1;
        }
        out->interfaces.push_back(class_name(idx));
    }

    std::set<std::string> referenced;
    for (auto& kv : classes) {
        std::string name = utf8_value(kv.second);
        if (!name.empty()) referenced.insert(name);
    }
    referenced.erase(out->name);
    out->class_refs.assign(referenced.begin(), referenced.end());

    std::set<std::string> method_set, field_set;
    for (size_t k = 0; k < member_refs.size(); k++) {
        std::string owner = class_name(member_refs[k].first);
        std::string name;
        auto it = name_and_type.find(member_refs[k].second);
        if (it != name_and_type.end()) name = utf8_value(it->second.first);
        if (owner.empty() || name.empty()) continue;
        std::string target = owner;
        target += '.';
        target += name;
        if (member_is_field[k]) field_set.insert(target);
        else method_set.insert(target);
    }
    size_t taken = 0;
    for (const std::string& v : method_set) {
        if (taken++ >= AUDIT_MAX_REFS_PER_CLASS) break;
        out->method_refs.push_back(v);
    }
    taken = 0;
    for (const std::string& v : field_set) {
        if (taken++ >= AUDIT_MAX_REFS_PER_CLASS) break;
        out->field_refs.push_back(v);
    }

    std::set<std::string> strings;
    for (uint16_t reference : string_refs) {
        std::string value = utf8_value(reference);
        if (!value.empty()) strings.insert(trunc_chars(value, AUDIT_MAX_STRING_CONSTANT));
        if (strings.size() >= AUDIT_MAX_STRINGS_PER_CLASS) break;
    }
    out->strings.assign(strings.begin(), strings.end());
    return 0;
}

// экранирование строк как serde_json::to_string
static void json_escape(const std::string& s, std::string* out) {
    out->push_back('"');
    for (size_t i = 0; i < s.size(); i++) {
        uint8_t c = (uint8_t)s[i];
        switch (c) {
            case '"': out->append("\\\"", 2); break;
            case '\\': out->append("\\\\", 2); break;
            case 0x08: out->append("\\b", 2); break;
            case 0x09: out->append("\\t", 2); break;
            case 0x0A: out->append("\\n", 2); break;
            case 0x0C: out->append("\\f", 2); break;
            case 0x0D: out->append("\\r", 2); break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out->append(buf);
                } else {
                    out->push_back(s[i]);
                }
        }
    }
    out->push_back('"');
}

void ma_serialize(const MaParseOut& info, std::string* out) {
    out->clear();
    out->append("{\"name\":");
    json_escape(info.name, out);
    out->append(",\"super_name\":");
    json_escape(info.super_name, out);
    {
        char buf[32];
        snprintf(buf, sizeof(buf), ",\"major\":%u,\"minor\":%u", info.major, info.minor);
        out->append(buf);
    }
    auto arr = [&](const std::vector<std::string>& v, const char* key) {
        out->append(",\"");
        out->append(key);
        out->append("\":[");
        for (size_t i = 0; i < v.size(); i++) {
            if (i) out->push_back(',');
            json_escape(v[i], out);
        }
        out->push_back(']');
    };
    arr(info.interfaces, "interfaces");
    arr(info.class_refs, "class_refs");
    arr(info.method_refs, "method_refs");
    arr(info.field_refs, "field_refs");
    arr(info.strings, "strings");
    out->push_back('}');
}

extern "C" int32_t niv_modaudit_parse(const uint8_t* data, uint64_t len, char* err, uint32_t err_cap,
                                      uint8_t** out_buf, uint64_t* out_len) {
    MaParseOut info;
    int code = 0, tag = 0;
    int rc = ma_parse_class(data, (size_t)len, &info, &code, &tag);
    if (rc != 0) {
        std::string msg = ma_error_text(code, tag);
        if (err && err_cap > 0) {
            size_t copy = msg.size() < err_cap - 1 ? msg.size() : err_cap - 1;
            memcpy(err, msg.data(), copy);
            err[copy] = 0;
        }
        return 1;
    }
    std::string json;
    ma_serialize(info, &json);
    uint8_t* buf = (uint8_t*)malloc(json.size() + 1);
    if (!buf) return 2;
    memcpy(buf, json.data(), json.size());
    buf[json.size()] = 0;
    *out_buf = buf;
    *out_len = json.size();
    return 0;
}

extern "C" void niv_modaudit_free(void* ptr) {
    free(ptr);
}
