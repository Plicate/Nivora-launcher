#ifndef NIV_JSON_H
#define NIV_JSON_H
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <utility>

namespace nivj {

enum class T : unsigned char { Null, Bool, Int, UInt, Double, Str, Arr, Obj };

struct V {
    T t = T::Null;
    bool b = false;
    long long i = 0;
    unsigned long long u = 0;
    double d = 0.0;
    std::string s;             // string value, or raw literal for numbers
    std::vector<V> arr;
    std::vector<std::pair<std::string, V>> obj;

    const V* get(const std::string& key) const {
        if (t != T::Obj) return nullptr;
        for (const auto& kv : obj) if (kv.first == key) return &kv.second;
        return nullptr;
    }
    bool is_null() const { return t == T::Null; }
    bool is_bool() const { return t == T::Bool; }
    bool is_str() const { return t == T::Str; }
    bool is_arr() const { return t == T::Arr; }
    bool is_obj() const { return t == T::Obj; }
    // serde_json Number::as_i64 semantics
    bool as_i64(long long& out) const {
        if (t == T::Int) { out = i; return true; }
        if (t == T::UInt) { if (u <= 9223372036854775807ULL) { out = (long long)u; return true; } return false; }
        return false;
    }
    bool as_u64(unsigned long long& out) const {
        if (t == T::UInt) { out = u; return true; }
        if (t == T::Int) { if (i >= 0) { out = (unsigned long long)i; return true; } return false; }
        return false;
    }
    bool as_f64(double& out) const {
        if (t == T::Int) { out = (double)i; return true; }
        if (t == T::UInt) { out = (double)u; return true; }
        if (t == T::Double) { out = d; return true; }
        return false;
    }
    bool as_bool(bool& out) const { if (t != T::Bool) return false; out = b; return true; }
};

bool parse(const std::string& text, V& out, std::string& err);
void write(const V& v, std::string& out);
// format a double exactly like serde_json's Number Display (ryu pretty)
void format_double(double v, std::string& out);

} // namespace nivj
#endif
