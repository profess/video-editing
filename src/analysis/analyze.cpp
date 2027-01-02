#include "analysis/analyze.hpp"

#include <algorithm>
#include <chrono>
#include <exception>
#include <future>
#include <iterator>
#include <mutex>
#include <utility>

#include "analysis/beats.hpp"
#include "analysis/captions.hpp"
#include "analysis/faces.hpp"
#include "analysis/loudness.hpp"
#include "analysis/motion.hpp"
#include "analysis/shots.hpp"
#include "analysis/silences.hpp"
#include "document/timeline.hpp"

namespace editor {
namespace {

/// Captions arrive one by one; saving each would write the whole index every time.
constexpr std::chrono::seconds kCaptionsSavedEvery{10};

template <class Data>
Layer<Data> skipped(int version, const char* reason) {
  return {.status = LayerStatus::skipped, .error = reason, .version = version};
}

/// One run of `analyze`. The two lanes share the layers and the callbacks.
class Analysis {
 public:
  Analysis(const std::filesystem::path& path, const MediaFacts& facts, const Analyzers& analyzers,
           FootageLayers known)
      : path_(path), facts_(facts), analyzers_(analyzers), layers_(std::move(known)) {}

  FootageLayers run() {
    throw_if_stopped(analyzers_.stop);
    if (facts_.is_still) return describe_still();
    if (facts_.has_audio) {
      if (!layers_.silences.ready()) make_silences();
    } else {
      layers_.silences = skipped<SilencesData>(kSilencesVersion, "no audio");
      layers_.transcript = skipped<TranscriptData>(kTranscriptVersion, "no audio");
      layers_.loudness = skipped<LoudnessData>(kLoudnessVersion, "no audio");
      layers_.beats = skipped<BeatsData>(kBeatsVersion, "no audio");
    }
    // The transcript needs the graphics chip, shots the processor and captions the network.
    std::future<void> speech;  // waits for its thread when it is destroyed
    if (facts_.has_audio && analyzers_.transcriber && !layers_.transcript.ready()) {
      speech = std::async(std::launch::async, [this] {
        if (analyzers_.on_thread) analyzers_.on_thread();
        make_transcript();
      });
    }
    if (facts_.has_audio) {
      measure(LayerName::loudness, layers_.loudness, kLoudnessVersion,
              [&](const auto& on_position) {
                return measure_loudness(path_, on_position, analyzers_.stop);
              });
    }
    if (facts_.has_video) {
      {
        const std::scoped_lock lock(mutex_);
        layers_.beats = skipped<BeatsData>(kBeatsVersion, "not a music file");
      }
      make_shots();
      measure(LayerName::motion, layers_.motion, kMotionVersion, [&](const auto& on_position) {
        return measure_motion(path_, on_position, analyzers_.stop);
      });
      if (analyzers_.faces) make_faces();
      make_captions();
    } else {
      measure(LayerName::beats, layers_.beats, kBeatsVersion, [&](const auto& on_position) {
        return detect_beats(path_, facts_.duration_ms, on_position, analyzers_.stop);
      });
      const std::scoped_lock lock(mutex_);
      layers_.shots = skipped<ShotsData>(kShotsVersion, "no video");
      layers_.captions = skipped<CaptionsData>(kCaptionsVersion, "no video");
      layers_.motion = skipped<MotionData>(kMotionVersion, "no video");
      layers_.faces = skipped<FacesData>(kFacesVersion, "no video");
    }
    if (speech.valid()) speech.get();
    return std::move(layers_);
  }

 private:
  /// A still is one shot that covers every clip of it, and has nothing else but its description.
  FootageLayers describe_still() {
    layers_.silences = skipped<SilencesData>(kSilencesVersion, "no audio");
    layers_.transcript = skipped<TranscriptData>(kTranscriptVersion, "no audio");
    layers_.loudness = skipped<LoudnessData>(kLoudnessVersion, "no audio");
    layers_.beats = skipped<BeatsData>(kBeatsVersion, "no audio");
    layers_.motion = skipped<MotionData>(kMotionVersion, "a picture");
    layers_.faces = skipped<FacesData>(kFacesVersion, "a picture");
    if (!layers_.shots.ready()) {
      layers_.shots = {
          .status = LayerStatus::ready,
          .data =
              ShotsData{
                  .items = {{.start_ms = -kStillReachMs, .end_ms = kStillReachMs, .caption = {}}}},
          .version = kShotsVersion};
      layers_.captions = {};
    }
    make_captions();
    return std::move(layers_);
  }

  /// Changes a layer and reports the change.
  template <class Data, class Change>
  void change(Layer<Data>& layer, const Change& how) {
    const std::scoped_lock lock(mutex_);
    how(layer);
    if (analyzers_.on_change) analyzers_.on_change(layers_);
  }

  void progress(LayerName layer, double share) {
    const std::scoped_lock lock(mutex_);
    if (analyzers_.on_progress) analyzers_.on_progress(layer, std::clamp(share, 0.0, 1.0));
  }

  /// `work` fills the layer in. If it throws, the layer keeps what it has.
  template <class Data, class Work>
  void make(LayerName name, Layer<Data>& layer, int version, const Work& work) {
    throw_if_stopped(analyzers_.stop);
    progress(name, 0);
    try {
      work();
      change(layer, [&](auto& l) {
        l = {.status = LayerStatus::ready, .data = std::move(l.data), .version = version};
      });
    } catch (const Stopped&) {
      throw;
    } catch (const std::exception& error) {
      change(layer, [&](auto& l) {
        l.status = LayerStatus::failed;
        l.error = error.what();
        l.version = version;
      });
    }
    progress(name, 1);
  }

  void make_silences() {
    make(LayerName::silences, layers_.silences, kSilencesVersion, [&] {
      layers_.silences.data = detect_silences(path_, facts_.duration_ms, analyzers_.stop);
    });
  }

  void make_transcript() {
    Layer<TranscriptData>& layer = layers_.transcript;
    make(LayerName::transcript, layer, kTranscriptVersion, [&] {
      TranscribeOptions options{.stop = analyzers_.stop};
      TranscriptData so_far;
      if (layer.data && layer.covered_ms && layer.version == kTranscriptVersion) {
        so_far = *layer.data;
        options.from_ms = *layer.covered_ms;
      }
      if (!so_far.language.empty()) options.language = so_far.language;
      options.on_heard = [&](const std::string& text) {
        const std::scoped_lock lock(mutex_);
        if (analyzers_.on_heard) analyzers_.on_heard(text);
      };
      std::string guessed = "en";
      const auto on_part = [&](TranscribedPart part) {
        if (part.language) guessed = *part.language;
        if (part.language_is_certain && so_far.language.empty()) so_far.language = guessed;
        TranscriptData fresh{.language = guessed, .sentences = std::move(part.sentences)};
        if (const auto* silences = layers_.silences.ready()) correct_word_starts(fresh, *silences);
        std::ranges::move(fresh.sentences, std::back_inserter(so_far.sentences));
        change(layer, [&](auto& l) {
          l = {.status = LayerStatus::running,
               .data = so_far,
               .version = kTranscriptVersion,
               .covered_ms = part.covered_ms};
        });
        progress(LayerName::transcript,
                 static_cast<double>(part.covered_ms) / static_cast<double>(facts_.duration_ms));
      };
      if (options.from_ms < facts_.duration_ms) {
        analyzers_.transcriber->transcribe(path_, facts_.duration_ms, on_part, options);
      }
      if (so_far.language.empty()) so_far.language = guessed;
      const std::scoped_lock lock(mutex_);
      layer.data = std::move(so_far);
    });
  }

  /// A layer that is made in one go. `work` gets a function to report the time it has read.
  template <class Data, class Work>
  void measure(LayerName name, std::optional<Layer<Data>>& layer, int version, const Work& work) {
    if (ready(layer)) return;
    {
      const std::scoped_lock lock(mutex_);
      layer.emplace();
    }
    make(name, *layer, version, [&] {
      Data data = work([&](Ms at) {
        progress(name, static_cast<double>(at) / static_cast<double>(facts_.duration_ms));
      });
      const std::scoped_lock lock(mutex_);
      layer->data = std::move(data);
    });
  }

  void make_shots() {
    if (layers_.shots.ready()) return;
    make(LayerName::shots, layers_.shots, kShotsVersion, [&] {
      cuts_ = detect_cuts(
          path_, facts_.duration_ms, [&](double share) { progress(LayerName::shots, share); },
          analyzers_.stop);
      ShotsData shots = build_shots(*cuts_, facts_.duration_ms);
      const std::scoped_lock lock(mutex_);
      layers_.shots.data = std::move(shots);
      layers_.captions = {};  // they belong to the shots
    });
  }

  /// The layer `shots` can't say where the cuts are: it also splits long shots and joins short
  /// ones.
  std::vector<Ms> find_cuts() {
    if (cuts_) return *cuts_;
    try {
      return detect_cuts(path_, facts_.duration_ms, nullptr, analyzers_.stop);
    } catch (const Stopped&) {
      throw;
    } catch (const std::exception&) {
      return {};  // faces are worth having all the same
    }
  }

  void make_faces() {
    measure(LayerName::faces, layers_.faces, kFacesVersion, [&](const auto& on_position) {
      return find_faces(path_, facts_.duration_ms, find_cuts(), on_position, analyzers_.stop);
    });
  }

  void make_captions() {
    const ShotsData* shots = layers_.shots.ready();
    if (!shots) {
      change(layers_.captions,
             [&](auto& l) { l = skipped<CaptionsData>(kCaptionsVersion, "shots not available"); });
    } else if (analyzers_.vision && (!layers_.captions.ready() || was_cut_off(layers_.captions))) {
      make_captions(*shots);
    }
  }

  void make_captions(const ShotsData& shots) {
    Layer<CaptionsData>& layer = layers_.captions;
    using Clock = std::chrono::steady_clock;
    Clock::time_point saved = Clock::now();
    const auto on_some = [&](const CaptionsData& so_far) {
      const std::scoped_lock lock(mutex_);
      layer = {.status = LayerStatus::running, .data = so_far, .version = kCaptionsVersion};
      if (analyzers_.on_progress) {
        const auto described = std::ranges::count_if(
            so_far.captions, [](const auto& caption) { return caption.has_value(); });
        analyzers_.on_progress(
            LayerName::captions,
            static_cast<double>(described) / static_cast<double>(so_far.captions.size()));
      }
      if (!analyzers_.on_change || Clock::now() - saved < kCaptionsSavedEvery) return;
      analyzers_.on_change(layers_);
      saved = Clock::now();
    };
    try {
      make(LayerName::captions, layer, kCaptionsVersion, [&] {
        CaptionsData known = layer.data.value_or(CaptionsData{});
        CaptionsData all = caption_shots(path_, shots, std::move(known), *analyzers_.vision,
                                         {.is_still = facts_.is_still,
                                          .on_some = on_some,
                                          .on_thread = analyzers_.on_thread,
                                          .stop = analyzers_.stop});
        const std::scoped_lock lock(mutex_);
        layer.data = std::move(all);
      });
    } catch (const Stopped&) {
      change(layer, [](auto&) {});  // what came since the last time
      throw;
    }
  }

  const std::filesystem::path& path_;
  const MediaFacts& facts_;
  const Analyzers& analyzers_;
  std::mutex mutex_;  // for `layers_` once there are two lanes, and for the callbacks
  FootageLayers layers_;
  /// Those of this run, if it looked for them.
  std::optional<std::vector<Ms>> cuts_;
};

}  // namespace

FootageLayers analyze(const std::filesystem::path& path, const MediaFacts& facts,
                      const Analyzers& analyzers, FootageLayers known) {
  return Analysis(path, facts, analyzers, std::move(known)).run();
}

bool has_work(const FootageLayers& layers, bool with_transcriber, bool with_vision,
              bool with_faces) {
  return layers.silences.is_pending() || layers.shots.is_pending() || is_pending(layers.loudness) ||
         is_pending(layers.motion) || is_pending(layers.beats) ||
         (with_faces && is_pending(layers.faces)) ||
         (with_transcriber && layers.transcript.is_pending()) ||
         (with_vision && (layers.captions.is_pending() || was_cut_off(layers.captions)));
}

}  // namespace editor
