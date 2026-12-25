// Transcript layer: speech to text with word times, by whisper.cpp on this machine.
#pragma once

#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "agent/stop.hpp"
#include "footage/footage.hpp"

namespace editor {

/// Versions 1 and 2 were made by the web app with faster-whisper, 3 without `correct_word_starts`.
inline constexpr int kTranscriptVersion = 4;

/// One token of a segment, as the recognizer aligned it with the sound.
struct SpokenToken {
  std::string text;
  /// When it has been said, in ms.
  Ms end_ms = 0;
};

/// One segment's tokens as words with times. `before_ms` is when the token before the segment
/// ended. A language written without spaces gets one word per character.
std::vector<Word> words_from_tokens(const std::vector<SpokenToken>& tokens, Ms before_ms,
                                    bool spaced_language);

/// After a pause, a word's start is only known to lie somewhere in the pause. This moves the
/// starts of words that came out too long, given all words of a recording.
void shorten_after_pauses(std::vector<Sentence>& sentences);

/// Moves the starts of words that were stretched back over a detected silence to where it ends. A
/// silence only counts if it ends near the word: quiet speech can lie inside a longer one.
void correct_word_starts(TranscriptData& transcript, const SilencesData& silences);

class Transcriber {
 public:
  /// `model` is Whisper "small" (multilingual) and `vad_model` the Silero voice detector, both in
  /// whisper.cpp's format. They are loaded on first use, which takes a moment.
  Transcriber(std::filesystem::path model, std::filesystem::path vad_model);
  ~Transcriber();
  Transcriber(const Transcriber&) = delete;
  Transcriber& operator=(const Transcriber&) = delete;

  /// Blocks for a few seconds per minute of sound. Throws std::runtime_error.
  TranscriptData transcribe(const std::filesystem::path& media, const StopFlag* stop = nullptr);

 private:
  struct Models;

  std::filesystem::path model_, vad_model_;
  std::mutex mutex_;  // one recording at a time
  std::unique_ptr<Models> models_;
};

}  // namespace editor
