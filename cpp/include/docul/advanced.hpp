#ifndef DOCUL_ADVANCED_HPP_
#define DOCUL_ADVANCED_HPP_

#include <string>
#include <string_view>
#include <functional>
#include <vector>

#include "docul/error.hpp"
#include "docul/render.hpp"

namespace docul {

struct TextMatch {
  int index = -1;
  int count = 0;
};

struct Link {
  float left = 0;
  float top = 0;
  float right = 0;
  float bottom = 0;
  int destination_page = -1;
  std::string uri;
};

class Document;

Result<std::string> extract_text(const Document& document, int page_index);
Result<std::vector<TextMatch>> find_text(const Document& document, int page_index,
                                         std::string_view query);
Result<std::vector<Link>> enumerate_links(const Document& document, int page_index);
Result<RenderedBitmap> render_progressive(
    Document& document, const RenderRequest& request,
    const std::function<bool()>& should_cancel);

}  // namespace docul

#endif
