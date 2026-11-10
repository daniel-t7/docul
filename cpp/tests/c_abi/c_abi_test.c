#include "docul/docul.h"

#include <stdio.h>
#include <string.h>

#ifndef DOCUL_TEST_FIXTURES_DIR
#define DOCUL_TEST_FIXTURES_DIR "fixtures"
#endif

int main(void) {
  char version[32];
  if (docul_engine_get_version(version, sizeof(version)).code != DOCUL_OK) return 1;
  docul_engine* engine = docul_engine_create();
  if (!engine) return 2;

  char path[256];
  snprintf(path, sizeof(path), "%s/hello.pdf", DOCUL_TEST_FIXTURES_DIR);
  docul_document* document = docul_open_file(engine, path, NULL);
  if (!document) return 3;

  int32_t pages = 0;
  if (docul_get_page_count(document, &pages).code != DOCUL_OK || pages != 1) return 4;
  docul_render_params params = {0};
  params.scale = 0.25f;
  params.format = DOCUL_FMT_RGBA;
  docul_bitmap* bitmap = docul_render_page(document, &params);
  if (!bitmap) return 5;

  docul_bitmap_info info;
  if (docul_bitmap_get_info(bitmap, &info).code != DOCUL_OK ||
      info.format != DOCUL_FMT_RGBA) return 6;
  const docul_pixel_view* view = NULL;
  if (docul_bitmap_lock(bitmap, &view).code != DOCUL_OK || !view ||
      !view->data || view->width <= 0) return 7;
  if (docul_bitmap_destroy(bitmap).code != DOCUL_OK) return 8;
  if (docul_bitmap_destroy(bitmap).code != DOCUL_INVALID_HANDLE) return 12;
  if (docul_view_release(view).code != DOCUL_OK) return 9;
  if (docul_document_close(document).code != DOCUL_OK) return 10;
  if (docul_document_close(document).code != DOCUL_INVALID_HANDLE) return 13;
  if (docul_get_page_count(document, &pages).code != DOCUL_INVALID_HANDLE) return 14;
  if (docul_cache_clear(engine).code != DOCUL_OK) return 11;
  docul_engine_destroy(engine);
  return 0;
}
