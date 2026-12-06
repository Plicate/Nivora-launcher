#ifndef NIV_SERVER_CORE_H
#define NIV_SERVER_CORE_H
#include <cstddef>
#ifdef __cplusplus
extern "C" {
#endif
char* niv_server_call(const char* request, size_t len);
void niv_server_free(char* p);
#ifdef __cplusplus
}
#endif
#endif
