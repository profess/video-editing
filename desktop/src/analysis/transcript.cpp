#include "analysis/transcript.hpp"

#include <whisper.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <utility>

#include "analysis/sound_parts.hpp"
#include "document/text.hpp"

namespace editor {
namespace {

constexpr int kMsPerCs = 10;  // whisper.cpp counts time in hundredths of a second
static_assert(kSoundRate == WHISPER_SAMPLE_RATE);
/// The language is guessed again for each part until one had this much speech.
constexpr Ms kEnoughForLanguage = 10'000;

/// Written with disfluencies so Whisper keeps fillers instead of cleaning them up.
constexpr const char* kPrompt =
    "Umm, let me think, uh, like, hmm... okay, so, er, here's what I mean.";

template <class T, void (*Free)(T*)>
struct Freer {
  void operator()(T* object) const { Free(object); }
};
using Whisper = std::unique_ptr<whisper_context, Freer<whisper_context, whisper_free>>;
using Vad = std::unique_ptr<whisper_vad_context, Freer<whisper_vad_context, whisper_vad_free>>;
using VadSegments =
    std::unique_ptr<whisper_vad_segments, Freer<whisper_vad_segments, whisper_vad_free_segments>>;

/// Punctuation that ends what comes before it. It belongs to the previous word but takes the
/// pause after the word as its own time, so it doesn't count for when the word ended.
bool is_closing_punctuation(std::string_view text) {
  constexpr std::u32string_view marks = U"\"'.,!?:;)]}…。，！？：、”";
  const std::u32string characters = decode_utf8(strip(text));
  return !characters.empty() &&
         std::ranges::all_of(characters, [&](char32_t c) { return marks.find(c) != marks.npos; });
}

bool ends_with_punctuation(const std::string& word) {
  const std::u32string characters = decode_utf8(word);
  return !characters.empty() && is_closing_punctuation(encode_utf8({&characters.back(), 1}));
}

/// The start of a character whose other bytes come in a later token.
bool is_cut_off(const std::string& text) {
  return !text.empty() && decode_utf8(text).back() == 0xFFFD;
}

bool is_spaced(const std::string& language) {
  constexpr std::array<std::string_view, 6> unspaced = {"zh", "ja", "th", "lo", "my", "yue"};
  return std::ranges::find(unspaced, language) == unspaced.end();
}

/// What whisper.cpp's callbacks need during one part.
struct Listening {
  const TranscribeOptions& options;
  int reported = 0;  // segments passed to `on_heard`

  /// Passes on what was recognized since the last time.
  void report(whisper_state* state) {
    const int count = whisper_full_n_segments_from_state(state);
    std::string text;
    for (; reported < count; ++reported) {
      text += whisper_full_get_segment_text_from_state(state, reported);
    }
    text = strip(encode_utf8(decode_utf8(text)));  // segments can split a character
    if (!text.empty() && options.on_heard) options.on_heard(text);
  }
};

/// The stretches of a recording with speech, put one after the other. Whisper makes up words in
/// long silences, so it only gets to hear these.
struct Speech {
  struct Part {
    Ms start;   // in the recording
    Ms offset;  // in `samples`
  };
  std::vector<Part> parts;
  std::vector<float> samples;

  /// Moves a word from its time in `samples` to its time in the recording.
  void restore(Word& word) const {
    const Ms middle = (word.start_ms + word.end_ms) / 2;
    const auto next = std::ranges::upper_bound(parts, middle, {}, &Part::offset);
    const Part& part = next == parts.begin() ? parts.front() : *std::prev(next);
    word.start_ms = std::max<Ms>(word.start_ms + part.start - part.offset, 0);
    word.end_ms += part.start - part.offset;
  }
};

Speech find_speech(whisper_vad_context& vad, const std::vector<float>& sound) {
  whisper_vad_params params = whisper_vad_default_params();
  // As the web app had it: only silences of 2 s and more are left out, and speech keeps margins.
  params.min_speech_duration_ms = 0;
  params.min_silence_duration_ms = 2000;
  params.speech_pad_ms = 400;
  const VadSegments segments(whisper_vad_segments_from_samples(&vad, params, sound.data(),
                                                               static_cast<int>(sound.size())));
  if (!segments) throw std::runtime_error("speech detection failed");
  Speech speech;
  const Ms length = static_cast<Ms>(sound.size()) / kSamplesPerMs;
  for (int i = 0; i < whisper_vad_segments_n_segments(segments.get()); ++i) {
    const float from = whisper_vad_segments_get_segment_t0(segments.get(), i) * kMsPerCs;
    const float to = whisper_vad_segments_get_segment_t1(segments.get(), i) * kMsPerCs;
    const Ms start = std::clamp<Ms>(static_cast<Ms>(from), 0, length);
    const Ms end = std::clamp<Ms>(static_cast<Ms>(to), start, length);
    speech.parts.push_back({start, static_cast<Ms>(speech.samples.size()) / kSamplesPerMs});
    speech.samples.insert(speech.samples.end(), sound.begin() + start * kSamplesPerMs,
                          sound.begin() + end * kSamplesPerMs);
  }
  return speech;
}

}  // namespace

std::vector<Word> words_from_tokens(const std::vector<SpokenToken>& tokens, Ms before_ms,
                                    bool spaced_language) {
  std::vector<Word> words;
  bool has_sound = false;  // the last word has more than punctuation
  for (const SpokenToken& token : tokens) {
    const bool closing = is_closing_punctuation(token.text);
    const bool starts_word =
        words.empty() || (spaced_language ? token.text.starts_with(' ')
                                          : !closing && !is_cut_off(words.back().text));
    if (starts_word) {
      words.push_back({before_ms, token.end_ms, ""});
      has_sound = false;
    }
    words.back().text += token.text;
    if (!closing || !has_sound) words.back().end_ms = token.end_ms;
    has_sound = has_sound || !closing;
    before_ms = token.end_ms;
  }
  return words;
}

void shorten_after_pauses(std::vector<Sentence>& sentences) {
  constexpr Ms kMedianLimit = 700;
  std::vector<Ms> lengths;
  for (const Sentence& sentence : sentences) {
    for (const Word& word : sentence.words) {
      if (word.end_ms > word.start_ms) lengths.push_back(word.end_ms - word.start_ms);
    }
  }
  if (lengths.empty()) return;
  const auto middle = lengths.begin() + static_cast<std::ptrdiff_t>(lengths.size() / 2);
  std::ranges::nth_element(lengths, middle);
  const Ms longest = 2 * std::min(*middle, kMedianLimit);
  for (Sentence& sentence : sentences) {
    for (std::size_t i = 0; i < sentence.words.size(); ++i) {
      if (i > 0 && !ends_with_punctuation(sentence.words[i - 1].text)) continue;
      Word& word = sentence.words[i];
      word.start_ms = std::max(word.start_ms, word.end_ms - longest);
    }
  }
}

void correct_word_starts(TranscriptData& transcript, const SilencesData& silences) {
  constexpr Ms kLateSilence = 100;
  constexpr Ms kShortestWord = 60;
  Ms before = 0;    // where the word before ends
  Ms earliest = 0;  // where this word can start, because the one before was made longer
  for (Sentence& sentence : transcript.sentences) {
    for (Word& word : sentence.words) {
      Ms start = std::max(word.start_ms, earliest);
      for (const Silence& silence : silences.items) {  // in order
        if (silence.end_ms > before && silence.end_ms <= word.end_ms + kLateSilence) {
          start = std::max(start, silence.end_ms);
        }
      }
      if (start != word.start_ms) {
        word.start_ms = start;
        if (word.end_ms < start + kShortestWord) {
          word.end_ms = start + kShortestWord;
          earliest = word.end_ms;
        }
      }
      before = word.end_ms;
    }
    if (sentence.words.empty()) continue;
    sentence.start_ms = sentence.words.front().start_ms;
    sentence.end_ms = sentence.words.back().end_ms;
  }
}

struct Transcriber::Models {
  Whisper whisper;
  Vad vad;
};

Transcriber::Transcriber(std::filesystem::path model, std::filesystem::path vad_model)
    : model_(std::move(model)), vad_model_(std::move(vad_model)) {}

Transcriber::~Transcriber() = default;

void Transcriber::load() {
  if (models_) return;
  whisper_context_params params = whisper_context_default_params();
  // Aligns each token with the sound, as the web app's recognizer does. The simpler times
  // whisper.cpp gives otherwise can be a second off, and edits cut at these times.
  params.dtw_token_timestamps = true;
  params.dtw_aheads_preset = WHISPER_AHEADS_SMALL;
  params.flash_attn = false;  // can't be combined with the alignment
  Models models;
  models.whisper.reset(whisper_init_from_file_with_params(model_.c_str(), params));
  models.vad.reset(whisper_vad_init_from_file_with_params(vad_model_.c_str(),
                                                          whisper_vad_default_context_params()));
  if (!models.whisper || !models.vad) {
    throw std::runtime_error("the speech recognition model is missing or damaged");
  }
  models_ = std::make_unique<Models>(std::move(models));
}

void Transcriber::transcribe(const std::filesystem::path& media, Ms duration_ms,
                             const std::function<void(TranscribedPart)>& on_part,
                             const TranscribeOptions& options) {
  const std::scoped_lock lock(mutex_);
  load();
  std::string language = options.language.value_or("auto");
  read_sound_parts(
      media, options.from_ms, duration_ms,
      [&](const SoundPart& sound) {
        TranscribedPart part = transcribe_part(sound.samples, sound.start_ms, options, language);
        if (part.language_is_certain) language = *part.language;
        on_part(std::move(part));
      },
      options.stop);
}

TranscribedPart Transcriber::transcribe_part(const std::vector<float>& sound, Ms start_ms,
                                             const TranscribeOptions& options,
                                             const std::string& language) {
  whisper_context* whisper = models_->whisper.get();
  TranscribedPart part;
  part.covered_ms = start_ms + static_cast<Ms>(sound.size()) / kSamplesPerMs;
  const Speech speech = find_speech(*models_->vad, sound);
  if (speech.samples.empty()) return part;

  whisper_full_params params = whisper_full_default_params(WHISPER_SAMPLING_BEAM_SEARCH);
  params.beam_search.beam_size = 5;
  params.n_threads = static_cast<int>(std::clamp(std::thread::hardware_concurrency(), 1U, 4U));
  params.language = language.c_str();
  params.initial_prompt = kPrompt;
  params.suppress_nst = true;
  params.token_timestamps = true;
  params.print_progress = false;
  // Asked before each half minute of sound, and while it is computed on the processor. The half
  // minute before is finished then. whisper.cpp 1.8.6 has a callback for new text, but it skips
  // text when tokens are aligned.
  Listening listening{options};
  params.encoder_begin_callback = [](whisper_context*, whisper_state* state, void* data) {
    auto& now = *static_cast<Listening*>(data);
    now.report(state);
    return !is_stopped(now.options.stop);
  };
  params.encoder_begin_callback_user_data = &listening;
  params.abort_callback = [](void* flag) { return is_stopped(static_cast<const StopFlag*>(flag)); };
  params.abort_callback_user_data = const_cast<StopFlag*>(options.stop);
  const int result =
      whisper_full(whisper, params, speech.samples.data(), static_cast<int>(speech.samples.size()));
  throw_if_stopped(options.stop);
  if (result != 0) throw std::runtime_error("speech recognition failed");

  part.language = whisper_lang_str(whisper_full_lang_id(whisper));
  Ms before = 0;
  for (int s = 0; s < whisper_full_n_segments(whisper); ++s) {
    std::vector<SpokenToken> tokens;
    for (int t = 0; t < whisper_full_n_tokens(whisper, s); ++t) {
      const whisper_token_data token = whisper_full_get_token_data(whisper, s, t);
      if (token.id >= whisper_token_eot(whisper)) continue;                // marks, not text
      const std::int64_t end = token.t_dtw >= 0 ? token.t_dtw : token.t1;  // -1: not aligned
      tokens.push_back({whisper_full_get_token_text(whisper, s, t), end * kMsPerCs});
    }
    if (tokens.empty()) continue;
    part.sentences.push_back(
        {.words = words_from_tokens(tokens, before, is_spaced(*part.language))});
    before = tokens.back().end_ms;
  }
  shorten_after_pauses(part.sentences);
  for (Sentence& sentence : part.sentences) {
    for (Word& word : sentence.words) {
      word.text = encode_utf8(decode_utf8(word.text));  // tokens can split a character
      sentence.text += word.text;
      speech.restore(word);
      word.start_ms += start_ms;
      word.end_ms += start_ms;
    }
    sentence.text = strip(sentence.text);
    std::erase_if(sentence.words, [](const Word& word) { return word.end_ms <= word.start_ms; });
    if (sentence.words.empty()) continue;
    sentence.start_ms = sentence.words.front().start_ms;
    sentence.end_ms = sentence.words.back().end_ms;
  }
  std::erase_if(part.sentences, [](const Sentence& sentence) { return sentence.words.empty(); });
  part.language_is_certain =
      !part.sentences.empty() &&
      static_cast<Ms>(speech.samples.size()) / kSamplesPerMs >= kEnoughForLanguage;
  return part;
}

}  // namespace editor
