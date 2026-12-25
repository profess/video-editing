// The project document, schema v2: the single source of truth for a project's timeline.
// Same JSON as the web app's `backend/app/domain/document.py` (plans/12 D10(b), D11).
#pragma once

#include <cstddef>
#include <cstdint>
#include <rfl.hpp>
#include <string>
#include <vector>

namespace editor {

/// A time or duration in integer milliseconds. Never a float, never seconds.
using Ms = std::int64_t;

inline constexpr int kSchemaVersion = 2;
inline constexpr std::int64_t kMaxPixelRate = 1920LL * 1080 * 240;

/// Limits a string's length in characters (Unicode code points), as Pydantic does.
/// rfl::Size alone would count UTF-8 bytes.
template <std::size_t Min, std::size_t Max>
struct Characters {
  using Limits = rfl::AllOf<rfl::Minimum<Min>, rfl::Maximum<Max>>;

  static rfl::Result<std::string> validate(const std::string& text) {
    std::size_t count = 0;
    for (const char byte : text) count += (static_cast<unsigned char>(byte) & 0xC0) != 0x80;
    return Limits::validate(count).transform([&](const auto&) { return text; });
  }

  template <class T>
  static rfl::parsing::schema::ValidationType to_schema() {
    return rfl::Size<Limits>::template to_schema<T>();
  }
};

template <int Min, int Max>
using IntBetween = rfl::Validator<int, rfl::Minimum<Min>, rfl::Maximum<Max>>;

using Color = rfl::Pattern<R"(^#[0-9A-Fa-f]{6}$)", "Color">;
using TextPosition = rfl::Literal<"top", "center", "bottom">;
using TrackName = rfl::Validator<std::string, Characters<1, 64>>;

using Locked = rfl::Description<"No operation may change this track's items.", bool>;
using SyncLock = rfl::Description<"Moves with ripple edits made on other tracks.", bool>;
using HiddenVideo = rfl::Description<"Hide the picture.", bool>;
using HiddenOverlay = rfl::Description<"Hide the overlays.", bool>;
using MutedVideo = rfl::Description<"Silence source audio.", bool>;
using MutedAudio = rfl::Description<"Silence the track.", bool>;
using FontSize = rfl::Description<"Pixels at project height.", IntBetween<8, 400>>;
using TextColor = rfl::Description<"#RRGGBB", Color>;
using Background = rfl::Description<"Semi-transparent black box behind text.", bool>;

// Fields in rfl::DefaultVal may be missing from the JSON. Any other field is required; the
// initializers on `name` only exist because reflect-cpp default-constructs the struct first.

/// Output settings of a project. `parse_document` also checks the rules that span fields.
struct ProjectSettings {
  rfl::DefaultVal<IntBetween<16, 3840>> width = IntBetween<16, 3840>(1920);
  rfl::DefaultVal<IntBetween<16, 2160>> height = IntBetween<16, 2160>(1080);
  rfl::DefaultVal<IntBetween<24, 240>> fps = IntBetween<24, 240>(60);
};

/// A range of a source asset placed on a video or audio track.
struct Clip {
  std::string id;
  std::string asset_id;
  Ms timeline_start_ms = 0;
  Ms source_in_ms = 0;
  Ms source_out_ms = 0;
};

struct VideoTrack {
  rfl::Literal<"video"> kind;
  std::string id;
  TrackName name = TrackName("Main");
  rfl::DefaultVal<Locked> locked = Locked(false);
  rfl::DefaultVal<SyncLock> sync_lock = SyncLock(true);
  rfl::DefaultVal<HiddenVideo> hidden = HiddenVideo(false);
  rfl::DefaultVal<MutedVideo> muted = MutedVideo(false);
  rfl::DefaultVal<std::vector<Clip>> clips;
};

/// Mixed into the output; its position in the track list doesn't matter.
struct AudioTrack {
  rfl::Literal<"audio"> kind;
  std::string id;
  TrackName name = TrackName("Audio");
  rfl::DefaultVal<Locked> locked = Locked(false);
  rfl::DefaultVal<SyncLock> sync_lock = SyncLock(true);
  rfl::DefaultVal<MutedAudio> muted = MutedAudio(false);
  rfl::DefaultVal<std::vector<Clip>> clips;
};

struct TextStyle {
  rfl::DefaultVal<FontSize> font_size = FontSize(IntBetween<8, 400>(64));
  rfl::DefaultVal<TextColor> color = TextColor(Color(std::string("#FFFFFF")));
  rfl::DefaultVal<TextPosition> position = TextPosition::make<"bottom">();
  rfl::DefaultVal<Background> background = Background(false);
};

struct TextItem {
  rfl::DefaultVal<rfl::Literal<"text">> kind;
  std::string id;
  std::string text;
  Ms timeline_start_ms = 0;
  Ms duration_ms = 0;
  rfl::DefaultVal<TextStyle> style;
};

/// Items drawn over the tracks below it.
struct OverlayTrack {
  rfl::Literal<"overlay"> kind;
  std::string id;
  TrackName name = TrackName("Text");
  rfl::DefaultVal<Locked> locked = Locked(false);
  rfl::DefaultVal<SyncLock> sync_lock = SyncLock(true);
  rfl::DefaultVal<HiddenOverlay> hidden = HiddenOverlay(false);
  rfl::DefaultVal<std::vector<TextItem>> items;
};

using Track = rfl::TaggedUnion<"kind", VideoTrack, AudioTrack, OverlayTrack>;
using SchemaVersion = rfl::Validator<int, rfl::EqualTo<kSchemaVersion>>;

/// `tracks` order is the visual stacking order, bottom to top.
struct ProjectDocument {
  rfl::DefaultVal<SchemaVersion> schema_version = SchemaVersion(kSchemaVersion);
  ProjectSettings settings;
  std::vector<Track> tracks;
};

}  // namespace editor
