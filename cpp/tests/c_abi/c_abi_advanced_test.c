// c_abi_advanced_test.c — Phase 10 coverage for the advanced C ABI surface:
// text extraction buffer sizing, text search, link enumeration, progressive
// rendering with cancellation, and invalid-handle handling.
#include "docul/docul.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef DOCUL_TEST_FIXTURES_DIR
#define DOCUL_TEST_FIXTURES_DIR "fixtures"
#endif

static int failures = 0;

#define CHECK(cond)                                                        \
  do {                                                                     \
    if (!(cond)) {                                                         \
      failures++;                                                       \
      fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
    }                                                                      \
  } while (0)

static docul_bool cancel_always(void* user) {
  (void)user;
  return 1;
}

int main(void) {
  docul_engine* engine = docul_engine_create();
  CHECK(engine != NULL);
  if (!engine) return 1;

  char path[256];
  snprintf(path, sizeof(path), "%s/hello.pdf", DOCUL_TEST_FIXTURES_DIR);
  docul_document* document = docul_open_file(engine, path, NULL);
  CHECK(document != NULL);
  if (!document) return 2;

  // --- invalid handles -----------------------------------------------------
  int32_t pages = 0;
  CHECK(docul_get_page_count(NULL, &pages).code == DOCUL_INVALID_HANDLE);
  CHECK(docul_get_page_count(document, NULL).code == DOCUL_INVALID_HANDLE);
  {
    docul_render_params params;
    memset(&params, 0, sizeof(params));
    params.scale = 1.0f;
    params.format = DOCUL_FMT_RGBA;
    CHECK(docul_render_page(NULL, &params) == NULL);
    CHECK(docul_last_error().code == DOCUL_INVALID_HANDLE);
    CHECK(docul_render_page(document, NULL) == NULL);
  }

  // --- page metadata -------------------------------------------------------
  CHECK(docul_get_page_count(document, &pages).code == DOCUL_OK);
  CHECK(pages == 1);
  {
    float width = 0.0f, height = 0.0f;
    CHECK(docul_get_page_size(document, 0, &width, &height).code == DOCUL_OK);
    CHECK(width > 0.0f && height > 0.0f);
    CHECK(docul_get_page_size(document, 99, &width, &height).code ==
          DOCUL_PAGE_OUT_OF_RANGE);
    CHECK(docul_get_page_size(document, -1, &width, &height).code ==
          DOCUL_PAGE_OUT_OF_RANGE);
  }

  // --- text extraction + output-buffer sizing ------------------------------
  {
    uint32_t required = 0;
    char tiny[8];
    docul_result result =
        docul_extract_text(document, 0, tiny, sizeof(tiny), &required);
    CHECK(result.code == DOCUL_INVALID_ARGUMENT);
    CHECK(required > sizeof(tiny));

    char* text = (char*)malloc(required);
    CHECK(text != NULL);
    if (text) {
      result = docul_extract_text(document, 0, text, required, &required);
      CHECK(result.code == DOCUL_OK);
      CHECK(strlen(text) > 0);
      CHECK(docul_extract_text(document, 99, text, required, &required).code ==
            DOCUL_PAGE_OUT_OF_RANGE);
      free(text);
    }
    CHECK(docul_extract_text(document, 0, NULL, 0, &required).code ==
          DOCUL_INVALID_ARGUMENT);
  }

  // --- text search ----------------------------------------------------------
  {
    uint32_t required = 0;
    docul_result result =
        docul_find_text(document, 0, "Hello", NULL, 0, &required);
    CHECK(result.code == DOCUL_INVALID_ARGUMENT);
    CHECK(required > 0);

    docul_text_match* matches =
        (docul_text_match*)malloc(sizeof(*matches) * required);
    CHECK(matches != NULL);
    if (matches) {
      result = docul_find_text(document, 0, "Hello", matches, required,
                               &required);
      CHECK(result.code == DOCUL_OK);
      CHECK(required > 0);
      CHECK(matches[0].index >= 0);
      CHECK(matches[0].count > 0);
      free(matches);
    }
    CHECK(docul_find_text(document, 0, "", NULL, 0, &required).code ==
          DOCUL_INVALID_ARGUMENT);
    CHECK(docul_find_text(document, 99, "Hello", NULL, 0, &required).code ==
          DOCUL_PAGE_OUT_OF_RANGE);
  }

  // --- links -----------------------------------------------------------------
  {
    uint32_t required = 0;
    docul_result result = docul_get_links(document, 0, NULL, 0, &required);
    CHECK(result.code == DOCUL_OK || result.code == DOCUL_INVALID_ARGUMENT);
    if (required > 0) {
      docul_link_info* links =
          (docul_link_info*)malloc(sizeof(*links) * required);
      CHECK(links != NULL);
      if (links) {
        result = docul_get_links(document, 0, links, required, &required);
        CHECK(result.code == DOCUL_OK);
        for (uint32_t i = 0; i < required; ++i) {
          CHECK(links[i].right >= links[i].left);
          CHECK(links[i].bottom >= links[i].top);
        }
        free(links);
      }
    }
    CHECK(docul_get_links(document, 99, NULL, 0, &required).code ==
          DOCUL_PAGE_OUT_OF_RANGE);
  }

  // --- progressive rendering -------------------------------------------------
  {
    docul_render_params params;
    memset(&params, 0, sizeof(params));
    params.page_index = 0;
    params.scale = 1.0f;
    params.format = DOCUL_FMT_RGBA;

    docul_bitmap* bitmap = docul_render_page_progressive(
        document, &params, cancel_always, NULL);
    CHECK(bitmap == NULL);
    CHECK(docul_last_error().code == DOCUL_RENDER_ABORTED);

    bitmap = docul_render_page_progressive(document, &params, NULL, NULL);
    if (!bitmap) {
      docul_result error = docul_last_error();
      fprintf(stderr, "progressive render failed: code=%d message=%s\n",
              error.code, error.message);
    }
    CHECK(bitmap != NULL);
    if (bitmap) {
      docul_bitmap_info info;
      CHECK(docul_bitmap_get_info(bitmap, &info).code == DOCUL_OK);
      CHECK(info.width > 0 && info.height > 0);
      CHECK(docul_bitmap_destroy(bitmap).code == DOCUL_OK);
    }

    // use_target_size/width_px/height_px must reach the renderer through the
    // C ABI. hello.pdf is 595x842pt: a 300px-wide box yields 300x425.
    params.use_target_size = 1;
    params.width_px = 300;
    params.height_px = 0;
    bitmap = docul_render_page_progressive(document, &params, NULL, NULL);
    CHECK(bitmap != NULL);
    if (bitmap) {
      docul_bitmap_info info;
      CHECK(docul_bitmap_get_info(bitmap, &info).code == DOCUL_OK);
      CHECK(info.width == 300);
      CHECK(info.height == 425);
      CHECK(docul_bitmap_destroy(bitmap).code == DOCUL_OK);
    }

    // A square box fits the portrait page by height: 141x200.
    params.width_px = 200;
    params.height_px = 200;
    bitmap = docul_render_page_progressive(document, &params, NULL, NULL);
    CHECK(bitmap != NULL);
    if (bitmap) {
      docul_bitmap_info info;
      CHECK(docul_bitmap_get_info(bitmap, &info).code == DOCUL_OK);
      CHECK(info.width == 141);
      CHECK(info.height == 200);
      CHECK(docul_bitmap_destroy(bitmap).code == DOCUL_OK);
    }

    CHECK(docul_render_page_progressive(document, &params, cancel_always,
                                        NULL) == NULL);
  }

  // --- multipage document -----------------------------------------------------
  {
    snprintf(path, sizeof(path), "%s/multipage.pdf", DOCUL_TEST_FIXTURES_DIR);
    docul_document* multi = docul_open_file(engine, path, NULL);
    CHECK(multi != NULL);
    if (multi) {
      CHECK(docul_get_page_count(multi, &pages).code == DOCUL_OK);
      CHECK(pages == 10);
      uint32_t required = 0;
      CHECK(docul_find_text(multi, 5, "Page", NULL, 0, &required).code ==
            DOCUL_OK);
      CHECK(docul_get_links(multi, 0, NULL, 0, &required).code == DOCUL_OK);
      CHECK(docul_document_close(multi).code == DOCUL_OK);
    }
  }

  CHECK(docul_document_close(document).code == DOCUL_OK);
  docul_engine_destroy(engine);

  if (failures == 0) {
    printf("c_abi_advanced_test: all checks passed\n");
    return 0;
  }
  fprintf(stderr, "c_abi_advanced_test: %d check(s) failed\n", failures);
  return 1;
}
