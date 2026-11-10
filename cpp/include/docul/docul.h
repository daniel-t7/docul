#ifndef DOCUL_H_
#define DOCUL_H_

#include "docul_types.h"

#ifdef __cplusplus
extern "C" {
#endif

docul_engine* docul_engine_create(void);
void docul_engine_destroy(docul_engine*);
docul_result docul_engine_get_version(char* buffer, uint32_t length);
docul_result docul_last_error(void);

docul_document* docul_open_file(docul_engine*, const char*, const char*);
docul_document* docul_open_memory(docul_engine*, const void*, size_t, const char*);
docul_result docul_document_close(docul_document*);
docul_result docul_get_page_count(docul_document*, int32_t*);
docul_result docul_get_page_size(docul_document*, int32_t, float*, float*);

docul_bitmap* docul_render_page(docul_document*, const docul_render_params*);
docul_bitmap* docul_render_thumbnail(docul_document*, int32_t, uint32_t,
                                     docul_pixel_format);
docul_result docul_bitmap_destroy(docul_bitmap*);
docul_result docul_bitmap_get_info(docul_bitmap*, docul_bitmap_info*);
docul_result docul_bitmap_lock(docul_bitmap*, const docul_pixel_view**);
docul_result docul_view_release(const docul_pixel_view*);

docul_result docul_cache_configure(docul_engine*, size_t, uint32_t);
docul_result docul_cache_clear(docul_engine*);

#ifdef __cplusplus
}
#endif

#endif
