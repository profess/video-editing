// Copies of clips, texts and shapes, for duplicating and pasting (plan 22 §4.2).
#include <algorithm>
#include <limits>
#include <set>

#include "document/transitions.hpp"
#include "operations/specs.hpp"
#include "operations/support/common.hpp"
#include "operations/support/make_spec.hpp"

namespace editor {
namespace {

using rfl::DefaultVal;
using rfl::Description;

constexpr const char* kOp = "copy_items";

struct CopyItemsParams {
  using Ids = rfl::Validator<std::vector<std::string>,
                             rfl::Size<rfl::AllOf<rfl::Minimum<1>, rfl::Maximum<100>>>>;
  Description<"Ids of the clips, texts and shapes.", Ids> item_ids =
      Ids(std::vector<std::string>(1));
  Description<"Where the earliest copy starts on the timeline (ms).", Ms> to_ms;
  DefaultVal<Description<
      "If a copied clip would overlap another one, insert the copies at the nearest cut and move "
      "everything after it right, instead of failing.",
      bool>>
      make_room;
};

/// What is copied from one track, in order of time.
struct Copies {
  std::string track_id;
  std::vector<Clip> clips;
  std::vector<ShapeItem> shapes;
  std::vector<TextItem> texts;

  bool empty() const { return clips.empty() && shapes.empty() && texts.empty(); }
};

struct Block {
  std::vector<Copies> tracks;
  Ms start = std::numeric_limits<Ms>::max();
  Ms end = 0;

  Ms length() const { return end - start; }
  void add(const auto& item) {
    start = std::min(start, item.timeline_start_ms);
    end = std::max(end, end_ms(item));
  }
};

void check_ids(const ProjectDocument& document, const std::vector<std::string>& ids) {
  std::set<std::string> known;
  for (const Track& track : document.tracks) {
    if (const auto* clips = clips_of(track)) {
      for (const Clip& clip : *clips) known.insert(clip.id);
    } else {
      for (const TextItem& item : *items_of(track)) known.insert(item.id);
      for (const ShapeItem& shape : shapes_of(track)) known.insert(shape.id);
    }
  }
  for (std::size_t i = 0; i < ids.size(); ++i) {
    if (known.contains(ids[i])) continue;
    throw OperationError(kOp, "item_not_found", "no clip, text or shape with id " + ids[i],
                         "item_ids." + std::to_string(i));
  }
}

Block take_copies(const ProjectDocument& document, const std::set<std::string>& ids) {
  Block block;
  const Ms min_ms = min_duration_ms(document);
  for (const Track& track : document.tracks) {
    Copies copies{.track_id = track_id(track)};
    if (const auto* clips = clips_of(track)) {
      for (std::size_t i = 0; i < clips->size(); ++i) {
        if (!ids.contains((*clips)[i].id)) continue;
        Clip copy = (*clips)[i];
        // Without the clip it belongs to, a transition would appear at a new neighbour.
        const Clip* before = clip_before(*clips, i, min_ms);
        if (!before || !ids.contains(before->id))
          copy.transition_in = std::optional<TransitionIn>();
        block.add(copy);
        copies.clips.push_back(std::move(copy));
      }
    } else {
      const auto take = [&](const auto& items, auto& into) {
        for (const auto& item : items) {
          if (!ids.contains(item.id)) continue;
          block.add(item);
          into.push_back(item);
        }
      };
      take(shapes_of(track), copies.shapes);
      take(*items_of(track), copies.texts);
    }
    if (copies.empty()) continue;
    check_unlocked(kOp, track);
    block.tracks.push_back(std::move(copies));
  }
  return block;
}

bool overlaps(const ProjectDocument& document, const Block& block, Ms shift) {
  return std::ranges::any_of(block.tracks, [&](const Copies& copies) {
    return std::ranges::any_of(copies.clips, [&](const Clip& copy) {
      return std::ranges::any_of(*clips_of(*find_track(document, copies.track_id)),
                                 [&](const Clip& other) {
                                   return copy.timeline_start_ms + shift < end_ms(other) &&
                                          other.timeline_start_ms < end_ms(copy) + shift;
                                 });
    });
  });
}

/// Moves everything from `to` on, or from the nearer edge of the clip there, and returns where the
/// block starts then.
Ms make_room(ProjectDocument& document, const Block& block, Ms to) {
  std::vector<std::string> edited;
  const Copies* first = nullptr;  // the track of the earliest clip
  for (const Copies& copies : block.tracks) {
    if (copies.clips.empty()) continue;
    edited.push_back(copies.track_id);
    if (!first || copies.clips.front().timeline_start_ms < first->clips.front().timeline_start_ms) {
      first = &copies;
    }
  }
  for (const Clip& clip : *clips_of(*find_track(document, first->track_id))) {
    const Ms start = clip.timeline_start_ms;
    const Ms end = end_ms(clip);
    if (to <= start || to >= end) continue;
    to = to - start <= end - to ? start : end;
    break;
  }
  ripple(document, kOp, edited, to, block.length());
  return to;
}

CreatedIds copy_items(ProjectDocument& document, const CopyItemsParams& p,
                      const EditContext& context) {
  const std::vector<std::string>& ids = raw(p.item_ids);
  check_ids(document, ids);
  Ms to = p.to_ms.value();
  check_not_negative(kOp, to, "to_ms");
  Block block = take_copies(document, {ids.begin(), ids.end()});
  if (raw(p.make_room) && overlaps(document, block, to - block.start)) {
    to = make_room(document, block, to);
  }
  CreatedIds created;
  for (Copies& copies : block.tracks) {
    Track& track = *find_track(document, copies.track_id);
    const auto place = [&](auto& copy) {
      copy.id = context.new_id();
      copy.timeline_start_ms += to - block.start;
      created.push_back(copy.id);
    };
    for (Clip& copy : copies.clips) {
      place(copy);
      try {
        check_overlap(kOp, track, copy, "to_ms");
      } catch (const OperationError& error) {
        if (!raw(p.make_room)) throw;
        throw OperationError(kOp, error.rule,
                             std::string(error.what()) + "; copy the tracks one at a time",
                             error.field);
      }
      clips_of(track)->push_back(std::move(copy));
    }
    for (ShapeItem& copy : copies.shapes) {
      place(copy);
      shape_list(track).push_back(std::move(copy));
    }
    for (TextItem& copy : copies.texts) {
      place(copy);
      items_of(track)->push_back(std::move(copy));
    }
  }
  return created;
}

}  // namespace

OperationSpec copy_items_spec() {
  return edit_spec<CopyItemsParams>(
      kOp,
      "Copies clips, texts and shapes to another time on their own tracks, with all their "
      "properties, "
      "effects and animations, and with the same distances between them. For a new part of a file "
      "use add_clip.",
      copy_items);
}

}  // namespace editor
