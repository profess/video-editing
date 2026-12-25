#include "footage/retakes.hpp"

#include <algorithm>
#include <map>
#include <numeric>
#include <optional>
#include <string_view>
#include <utility>

#include "document/text.hpp"
#include "document/timeline.hpp"
#include "footage/tokens.hpp"

namespace editor {
namespace {

constexpr Ms kPause = 400;
constexpr Ms kFarApart = 90'000;
constexpr std::size_t kMinTokens = 4;
constexpr Ms kNearClipStart = 300;
/// A next phrase later than this doesn't belong to the pause after a take.
constexpr Ms kLongPause = 3'000;
constexpr Ms kSilenceBefore = 120;
constexpr Ms kNearEnd = 300;

/// Words that were said in one go, and their tokens without the fillers.
struct Phrase {
  std::size_t first = 0;  // words
  std::size_t last = 0;
  /// The first word that isn't a filler.
  std::size_t first_spoken = 0;
  std::vector<std::u32string> tokens;
};

/// Positions of tokens, both included.
struct Range {
  std::size_t first = 0;
  std::size_t last = 0;
  std::size_t size() const { return last - first + 1; }
};

/// How two phrases match: the tokens they have in common, in order.
struct Common {
  std::size_t length = 0;
  Range in_a;
  Range in_b;
};

/// A longest common subsequence; of several, the one that lies closest together in `b`, and of
/// those the earliest.
Common longest_common(const std::vector<std::u32string>& a, const std::vector<std::u32string>& b) {
  /// The longest up to here, and where it starts: as late as possible in `b`.
  struct Best {
    std::size_t length = 0;
    std::size_t start_a = 0;
    std::size_t start_b = 0;
  };
  const auto better = [](const Best& x, const Best& y) {
    return x.length != y.length ? x.length > y.length : x.start_b > y.start_b;
  };
  Common result;
  std::vector<Best> above(b.size() + 1);
  for (std::size_t i = 0; i < a.size(); ++i) {
    std::vector<Best> row(b.size() + 1);
    for (std::size_t j = 0; j < b.size(); ++j) {
      row[j + 1] = better(row[j], above[j + 1]) ? row[j] : above[j + 1];
      if (a[i] != b[j]) continue;
      Best here = above[j];
      if (here.length++ == 0) here = {1, i, j};
      if (better(here, row[j + 1])) row[j + 1] = here;
      const Common found{here.length, {here.start_a, i}, {here.start_b, j}};
      const bool shorter =
          found.length == result.length && std::pair(found.in_b.size(), found.in_b.first) <
                                               std::pair(result.in_b.size(), result.in_b.first);
      if (found.length > result.length || shorter) result = found;
    }
    above = std::move(row);
  }
  return result;
}

/// Two phrases that say the same.
struct Pair {
  std::size_t earlier = 0;
  std::size_t later = 0;
  Range in_earlier;
  Range in_later;
  bool false_start = false;
};

std::optional<Pair> compare(const std::vector<Phrase>& phrases, std::size_t earlier,
                            std::size_t later) {
  const auto& a = phrases[earlier].tokens;
  const auto& b = phrases[later].tokens;
  if (a.size() >= kMinTokens && b.size() >= kMinTokens) {
    const bool swap = a.size() > b.size();  // the closest match is looked for in the longer one
    const Common common = swap ? longest_common(b, a) : longest_common(a, b);
    const std::size_t shorter = std::min(a.size(), b.size());
    if (10 * common.length >= 8 * shorter && 2 * common.in_b.size() <= 3 * shorter) {
      return Pair{earlier, later, swap ? common.in_b : common.in_a,
                  swap ? common.in_a : common.in_b, false};
    }
  }
  const bool can_begin = a.size() == 2 || a.size() == 3;
  if (later == earlier + 1 && can_begin && b.size() >= a.size() &&
      std::equal(a.begin(), a.end(), b.begin())) {
    return Pair{earlier, later, {0, a.size() - 1}, {0, a.size() - 1}, true};
  }
  return std::nullopt;
}

class Finder {
 public:
  Finder(const std::vector<Clip>& clips, const TimelineFootage& footage)
      : clips_(clips), silences_(footage.silences), words_(footage.words()) {
    for (const Word& word : words_) clip_of_.push_back(clip_at((word.start_ms + word.end_ms) / 2));
    split_into_phrases();
  }

  std::vector<RetakeGroup> groups() {
    std::vector<Pair> pairs;
    for (std::size_t i = 0; i < phrases_.size(); ++i) {
      const Ms end = words_[phrases_[i].last].end_ms;
      for (std::size_t j = i + 1; j < phrases_.size(); ++j) {
        if (words_[phrases_[j].first].start_ms - end > kFarApart) break;
        if (const auto pair = compare(phrases_, i, j)) pairs.push_back(*pair);
      }
    }

    const std::vector<Range> takes = join_phrases(pairs);  // phrases of each take
    std::vector<std::size_t> take_of(phrases_.size());
    for (std::size_t t = 0; t < takes.size(); ++t) {
      for (std::size_t p = takes[t].first; p <= takes[t].last; ++p) take_of[p] = t;
    }
    std::vector<std::size_t> group(takes.size());
    std::iota(group.begin(), group.end(), std::size_t{0});
    for (const Pair& pair : pairs) {
      const std::size_t a = group[take_of[pair.earlier]];
      const std::size_t b = group[take_of[pair.later]];
      std::ranges::replace(group, std::max(a, b), std::min(a, b));
    }

    std::map<std::size_t, RetakeGroup> found;  // by the first take, so in timeline order
    for (std::size_t t = 0; t < takes.size(); ++t) found[group[t]].takes.push_back(take(takes[t]));
    std::vector<RetakeGroup> result;
    for (auto& [first, one] : found) {
      if (one.takes.size() > 1) result.push_back(std::move(one));
    }
    return result;
  }

 private:
  std::size_t clip_at(Ms at) const {
    const auto after = std::ranges::upper_bound(clips_, at, {}, &Clip::timeline_start_ms);
    return static_cast<std::size_t>(std::max<std::ptrdiff_t>(after - clips_.begin() - 1, 0));
  }

  /// Whether nothing is missing between two clips, given by position.
  bool is_continuous(std::size_t from, std::size_t to) const {
    for (std::size_t i = from; i < to; ++i) {
      const Clip& a = clips_[i];
      const Clip& b = clips_[i + 1];
      if (a.asset_id != b.asset_id || a.source_out_ms != b.source_in_ms) return false;
    }
    return true;
  }

  bool is_break(std::size_t before, std::size_t after) const {
    const Word& a = words_[before];
    const Word& b = words_[after];
    constexpr std::string_view kQuotes = "\"' ";
    const std::size_t last = a.text.find_last_not_of(kQuotes);
    if (last != std::string::npos &&
        std::string_view(".?!").find(a.text[last]) != std::string::npos)
      return true;
    if (b.start_ms - a.end_ms >= kPause) return true;
    if (!is_continuous(clip_of_[before], clip_of_[after])) return true;
    return std::ranges::any_of(silences_, [&](const Silence& silence) {
      const Ms middle = (silence.start_ms + silence.end_ms) / 2;
      return middle >= a.end_ms && middle <= b.start_ms;
    });
  }

  void split_into_phrases() {
    for (std::size_t i = 0; i < words_.size(); ++i) {
      if (i == 0 || is_break(i - 1, i)) phrases_.push_back({.first = i, .first_spoken = i});
      Phrase& phrase = phrases_.back();
      phrase.last = i;
      if (is_filler(words_[i].text)) continue;
      std::vector<std::u32string> tokens = normalize_tokens(words_[i].text);
      if (tokens.empty()) continue;
      if (phrase.tokens.empty()) phrase.first_spoken = i;
      std::ranges::move(tokens, std::back_inserter(phrase.tokens));
    }
    std::erase_if(phrases_, [](const Phrase& phrase) { return phrase.tokens.empty(); });
  }

  /// Neighbours that match one part after the other of the same phrase are one line, said with a
  /// pause in it.
  std::vector<Range> join_phrases(const std::vector<Pair>& pairs) const {
    /// Where each phrase matches the others: phrase, then the other one.
    std::map<std::size_t, std::map<std::size_t, Range>> in_other;
    for (const Pair& pair : pairs) {
      if (pair.false_start) continue;
      in_other[pair.earlier][pair.later] = pair.in_later;
      in_other[pair.later][pair.earlier] = pair.in_earlier;
    }
    const auto belong_together = [&](std::size_t p) {  // p and p + 1
      const auto here = in_other.find(p);
      const auto next = in_other.find(p + 1);
      if (here == in_other.end() || next == in_other.end()) return false;
      return std::ranges::any_of(here->second, [&](const auto& match) {
        const auto same = next->second.find(match.first);
        return same != next->second.end() && match.second.last < same->second.first;
      });
    };
    std::vector<Range> takes;
    for (std::size_t p = 0; p < phrases_.size(); ++p) {
      if (p > 0 && belong_together(p - 1)) {
        takes.back().last = p;
      } else {
        takes.push_back({p, p});
      }
    }
    return takes;
  }

  Take take(Range phrases) const {
    const std::size_t first = phrases_[phrases.first].first;
    const std::size_t last = phrases_[phrases.last].last;
    Take result{.start_ms = words_[first].start_ms, .end_ms = words_[last].end_ms, .text = ""};
    for (std::size_t i = first; i <= last; ++i) result.text += words_[i].text;
    result.text = strip(result.text);

    result.cut_start_ms = result.start_ms;
    const Ms clip_start = clips_[clip_of_[first]].timeline_start_ms;
    const bool alone = first == 0 || words_[first - 1].end_ms <= clip_start;
    if (alone && result.start_ms - clip_start <= kNearClipStart) result.cut_start_ms = clip_start;
    result.cut_end_ms = cut_end(phrases.last, last);
    return result;
  }

  Ms cut_end(std::size_t phrase, std::size_t last) const {
    const Ms spoken = words_[last].end_ms;
    if (phrase + 1 < phrases_.size()) {
      const std::size_t next = phrases_[phrase + 1].first_spoken;
      const Ms start = words_[next].start_ms;
      if (start - spoken <= kLongPause && is_continuous(clip_of_[last], clip_of_[next])) {
        return start;
      }
    }
    // Only as far as the sound goes: what follows may be footage without speech.
    const Ms clip_end = end_ms(clips_[clip_of_[last]]);
    for (const Silence& silence : silences_) {
      if (silence.start_ms >= spoken - kSilenceBefore && silence.start_ms <= spoken + kNearEnd) {
        return std::min(silence.start_ms, clip_end);
      }
    }
    return clip_end - spoken <= kNearEnd ? clip_end : spoken;
  }

  const std::vector<Clip>& clips_;
  const std::vector<Silence>& silences_;
  std::vector<Word> words_;
  std::vector<std::size_t> clip_of_;  // of each word
  std::vector<Phrase> phrases_;
};

}  // namespace

std::vector<RetakeGroup> find_retakes(const Track& track, const TimelineFootage& footage) {
  return Finder(*clips_of(track), footage).groups();
}

}  // namespace editor
