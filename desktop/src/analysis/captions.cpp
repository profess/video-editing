#include "analysis/captions.hpp"

#include <algorithm>
#include <atomic>
#include <future>
#include <mutex>
#include <vector>

#include "document/text.hpp"
#include "media/frames.hpp"

namespace editor {
namespace {

constexpr std::size_t kMaxShots = 200;
constexpr std::size_t kAtOnce = 4;
constexpr Ms kFramesPerShot = 4;
constexpr std::size_t kMaxCaptionCharacters = 300;

/// The question with frames from 1/8, 3/8, 5/8 and 7/8 of the shot.
Message question(const std::filesystem::path& path, const Shot& shot) {
  std::vector<rfl::Generic> parts = {
      text_part("These are 4 frames in time order from one shot of a video. In one sentence of at "
                "most 25 words, describe what is visible and what happens. No preamble.")};
  const Ms length = shot.end_ms - shot.start_ms;
  for (Ms k = 0; k < kFramesPerShot; ++k) {
    const Ms at = shot.start_ms + length * (2 * k + 1) / (2 * kFramesPerShot);
    parts.push_back(image_part(grab_frame(path, at)));
  }
  return parts_message(std::move(parts));
}

std::u32string_view trim(std::u32string_view text, bool (*drop)(char32_t)) {
  while (!text.empty() && drop(text.front())) text.remove_prefix(1);
  while (!text.empty() && drop(text.back())) text.remove_suffix(1);
  return text;
}

}  // namespace

std::optional<std::string> clean_caption(const std::string& text) {
  std::u32string line;
  for (const char32_t c : decode_utf8(text)) {
    if (!is_space(c)) {
      line += c;
    } else if (!line.ends_with(U' ')) {
      line += U' ';
    }
  }
  const auto is_quote = [](char32_t c) {
    return c == U'"' || c == U'\'' || c == U'“' || c == U'”';
  };
  const auto caption =
      trim(trim(trim(line, is_space), is_quote), is_space).substr(0, kMaxCaptionCharacters);
  if (caption.empty()) return std::nullopt;
  return encode_utf8(caption);
}

CaptionsData caption_shots(const std::filesystem::path& path, const ShotsData& shots,
                           LlmClient& vision, const StopFlag* stop) {
  CaptionsData data;
  data.captions.resize(shots.items.size());
  const std::size_t count = std::min(shots.items.size(), kMaxShots);
  std::atomic<std::size_t> next = 0;
  std::mutex mutex;
  std::string first_error;
  const auto work = [&] {
    for (std::size_t i = next++; i < count && !is_stopped(stop); i = next++) {
      try {
        const LlmResponse reply =
            vision.complete({question(path, shots.items[i])}, {}, Deadline::max());
        data.captions[i] = clean_caption(reply.content.value_or(""));
      } catch (const std::runtime_error& error) {  // FrameUnavailable or LlmError
        const std::scoped_lock lock(mutex);
        if (first_error.empty()) first_error = error.what();
      }
    }
  };
  std::vector<std::future<void>> workers;
  workers.reserve(kAtOnce);
  for (std::size_t i = 0; i < std::min(count, kAtOnce); ++i) {
    workers.push_back(std::async(std::launch::async, work));
  }
  for (auto& worker : workers) worker.get();
  throw_if_stopped(stop);

  if (count > 0 &&
      std::ranges::none_of(data.captions, [](const auto& text) { return text.has_value(); })) {
    throw std::runtime_error(
        "no shot could be captioned: " +
        (first_error.empty() ? "the model returned no captions" : first_error));
  }
  return data;
}

}  // namespace editor
