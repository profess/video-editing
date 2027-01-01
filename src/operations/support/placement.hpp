// The make-room rule for placing a clip without overlap (plans/completed/04 §2.1, §4.2).
#pragma once

#include <optional>
#include <string>

#include "operations/operation.hpp"

namespace editor {

/// The part of a file to place. Without an end it goes to the file's end, and a still lasts its
/// natural length.
struct SourceRange {
  const std::string& asset_id;
  Ms in_ms = 0;
  std::optional<Ms> out_ms;
};

/// The file for a clip on `track`. Rejects unknown files and files of the wrong kind.
const AssetInfo& usable_asset(const std::string& op, const Track& track,
                              const std::string& asset_id, const EditContext& context,
                              const std::string& path = "");

/// Rejects a range that isn't in the file.
void check_source_range(const std::string& op, const AssetInfo& asset, Ms in, Ms out,
                        const std::string& field);

/// A clip for `track`, still without an id and at time 0. Rejects unknown files, files of the
/// wrong kind, and impossible or too short ranges. `path` goes in front of the fields' names.
Clip new_clip(const ProjectDocument& document, const std::string& op, const Track& track,
              const SourceRange& range, const EditContext& context, const std::string& path = "");

/// `make_room` and `overwrite` exclude each other.
void check_one_way(const std::string& op, bool make_room, bool overwrite);

/// Makes room on `track` for a clip dropped at `drop` and returns where the clip starts. The
/// caller adds the clip.
///
/// `drop` is measured on the timeline as it is now. `lifted` is the clip being moved within
/// `track`, still with its old times but already taken off the track; null for a new clip or one
/// arriving from another track.
///
/// - Dropped inside another clip (start <= drop < end): inserted at that clip's nearest edge
///   (ties go to the start). A moved clip's old slot closes first; everything from the insert
///   point moves right by `duration`.
/// - Dropped in empty space: lands exactly at `drop`. If the next clip starts too early, it and
///   everything after it move right by the shortfall. A moved clip's old slot stays.
///
/// Other tracks follow through the sync-lock ripple, which may be blocked.
Ms make_room(ProjectDocument& document, const std::string& op, const Track& track, Ms drop,
             Ms duration, const Clip* lifted = nullptr,
             const std::optional<std::string>& excluded_track = std::nullopt);

}  // namespace editor
