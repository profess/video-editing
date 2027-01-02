// The project document, schema v2: the single source of truth for a project's timeline.
// The JSON began as the web app's (plans/12 D10(b), D11).
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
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

// What a clip can have beyond its times. Absent means "as usual"; `document/properties.hpp` reads
// them. `set_clip_properties` takes the same types, so this is the only list of their limits.
using SpeedPercent = IntBetween<10, 1600>;
using ClipFit = rfl::Literal<"contain", "cover", "stretch">;
using VolumePercent =
    rfl::Description<"Volume in percent; default 100.", std::optional<IntBetween<0, 400>>>;
using ClipMuted = rfl::Description<"Silence this clip; default false.", std::optional<bool>>;
using FadeIn = rfl::Description<"The sound rises over this time (ms) at the clip's start.",
                                std::optional<rfl::Validator<Ms, rfl::Minimum<0>>>>;
using FadeOut = rfl::Description<"The sound falls over this time (ms) at the clip's end.",
                                 std::optional<rfl::Validator<Ms, rfl::Minimum<0>>>>;
using PanPercent = rfl::Description<
    "Further left below 0, further right above, -100 and 100 only one side; "
    "default 0.",
    std::optional<IntBetween<-100, 100>>>;
using Channels = rfl::Literal<"stereo", "left", "right", "mono", "swapped">;
using ClipChannels = rfl::Description<
    "stereo (default). left, right: this channel of the file on both sides, if a voice is only on "
    "one. mono: both channels on both sides. swapped.",
    std::optional<Channels>>;
using OpacityPercent =
    rfl::Description<"Opacity of the picture in percent; default 100. Video tracks only.",
                     std::optional<IntBetween<0, 100>>>;
using ScalePercent = rfl::Description<
    "Size in percent of the size that `fit` gives; default 100. Video tracks only.",
    std::optional<IntBetween<10, 1000>>>;
using XPercent = rfl::Description<
    "How far right of the centre, in percent of the video's width; default 0. Video tracks only.",
    std::optional<IntBetween<-100, 100>>>;
using YPercent = rfl::Description<
    "How far below the centre, in percent of the video's height; default 0. Video tracks only.",
    std::optional<IntBetween<-100, 100>>>;
using RotationDegrees = rfl::Description<"Degrees clockwise; default 0. Video tracks only.",
                                         std::optional<IntBetween<-360, 360>>>;
using FitMode = rfl::Description<
    "contain: the whole picture (default). cover: fills the video, cutting off edges. stretch: "
    "fills it without keeping the shape. Video tracks only.",
    std::optional<ClipFit>>;

using BrightnessPercent =
    rfl::Description<"Brighter above 0, darker below; default 0. Video tracks only.",
                     std::optional<IntBetween<-100, 100>>>;
using ContrastPercent =
    rfl::Description<"More contrast above 0, less below; default 0. Video tracks only.",
                     std::optional<IntBetween<-100, 100>>>;
using SaturationPercent = rfl::Description<
    "Stronger colours above 0, weaker below, -100 is black and white; default 0. Video tracks "
    "only.",
    std::optional<IntBetween<-100, 100>>>;
using WarmthPercent = rfl::Description<
    "Warmer (more orange) above 0, cooler (more blue) below; default 0. Video "
    "tracks only.",
    std::optional<IntBetween<-100, 100>>>;
using ShakePercent = rfl::Description<
    "Shakes the picture like a camera in an earthquake, 100 the most; default 0. Video tracks "
    "only.",
    std::optional<IntBetween<0, 100>>>;

using FlipX = rfl::Description<
    "Turn the picture around, left to right (a mirror image); default false. Video tracks only.",
    std::optional<bool>>;
using FlipY =
    rfl::Description<"Turn it upside down as a reflection; default false. Video tracks only.",
                     std::optional<bool>>;
using Disabled = rfl::Description<
    "Switch the clip off: it is neither seen nor heard, but keeps its place; default false.",
    std::optional<bool>>;

using TransitionType =
    rfl::Literal<"dissolve", "dip_to_black", "dip_to_white", "crossfade", "wipe", "clock_wipe",
                 "barn_doors", "iris", "blinds", "noise_wipe", "push", "slide", "whip", "zoom_in",
                 "zoom_out", "spin", "dip_to_color", "film_dissolve", "flash", "blur_dissolve",
                 "glitch_cut">;
using TransitionAngle =
    rfl::Description<"Direction in which it moves: 0 to the right, 90 down, 180 to the left.",
                     std::optional<IntBetween<0, 360>>>;
using TransitionColor = rfl::Description<"#RRGGBB", std::optional<Color>>;
using TransitionEasing =
    rfl::Description<"How its speed changes.",
                     std::optional<rfl::Literal<"linear", "ease_in", "ease_out", "ease_in_out">>>;
/// What was asked for. `document/transitions.hpp` says what plays, `transition_kinds.hpp` which
/// settings a type has. They are absent at its usual values.
struct TransitionIn {
  TransitionType type;
  rfl::Validator<Ms, rfl::Minimum<1>> duration_ms = 500;
  TransitionAngle angle_degrees = {};
  TransitionColor color = {};
  TransitionEasing easing = {};
};

using AnimatedProperty = rfl::Literal<"opacity_percent", "scale_percent", "x_percent", "y_percent",
                                      "volume_percent", "rotation_degrees", "brightness_percent",
                                      "contrast_percent", "saturation_percent", "warmth_percent">;
using Easing =
    rfl::Literal<"linear", "ease_in", "ease_out", "ease_in_out", "hold", "overshoot", "bounce">;
struct Keyframe {
  /// Clips: a time of the source. Texts and shapes: from the item's start.
  Ms at_ms = 0;
  int value = 0;
  /// How it goes on to the next one.
  rfl::DefaultVal<Easing> easing;
};
/// At least one keyframe, in order of time. An item has at most one for each property, and while
/// it has one, the constant field is absent.
struct Animation {
  AnimatedProperty property;
  std::vector<Keyframe> keyframes;
};
using AnimationsField =
    rfl::Description<"Values that change while it plays. Absent if there are none.",
                     std::optional<std::vector<Animation>>>;

/// A moment of a clip and what it shows then. Between two points time runs evenly.
struct TimePoint {
  /// From the clip's start.
  Ms at_ms = 0;
  Ms source_ms = 0;
  rfl::Description<"From here to the next point a loop starts again. Absent if not.",
                   std::optional<bool>>
      jump = std::optional<bool>();
};

/// A clip's speed, and how long it is on the timeline because of it.
struct Retime {
  SpeedPercent speed_percent = SpeedPercent(100);
  Ms duration_ms = 0;
  rfl::Description<
      "For a speed that changes, or time that doesn't run forwards. Then speed_percent is 100, or "
      "the speed of a clip that was turned around as a whole.",
      std::optional<std::vector<TimePoint>>>
      points = std::optional<std::vector<TimePoint>>();
};

// Fields in rfl::DefaultVal may be missing from the JSON. Any other field is required; the
// initializers on `name` only exist because reflect-cpp default-constructs the struct first.

/// Output settings of a project. `parse_document` also checks the rules that span fields.
struct ProjectSettings {
  rfl::DefaultVal<IntBetween<16, 3840>> width = IntBetween<16, 3840>(1920);
  rfl::DefaultVal<IntBetween<16, 3840>> height = IntBetween<16, 3840>(1080);
  rfl::DefaultVal<IntBetween<24, 240>> fps = IntBetween<24, 240>(60);
};

using EffectType =
    rfl::Literal<"exposure", "tint", "highlights", "shadows", "vibrance", "fade", "colorize",
                 "split_tone", "keep_color", "invert", "posterize", "blur", "motion_blur",
                 "zoom_blur", "sharpen", "glow", "vignette", "grain", "pixelate", "mirror",
                 "rgb_split", "scan_lines", "glitch", "edges", "wave", "chroma_key", "luma_key">;
using EffectEnabled =
    rfl::Description<"false switches it off and keeps it; default true.", std::optional<bool>>;
using EffectAmount =
    rfl::Description<"How strong it is, in percent.", std::optional<IntBetween<-100, 100>>>;
using EffectSize =
    rfl::Description<"How large or wide it is, in percent.", std::optional<IntBetween<0, 100>>>;
using EffectAngle = rfl::Description<"Its direction, in degrees clockwise from the right.",
                                     std::optional<IntBetween<0, 360>>>;
using EffectHue =
    rfl::Description<"Its colour: 0 red, 120 green, 240 blue.", std::optional<IntBetween<0, 360>>>;
/// "person" is every person in the picture, found by looking at it (plan 31).
using MaskShape = rfl::Literal<"rectangle", "ellipse", "person">;
/// In thousandths of the file's upright picture: 0 to 1000 is inside it. x and y are the middle. A
/// width of 0 means that the area isn't there until the next place.
struct AreaPlace {
  /// A time of the source.
  Ms at_ms = 0;
  int x = 500;
  int y = 500;
  int width = 500;
  int height = 500;
};
using MaskCorner = rfl::Description<"Round corners of a rectangle, of its shorter side.",
                                    std::optional<IntBetween<0, 50>>>;
using MaskRotation =
    rfl::Description<"Clockwise; default 0.", std::optional<IntBetween<-360, 360>>>;
struct MaskArea {
  MaskShape shape;
  /// By source time. A single one has the time 0 and never moves. A person has none.
  std::vector<AreaPlace> places;
  MaskCorner corner_percent = {};
  MaskRotation rotation_degrees = {};
};
using MaskFeather =
    rfl::Description<"Soft edge, in percent of the picture's height, half of it on each side.",
                     std::optional<IntBetween<0, 50>>>;
using MaskInverted =
    rfl::Description<"true: everything but the areas; default false.", std::optional<bool>>;
/// The part of a file, in source time, in which the places are known; both ends belong to it. If
/// they are equal nothing is known. Outside of it the mask counts as the whole picture.
struct SearchedRange {
  Ms start_ms = 0;
  Ms end_ms = 0;
};
/// A part of a picture. `document/masks.hpp` reads it.
struct Mask {
  /// Together they are one area.
  std::vector<MaskArea> areas;
  MaskFeather feather_percent = {};
  MaskInverted inverted = {};
  /// Only on effects, for places that were found by looking at the pictures.
  rfl::Description<"Where in the file the places are known.", std::optional<SearchedRange>>
      searched = std::optional<SearchedRange>();
};

/// Something done to a clip's picture. `document/effects.hpp` says which settings a type has.
struct Effect {
  EffectType type;
  EffectEnabled enabled = {};
  EffectAmount amount_percent = {};
  EffectSize size_percent = {};
  EffectAngle angle_degrees = {};
  EffectHue hue_degrees = {};
  rfl::Description<"Where it works. Absent for the whole picture.", std::optional<Mask>> mask =
      std::optional<Mask>();
  /// At times of the source. While there are some, `amount_percent` is absent.
  rfl::Description<"An amount that changes while the clip plays.",
                   std::optional<std::vector<Keyframe>>>
      amount_keyframes = std::optional<std::vector<Keyframe>>();
};
using EffectsField = rfl::Description<
    "What is done to the picture, in this order. Absent if there is nothing. "
    "Video tracks only.",
    std::optional<std::vector<Effect>>>;

using SoundEffectType =
    rfl::Literal<"reduce_noise", "remove_hum", "high_pass", "low_pass", "bass", "presence",
                 "treble", "deess", "compress", "gate", "echo", "room", "telephone", "pitch">;
using EffectFrequency = rfl::Description<"In Hz.", std::optional<IntBetween<20, 20000>>>;
using EffectTime =
    rfl::Description<"Between two echoes, in ms.", std::optional<IntBetween<50, 1000>>>;
using EffectSemitones = rfl::Description<"Lower below 0, higher above; 12 are an octave.",
                                         std::optional<IntBetween<-12, 12>>>;
/// Something done to a clip's sound. `document/sound_effects.hpp` says which settings a type has.
struct SoundEffect {
  SoundEffectType type;
  EffectEnabled enabled = {};
  EffectAmount amount_percent = {};
  EffectFrequency frequency_hz = {};
  EffectTime time_ms = {};
  EffectSemitones semitones = {};
};
using SoundEffectsField =
    rfl::Description<"What is done to the sound, in this order. Absent if there is nothing.",
                     std::optional<std::vector<SoundEffect>>>;

/// What a file made from the original should be like (plan 29). Absent fields: nothing.
/// `document/processing.hpp` reads them.
struct Processing {
  rfl::Description<"How calm a shaky picture becomes.", std::optional<IntBetween<1, 100>>>
      stabilise_percent = {};
  rfl::Description<"How much of the picture's noise goes.", std::optional<IntBetween<1, 100>>>
      picture_noise_percent = {};
  rfl::Description<"Whole pictures from interlaced ones.", std::optional<bool>> deinterlace = {};
  rfl::Description<"More pictures for slow motion.", std::optional<bool>> smooth_motion = {};
  rfl::Description<"How much of all but the voice goes.", std::optional<IntBetween<1, 100>>>
      isolate_voice_percent = {};
};

/// A range of a source asset placed on a video or audio track.
struct Clip {
  std::string id;
  std::string asset_id;
  Ms timeline_start_ms = 0;
  Ms source_in_ms = 0;
  Ms source_out_ms = 0;
  rfl::Description<"Absent at the usual speed. Video tracks only.", std::optional<Retime>> retime =
      std::optional<Retime>();
  VolumePercent volume_percent = {};
  ClipMuted muted = {};
  FadeIn fade_in_ms = {};
  FadeOut fade_out_ms = {};
  PanPercent pan_percent = {};
  ClipChannels channels = {};
  OpacityPercent opacity_percent = {};
  ScalePercent scale_percent = {};
  XPercent x_percent = {};
  YPercent y_percent = {};
  RotationDegrees rotation_degrees = {};
  FitMode fit = {};
  BrightnessPercent brightness_percent = {};
  ContrastPercent contrast_percent = {};
  SaturationPercent saturation_percent = {};
  WarmthPercent warmth_percent = {};
  ShakePercent shake_percent = {};
  FlipX flip_x = {};
  FlipY flip_y = {};
  Disabled disabled = {};
  EffectsField effects = {};
  SoundEffectsField sound_effects = {};
  rfl::Description<
      "The part of the picture that is shown. Absent for all of it. Video tracks only.",
      std::optional<Mask>>
      mask = std::optional<Mask>();
  rfl::Description<"How this clip follows the one before it. Absent for a hard cut.",
                   std::optional<TransitionIn>>
      transition_in = std::optional<TransitionIn>();
  AnimationsField animations = {};
  rfl::Description<"Files to make from the original. Absent if there are none.",
                   std::optional<Processing>>
      processing = std::optional<Processing>();
};

// Of a whole track's sound. Absent at the usual value; `sound_of` in `document/properties.hpp`
// reads them.
using DuckPercent = rfl::Description<
    "This track gets quieter by this much while other tracks are heard, as music under speech; "
    "default 0.",
    std::optional<IntBetween<0, 100>>>;

struct VideoTrack {
  rfl::Literal<"video"> kind;
  std::string id;
  TrackName name = TrackName("Main");
  rfl::DefaultVal<Locked> locked = Locked(false);
  rfl::DefaultVal<SyncLock> sync_lock = SyncLock(true);
  rfl::DefaultVal<HiddenVideo> hidden = HiddenVideo(false);
  rfl::DefaultVal<MutedVideo> muted = MutedVideo(false);
  VolumePercent volume_percent = {};
  PanPercent pan_percent = {};
  DuckPercent duck_percent = {};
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
  VolumePercent volume_percent = {};
  PanPercent pan_percent = {};
  DuckPercent duck_percent = {};
  rfl::DefaultVal<std::vector<Clip>> clips;
};

// How a text looks beyond its size, colour, place and box. Absent means "as usual";
// `document/text_style.hpp` reads them. `set_text_style` takes the same types.
using TextFont = rfl::Description<
    "Default dejavu_sans.",
    std::optional<rfl::Literal<"dejavu_sans", "helvetica_neue", "avenir_next", "futura", "georgia",
                               "didot", "american_typewriter", "menlo", "impact", "arial_rounded",
                               "marker_felt", "chalkboard">>>;
using TextBold = rfl::Description<"Default false.", std::optional<bool>>;
using TextItalic = rfl::Description<"Default false.", std::optional<bool>>;
using TextAlign = rfl::Description<"Of the lines within the block; default left.",
                                   std::optional<rfl::Literal<"left", "center", "right">>>;
using TextX = rfl::Description<"Right of `position`, in percent of the video's width.",
                               std::optional<IntBetween<-100, 100>>>;
using TextY = rfl::Description<"Below `position`, in percent of the video's height.",
                               std::optional<IntBetween<-100, 100>>>;
using TextWidth =
    rfl::Description<"Lines are broken at this part of the video's width. Absent: never.",
                     std::optional<IntBetween<10, 100>>>;
using TextRotation =
    rfl::Description<"Clockwise; default 0.", std::optional<IntBetween<-360, 360>>>;
using LetterSpacing =
    rfl::Description<"Of the font size; default 0.", std::optional<IntBetween<-20, 100>>>;
using LineSpacing =
    rfl::Description<"Of the usual distance; default 100.", std::optional<IntBetween<50, 300>>>;
using TextUppercase = rfl::Description<"Show capitals only.", std::optional<bool>>;
using OutlinePercent =
    rfl::Description<"Line around the letters, of the font size; default 0: none. Usually 8.",
                     std::optional<IntBetween<0, 30>>>;
using OutlineColor = rfl::Description<"Default #000000.", std::optional<Color>>;
using ShadowPercent = rfl::Description<"Of the font size; default 0, usually 5 to 10.",
                                       std::optional<IntBetween<0, 30>>>;
using BoxColor = rfl::Description<"Of `background`; default #000000.", std::optional<Color>>;
using BoxOpacity =
    rfl::Description<"Of `background`; default 50.", std::optional<IntBetween<0, 100>>>;
using BoxCorner =
    rfl::Description<"Round corners, of the box's height.", std::optional<IntBetween<0, 50>>>;
using HighlightColor =
    rfl::Description<"Colour of the word being said, in captions.", std::optional<Color>>;
using HighlightBoxColor = rfl::Description<"Box behind the word being said.", std::optional<Color>>;
using TextEnter =
    rfl::Description<"How it appears, in a quarter of a second; type and words take longer.",
                     std::optional<rfl::Literal<"none", "fade", "pop", "rise", "type", "words">>>;
using TextLeave = rfl::Description<"How it disappears.",
                                   std::optional<rfl::Literal<"none", "fade", "pop", "rise">>>;

struct TextStyle {
  rfl::DefaultVal<FontSize> font_size = FontSize(IntBetween<8, 400>(64));
  rfl::DefaultVal<TextColor> color = TextColor(Color(std::string("#FFFFFF")));
  rfl::DefaultVal<TextPosition> position = TextPosition::make<"bottom">();
  rfl::DefaultVal<Background> background = Background(false);
  TextFont font = {};
  TextBold bold = {};
  TextItalic italic = {};
  TextAlign align = {};
  TextX x_percent = {};
  TextY y_percent = {};
  TextWidth width_percent = {};
  TextRotation rotation_degrees = {};
  LetterSpacing letter_spacing_percent = {};
  LineSpacing line_spacing_percent = {};
  TextUppercase uppercase = {};
  OutlinePercent outline_percent = {};
  OutlineColor outline_color = {};
  ShadowPercent shadow_percent = {};
  BoxColor box_color = {};
  BoxOpacity box_opacity_percent = {};
  BoxCorner box_corner_percent = {};
  HighlightColor highlight_color = {};
  HighlightBoxColor highlight_box_color = {};
  TextEnter enter = {};
  TextLeave leave = {};
};

/// When a word of a text is said, from the start of the text.
struct WordTime {
  Ms start_ms = 0;
  Ms end_ms = 0;
};
using WordTimes = rfl::Description<
    "Of captions: when each word of `text` is said, in ms from the start of the text.",
    std::optional<std::vector<WordTime>>>;

struct TextItem {
  rfl::DefaultVal<rfl::Literal<"text">> kind;
  std::string id;
  std::string text;
  Ms timeline_start_ms = 0;
  Ms duration_ms = 0;
  rfl::DefaultVal<TextStyle> style;
  AnimationsField animations = {};
  WordTimes words = {};
};

// A shape's look. Absent means "as usual"; `document/shapes.hpp` reads them. Sizes and places are
// decimals, because 1 percent of a canvas is too coarse for a thin bar.
template <auto Min, auto Max>
using DecimalBetween = rfl::Validator<double, rfl::Minimum<Min>, rfl::Maximum<Max>>;

using ShapeKind = rfl::Literal<"rectangle", "ellipse", "triangle", "star", "arrow">;
using ShapeX =
    rfl::Description<"Its middle, right of the video's middle, in percent of the video's width.",
                     std::optional<DecimalBetween<-200, 200>>>;
using ShapeY = rfl::Description<"Its middle, below the video's middle, in percent of the height.",
                                std::optional<DecimalBetween<-200, 200>>>;
using ShapeWidth = rfl::Description<"In percent of the video's width; default 30.",
                                    std::optional<DecimalBetween<0.1, 300>>>;
using ShapeHeight = rfl::Description<"In percent of the video's height; default 30.",
                                     std::optional<DecimalBetween<0.1, 300>>>;
using ShapeRotation =
    rfl::Description<"Clockwise; default 0.", std::optional<IntBetween<-360, 360>>>;
using ShapeOpacity = rfl::Description<"Default 100.", std::optional<IntBetween<0, 100>>>;
using ShapeColor = rfl::Description<"#RRGGBB; default #FFFFFF.", std::optional<Color>>;
using SecondColor =
    rfl::Description<"Then a gradient goes from `color` to this one.", std::optional<Color>>;
using GradientDegrees =
    rfl::Description<"Direction of the gradient: 0 to the right (default), 90 down.",
                     std::optional<IntBetween<0, 360>>>;
using CornerPercent = rfl::Description<"Round corners of a rectangle, of its shorter side.",
                                       std::optional<IntBetween<0, 50>>>;
using ShapeOutline =
    rfl::Description<"Line inside the edge, in percent of the video's height; default 0: none.",
                     std::optional<DecimalBetween<0, 20>>>;
using ShapeFilled = rfl::Description<"false: only the outline; default true.", std::optional<bool>>;
using ShapeReveal = rfl::Description<
    "Grows in this direction from nothing to whole while it is shown, like a progress bar.",
    std::optional<rfl::Literal<"none", "right", "left", "down", "up">>>;

struct ShapeStyle {
  ShapeX x_percent = {};
  ShapeY y_percent = {};
  ShapeWidth width_percent = {};
  ShapeHeight height_percent = {};
  ShapeRotation rotation_degrees = {};
  ShapeOpacity opacity_percent = {};
  ShapeColor color = {};
  SecondColor second_color = {};
  GradientDegrees gradient_degrees = {};
  CornerPercent corner_percent = {};
  ShapeOutline outline_percent = {};
  OutlineColor outline_color = {};
  ShapeFilled filled = {};
  ShapeReveal reveal = {};
};

struct ShapeItem {
  std::string id;
  ShapeKind shape;
  Ms timeline_start_ms = 0;
  Ms duration_ms = 0;
  ShapeStyle style;
  AnimationsField animations = {};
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
  /// Absent instead of false. At most one track has it.
  rfl::Description<"This track holds the spoken words, made by `add_captions`.",
                   std::optional<bool>>
      captions = std::optional<bool>();
  /// Below the texts of the track; the later ones on top.
  rfl::Description<"Absent if there are none.", std::optional<std::vector<ShapeItem>>> shapes =
      std::optional<std::vector<ShapeItem>>();
};

using Track = rfl::TaggedUnion<"kind", VideoTrack, AudioTrack, OverlayTrack>;
using SchemaVersion = rfl::Validator<int, rfl::EqualTo<kSchemaVersion>>;

/// The sound of the whole video.
struct ProjectSound {
  VolumePercent volume_percent = {};
};

/// `tracks` order is the visual stacking order, bottom to top.
struct ProjectDocument {
  rfl::DefaultVal<SchemaVersion> schema_version = SchemaVersion(kSchemaVersion);
  ProjectSettings settings;
  std::vector<Track> tracks;
  rfl::Description<"Absent at the usual volume.", std::optional<ProjectSound>> sound =
      std::optional<ProjectSound>();
};

}  // namespace editor
