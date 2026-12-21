// The footage index: what is in each asset (silences, speech, shots), and its timeline view.
//
// The index stores positions inside the file (source ms). `map_to_timeline` converts them to
// timeline ms for the current document, so the agent never has to convert between the two.
// Same data as the web app's `backend/app/domain/footage.py`.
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
/// One caption per shot, in shot order; null where captioning failed or was capped.
struct CaptionsData {
  std::vector<std::optional<std::string>> captions;
};

enum class LayerStatus { pending, running, ready, failed, skipped };

template <class Data>
struct Layer {
  LayerStatus status = LayerStatus::pending;
  std::optional<Data> data;
  /// Why it failed or was skipped, for the user.
  std::optional<std::string> error;
  /// Version of the analyzer that made the data.
  std::optional<int> version;

  /// The data, if the layer is ready.
  const Data* ready() const { return status == LayerStatus::ready && data ? &*data : nullptr; }
  /// Failed and skipped are final, so they are not pending.
  bool is_pending() const {
    return status == LayerStatus::pending || status == LayerStatus::running;
  }
};

/// One asset's index, in the order the layers are made.
struct FootageLayers {
  Layer<SilencesData> silences;
  Layer<TranscriptData> transcript;
  Layer<ShotsData> shots;
  Layer<CaptionsData> captions;
};

struct FootageIndex {
  std::string filename;
  FootageLayers layers;
};

/// Indexes by asset id.
using FootageIndexes = std::map<std::string, FootageIndex>;

/// The index of every clip on one track, in timeline ms and timeline order.
struct TimelineFootage {
  std::vector<Silence> silences;
  std::vector<Sentence> sentences;
  std::vector<Shot> shots;
  /// Filename to the layers still being made, for assets used on the track.
  std::map<std::string, std::vector<std::string>> pending;

  std::vector<Word> words() const;
  /// Files on the track whose `layer` is still being made.
  std::vector<std::string> waiting_for(const std::string& layer) const;
};

/// `track` must be a video or audio track of a valid document.
TimelineFootage map_to_timeline(const Track& track, const FootageIndexes& indexes);

}  // namespace editor
