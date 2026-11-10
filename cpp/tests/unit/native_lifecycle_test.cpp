#include <gtest/gtest.h>

#include <atomic>
#include <string>
#include <thread>
#include <vector>

#include "docul/document.hpp"

namespace docul {
namespace {

TEST(NativeLifecycleTest, ConcurrentRendersCompleteBeforeDocumentClose) {
  auto opened = Document::open_file(
      std::string(DOCUL_TEST_FIXTURES_DIR) + "/multipage.pdf");
  ASSERT_TRUE(opened.ok()) << opened.error().message();
  Document document = opened.take();

  std::atomic<int> failures{0};
  std::vector<std::thread> workers;
  for (int worker = 0; worker < 4; ++worker) {
    workers.emplace_back([&document, &failures, worker] {
      for (int iteration = 0; iteration < 10; ++iteration) {
        RenderRequest request = RenderRequest::for_scale(
            (worker + iteration) % 10, 0.5f);
        request.no_cache = true;
        auto rendered = document.render(request);
        if (!rendered.ok() || !rendered.value().valid()) {
          failures.fetch_add(1, std::memory_order_relaxed);
        }
      }
    });
  }
  for (auto& worker : workers) worker.join();

  EXPECT_EQ(failures.load(std::memory_order_relaxed), 0);
}

}  // namespace
}  // namespace docul
