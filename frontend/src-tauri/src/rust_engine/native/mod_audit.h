#ifndef NIV_MOD_AUDIT_H
#define NIV_MOD_AUDIT_H
#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>

struct MaParseOut {
    std::string name;
    std::string super_name;
    uint16_t major;
    uint16_t minor;
    std::vector<std::string> interfaces;
    std::vector<std::string> class_refs;
    std::vector<std::string> method_refs;
    std::vector<std::string> field_refs;
    std::vector<std::string> strings;
};

// 0 = ok, иначе код ошибки; err_tag для кода 5 (неизвестный тег)
int ma_parse_class(const uint8_t* data, size_t len, MaParseOut* out, int* err_code, int* err_tag);
std::string ma_error_text(int code, int tag);
void ma_serialize(const MaParseOut& info, std::string* out);

extern "C" {
int32_t niv_modaudit_parse(const uint8_t* data, uint64_t len, char* err, uint32_t err_cap,
                           uint8_t** out_buf, uint64_t* out_len);
void niv_modaudit_free(void* ptr);
}
#endif
