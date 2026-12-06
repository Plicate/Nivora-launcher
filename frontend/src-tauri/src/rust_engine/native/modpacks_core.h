#ifndef NIV_MODPACKS_CORE_H
#define NIV_MODPACKS_CORE_H
#include <cstddef>
#ifdef __cplusplus
extern "C" {
#endif
char* niv_mp_call(const char* request, size_t len);
void niv_mp_free(char* p);
int niv_mp_safe_archive_name(const unsigned char* input, size_t len, unsigned char** out,
                             size_t* out_len, unsigned char** err, size_t* err_len);
int niv_mp_archive_name(const unsigned char* input, size_t len, unsigned char** out, size_t* out_len,
                        unsigned char** err, size_t* err_len);
int niv_mp_strip_modpack_prefix(const unsigned char* input, size_t len, unsigned char** out,
                                size_t* out_len, unsigned char** err, size_t* err_len);
int niv_mp_archive_destination(const unsigned char* input, size_t len, unsigned char** out,
                               size_t* out_len, unsigned char** err, size_t* err_len);
int niv_mp_loader_managed_path(const unsigned char* input, size_t len);
int niv_mp_is_server_override(const unsigned char* input, size_t len);
#ifdef __cplusplus
}
#endif
#endif
