#include "analysis/analyze.hpp"

#include <exception>

#include "analysis/captions.hpp"
#include "analysis/shots.hpp"
#include "analysis/silences.hpp"

namespace editor {
namespace {

template <class Data, class Make>
Layer<Data> make_layer(int version, const Make& make) {
  try {
    return {.status = LayerStatus::ready, .data = make(), .version = version};
  } catch (const std::exception& error) {
    return {.status = LayerStatus::failed, .error = error.what(), .version = version};
  }
}

template <class Data>
Layer<Data> skipped(int version, const char* reason) {
  return {.status = LayerStatus::skipped, .error = reason, .version = version};
}

}  // namespace

FootageLayers analyze(const std::filesystem::path& path, const MediaFacts& facts,
                      const Analyzers& analyzers) {
  FootageLayers layers;
  if (!facts.has_audio) {
    layers.silences = skipped<SilencesData>(kSilencesVersion, "no audio");
    layers.transcript = skipped<TranscriptData>(kTranscriptVersion, "no audio");
  } else {
    layers.silences = make_layer<SilencesData>(
        kSilencesVersion, [&] { return detect_silences(path, facts.duration_ms); });
    if (analyzers.transcriber) {
      layers.transcript = make_layer<TranscriptData>(
          kTranscriptVersion, [&] { return analyzers.transcriber->transcribe(path); });
    }
  }
  if (!facts.has_video) {
    layers.shots = skipped<ShotsData>(kShotsVersion, "no video");
    layers.captions = skipped<CaptionsData>(kCaptionsVersion, "no video");
    return layers;
  }
  layers.shots =
      make_layer<ShotsData>(kShotsVersion, [&] { return detect_shots(path, facts.duration_ms); });
  if (const ShotsData* shots = layers.shots.ready(); !shots) {
    layers.captions = skipped<CaptionsData>(kCaptionsVersion, "shots not available");
  } else if (analyzers.vision) {
    layers.captions = make_layer<CaptionsData>(
        kCaptionsVersion, [&] { return caption_shots(path, *shots, *analyzers.vision); });
  }
  return layers;
}

}  // namespace editor
