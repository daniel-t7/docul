#include "docul/advanced.hpp"
#include "docul/document.hpp"

#include <fpdf_doc.h>
#include <fpdf_progressive.h>
#include <fpdf_text.h>
#include <fpdfview.h>

#include <string>
#include <vector>
#include <algorithm>
#include <cmath>
#include <limits>

#include "document_impl.hpp"
#include "bitmap_payload.hpp"
#include "pdfium_global.hpp"

namespace docul {
namespace {

std::string utf16_to_utf8(const unsigned short* data, int length) {
  std::string out;
  for (int i = 0; i < length && data[i] != 0; ++i) {
    uint32_t code = data[i];
    if (code >= 0xD800 && code <= 0xDBFF && i + 1 < length) {
      const uint32_t low = data[i + 1];
      if (low >= 0xDC00 && low <= 0xDFFF) {
        code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
        ++i;
      }
    }
    if (code <= 0x7F) out.push_back(static_cast<char>(code));
    else if (code <= 0x7FF) {
      out.push_back(static_cast<char>(0xC0 | (code >> 6)));
      out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    } else if (code <= 0xFFFF) {
      out.push_back(static_cast<char>(0xE0 | (code >> 12)));
      out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    } else {
      out.push_back(static_cast<char>(0xF0 | (code >> 18)));
      out.push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    }
  }
  return out;
}

Result<Page*> load_page(const Document& document, int index) {
  auto* mutable_document = const_cast<Document*>(&document);
  return mutable_document->page(index);
}

}  // namespace

Result<std::string> extract_text(const Document& document, int page_index) {
  auto page = load_page(document, page_index);
  if (!page) return Result<std::string>::failure(page.error());
  PdfiumLock lock(PdfiumGlobal::instance().mutex());
  FPDF_TEXTPAGE text = FPDFText_LoadPage(
      reinterpret_cast<FPDF_PAGE>(page.value()->native_handle()));
  if (!text) {
    return Result<std::string>::failure(docul_error::page,
                                        "text: could not load text page");
  }
  const int count = FPDFText_CountChars(text);
  std::vector<unsigned short> buffer(static_cast<size_t>(count) + 1);
  const int written = count > 0 ? FPDFText_GetText(text, 0, count, buffer.data()) : 0;
  std::string result = utf16_to_utf8(buffer.data(), written > 0 ? written : 0);
  FPDFText_ClosePage(text);
  return Result<std::string>::success(std::move(result));
}

Result<std::vector<TextMatch>> find_text(const Document& document, int page_index,
                                         std::string_view query) {
  if (query.empty()) {
    return Result<std::vector<TextMatch>>::failure(
        docul_error::invalid_argument, "text search query must not be empty");
  }
  auto page = load_page(document, page_index);
  if (!page) return Result<std::vector<TextMatch>>::failure(page.error());
  PdfiumLock lock(PdfiumGlobal::instance().mutex());
  FPDF_TEXTPAGE text = FPDFText_LoadPage(
      reinterpret_cast<FPDF_PAGE>(page.value()->native_handle()));
  if (!text) return Result<std::vector<TextMatch>>::failure(
      docul_error::page, "text: could not load text page");
  const int count = FPDFText_CountChars(text);
  std::vector<unsigned short> buffer(static_cast<size_t>(count) + 1);
  const int written = count > 0 ? FPDFText_GetText(text, 0, count, buffer.data()) : 0;
  const std::string haystack = utf16_to_utf8(buffer.data(), written > 0 ? written : 0);
  std::vector<TextMatch> matches;
  size_t offset = 0;
  while ((offset = haystack.find(query, offset)) != std::string::npos) {
    matches.push_back(TextMatch{static_cast<int>(offset), static_cast<int>(query.size())});
    offset += query.size();
  }
  FPDFText_ClosePage(text);
  return Result<std::vector<TextMatch>>::success(std::move(matches));
}

Result<std::vector<Link>> enumerate_links(const Document& document, int page_index) {
  auto page = load_page(document, page_index);
  if (!page) return Result<std::vector<Link>>::failure(page.error());
  PdfiumLock lock(PdfiumGlobal::instance().mutex());
  FPDF_PAGE native_page = reinterpret_cast<FPDF_PAGE>(page.value()->native_handle());
  FPDF_DOCUMENT native_doc = reinterpret_cast<FPDF_DOCUMENT>(document.impl_->doc);
  std::vector<Link> links;
  int position = 0;
  FPDF_LINK link = nullptr;
  while (FPDFLink_Enumerate(native_page, &position, &link)) {
    FS_RECTF rect{};
    if (!FPDFLink_GetAnnotRect(link, &rect)) continue;
    Link item{rect.left, rect.top, rect.right, rect.bottom, -1, {}};
    if (FPDF_DEST dest = FPDFLink_GetDest(native_doc, link)) {
      item.destination_page = FPDFDest_GetDestPageIndex(native_doc, dest);
    }
    if (FPDF_ACTION action = FPDFLink_GetAction(link);
        action && FPDFAction_GetType(action) == PDFACTION_URI) {
      const unsigned long size = FPDFAction_GetURIPath(native_doc, action, nullptr, 0);
      if (size > 0) {
        std::vector<char> uri(size);
        FPDFAction_GetURIPath(native_doc, action, uri.data(), size);
        item.uri.assign(uri.data());
      }
    }
    links.push_back(std::move(item));
  }
  return Result<std::vector<Link>>::success(std::move(links));
}

namespace {
FPDF_BOOL pause_callback(IFSDK_PAUSE* pause) {
  return (*static_cast<const std::function<bool()>*>(pause->user))() ? 1 : 0;
}
}

Result<RenderedBitmap> render_progressive(
    Document& document, const RenderRequest& request,
    const std::function<bool()>& should_cancel) {
  if (!document.impl_) {
    return Result<RenderedBitmap>::failure(docul_error::invalid_handle,
                                           "progressive render: document is not open");
  }
  if (request.format != PixelFormat::bgra && request.format != PixelFormat::rgba) {
    return Result<RenderedBitmap>::failure(docul_error::invalid_argument,
                                           "progressive render: invalid format");
  }
  auto size = document.page_size_points(request.page_index);
  if (!size) return Result<RenderedBitmap>::failure(size.error());
  float scale = request.scale;
  if (request.use_target_size) {
    if (request.width_px <= 0 && request.height_px <= 0) {
      return Result<RenderedBitmap>::failure(docul_error::invalid_argument,
                                             "progressive render: invalid target size");
    }
    const float page_width = size.value().width;
    const float page_height = size.value().height;
    const bool quarter_turn = (request.rotation % 2) != 0;
    const float rotated_width = quarter_turn ? page_height : page_width;
    const float rotated_height = quarter_turn ? page_width : page_height;
    // A missing target dimension is derived from the page aspect ratio, which
    // matches Document::render() and the RenderRequest contract.
    const float scale_x =
        request.width_px > 0 ? request.width_px / rotated_width
                             : std::numeric_limits<float>::infinity();
    const float scale_y =
        request.height_px > 0 ? request.height_px / rotated_height
                              : std::numeric_limits<float>::infinity();
    scale = std::min(scale_x, scale_y);
  }
  if (!(scale > 0) || !std::isfinite(scale)) {
    return Result<RenderedBitmap>::failure(docul_error::invalid_argument,
                                           "progressive render: invalid scale");
  }
  const bool quarter_turn = (request.rotation % 2) != 0;
  const float output_width = quarter_turn ? size.value().height : size.value().width;
  const float output_height = quarter_turn ? size.value().width : size.value().height;
  const int width = std::clamp(
      static_cast<int>(std::lround(output_width * scale)), 1, 8192);
  const int height = std::clamp(
      static_cast<int>(std::lround(output_height * scale)), 1, 8192);
  PdfiumLock lock(document.impl_->global.mutex());
  auto page = document.impl_->get_page_locked(request.page_index);
  if (!page) return Result<RenderedBitmap>::failure(page.error());
  FPDF_BITMAP bitmap = FPDFBitmap_CreateEx(width, height, FPDFBitmap_BGRA, nullptr, 0);
  if (!bitmap || !FPDFBitmap_FillRect(bitmap, 0, 0, width, height, 0xFFFFFFFF)) {
    if (bitmap) FPDFBitmap_Destroy(bitmap);
    return Result<RenderedBitmap>::failure(docul_error::out_of_memory,
                                           "progressive render: bitmap allocation failed");
  }
  IFSDK_PAUSE pause{1, pause_callback,
                    const_cast<std::function<bool()>*>(&should_cancel)};
  FPDF_PAGE native_page = reinterpret_cast<FPDF_PAGE>(page.value()->native_handle());
  int status = FPDF_RenderPageBitmap_Start(bitmap, native_page, 0, 0, width, height,
                                           ((request.rotation % 4) + 4) % 4,
                                           static_cast<int>(request.flags), &pause);
  while (status == FPDF_RENDER_TOBECONTINUED) {
    if (should_cancel && should_cancel()) {
      FPDF_RenderPage_Close(native_page);
      FPDFBitmap_Destroy(bitmap);
      return Result<RenderedBitmap>::failure(docul_error::render_aborted,
                                             "progressive render cancelled");
    }
    status = FPDF_RenderPage_Continue(native_page, &pause);
  }
  FPDF_RenderPage_Close(native_page);
  if (status != FPDF_RENDER_DONE) {
    FPDFBitmap_Destroy(bitmap);
    return Result<RenderedBitmap>::failure(docul_error::render_aborted,
                                           "progressive render failed");
  }
  auto payload = BitmapPayload::from_pdfium_owned(bitmap);
  if (!payload) return Result<RenderedBitmap>::failure(docul_error::out_of_memory,
                                                        "progressive render failed");
  RenderedBitmap result(std::move(payload), ThumbnailSource::rendered);
  if (request.format == PixelFormat::rgba) return result.to_rgba();
  return Result<RenderedBitmap>::success(std::move(result));
}

}  // namespace docul
