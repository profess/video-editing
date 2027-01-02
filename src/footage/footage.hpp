// The footage index: what is in each asset (silences, speech, shots), and its timeline view.
//
// The index stores positions inside the file (source ms). `map_to_timeline` converts them to
// timeline ms for the current document, so the agent never has to convert between the two.
// The data began as the web app's.
#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "document/document.hpp"

namespace editor {

struct Silence {
  Ms start_ms = 0;
  Ms end_ms = 0;
};

struct Word {
  Ms start_ms = 0;
  Ms end_ms = 0;
  /// As the recognizer wrote it, with leading space and punctuation.
  std::string text;
};

/// One recognizer segment: roughly a sentence or phrase.
struct Sentence {
  Ms start_ms = 0;
  Ms end_ms = 0;
  std::string text;
  std::vector<Word> words;
};

/// A sentence on the timeline.
struct TimelineSentence : Sentence {
  /// Whether its language puts spaces between words. One track can hold files in several.
  bool spaced = true;
};

struct Shot {
  Ms start_ms = 0;
  Ms end_ms = 0;
  std::optional<std::string> caption;
};

// The data of each layer. Field names are the web app's stored JSON.
struct SilencesData {
  std::vector<Silence> items;
};
struct TranscriptData {
  std::string language;
  std::vector<Sentence> sentences;
};
/// Contiguous shots covering the whole asset.
struct ShotsData {
  std::vector<Shot> items;
};
/// One caption per shot, in shot order; null where there is none (yet).
struct CaptionsData {
  std::vector<std::optional<std::string>> captions;
};

/// One value per 100 ms: window i covers [i * 100, (i + 1) * 100).
struct LoudnessData {
  /// Tenths of LUFS, at least -700.
  int whole_db10 = -700;
  std::vector<int> windows;
};
/// How much the picture differs from the one 100 ms before, 0 to 10000.
struct MotionData {
  std::vector<int> windows;
};
struct Beat {
  Ms at_ms = 0;
  /// 0 to 100, in percent of the file's strongest.
  int strength = 0;
};
/// Only of files without video.
struct BeatsData {
  int bpm = 0;
  std::vector<Beat> beats;
};
inline constexpr Ms kWindowMs = 100;

/// Where a face is, in thousandths of the file's upright picture; x and y are the middle.
struct FaceBox {
  Ms at_ms = 0;
  int x = 0;
  int y = 0;
  int width = 0;
  int height = 0;
};
/// One person as long as they stay in view. Nobody is recognised again later.
struct Face {
  int id = 0;
  std::vector<FaceBox> boxes;  // in order of time, `kFaceStepMs` apart or more
};
struct FacesData {
  std::vector<Face> faces;
  /// Where the picture really changes, as the analyzer found it. Not the borders of `ShotsData`.
  std::vector<Ms> cuts;
};
inline constexpr Ms kFaceStepMs = 200;

enum class LayerStatus { pending, running, ready, failed, skipped };

template <class Data>
struct Layer {
  LayerStatus status = LayerStatus::pending;
  std::optional<Data> data;
  /// Why it failed or was skipped, for the user.
  std::optional<std::string> error;
  /// Version of the analyzer that made the data.
  std::optional<int> version;
  /// How far the data of an unfinished transcript goes, from the file's start.
  std::optional<Ms> covered_ms;

  /// The data, if the layer is complete.
  const Data* ready() const { return status == LayerStatus::ready && data ? &*data : nullptr; }
  /// The data there is, complete or not.
  const Data* available() const { return data ? &*data : nullptr; }
  /// Still to be made or finished. Failed and skipped are final. `running` in a project file means
  /// begun and not finished.
  bool is_pending() const {
    return status == LayerStatus::pending || status == LayerStatus::running;
  }
};

/// One asset's index.
struct FootageLayers {
  Layer<SilencesData> silences;
  Layer<TranscriptData> transcript;
  Layer<ShotsData> shots;
  Layer<CaptionsData> captions;
  // Added later (plan 10). Optional, or the index of an older project could not be read. Absent
  // means that nobody has tried yet.
  std::optional<Layer<LoudnessData>> loudness;
  std::optional<Layer<MotionData>> motion;
  std::optional<Layer<BeatsData>> beats;
  std::optional<Layer<FacesData>> faces;  // plan 28
};

template <class Data>
const Data* ready(const std::optional<Layer<Data>>& layer) {
  return layer ? layer->ready() : nullptr;
}
template <class Data>
bool is_pending(const std::optional<Layer<Data>>& layer) {
  return !layer || layer->is_pending();
}

struct FootageIndex {
  std::string filename;
  FootageLayers layers;
  /// The user doesn't want faces to be looked for. Those found before can still be used.
  bool faces_off = false;
};

/// Indexes by asset id.
using FootageIndexes = std::map<std::string, FootageIndex>;

/// The index of every clip on one track, in timeline ms and timeline order.
struct TimelineFootage {
  /// A layer that covers only a part of its file.
  struct Partly {
    std::string file;
    std::string layer;
    /// How far it goes, for the agent: "speech indexed up to 60000 ms, the rest is …".
    std::string text;
  };

  std::vector<Silence> silences;
  std::vector<TimelineSentence> sentences;
  std::vector<Shot> shots;
  /// Filename to the layers without any data yet, for assets used on the track.
  std::map<std::string, std::vector<std::string>> pending;
  std::vector<Partly> partly;

  std::vector<Word> words() const;
  /// Files on the track whose `layer` has no data yet.
  std::vector<std::string> waiting_for(const std::string& layer) const;
  /// "<file>: <text>" for files on the track whose `layer` is only partly made.
  std::vector<std::string> partly_indexed(const std::string& layer) const;
};

/// `track` must be a video or audio track of a valid document.
TimelineFootage map_to_timeline(const Track& track, const FootageIndexes& indexes);

}  // namespace editor
