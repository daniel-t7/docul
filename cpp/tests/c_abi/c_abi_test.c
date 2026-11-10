#include "docul/docul.h"

#include <stdio.h>
#include <stdlib.h>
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
  if (docul_cache_configure(engine, 1024 * 1024, 2).code != DOCUL_OK) return 15;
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

  FILE* file = fopen(path, "rb");
  if (!file) return 16;
  if (fseek(file, 0, SEEK_END) != 0) return 17;
  long file_size = ftell(file);
  if (file_size <= 0 || fseek(file, 0, SEEK_SET) != 0) return 18;
  unsigned char* bytes = (unsigned char*)malloc((size_t)file_size);
  if (!bytes || fread(bytes, 1, (size_t)file_size, file) != (size_t)file_size) return 19;
  fclose(file);
  docul_document* memory_document =
      docul_open_memory(engine, bytes, (size_t)file_size, NULL);
  free(bytes);
  if (!memory_document) return 20;
  docul_bitmap* thumbnail = docul_render_thumbnail(memory_document, 0, 64, DOCUL_FMT_BGRA);
  if (!thumbnail) return 21;
  if (docul_bitmap_destroy(thumbnail).code != DOCUL_OK) return 22;
  if (docul_document_close(memory_document).code != DOCUL_OK) return 23;

  docul_engine_destroy(engine);
  return 0;
}
