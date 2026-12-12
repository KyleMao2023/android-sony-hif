#pragma once

#include <cstddef>
#include <cstdint>

struct EditorHifInfo {
    uint32_t width;
    uint32_t height;
    uint32_t bit_depth;
    uint32_t chroma;
    uint32_t primaries;
    uint32_t transfer;
    uint32_t is_hlg;
    uint32_t has_exif;
    uint32_t has_thumbnail;
    uint32_t grid_rows;
    uint32_t grid_columns;
    uint32_t tile_width;
    uint32_t tile_height;
};

extern "C" {
const char* editor_hif_last_error();
int32_t editor_hif_is_heif(const uint8_t* data, size_t len);
int32_t editor_hif_probe(const uint8_t* data, size_t len, EditorHifInfo* out);
int32_t editor_hif_decode_thumb_rgba8(
    const uint8_t* data,
    size_t len,
    uint32_t* out_w,
    uint32_t* out_h,
    uint8_t** out_buf,
    size_t* out_len);
void editor_hif_free_buf(uint8_t* buf, size_t len);

void* editor_hif_decode_raw(const uint8_t* data, size_t len);
int32_t editor_hif_get_info(const void* handle, EditorHifInfo* out);
int32_t editor_hif_get_exif(const void* handle, const uint8_t** out_ptr, size_t* out_len);
int32_t editor_hif_build_proxy_f16(
    const void* handle,
    uint32_t max_long_edge,
    uint32_t* out_w,
    uint32_t* out_h,
    uint16_t** out_buf,
    size_t* out_u16_len);
void editor_hif_free_u16_buf(uint16_t* buf, size_t len);
int32_t editor_hif_extract_roi_f16(
    const void* handle,
    uint32_t x,
    uint32_t y,
    uint32_t w,
    uint32_t h,
    uint16_t* out_buf,
    size_t out_u16_len);
void editor_hif_free(void* handle);
}
