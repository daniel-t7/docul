#ifndef DOCUL_TYPES_H_
#define DOCUL_TYPES_H_

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32)
#if defined(DOCUL_BUILDING_LIBRARY) && defined(DOCUL_BUILD_SHARED)
#define DOCUL_API __declspec(dllexport)
#elif defined(DOCUL_BUILD_SHARED)
#define DOCUL_API __declspec(dllimport)
#else
#define DOCUL_API
#endif
#elif defined(__GNUC__) || defined(__clang__)
#define DOCUL_API __attribute__((visibility("default")))
#else
#define DOCUL_API
#endif

typedef struct docul_engine docul_engine;
typedef struct docul_document docul_document;
typedef struct docul_bitmap docul_bitmap;
typedef struct docul_pixel_view docul_pixel_view;

typedef int32_t docul_bool;

typedef enum docul_error_code {
  DOCUL_OK = 0,
  DOCUL_UNKNOWN = 1, DOCUL_FILE = 2, DOCUL_FORMAT = 3,
  DOCUL_PASSWORD = 4, DOCUL_SECURITY = 5, DOCUL_PAGE = 6,
  DOCUL_LIBRARY_NOT_INITIALIZED = 100, DOCUL_INVALID_HANDLE = 101,
  DOCUL_INVALID_ARGUMENT = 102, DOCUL_OUT_OF_MEMORY = 103,
  DOCUL_PAGE_OUT_OF_RANGE = 104, DOCUL_RENDER_ABORTED = 105,
  DOCUL_TOO_MANY_VIEWS = 106
} docul_error_code;

typedef struct docul_result {
  docul_error_code code;
  char message[256];
} docul_result;

typedef enum docul_pixel_format {
  DOCUL_FMT_BGRA = 0,
  DOCUL_FMT_RGBA = 1
} docul_pixel_format;

typedef struct docul_render_params {
  int32_t page_index;
  float scale;
  docul_bool use_target_size;
  int32_t width_px;
  int32_t height_px;
  int32_t rotation;
  uint32_t flags;
  docul_pixel_format format;
  docul_bool no_cache;
} docul_render_params;

typedef struct docul_bitmap_info {
  int32_t width;
  int32_t height;
  int32_t stride;
  docul_pixel_format format;
} docul_bitmap_info;

typedef struct docul_pixel_view {
  const uint8_t* data;
  int32_t width;
  int32_t height;
  int32_t stride;
  docul_pixel_format format;
} docul_pixel_view;
typedef docul_bool (*docul_cancel_callback)(void* user);

typedef struct docul_text_match {
  int32_t index;
  int32_t count;
} docul_text_match;

typedef struct docul_link_info {
  float left;
  float top;
  float right;
  float bottom;
  int32_t destination_page;
  char uri[1024];
} docul_link_info;

#ifdef __cplusplus
}
#endif

#endif
