#ifndef NIV_AT_CORE
#define NIV_AT_CORE
#include <stddef.h>
#include <string_view>
#include <stdint.h>

// пара ключ-значение из JSON-карты: kind 0 null, 1 bool, 2 целое число,
// 3 дробное число, 4 строка, 5 прочее
typedef struct {
    const uint8_t* ptr;
    uint64_t len;
} NivAtStr;

typedef struct {
    NivAtStr key;
    uint8_t kind;
    int64_t ival;
    NivAtStr sval;
} NivAtPair;

typedef struct {
    NivAtStr mod_id;
    NivAtStr name;
} NivAtMod;

static inline std::string_view at_view(NivAtStr s) {
    return std::string_view((const char*)s.ptr, s.len);
}

extern "C" {
void niv_at_memory_profile(int64_t system_total_kib, uint8_t gpu_class,
    uint8_t tier, int gpu_discrete, double* share, int64_t* step);
int niv_at_allowed_tokens(NivAtStr key, char* out, size_t cap);
int niv_at_format_option_float(double value, char* out, size_t cap);
int64_t niv_at_required_java(NivAtStr version);
extern "C" {
int64_t niv_at_version_major(NivAtStr version);
int niv_at_classify(const NivAtMod* mods, size_t count, char* out, size_t cap);
int64_t niv_at_estimate_heap(const NivAtPair* stats, size_t stats_n,
    int64_t total_kib, int has_mods, const NivAtMod* mods, size_t mods_n,
    int has_options, const NivAtPair* options, size_t options_n,
    uint8_t gpu_class, uint8_t tier, int gpu_discrete);
int niv_at_options(const NivAtPair* options, size_t options_n,
    uint8_t gpu_class, int64_t cpu_cores, int64_t display_hz,
    int64_t display_w, int64_t display_h, int64_t shader_packs,
    int64_t fps_cap, NivAtStr version, uint8_t mode,
    char* out, size_t cap);
int niv_at_safe(const NivAtPair* options, size_t options_n,
    NivAtStr key, NivAtStr value);
int niv_at_clamp_xms(const NivAtStr* args, size_t n, int64_t max_heap_kib,
    int64_t default_kib, char* out, size_t cap);
int niv_at_clamp_one(NivAtStr arg, int64_t max_heap_kib,
    int64_t default_kib, char* out, size_t cap);
}
}

#endif
