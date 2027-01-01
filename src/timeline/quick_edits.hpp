// What the commands of the menus and keys mean as operations, for what is selected and where the
// playhead is (plan 22 §4.5). No operations: the command isn't possible now.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "timeline/drag.hpp"

namespace editor {

using Requests = std::vector<OperationRequest>;

/// An item and its track. Exactly one of `clip`, `text` and `shape` is set.
struct PlacedItem {
  const Track* track = nullptr;
  const Clip* clip = nullptr;
  const TextItem* text = nullptr;
  const ShapeItem* shape = nullptr;

  const std::string& id() const { return clip ? clip->id : text ? text->id : shape->id; }
  Ms start() const {
    return clip   ? clip->timeline_start_ms
           : text ? text->timeline_start_ms
                  : shape->timeline_start_ms;
  }
  Ms end() const { return clip ? end_ms(*clip) : text ? end_ms(*text) : end_ms(*shape); }
};
/// Null if there is none with this id.
std::optional<PlacedItem> find_item(const ProjectDocument& document, const std::string& id);
/// In the order of `ids`, without those that are gone.
std::vector<PlacedItem> find_items(const ProjectDocument& document,
                                   const std::vector<std::string>& ids);
/// Every item of one track between two of its items, both included, in order of time. Only `to` if
/// they are on different tracks.
std::vector<std::string> items_between(const ProjectDocument& document, const std::string& from,
                                       const std::string& to);

/// With `ripple`, all must be on one track: the first gap would block the next one otherwise.
Requests delete_items(const std::vector<PlacedItem>& items, bool ripple);

/// `at` is the playhead on a frame in all of these.
/// Cuts off what lies before (`trim_start`) or after it: of the given clip if it is inside, else of
/// the main track's clip there. Only on the main track what follows moves along.
Requests trim_to_playhead(const ProjectDocument& document, const EditContext& context,
                          const std::optional<PlacedItem>& selected, DragKind edge, Ms at);
/// Brings the edge that is nearer to the playhead there, as far as the file goes.
Requests extend_to_playhead(const ProjectDocument& document, const EditContext& context,
                            const PlacedItem& item, Ms at);
/// Every clip there on an unlocked track, but for pieces shorter than a frame.
Requests split_all_tracks(const ProjectDocument& document, Ms at);
/// The text, if the playhead is inside it.
Requests split_text_at(const PlacedItem& item, Ms at);
/// The nearest cut on the clip's track moves there.
Requests roll_to_playhead(const ProjectDocument& document, const PlacedItem& item, Ms at);

Requests slip_by_frames(const ProjectDocument& document, const PlacedItem& item, int frames);
Requests slide_by_frames(const ProjectDocument& document, const PlacedItem& item, int frames);

/// Clips with a touching clip before them.
std::vector<std::string> with_clip_before(const ProjectDocument& document,
                                          const std::vector<PlacedItem>& items);
/// One clip is joined with the one before it; of several, those whose clip before is given too.
/// The same for texts, which must all be on one track, at most 20.
Requests join_items(const ProjectDocument& document, const std::vector<PlacedItem>& items);

/// All properties that each target can have. From a text to texts, and from a shape to shapes: how
/// it looks.
Requests paste_properties(const PlacedItem& from, const std::vector<PlacedItem>& targets);

/// `set_text_style` for any number of texts.
Requests style_texts(const std::vector<std::string>& ids, const rfl::Generic& style);

/// A list of ids as a param.
rfl::Generic id_list(const std::vector<std::string>& ids);

}  // namespace editor
