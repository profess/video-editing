// Captions layer: one sentence per shot, from a vision model shown four frames of it.
#pragma once

#include <filesystem>
#include <string>

#include "agent/llm.hpp"
#include "agent/stop.hpp"
#include "footage/footage.hpp"

namespace editor {

inline constexpr int kCaptionsVersion = 1;

/// Captions the first 200 shots, four at a time. A shot that fails gets no caption. Throws
/// std::runtime_error if none could be captioned.
CaptionsData caption_shots(const std::filesystem::path& path, const ShotsData& shots,
                           LlmClient& vision, const StopFlag* stop = nullptr);

/// The model's text as one line of at most 300 characters without quotes around it; null if empty.
std::optional<std::string> clean_caption(const std::string& text);

}  // namespace editor
