#ifndef WORLD_PREVIEW_H
#define WORLD_PREVIEW_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct WpRenderedOut {
    uint8_t* rgba;
    uint64_t rgba_len;
    int32_t width;
    int32_t height;
    int32_t has_focus;
    int32_t fx0;
    int32_t fy0;
    int32_t fx1;
    int32_t fy1;
    int32_t has_spawn;
    int32_t spawn_x;
    int32_t spawn_y;
    uint64_t top_faces;
    uint64_t side_faces;
} WpRenderedOut;

int wp_init(const uint8_t* atlas, uint64_t atlas_len, int32_t atlas_width);
int wp_collect(const char* world_dir, int32_t min_x, int32_t min_z, int32_t max_x, int32_t max_z,
               int32_t step, int32_t top_only, uint32_t workers, uint8_t** out_buf,
               uint64_t* out_len, uint64_t* out_columns, uint64_t* out_blocks, char* err,
               uint32_t err_len);
int wp_render(int32_t mode, const uint8_t* packed, uint64_t packed_len, int32_t step,
              int32_t spawn_x, int32_t spawn_z, int32_t win_x0, int32_t win_z0, int32_t win_w,
              int32_t block_px, WpRenderedOut* out, char* err, uint32_t err_len);
int wp_encode_png(const uint8_t* rgba, uint32_t width, uint32_t height, uint8_t** out_buf,
                  uint64_t* out_len, char* err, uint32_t err_len);
void wp_free(void* ptr);

#ifdef __cplusplus
}
#endif

#endif
