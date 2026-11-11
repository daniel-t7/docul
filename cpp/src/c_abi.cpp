#define DOCUL_BUILDING_LIBRARY
#include "docul/docul.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

#include "docul/document.hpp"
#include "docul/advanced.hpp"

struct docul_engine {
  size_t budget = 96u * 1024u * 1024u;
  size_t page_capacity = 5;
  std::mutex mutex;
  std::unordered_set<docul_document*> documents;
};
struct docul_document {
  std::unique_ptr<docul::Document> value;
  docul_engine* engine = nullptr;
  bool closed = false;
};
struct docul_bitmap {
  docul::RenderedBitmap value;
  bool destroyed = false;
};
namespace {

using namespace docul;

struct ViewHolder {
  PixelView value;
  docul_pixel_view info{};
};
std::mutex registry_mutex;
std::unordered_set<docul_bitmap*> bitmaps;
std::unordered_set<const docul_pixel_view*> views;
thread_local Error last_error(docul_error::ok, "");

docul_result result(const Error& error) {
  last_error = error;
  docul_result out{};
  out.code = static_cast<docul_error_code>(error.code());
  std::strncpy(out.message, error.message().c_str(), sizeof(out.message) - 1);
  return out;
}
docul_result ok() { return result(Error(docul_error::ok, "")); }
docul_result invalid(const char* message) {
  return result(Error(docul_error::invalid_handle, message));
}
std::optional<std::string_view> password_view(const char* password) {
  if (!password) return std::nullopt;
  return std::string_view(password);
}
PixelFormat format(docul_pixel_format value) {
  return value == DOCUL_FMT_RGBA ? PixelFormat::rgba : PixelFormat::bgra;
}

}  // namespace

extern "C" {

docul_engine* docul_engine_create(void) {
  return new (std::nothrow) docul_engine();
}

void docul_engine_destroy(docul_engine* engine) {
  if (!engine) return;
  std::vector<docul_document*> documents;
  {
    std::lock_guard lock(engine->mutex);
    documents.assign(engine->documents.begin(), engine->documents.end());
  }
  for (docul_document* document : documents) docul_document_close(document);
  delete engine;
}

docul_result docul_engine_get_version(char* buffer, uint32_t length) {
  constexpr char version[] = "docul/0.1.0";
  if (!buffer || length == 0) {
    return result(Error(docul_error::invalid_argument, "version buffer is invalid"));
  }
  if (length <= sizeof(version) - 1) {
    return result(Error(docul_error::invalid_argument, "version buffer is too small"));
  }
  std::memcpy(buffer, version, sizeof(version));
  return ok();
}

docul_result docul_last_error(void) { return result(last_error); }

docul_document* docul_open_file(docul_engine* engine, const char* path,
                                const char* password) {
  if (!engine || !path) {
    result(Error(docul_error::invalid_argument, "engine and path are required"));
    return nullptr;
  }
  auto opened = Document::open_file(path, password_view(password));
  if (!opened) { result(opened.error()); return nullptr; }
  auto* document = new (std::nothrow) docul_document{std::make_unique<Document>(opened.take()), engine, false};
  if (!document) { result(Error(docul_error::out_of_memory, "document allocation failed")); return nullptr; }
  document->value->set_page_cache_capacity(engine->page_capacity);
  document->value->set_bitmap_cache_budget(engine->budget);
  std::lock_guard lock(engine->mutex);
  engine->documents.insert(document);
  return document;
}

docul_document* docul_open_memory(docul_engine* engine, const void* data,
                                  size_t size, const char* password) {
  if (!engine || (!data && size != 0)) {
    result(Error(docul_error::invalid_argument, "engine and memory are required"));
    return nullptr;
  }
  std::vector<uint8_t> bytes;
  if (data) bytes.assign(static_cast<const uint8_t*>(data),
                         static_cast<const uint8_t*>(data) + size);
  auto opened = Document::open_memory(std::move(bytes), password_view(password));
  if (!opened) { result(opened.error()); return nullptr; }
  auto* document = new (std::nothrow) docul_document{std::make_unique<Document>(opened.take()), engine, false};
  if (!document) { result(Error(docul_error::out_of_memory, "document allocation failed")); return nullptr; }
  document->value->set_page_cache_capacity(engine->page_capacity);
  document->value->set_bitmap_cache_budget(engine->budget);
  std::lock_guard lock(engine->mutex);
  engine->documents.insert(document);
  return document;
}

docul_result docul_document_close(docul_document* document) {
  if (!document || document->closed) return invalid("document is closed");
  document->closed = true;
  if (document->engine) {
    std::lock_guard lock(document->engine->mutex);
    document->engine->documents.erase(document);
  }
  document->value.reset();
  return ok();
}

docul_result docul_get_page_count(docul_document* document, int32_t* out) {
  if (!document || document->closed || !out) return invalid("document or output is invalid");
  *out = document->value->page_count();
  return ok();
}

docul_result docul_get_page_size(docul_document* document, int32_t index,
                                 float* width, float* height) {
  if (!document || document->closed || !width || !height) return invalid("document or output is invalid");
  auto size = document->value->page_size_points(index);
  if (!size) return result(size.error());
  *width = size.value().width; *height = size.value().height; return ok();
}

docul_bitmap* docul_render_page(docul_document* document,
                                const docul_render_params* params) {
  if (!document || document->closed || !params) {
    result(Error(docul_error::invalid_handle, "document or parameters are invalid"));
    return nullptr;
  }
  RenderRequest request;
  request.page_index = params->page_index; request.scale = params->scale;
  request.use_target_size = params->use_target_size != 0;
  request.width_px = params->width_px; request.height_px = params->height_px;
  request.rotation = params->rotation; request.flags = params->flags;
  request.format = format(params->format); request.no_cache = params->no_cache != 0;
  auto rendered = document->value->render(request);
  if (!rendered) { result(rendered.error()); return nullptr; }
  auto* bitmap = new (std::nothrow) docul_bitmap{rendered.take(), false};
  if (!bitmap) { result(Error(docul_error::out_of_memory, "bitmap allocation failed")); return nullptr; }
  std::lock_guard lock(registry_mutex); bitmaps.insert(bitmap); return bitmap;
}

docul_bitmap* docul_render_thumbnail(docul_document* document, int32_t page,
                                     uint32_t edge, docul_pixel_format pixel_format) {
  if (!document || document->closed) { result(Error(docul_error::invalid_handle, "document is closed")); return nullptr; }
  auto rendered = document->value->render_thumbnail(page, edge, format(pixel_format));
  if (!rendered) { result(rendered.error()); return nullptr; }
  auto* bitmap = new (std::nothrow) docul_bitmap{rendered.value().bitmap, false};
  if (!bitmap) { result(Error(docul_error::out_of_memory, "bitmap allocation failed")); return nullptr; }
  std::lock_guard lock(registry_mutex); bitmaps.insert(bitmap); return bitmap;
}

docul_bitmap* docul_render_page_progressive(docul_document* document,
                                            const docul_render_params* params,
                                            docul_cancel_callback callback,
                                            void* user) {
  if (!document || document->closed || !params) {
    result(Error(docul_error::invalid_handle, "document or parameters are invalid"));
    return nullptr;
  }
  RenderRequest request;
  request.page_index = params->page_index; request.scale = params->scale;
  request.use_target_size = params->use_target_size != 0;
  request.width_px = params->width_px; request.height_px = params->height_px;
  request.rotation = params->rotation; request.flags = params->flags;
  request.format = format(params->format); request.no_cache = params->no_cache != 0;
  auto rendered = render_progressive(*document->value, request, [callback, user] {
    return callback && callback(user) != 0;
  });
  if (!rendered) { result(rendered.error()); return nullptr; }
  auto* bitmap = new (std::nothrow) docul_bitmap{rendered.take(), false};
  if (!bitmap) { result(Error(docul_error::out_of_memory, "bitmap allocation failed")); return nullptr; }
  std::lock_guard lock(registry_mutex); bitmaps.insert(bitmap); return bitmap;
}

docul_result docul_bitmap_destroy(docul_bitmap* bitmap) {
  if (!bitmap) return invalid("bitmap is destroyed");
  {
    std::lock_guard lock(registry_mutex);
    if (!bitmaps.contains(bitmap)) return invalid("bitmap handle is invalid");
    if (bitmap->destroyed) return invalid("bitmap is destroyed");
    bitmap->destroyed = true;
    bitmaps.erase(bitmap);
  }
  bitmap->value = RenderedBitmap{};
  return ok();
}

docul_result docul_bitmap_get_info(docul_bitmap* bitmap, docul_bitmap_info* out) {
  if (!bitmap || !out) return invalid("bitmap or output is invalid");
  {
    std::lock_guard lock(registry_mutex);
    if (!bitmaps.contains(bitmap)) return invalid("bitmap handle is invalid");
  }
  if (bitmap->destroyed) return invalid("bitmap or output is invalid");
  out->width = bitmap->value.width(); out->height = bitmap->value.height();
  out->stride = bitmap->value.stride();
  out->format = bitmap->value.format() == PixelFormat::rgba ? DOCUL_FMT_RGBA : DOCUL_FMT_BGRA;
  return ok();
}

docul_result docul_bitmap_lock(docul_bitmap* bitmap, const docul_pixel_view** out) {
  if (!bitmap || !out) return invalid("bitmap or output is invalid");
  {
    std::lock_guard lock(registry_mutex);
    if (!bitmaps.contains(bitmap)) return invalid("bitmap handle is invalid");
  }
  if (bitmap->destroyed) return invalid("bitmap or output is invalid");
  auto locked = bitmap->value.lock();
  if (!locked) return result(locked.error());
  auto* holder = new (std::nothrow) ViewHolder{locked.take(), {}};
  if (!holder) return result(Error(docul_error::out_of_memory, "view allocation failed"));
  holder->info = {holder->value.data(), holder->value.width(), holder->value.height(),
                  holder->value.stride(), holder->value.format() == PixelFormat::rgba ? DOCUL_FMT_RGBA : DOCUL_FMT_BGRA};
  *out = &holder->info;
  std::lock_guard lock(registry_mutex); views.insert(*out); return ok();
}

docul_result docul_view_release(const docul_pixel_view* view) {
  if (!view) return invalid("view is invalid");
  std::lock_guard lock(registry_mutex);
  if (!views.erase(view)) return invalid("view is already released");
  auto* holder = reinterpret_cast<const ViewHolder*>(
      reinterpret_cast<const char*>(view) - offsetof(ViewHolder, info));
  delete const_cast<ViewHolder*>(holder);
  return ok();
}

docul_result docul_cache_configure(docul_engine* engine, size_t budget,
                                   uint32_t page_capacity) {
  if (!engine || page_capacity == 0) return result(Error(docul_error::invalid_argument, "invalid cache configuration"));
  std::lock_guard lock(engine->mutex);
  engine->budget = budget; engine->page_capacity = page_capacity;
  for (auto* document : engine->documents) {
    if (!document->closed) {
      document->value->set_bitmap_cache_budget(budget);
      document->value->set_page_cache_capacity(page_capacity);
    }
  }
  return ok();
}

docul_result docul_cache_clear(docul_engine* engine) {
  if (!engine) return invalid("engine is invalid");
  std::lock_guard lock(engine->mutex);
  for (auto* document : engine->documents) if (!document->closed) document->value->clear_bitmap_cache();
  return ok();
}

docul_result docul_extract_text(docul_document* document, int32_t page,
                                char* buffer, uint32_t capacity,
                                uint32_t* required) {
  if (!document || document->closed || !buffer || !required) {
    return result(Error(docul_error::invalid_argument, "text output is invalid"));
  }
  auto text = extract_text(*document->value, page);
  if (!text) return result(text.error());
  *required = static_cast<uint32_t>(text.value().size() + 1);
  if (capacity < *required) {
    return result(Error(docul_error::invalid_argument, "text buffer is too small"));
  }
  std::memcpy(buffer, text.value().c_str(), *required);
  return ok();
}

docul_result docul_find_text(docul_document* document, int32_t page,
                             const char* query, docul_text_match* matches,
                             uint32_t capacity, uint32_t* required) {
  if (!document || document->closed || !query || !required) {
    return result(Error(docul_error::invalid_argument, "text search arguments are invalid"));
  }
  auto found = find_text(*document->value, page, query);
  if (!found) return result(found.error());
  *required = static_cast<uint32_t>(found.value().size());
  if (capacity < *required || (!matches && *required != 0)) {
    return result(Error(docul_error::invalid_argument, "match buffer is too small"));
  }
  for (uint32_t i = 0; i < *required; ++i) {
    matches[i].index = found.value()[i].index;
    matches[i].count = found.value()[i].count;
  }
  return ok();
}

docul_result docul_get_links(docul_document* document, int32_t page,
                             docul_link_info* links, uint32_t capacity,
                             uint32_t* required) {
  if (!document || document->closed || !required) {
    return result(Error(docul_error::invalid_argument, "link output is invalid"));
  }
  auto found = enumerate_links(*document->value, page);
  if (!found) return result(found.error());
  *required = static_cast<uint32_t>(found.value().size());
  if (capacity < *required || (!links && *required != 0)) {
    return result(Error(docul_error::invalid_argument, "link buffer is too small"));
  }
  for (uint32_t i = 0; i < *required; ++i) {
    const auto& source = found.value()[i];
    links[i] = {};
    links[i].left = source.left; links[i].top = source.top;
    links[i].right = source.right; links[i].bottom = source.bottom;
    links[i].destination_page = source.destination_page;
    std::strncpy(links[i].uri, source.uri.c_str(), sizeof(links[i].uri) - 1);
  }
  return ok();
}

}  // extern "C"
