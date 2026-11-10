// render_bench.cpp — first rendering numbers (implementation-plan Phase 2).
//
// Reports median/p95 render time for a 595x842 pt text page at 2x and for
// thumbnails. Build in Release for representative numbers:
//
//   cmake --build build/release --target docul_render_bench
//   ./build/release/tests/docul_render_bench
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

#include "docul/document.hpp"

namespace {

using Clock = std::chrono::steady_clock;

double milliseconds(Clock::duration duration) {
  return std::chrono::duration<double, std::milli>(duration).count();
}

struct Stats {
  double median_ms = 0.0;
  double p95_ms = 0.0;
  double mean_ms = 0.0;
  double min_ms = 0.0;
};

Stats summarize(std::vector<double> samples) {
  Stats stats;
  if (samples.empty()) {
    return stats;
  }
  std::sort(samples.begin(), samples.end());
  stats.median_ms = samples[samples.size() / 2];
  stats.p95_ms = samples[static_cast<size_t>(
      static_cast<double>(samples.size() - 1) * 0.95)];
  stats.min_ms = samples.front();
  double sum = 0.0;
  for (double sample : samples) {
    sum += sample;
  }
  stats.mean_ms = sum / static_cast<double>(samples.size());
  return stats;
}

void print(const char* label, const Stats& stats) {
  std::printf(
      "{\"case\":\"%s\",\"median_ms\":%.3f,\"p95_ms\":%.3f,\"mean_ms\":%.3f,"
      "\"min_ms\":%.3f}\n",
      label, stats.median_ms, stats.p95_ms, stats.mean_ms, stats.min_ms);
}

}  // namespace

int main(int argc, char** argv) {
  const std::string fixture =
      argc > 1 ? argv[1] : std::string(DOCUL_TEST_FIXTURES_DIR) + "/hello.pdf";

  auto opened = docul::Document::open_file(fixture);
  if (!opened.ok()) {
    std::fprintf(stderr, "failed to open %s: %s\n", fixture.c_str(),
                 opened.error().message().c_str());
    return 1;
  }
  docul::Document document = opened.take();
  if (document.page_count() <= 0) {
    std::fprintf(stderr, "%s has no pages\n", fixture.c_str());
    return 1;
  }

  constexpr int kWarmup = 5;
  constexpr int kIterations = 50;

  const auto render_2x = [&] {
    auto request = docul::RenderRequest::for_scale(0, 2.0f);
    request.no_cache = true;
    auto rendered = document.render(request);
    if (!rendered.ok()) {
      std::fprintf(stderr, "render failed: %s\n",
                   rendered.error().message().c_str());
    }
    return rendered.ok();
  };
  for (int i = 0; i < kWarmup; ++i) {
    render_2x();
  }
  std::vector<double> render_samples;
  render_samples.reserve(kIterations);
  for (int i = 0; i < kIterations; ++i) {
    const auto start = Clock::now();
    if (!render_2x()) {
      return 1;
    }
    render_samples.push_back(milliseconds(Clock::now() - start));
  }
  print("render_2x", summarize(std::move(render_samples)));

  for (int i = 0; i < kWarmup; ++i) {
    (void)document.render_thumbnail(0);
  }
  std::vector<double> thumbnail_samples;
  thumbnail_samples.reserve(kIterations);
  for (int i = 0; i < kIterations; ++i) {
    const auto start = Clock::now();
    auto thumbnail = document.render_thumbnail(0);
    if (!thumbnail.ok()) {
      std::fprintf(stderr, "thumbnail failed: %s\n",
                   thumbnail.error().message().c_str());
      return 1;
    }
    thumbnail_samples.push_back(milliseconds(Clock::now() - start));
  }
  print("thumbnail_256", summarize(std::move(thumbnail_samples)));

  return 0;
}
