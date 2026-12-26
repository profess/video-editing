// Transcript layer: speech to text with word times, by whisper.cpp on this machine.
#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "footage/footage.hpp"
#include "model/stop.hpp"

namespace editor {

/// Versions 1 and 2 were made by the web app with faster-whisper, 3 without `correct_word_starts`,
/// 4 in one piece.
inline constexpr int kTranscriptVersion = 5;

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

/// What was said in one part of a file.
struct TranscribedPart {
  std::vector<Sentence> sentences;
  /// Null if there was no speech.
  std::optional<std::string> language;
  /// There was enough speech to be sure of the language.
  bool language_is_certain = false;
  /// Where the part ends.
  Ms covered_ms = 0;
};

struct TranscribeOptions {
  /// Where an earlier transcription of the file stopped.
  Ms from_ms = 0;
  /// Null to detect it, which goes on until it is certain.
  std::optional<std::string> language;
  std::function<void(const std::string& text)> on_heard = nullptr;
  const StopFlag* stop = nullptr;
};

class Transcriber {
 public:
  /// `model` is Whisper "small" (multilingual) and `vad_model` the Silero voice detector, both in
  /// whisper.cpp's format. They are loaded on first use, which takes a moment.
  Transcriber(std::filesystem::path model, std::filesystem::path vad_model);
  virtual ~Transcriber();
  Transcriber(const Transcriber&) = delete;
  Transcriber& operator=(const Transcriber&) = delete;

  /// Goes through the file in parts of about a minute and hands each out. Blocks for a few seconds
  /// per minute of sound. `on_heard` gets new text of the part under way, for display only: its
  /// times aren't final and it comes again with the part. All callbacks run on this thread. Throws
  /// Stopped and std::runtime_error; parts that were handed out stay valid.
  virtual void transcribe(const std::filesystem::path& media, Ms duration_ms,
                          const std::function<void(TranscribedPart)>& on_part,
                          const TranscribeOptions& options = {});

 private:
  struct Models;

  void load();
  TranscribedPart transcribe_part(const std::vector<float>& sound, Ms start_ms,
                                  const TranscribeOptions& options, const std::string& language);

  std::filesystem::path model_, vad_model_;
  std::mutex mutex_;  // one recording at a time
  std::unique_ptr<Models> models_;
};

}  // namespace editor
