#include "agent/tools/face_areas.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

#include "document/masks.hpp"
#include "document/timeline.hpp"

namespace editor {
namespace {

/// A face while it is covered: its boxes, and one at each end.
struct Span {
  int id = 0;
  /// The shot it belongs to.
  std::size_t shot = 0;
  Ms from = 0;
  /// Not covered any more.
  Ms to = 0;
  std::vector<FaceBox> boxes;
  double size = 0;
};

FaceBox box_at(const std::vector<FaceBox>& boxes, Ms at) {
  const auto after = std::ranges::upper_bound(boxes, at, {}, &FaceBox::at_ms);
  FaceBox result = after == boxes.begin() ? boxes.front() : *std::prev(after);
  if (after != boxes.begin() && after != boxes.end()) {
    const FaceBox& a = *std::prev(after);
    const double t =
        static_cast<double>(at - a.at_ms) / static_cast<double>(after->at_ms - a.at_ms);
    const auto between = [&](int from, int to) {
      return static_cast<int>(std::lround(from + (to - from) * t));
    };
    result = {.x = between(a.x, after->x),
              .y = between(a.y, after->y),
              .width = between(a.width, after->width),
              .height = between(a.height, after->height)};
  }
  result.at_ms = at;
  return result;
}

/// How far a box may be off the line between two others, in the unit "too far".
double distance(const FaceBox& box, const FaceBox& a, const FaceBox& b) {
  const double t =
      static_cast<double>(box.at_ms - a.at_ms) / static_cast<double>(b.at_ms - a.at_ms);
  const auto off = [&](int FaceBox::* value, int size) {
    const double line = a.*value + (b.*value - a.*value) * t;
    return std::abs(box.*value - line) / std::min(10.0, size / 10.0);
  };
  return std::max({off(&FaceBox::x, box.width), off(&FaceBox::width, box.width),
                   off(&FaceBox::y, box.height), off(&FaceBox::height, box.height)});
}

/// An ellipse that covers the face with room to spare.
AreaPlace place_around(const FaceBox& box) {
  const auto larger = [](int size, int tenths) {
    return std::min((size * tenths + 9) / 10, kMostAreaSize);
  };
  const auto inside = [](int value) { return std::clamp(value, kLeastPlace, kMostPlace); };
  return {.at_ms = box.at_ms,
          .x = inside(box.x),
          .y = inside(box.y),
          .width = larger(box.width, 14),
          .height = larger(box.height, 16)};
}

/// One ellipse around several: the one around the rectangle that holds them.
AreaPlace hull(const std::vector<AreaPlace>& places) {
  double left = places.front().x;
  double right = left;
  double top = places.front().y;
  double bottom = top;
  for (const AreaPlace& place : places) {
    left = std::min(left, place.x - place.width / 2.0);
    right = std::max(right, place.x + place.width / 2.0);
    top = std::min(top, place.y - place.height / 2.0);
    bottom = std::max(bottom, place.y + place.height / 2.0);
  }
  const auto around = [](double size) {
    // One more, because the middle is rounded.
    return std::min(static_cast<int>(std::ceil(size * std::sqrt(2.0))) + 1, kMostAreaSize);
  };
  return {.at_ms = places.front().at_ms,
          .x = static_cast<int>(std::lround((left + right) / 2)),
          .y = static_cast<int>(std::lround((top + bottom) / 2)),
          .width = around(right - left),
          .height = around(bottom - top)};
}

AreaPlace nowhere(Ms at) { return {.at_ms = at, .x = 500, .y = 500, .width = 0, .height = 0}; }

bool overlap(const Span& a, const Span& b) { return a.from <= b.to && b.from <= a.to; }

/// Whether one more span fits with at most `most` at any moment. Only starts need a look.
bool fits(const std::vector<const Span*>& accepted, const Span& span, std::size_t most) {
  const auto count_at = [&](Ms at) {
    return std::ranges::count_if(
        accepted, [&](const Span* other) { return other->from <= at && at <= other->to; });
  };
  if (static_cast<std::size_t>(count_at(span.from)) >= most) return false;
  return std::ranges::none_of(accepted, [&](const Span* other) {
    return other->from > span.from && other->from <= span.to &&
           static_cast<std::size_t>(count_at(other->from)) >= most;
  });
}

/// The largest faces of each shot for which there is an area, in order of time.
std::vector<const Span*> chosen(const std::vector<Span>& spans, std::vector<int>& left_out) {
  std::vector<const Span*> by_size;
  for (const Span& span : spans) by_size.push_back(&span);
  std::ranges::stable_sort(by_size, std::ranges::greater(), &Span::size);
  std::vector<const Span*> result;
  for (const Span* span : by_size) {
    std::vector<const Span*> same_shot;
    std::ranges::copy_if(result, std::back_inserter(same_shot),
                         [&](const Span* other) { return other->shot == span->shot; });
    if (fits(same_shot, *span, kMaxAreas)) {
      result.push_back(span);
    } else {
      left_out.push_back(span->id);
    }
  }
  std::ranges::stable_sort(result, {}, &Span::from);
  return result;
}

AreaPlace place_at(const Span& span, Ms at) { return place_around(box_at(span.boxes, at)); }

/// Which faces share an area. Two at the same time only at a cut, if eight aren't enough for the
/// faces on both sides: then one ellipse covers both for these few pictures.
std::vector<std::vector<const Span*>> shared_out(const std::vector<const Span*>& spans) {
  std::vector<std::vector<const Span*>> areas;
  for (const Span* span : spans) {
    const auto is_there = [&](const Span* other) { return overlap(*other, *span); };
    const auto free = std::ranges::find_if(
        areas, [&](const auto& area) { return std::ranges::none_of(area, is_there); });
    if (free != areas.end()) {
      free->push_back(span);
      continue;
    }
    if (areas.size() < kMaxAreas) {
      areas.push_back({span});
      continue;
    }
    std::vector<const Span*>* best = nullptr;
    double least = 0;
    for (auto& area : areas) {
      std::vector<AreaPlace> places = {place_at(*span, span->from)};
      bool same_shot = false;
      for (const Span* other : area) {
        if (!is_there(other)) continue;
        same_shot = same_shot || other->shot == span->shot;
        places.push_back(place_at(*other, span->from));
      }
      if (same_shot) continue;
      const AreaPlace both = hull(places);
      const double size = static_cast<double>(both.width) * both.height;
      if (!best || size < least) {
        best = &area;
        least = size;
      }
    }
    // There is always one: at most seven others of the same shot are there.
    if (best) best->push_back(span);
  }
  return areas;
}

/// The places of an area in which these faces are, one after the other.
std::vector<AreaPlace> compiled(const std::vector<const Span*>& spans, const SearchedRange& range) {
  // The searched range includes its end, so the last time at which something can change is after
  // it.
  const Ms end = range.end_ms + 1;
  std::vector<Ms> changes = {range.start_ms};
  for (const Span* span : spans) {
    changes.push_back(span->from);
    if (span->to < end) changes.push_back(span->to);
  }
  std::ranges::sort(changes);
  changes.erase(std::ranges::unique(changes).begin(), changes.end());
  std::vector<AreaPlace> places;
  const auto add = [&](const AreaPlace& place) {
    if (places.empty() || places.back().at_ms < place.at_ms) places.push_back(place);
  };
  for (std::size_t i = 0; i < changes.size(); ++i) {
    const Ms from = changes[i];
    const Ms last = (i + 1 < changes.size() ? changes[i + 1] : end) - 1;
    std::vector<const Span*> there;
    std::ranges::copy_if(spans, std::back_inserter(there),
                         [&](const Span* span) { return span->from <= from && from < span->to; });
    if (there.empty()) {
      add(nowhere(from));
    } else if (there.size() == 1) {
      const Span& span = *there.front();
      add(place_at(span, from));
      for (const FaceBox& box : span.boxes) {
        if (box.at_ms > from && box.at_ms < last) add(place_around(box));
      }
      add(place_at(span, last));
    } else {
      // Straight lines between two such hulls hold everything that moves in straight lines.
      std::vector<Ms> times = {from, last};
      for (const Span* span : there) {
        for (const FaceBox& box : span->boxes) {
          if (box.at_ms > from && box.at_ms < last) times.push_back(box.at_ms);
        }
      }
      std::ranges::sort(times);
      for (const Ms at : times) {
        std::vector<AreaPlace> all;
        for (const Span* span : there) all.push_back(place_at(*span, at));
        add(hull(all));
      }
    }
  }
  // A place that only repeats the one before it says nothing, unless the area goes on from there.
  const auto same = [](const AreaPlace& a, const AreaPlace& b) {
    return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
  };
  std::vector<AreaPlace> needed;
  for (std::size_t i = 0; i < places.size(); ++i) {
    const bool repeats = !needed.empty() && same(needed.back(), places[i]);
    const bool goes_on = i + 1 < places.size() && places[i + 1].width > 0 &&
                         !same(places[i], places[i + 1]) && places[i].width > 0;
    if (!repeats || goes_on) needed.push_back(places[i]);
  }
  if (needed.size() == 1) needed.front().at_ms = 0;
  return needed;
}

/// The part of a face within the searched range; nothing if there is none.
std::optional<Span> span_of(const Face& face, const std::vector<Ms>& cuts,
                            const SearchedRange& range, const PictureTimes& file) {
  const Ms first = face.boxes.front().at_ms;
  const Ms last = face.boxes.back().at_ms;
  const Seen all = seen(face, cuts, file.duration_ms);
  // A file's pictures don't always come exactly at the calculated times, so a face is covered one
  // picture further than the cut.
  // Backwards the picture before the cut is shown for just as long, so add what rounding takes
  // away.
  const Ms picture = (1000 * file.rate.den + file.rate.num - 1) / file.rate.num + 2;
  const auto shown_from = [&](Ms cut) {
    return (2 * picture_of_cut(cut, file.rate) - 1) * 500 * file.rate.den / file.rate.num;
  };
  const auto next = std::ranges::upper_bound(cuts, first);
  Span span{.id = face.id, .shot = static_cast<std::size_t>(next - cuts.begin())};
  span.from = next != cuts.begin() && all.from_ms == *std::prev(next)
                  ? shown_from(*std::prev(next)) - picture
                  : all.from_ms;
  span.to = next != cuts.end() && all.to_ms == *next ? shown_from(*next) + picture : all.to_ms;
  // To the end, and not only until the last picture that was looked at.
  const bool to_the_end = all.to_ms >= file.duration_ms;
  span.from = std::max(span.from, range.start_ms);
  span.to = to_the_end || span.to > range.end_ms ? range.end_ms + 1 : span.to;
  if (span.from >= span.to) return std::nullopt;
  // Only the boxes around this range: a long file has thousands, and every clip asks.
  auto near_from = std::ranges::upper_bound(face.boxes, span.from, {}, &FaceBox::at_ms);
  if (near_from != face.boxes.begin()) --near_from;
  auto near_to = std::ranges::lower_bound(face.boxes, span.to, {}, &FaceBox::at_ms);
  if (near_to != face.boxes.end()) ++near_to;
  const std::vector<FaceBox> boxes = fewer({near_from, near_to});
  const Ms end = span.to - 1;
  span.boxes.push_back(box_at(boxes, span.from));
  for (const FaceBox& box : boxes) {
    if (box.at_ms > span.from && box.at_ms < end) span.boxes.push_back(box);
    if (box.at_ms < range.start_ms || box.at_ms > range.end_ms) continue;
    span.size = std::max(span.size, static_cast<double>(box.width) * box.height);
  }
  if (end > span.from) span.boxes.push_back(box_at(boxes, end));
  if (span.size == 0) {
    const FaceBox& near = last < range.start_ms ? face.boxes.back() : face.boxes.front();
    span.size = static_cast<double>(near.width) * near.height;
  }
  return span;
}

}  // namespace

std::int64_t picture_of_cut(Ms cut, const Rate& rate) {
  return divide(cut * rate.num, 1000 * rate.den);
}

Seen seen(const Face& face, const std::vector<Ms>& cuts, Ms duration_ms) {
  // Nobody looked again for long enough to say that it is gone: the file's sound can be longer
  // than its pictures, and then the last one stays.
  constexpr Ms kNearEnd = 1000;
  const Ms first = face.boxes.front().at_ms;
  const Ms last = face.boxes.back().at_ms;
  const auto next = std::ranges::upper_bound(cuts, first);
  Seen result{.from_ms = std::max<Ms>(first - kAroundFace, 0), .to_ms = last + kAroundFace};
  if (next != cuts.begin()) result.from_ms = std::max(result.from_ms, *std::prev(next));
  if (next != cuts.end()) {
    result.to_ms = std::min(result.to_ms, *next);
  } else if (last + kNearEnd >= duration_ms) {
    result.to_ms = std::max(result.to_ms, duration_ms);
  }
  return result;
}

std::vector<std::size_t> needed(
    std::size_t size,
    const std::function<double(std::size_t, std::size_t, std::size_t)>& distance) {
  std::vector<std::size_t> result;
  if (size == 0) return result;
  std::vector<bool> kept(size);
  kept.front() = kept.back() = true;
  std::vector<std::pair<std::size_t, std::size_t>> open = {{0, size - 1}};
  while (!open.empty()) {
    const auto [from, to] = open.back();
    open.pop_back();
    double most = 1;
    std::size_t furthest = 0;
    for (std::size_t i = from + 1; i < to; ++i) {
      if (const double off = distance(i, from, to); off > most) {
        most = off;
        furthest = i;
      }
    }
    if (furthest == 0) continue;
    kept[furthest] = true;
    open.emplace_back(from, furthest);
    open.emplace_back(furthest, to);
  }
  for (std::size_t i = 0; i < size; ++i) {
    if (kept[i]) result.push_back(i);
  }
  return result;
}

std::vector<FaceBox> fewer(const std::vector<FaceBox>& boxes) {
  std::vector<FaceBox> result;
  for (const std::size_t i :
       needed(boxes.size(), [&](std::size_t at, std::size_t a, std::size_t b) {
         return distance(boxes[at], boxes[a], boxes[b]);
       })) {
    result.push_back(boxes[i]);
  }
  return result;
}

std::optional<FaceAreas> cover_faces(const std::vector<const Face*>& faces,
                                     const std::vector<Ms>& cuts, Seen shown,
                                     const PictureTimes& file) {
  for (const Ms around :
       {kSearchedAround, Ms{15'000}, Ms{7'500}, Ms{3'750}, Ms{1'875}, file.frame_ms}) {
    FaceAreas result;
    result.searched = {.start_ms = std::max<Ms>(shown.from_ms - around, 0),
                       .end_ms = std::min(shown.to_ms + around, file.duration_ms)};
    std::vector<Span> spans;
    for (const Face* face : faces) {
      if (auto span = span_of(*face, cuts, result.searched, file))
        spans.push_back(std::move(*span));
    }
    bool too_many = false;
    for (const auto& together : shared_out(chosen(spans, result.left_out))) {
      std::vector<AreaPlace> places = compiled(together, result.searched);
      too_many = too_many || places.size() > kMaxPlaces;
      result.areas.push_back({.shape = MaskShape::make<"ellipse">(), .places = std::move(places)});
    }
    if (!too_many) return result;
  }
  return std::nullopt;
}

}  // namespace editor
