#include "analysis/captions.hpp"

#include <algorithm>
#include <bit>
#include <chrono>
#include <future>
#include <mutex>
#include <vector>

#include "document/text.hpp"
#include "media/frames.hpp"

namespace editor {
namespace {

constexpr std::size_t kOldMaxShots = 200;  // in version 1
/// Failed requests in a row after which the model counts as gone.
constexpr int kGiveUpAfter = 8;
constexpr std::size_t kAtOnce = 4;
/// For one shot. Without it a lost answer would stop a worker for good.
constexpr std::chrono::seconds kAnswerTime{90};
constexpr Ms kFramesPerShot = 4;
constexpr std::size_t kMaxCaptionCharacters = 300;

/// For the one picture of a still.
Message question_about_still(const std::filesystem::path& path) {
  return parts_message(
      {text_part("This is a picture. In one sentence of at most 25 words, describe what is "
                 "visible. No preamble."),
       image_part(grab_frame(path, 0))});
}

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

bool was_cut_off(const Layer<CaptionsData>& captions) {
  const CaptionsData* data = captions.ready();
  return data && captions.version == 1 && data->captions.size() > kOldMaxShots;
}

std::vector<std::size_t> spread_order(std::size_t count) {
  std::vector<std::size_t> order;
  order.reserve(count);
  const std::size_t places = std::bit_ceil(count);
  for (std::size_t i = 0; count > 0 && i < places; ++i) {
    std::size_t mirrored = 0;  // the bits of i in reverse
    for (std::size_t bit = 1; bit < places; bit <<= 1U) {
      mirrored = mirrored << 1U | static_cast<std::size_t>((i & bit) != 0);
    }
    if (mirrored < count) order.push_back(mirrored);
  }
  return order;
}

CaptionsData caption_shots(const std::filesystem::path& path, const ShotsData& shots,
                           CaptionsData so_far, LlmClient& vision,
                           const ShotCaptionOptions& options) {
  so_far.captions.resize(shots.items.size());
  std::vector<std::size_t> order = spread_order(shots.items.size());
  std::erase_if(order, [&](std::size_t shot) { return so_far.captions[shot].has_value(); });

  std::mutex mutex;  // for all below
  std::size_t next = 0;
  int failed_in_a_row = 0;
  bool answered = false;
  std::string model_error;
  std::string file_error;
  const auto take = [&]() -> std::optional<std::size_t> {
    const std::scoped_lock lock(mutex);
    if (next == order.size() || failed_in_a_row >= kGiveUpAfter || is_stopped(options.stop)) {
      return std::nullopt;
    }
    return order[next++];
  };
  const auto model_failed = [&](const std::string& why) {
    ++failed_in_a_row;
    if (model_error.empty()) model_error = why;
  };
  const auto work = [&] {
    if (options.on_thread) options.on_thread();
    while (const auto shot = take()) {
      try {
        const Message asked =
            options.is_still ? question_about_still(path) : question(path, shots.items[*shot]);
        const LlmResponse reply =
            vision.complete({asked}, {}, std::chrono::steady_clock::now() + kAnswerTime, {});
        auto caption = clean_caption(reply.content.value_or(""));
        const std::scoped_lock lock(mutex);
        if (!caption) {
          model_failed("the model returned no captions");
          continue;
        }
        answered = true;
        failed_in_a_row = 0;
        so_far.captions[*shot] = std::move(caption);
        if (options.on_some) options.on_some(so_far);
      } catch (const FrameUnavailable& error) {  // says nothing about the model
        const std::scoped_lock lock(mutex);
        if (file_error.empty()) file_error = error.what();
      } catch (const std::runtime_error& error) {  // LlmError
        const std::scoped_lock lock(mutex);
        model_failed(error.what());
      }
    }
  };
  std::vector<std::future<void>> workers;
  workers.reserve(kAtOnce);
  for (std::size_t i = 0; i < std::min(order.size(), kAtOnce); ++i) {
    workers.push_back(std::async(std::launch::async, work));
  }
  for (auto& worker : workers) worker.get();
  throw_if_stopped(options.stop);

  const bool described =
      std::ranges::any_of(so_far.captions, [](const auto& caption) { return caption.has_value(); });
  if (!described && !shots.items.empty()) {
    throw std::runtime_error("no shot could be captioned: " +
                             (model_error.empty() ? file_error : model_error));
  }
  const bool gone = failed_in_a_row >= kGiveUpAfter || (!answered && !model_error.empty());
  if (gone) throw std::runtime_error("the model stopped answering: " + model_error);
  return so_far;
}

}  // namespace editor
