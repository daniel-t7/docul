#ifndef DOCUL_H_
#define DOCUL_H_

#include "docul_types.h"

#ifdef __cplusplus
extern "C" {
#endif

DOCUL_API docul_engine* docul_engine_create(void);
DOCUL_API void docul_engine_destroy(docul_engine*);
DOCUL_API docul_result docul_engine_get_version(char* buffer, uint32_t length);
DOCUL_API docul_result docul_last_error(void);

DOCUL_API docul_document* docul_open_file(docul_engine*, const char*, const char*);
DOCUL_API docul_document* docul_open_memory(docul_engine*, const void*, size_t, const char*);
DOCUL_API docul_result docul_document_close(docul_document*);
DOCUL_API docul_result docul_get_page_count(docul_document*, int32_t*);
DOCUL_API docul_result docul_get_page_size(docul_document*, int32_t, float*, float*);

DOCUL_API docul_bitmap* docul_render_page(docul_document*, const docul_render_params*);
DOCUL_API docul_bitmap* docul_render_thumbnail(docul_document*, int32_t, uint32_t,
                                                docul_pixel_format);
DOCUL_API docul_bitmap* docul_render_page_progressive(
    docul_document*, const docul_render_params*, docul_cancel_callback, void*);
DOCUL_API docul_result docul_bitmap_destroy(docul_bitmap*);
DOCUL_API docul_result docul_bitmap_get_info(docul_bitmap*, docul_bitmap_info*);
DOCUL_API docul_result docul_bitmap_lock(docul_bitmap*, const docul_pixel_view**);
DOCUL_API docul_result docul_view_release(const docul_pixel_view*);

DOCUL_API docul_result docul_cache_configure(docul_engine*, size_t, uint32_t);
DOCUL_API docul_result docul_cache_clear(docul_engine*);
DOCUL_API docul_result docul_extract_text(docul_document*, int32_t, char*, uint32_t,
                                           uint32_t*);
DOCUL_API docul_result docul_find_text(docul_document*, int32_t, const char*,
                                       docul_text_match*, uint32_t, uint32_t*);
DOCUL_API docul_result docul_get_links(docul_document*, int32_t, docul_link_info*,
                                       uint32_t, uint32_t*);

#ifdef __cplusplus
}
#endif

#endif
