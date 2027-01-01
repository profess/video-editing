// Captions layer: one sentence per shot, from a vision model shown four frames of it.
#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "footage/footage.hpp"
#include "model/llm.hpp"
#include "model/stop.hpp"

namespace editor {

inline constexpr int kCaptionsVersion = 2;

/// Version 1 described only the first 200 shots but was called ready.
bool was_cut_off(const Layer<CaptionsData>& captions);

struct ShotCaptionOptions {
  /// The file is a picture: its one shot is described from one frame.
  bool is_still = false;
  /// Gets all captions so far after each new one. Never called by two threads at once.
  std::function<void(const CaptionsData&)> on_some = nullptr;
  /// Called on each thread that is started, before it works.
  std::function<void()> on_thread = nullptr;
  const StopFlag* stop = nullptr;
};

/// Describes the shots that `so_far` has nothing for, four at a time, spread over the file first.
/// A shot that fails stays null. Throws Stopped, and std::runtime_error if the model stops
/// answering; what `on_some` got stays valid.
CaptionsData caption_shots(const std::filesystem::path& path, const ShotsData& shots,
                           CaptionsData so_far, LlmClient& vision,
                           const ShotCaptionOptions& options = {});

/// 0 to count - 1, so that every beginning of it is spread evenly: 0, 4, 2, 6, 1, 5, 3, 7.
std::vector<std::size_t> spread_order(std::size_t count);

/// The model's text as one line of at most 300 characters without quotes around it; null if empty.
std::optional<std::string> clean_caption(const std::string& text);

}  // namespace editor
