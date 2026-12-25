#include "analysis/analyze.hpp"

#include <exception>
#include <utility>

#include "analysis/captions.hpp"
#include "analysis/shots.hpp"
#include "analysis/silences.hpp"

namespace editor {
namespace {

template <class Data, class Make>
Layer<Data> make_layer(int version, const Make& make) {
  try {
    return {.status = LayerStatus::ready, .data = make(), .version = version};
  } catch (const Stopped&) {
    throw;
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
                      const Analyzers& analyzers, FootageLayers known) {
  FootageLayers layers = std::move(known);
  const auto begin = [&](LayerName name) {
    throw_if_stopped(analyzers.stop);
    if (analyzers.on_layer) analyzers.on_layer(name, layers);
  };
  if (!facts.has_audio) {
    layers.silences = skipped<SilencesData>(kSilencesVersion, "no audio");
    layers.transcript = skipped<TranscriptData>(kTranscriptVersion, "no audio");
  } else {
    if (!layers.silences.ready()) {
      begin(LayerName::silences);
      layers.silences = make_layer<SilencesData>(kSilencesVersion, [&] {
        return detect_silences(path, facts.duration_ms, analyzers.stop);
      });
    }
    if (analyzers.transcriber && !layers.transcript.ready()) {
      begin(LayerName::transcript);
      layers.transcript = make_layer<TranscriptData>(kTranscriptVersion, [&] {
        TranscriptData transcript = analyzers.transcriber->transcribe(path, analyzers.stop);
        if (const auto* silences = layers.silences.ready()) {
          correct_word_starts(transcript, *silences);
        }
        return transcript;
      });
    }
  }
  if (!facts.has_video) {
    layers.shots = skipped<ShotsData>(kShotsVersion, "no video");
    layers.captions = skipped<CaptionsData>(kCaptionsVersion, "no video");
    return layers;
  }
  if (!layers.shots.ready()) {
    begin(LayerName::shots);
    layers.shots = make_layer<ShotsData>(
        kShotsVersion, [&] { return detect_shots(path, facts.duration_ms, analyzers.stop); });
    layers.captions = {};  // they belong to the shots
  }
  if (const ShotsData* shots = layers.shots.ready(); !shots) {
    layers.captions = skipped<CaptionsData>(kCaptionsVersion, "shots not available");
  } else if (analyzers.vision && !layers.captions.ready()) {
    begin(LayerName::captions);
    layers.captions = make_layer<CaptionsData>(kCaptionsVersion, [&] {
      return caption_shots(path, *shots, *analyzers.vision, analyzers.stop);
    });
  }
  return layers;
}

bool has_work(const FootageLayers& layers, bool with_transcriber, bool with_vision) {
  return layers.silences.is_pending() || layers.shots.is_pending() ||
         (with_transcriber && layers.transcript.is_pending()) ||
         (with_vision && layers.captions.is_pending());
}

}  // namespace editor
