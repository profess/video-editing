// Showing a file made from the original in place of it (plan 29 §4.3): which time to ask it for.
#pragma once

#include <cstdint>
#include <set>
#include <string>

#include "document/document.hpp"
#include "document/rate.hpp"
#include "media/made_file.hpp"
#include "playback/scene.hpp"

namespace editor {

/// The clip's made picture, or null: the original.
const MadeFile* made_picture(const MadeByClip& made, const std::string& clip_id);

/// The clips that ask for more pictures than their original has.
std::set<std::string> smooth_clips(const ProjectDocument& document);

/// When the picture to show lies in the file that is open, in µs from its start. `made` is null
/// for the original. With `smooth` the exact time counts, because there are pictures between the
/// frames.
std::int64_t picture_time_us(std::int64_t source_frame, double source_ms, Rate rate,
                             const MadeFile* made, bool smooth);
/// Of a layer. Backwards the exact time counts one picture earlier, as `source_frame` does.
std::int64_t picture_time_us(const VideoLayer& layer, Rate rate, const MadeFile* made, bool smooth);

/// Whether the clip's own mask, or that of one of the layer's effects, is a person.
bool shows_person(const VideoLayer& layer);
/// How many pictures of an outline to keep: they are small. Backwards as many as of the picture.
inline constexpr std::size_t kOutlinePictures = 32;
/// The decoder of a clip's outline, by that of its picture, and the other way round. That of a
/// picture stays as it is.
std::string outline_key(const std::string& decoder);
std::string picture_key(const std::string& key);
/// A time in the clip's picture file, `picture` or if that is null the original, as a time in its
/// outline. In µs.
std::int64_t outline_time_us(std::int64_t us, const MadeFile* picture, const MadeFile& outline);

}  // namespace editor
