#include "app/editor/editor_session.hpp"

#include <QFile>
#include <QFileInfo>
#include <algorithm>
#include <cmath>
#include <map>
#include <span>
#include <utility>

#include "agent/tools/caption_tools.hpp"
#include "agent/tools/face_tools.hpp"
#include "agent/tools/loudness_tools.hpp"
#include "agent/tools/notes.hpp"
#include "app/editor/attempt.hpp"
#include "app/editor/caption_import.hpp"
#include "document/animation.hpp"
#include "document/canvas.hpp"
#include "document/effects.hpp"
#include "document/generic.hpp"
#include "document/masks.hpp"
#include "document/processing.hpp"
#include "document/properties.hpp"
#include "document/shapes.hpp"
#include "document/sound_effects.hpp"
#include "document/text_style.hpp"
#include "document/time_map.hpp"
#include "document/transition_kinds.hpp"
#include "document/transitions.hpp"
#include "operations/describe.hpp"
#include "operations/ids.hpp"
#include "processing/smooth_motion.hpp"
#include "timeline/layout.hpp"
#include "timeline/picture_place.hpp"

namespace editor {
namespace {

/// Of a new text or shape.
constexpr Ms kOverlayDuration = 3000;
/// Of a background, if there is nothing yet that it could lie behind.
constexpr Ms kBackgroundDuration = 5000;

QString text(const std::string& value) { return QString::fromStdString(value); }

/// Values from QML as operation params.
rfl::Generic generic(const QVariant& value) {
  if (value.typeId() == QMetaType::QVariantMap) {
    rfl::Generic::Object result;
    const QVariantMap map = value.toMap();
    for (auto entry = map.begin(); entry != map.end(); ++entry) {
      result[entry.key().toStdString()] = generic(entry.value());
    }
    return rfl::Generic(std::move(result));
  }
  if (value.typeId() == QMetaType::QVariantList) {
    rfl::Generic::Array result;
    for (const QVariant& entry : value.toList()) result.push_back(generic(entry));
    return rfl::Generic(std::move(result));
  }
  if (value.typeId() == QMetaType::Bool) return rfl::Generic(value.toBool());
  if (value.typeId() == QMetaType::QString) return rfl::Generic(value.toString().toStdString());
  // JavaScript has only one kind of number.
  const double number = value.toDouble();
  if (number != std::floor(number)) return rfl::Generic(number);
  return rfl::Generic(static_cast<std::int64_t>(number));
}

rfl::Generic with_id(const char* name, const std::string& id, const QVariantMap& changes) {
  auto params = generic(QVariant(changes)).to_object().value();
  params[name] = rfl::Generic(id);
  return rfl::Generic(std::move(params));
}

std::vector<std::string> ids_of(const std::vector<PlacedItem>& items) {
  std::vector<std::string> ids;
  ids.reserve(items.size());
  for (const PlacedItem& item : items) ids.push_back(item.id());
  return ids;
}

/// The settings of a type as the window needs them; with their values if there is an effect.
template <class Kind, class Effect>
QVariantList settings_of(const Kind& kind, const auto& settings, const Effect* effect,
                         Ms source_ms = 0) {
  QVariantList result;
  for (const auto& setting : settings) {
    const std::optional<SettingRange>& range = kind.*setting.range;
    if (!range) continue;
    QVariantMap entry{{"name", text(setting.name)}, {"label", text(setting.label)},
                      {"unit", text(setting.unit)}, {"from", range->least},
                      {"to", range->most},          {"preset", range->preset}};
    if (effect) {
      if constexpr (requires { values_of(*effect, 0.0); }) {
        entry["value"] = values_of(*effect, static_cast<double>(source_ms)).*setting.value;
      } else {
        entry["value"] = values_of(*effect).*setting.value;
      }
    }
    result.append(entry);
  }
  return result;
}

/// A mask with every value, in percent, as it is at a time of the source; empty without one.
/// `fixed`: one area that doesn't move, so its place can be changed here.
QVariantMap mask_for_window(const std::optional<Mask>& mask, Ms source_ms) {
  if (!mask) return {};
  const MaskArea& area = mask->areas.front();
  if (is_person(area)) {
    return {{"shape", text("person")},
            {"width", 0},
            {"height", 0},
            {"feather", 0},
            {"inverted", is_inverted(*mask)},
            {"moving", false},
            {"areas", 1},
            {"fixed", false},
            {"searched", false}};
  }
  const AreaAt at = area_at(area, static_cast<double>(source_ms));
  return {{"shape", text(area.shape.name())},
          {"x", at.x / 10},
          {"y", at.y / 10},
          {"width", at.width / 10},
          {"height", at.height / 10},
          {"corner", corner_percent(area)},
          {"rotation", rotation_degrees(area)},
          {"feather", feather_percent(*mask)},
          {"inverted", is_inverted(*mask)},
          {"moving", is_moving(*mask)},
          {"areas", static_cast<int>(mask->areas.size())},
          {"fixed", mask->areas.size() == 1 && !is_moving(*mask) && !is_searched(*mask)},
          {"searched", is_searched(*mask)}};
}

/// Whether the window shows something else about the clip at another time.
bool changes_with_time(const Clip& clip) {
  const auto moves = [](const std::optional<Mask>& mask) { return mask && is_moving(*mask); };
  return clip.animations.value() || moves(clip.mask.value()) ||
         std::ranges::any_of(effects_of(clip), [&](const Effect& effect) {
           return is_amount_animated(effect) || moves(effect.mask.value());
         });
}

/// `property` as the window names it: one of `AnimatedProperty`, or "effect_amount:2" for the
/// amount of the third effect of the clip.
struct AnimatedValue {
  std::string property;
  std::optional<std::size_t> effect;
};
constexpr const char* kAmount = "effect_amount:";
AnimatedValue animated_value(const QString& name) {
  const QString prefix = QString::fromLatin1(kAmount);
  if (!name.startsWith(prefix)) return {.property = name.toStdString(), .effect = std::nullopt};
  return {.property = "effect_amount",
          .effect = static_cast<std::size_t>(name.mid(prefix.size()).toUInt())};
}
/// The params of `set_keyframes` that say what is animated.
rfl::Generic::Object keyframe_params(const std::string& item_id, const AnimatedValue& value,
                                     const Clip* clip) {
  rfl::Generic::Object params;
  params["item_id"] = rfl::Generic(item_id);
  params["property"] = rfl::Generic(value.property);
  if (value.effect && clip && *value.effect < effects_of(*clip).size()) {
    params["effect"] = rfl::Generic(effects_of(*clip)[*value.effect].type.name());
    params["effect_index"] = rfl::Generic(static_cast<std::int64_t>(*value.effect));
  }
  return params;
}

/// What only effects of the picture have.
QVariantMap limits_for_window(const Effect& effect, Ms source_ms) {
  return {{"mask", mask_for_window(effect.mask.value(), source_ms)},
          {"searched", is_searched(effect)},
          {"animated", is_amount_animated(effect)}};
}
QVariantMap limits_for_window(const SoundEffect&, Ms) { return {}; }

template <class Effect>
QVariantList effects_for_window(const std::vector<Effect>& effects, const auto& settings,
                                Ms source_ms) {
  QVariantList result;
  for (const Effect& effect : effects) {
    const auto& kind = kind_of(effect);
    QVariantMap entry = limits_for_window(effect, source_ms);
    entry.insert({{"type", text(kind.type)},
                  {"label", text(kind.label)},
                  {"enabled", is_enabled(effect)},
                  {"settings", settings_of(kind, settings, &effect, source_ms)}});
    result.append(entry);
  }
  return result;
}

/// Every type of effect of the picture, or of the sound.
template <class Effect, class Kind>
QVariantList kinds_for_window(const std::vector<Kind>& kinds, const auto& settings) {
  QVariantList result;
  for (const Kind& kind : kinds) {
    const Effect* none = nullptr;
    result.append(QVariantMap{{"type", text(kind.type)},
                              {"label", text(kind.label)},
                              {"settings", settings_of(kind, settings, none)}});
  }
  return result;
}

/// The speeds of a clip with points, one after the other; empty for every other clip.
QVariantList speeds_for_window(const Clip& clip) {
  QVariantList result;
  if (!has_time_map(clip)) return result;
  for (const TimeLine& line : lines_of(clip)) {
    if (line.jump) continue;
    result.append(
        QVariantMap{{"atMs", line.at_ms}, {"endMs", line.end_ms}, {"percent", line_speed(line)}});
  }
  return result;
}

/// Every property of a clip, also those that are as usual.
QVariantMap properties_of(const ProjectDocument& document, const Clip& clip, Ms source_ms) {
  const auto holds = [&](const Track& track) {
    const std::vector<Clip>* clips = clips_of(track);
    return clips && std::ranges::find(*clips, clip.id, &Clip::id) != clips->end();
  };
  const Track& track = *std::ranges::find_if(document.tracks, holds);
  const Fades fades = fades_of(clip);
  const std::vector<Clip>& clips = *clips_of(track);
  const auto i =
      static_cast<std::size_t>(std::ranges::find(clips, clip.id, &Clip::id) - clips.begin());
  const Ms min_ms = min_duration_ms(document);
  static const std::map<Direction, const char*> directions = {{Direction::forwards, "forwards"},
                                                              {Direction::backwards, "backwards"},
                                                              {Direction::mixed, "mixed"}};
  const Clip* before = clip_before(clips, i, min_ms);
  const auto transition = active_transition(clips, i, min_ms);
  return {
      {"trackKind", text(track_kind(track))},
      {"onMainTrack", &track == &main_track(document)},
      {"speedPercent", constant_speed(clip).value_or(100)},
      {"changing", !constant_speed(clip)},
      {"direction", QLatin1String(directions.at(direction(clip)))},
      {"speeds", speeds_for_window(clip)},
      {"volumePercent", volume_percent(clip)},
      {"muted", is_muted(clip)},
      {"fadeInMs", static_cast<qint64>(fades.in)},
      {"fadeOutMs", static_cast<qint64>(fades.out)},
      {"speedHeard", is_speed_heard(clip)},
      {"panPercent", pan_percent(clip)},
      {"channels", text(channels_of(clip).name())},
      {"soundEffects",
       effects_for_window(sound_effects_of(clip), sound_effect_settings(), source_ms)},
      {"fit", text(fit_of(clip))},
      {"scalePercent", scale_percent(clip)},
      {"xPercent", x_percent(clip)},
      {"yPercent", y_percent(clip)},
      {"rotationDegrees", rotation_degrees(clip)},
      {"opacityPercent", opacity_percent(clip)},
      {"brightnessPercent", brightness_percent(clip)},
      {"contrastPercent", contrast_percent(clip)},
      {"saturationPercent", saturation_percent(clip)},
      {"warmthPercent", warmth_percent(clip)},
      {"shakePercent", shake_percent(clip)},
      {"flipX", is_flipped_x(clip)},
      {"flipY", is_flipped_y(clip)},
      {"disabled", is_disabled(clip)},
      {"stabilisePercent", stabilise_percent(clip)},
      {"pictureNoisePercent", picture_noise_percent(clip)},
      {"deinterlace", is_deinterlaced(clip)},
      {"smoothMotion", has_smooth_motion(clip)},
      {"isolateVoicePercent", isolate_voice_percent(clip)},
      {"effects", effects_for_window(effects_of(clip), effect_settings(), source_ms)},
      {"mask", mask_for_window(clip.mask.value(), source_ms)},
      {"transition", transition ? text(transition->asked->type.name()) : QStringLiteral("none")},
      {"transitionMs", static_cast<qint64>(transition ? transition->duration_ms : 0)},
      {"transitionAngle", transition ? values_of(*transition->asked).angle : 0},
      {"transitionColor", transition ? text(values_of(*transition->asked).color) : QString()},
      {"transitionEasing", transition ? text(values_of(*transition->asked).easing) : QString()},
      // 0 if there is no clip to come from.
      {"longestTransitionMs", static_cast<qint64>(before ? longest_transition(*before, clip) : 0)}};
}

/// How a text looks, with every value.
QVariantMap style_for_window(const TextStyle& style) {
  return {{"fontSize", static_cast<int>(raw(style.font_size))},
          {"color", text(raw(style.color))},
          {"position", text(style.position.value().name())},
          {"background", raw(style.background)},
          {"font", text(font_name(style))},
          {"bold", is_bold(style)},
          {"italic", is_italic(style)},
          {"align", text(align_of(style))},
          {"xPercent", x_percent(style)},
          {"yPercent", y_percent(style)},
          {"widthPercent", width_percent(style).value_or(0)},
          {"rotationDegrees", rotation_degrees(style)},
          {"letterSpacingPercent", letter_spacing_percent(style)},
          {"lineSpacingPercent", line_spacing_percent(style)},
          {"uppercase", is_uppercase(style)},
          {"outlinePercent", outline_percent(style)},
          {"outlineColor", text(outline_color(style))},
          {"shadowPercent", shadow_percent(style)},
          {"boxColor", text(box_color(style))},
          {"boxOpacityPercent", box_opacity_percent(style)},
          {"boxCornerPercent", box_corner_percent(style)},
          {"highlightColor", text(highlight_color(style).value_or(""))},
          {"highlightBoxColor", text(highlight_box_color(style).value_or(""))},
          {"enter", text(enter_of(style))},
          {"leave", text(leave_of(style))}};
}

/// How a shape looks, with every value.
QVariantMap style_for_window(const ShapeStyle& style) {
  return {{"xPercent", x_percent(style)},
          {"yPercent", y_percent(style)},
          {"widthPercent", width_percent(style)},
          {"heightPercent", height_percent(style)},
          {"rotationDegrees", rotation_degrees(style)},
          {"opacityPercent", opacity_percent(style)},
          {"color", text(color_of(style))},
          {"secondColor", text(second_color(style).value_or(""))},
          {"gradientDegrees", gradient_degrees(style)},
          {"cornerPercent", corner_percent(style)},
          {"outlinePercent", outline_percent(style)},
          {"outlineColor", text(outline_color(style))},
          {"filled", is_filled(style)},
          {"reveal", text(reveal_of(style))}};
}

/// "opacity_percent" is opacityPercent in `selection`.
QString name_for_window(const std::string& property) {
  QString name;
  for (const QString& word : text(property).split(QLatin1Char('_'))) {
    name += name.isEmpty() ? word : word.left(1).toUpper() + word.mid(1);
  }
  return name;
}

/// For animated properties, their value now instead of a constant one, and their names.
void add_animations(const std::optional<Animations>& animations, ItemKind kind, Ms at,
                    QVariantMap& result) {
  QStringList animated;
  for (const Animation& animation : animations.value_or(Animations())) {
    const std::string property = animation.property.name();
    animated.append(text(property));
    result[name_for_window(property)] =
        value_at(animation.keyframes, static_cast<double>(at), limits_of(kind, property));
  }
  result["animated"] = animated;
}

/// The topmost clip at a time: of the video tracks from the top, then of the audio tracks.
const Clip* clip_at(const ProjectDocument& document, Ms at) {
  for (const Track* track : displayed_tracks(document)) {
    const std::vector<Clip>* clips = clips_of(*track);
    if (!clips || is_locked(*track)) continue;
    for (const Clip& clip : *clips) {
      if (clip.timeline_start_ms <= at && at < end_ms(clip)) return &clip;
    }
  }
  return nullptr;
}

}  // namespace

const Clip* find_clip_in(const ProjectDocument& document, const std::string& id) {
  for (const Track& track : document.tracks) {
    const std::vector<Clip>* clips = clips_of(track);
    if (!clips) continue;
    const auto found = std::ranges::find(*clips, id, &Clip::id);
    if (found != clips->end()) return &*found;
  }
  return nullptr;
}

const TextItem* find_text_in(const ProjectDocument& document, const std::string& id) {
  for (const Track& track : document.tracks) {
    const std::vector<TextItem>* items = items_of(track);
    if (!items) continue;
    const auto found = std::ranges::find(*items, id, &TextItem::id);
    if (found != items->end()) return &*found;
  }
  return nullptr;
}

const ShapeItem* find_shape_in(const ProjectDocument& document, const std::string& id) {
  for (const Track& track : document.tracks) {
    const std::span<const ShapeItem> shapes = shapes_of(track);
    const auto found = std::ranges::find(shapes, id, &ShapeItem::id);
    if (found != shapes.end()) return &*found;
  }
  return nullptr;
}

EditorSession::EditorSession(Project project, QObject* parent)
    : QObject(parent), project_(std::move(project)), library_(&project_) {
  project_.set_can_smooth_motion(editor::can_smooth_motion());
  connect(&playback_, &Playback::message, this, &EditorSession::message);
  connect(&playback_, &Playback::playheadChanged, this, [this] {
    update_can();
    const Clip* clip = selected_clip();
    const TextItem* item = selected_text();
    const ShapeItem* shape = selected_shape();
    // The values of an animated item are other ones at another time.
    if ((clip && changes_with_time(*clip)) || (item && item->animations.value()) ||
        (shape && shape->animations.value())) {
      emit selectionChanged();
    }
  });
  connect(&library_, &MediaLibrary::message, this, &EditorSession::message);
  connect(&library_, &MediaLibrary::changed, this, &EditorSession::refresh);
  connect(&library_, &MediaLibrary::footageChanged, this, [this] {
    update_captions();
    update_can();
  });
  refresh();
}

// --- showing ---

int EditorSession::canvas_width() const { return static_cast<int>(raw(document().settings.width)); }
int EditorSession::canvas_height() const {
  return static_cast<int>(raw(document().settings.height));
}

qint64 EditorSession::duration() const { return duration_ms(document()); }

QVariantList EditorSession::effect_kinds() const {
  return kinds_for_window<Effect>(::editor::effect_kinds(), effect_settings());
}

QVariantList EditorSession::sound_effect_kinds() const {
  return kinds_for_window<SoundEffect>(::editor::sound_effect_kinds(), sound_effect_settings());
}

QVariantList EditorSession::transition_kinds() const {
  static const std::map<Angles, QString> angles = {
      {Angles::none, "none"}, {Angles::any, "any"}, {Angles::quarter, "quarter"}};
  QVariantList result;
  for (const TransitionKind& kind : ::editor::transition_kinds()) {
    result.append(QVariantMap{{"type", text(kind.type)},
                              {"label", text(kind.label)},
                              {"group", text(kind.group)},
                              {"angles", angles.at(kind.angles)},
                              {"hasColor", kind.has_color},
                              {"easing", text(kind.easing)}});
  }
  return result;
}

EditContext EditorSession::context() const {
  return {.assets = project_.assets(),
          .new_id = new_uuid,
          .can_smooth_motion = project_.can_smooth_motion()};
}

std::vector<NeededFile> EditorSession::needed_files(const ProjectDocument& document) const {
  return editor::needed_files(document, project_.assets(), files(), project_.can_smooth_motion());
}

void EditorSession::use_made(std::function<MadeByClip(const std::vector<NeededFile>&)> find) {
  made_ = std::move(find);
  show_made();
}

void EditorSession::show_made() {
  playback_.show(document(), solo_, project_.media(),
                 made_ ? made_(needed_files(document())) : MadeByClip());
}

void EditorSession::refresh() {
  std::erase_if(solo_, [&](const std::string& id) { return !find_track(document(), id); });
  const auto gone = [&](const std::string& id) { return !find_item(document(), id); };
  if (std::erase_if(selected_, gone) > 0) emit selectedIdsChanged();
  refresh_lists();
  show_made();
  history_.show(project_);
  update_captions();
  update_can();
  emit documentChanged();
  emit selectionChanged();
  playback_.stay_inside();
}

void EditorSession::refresh_lists() {
  tracks_.show(drag_ ? *drag_ : document(), project_.media(), solo_);
  library_.refresh();
}

void EditorSession::show_drag(std::optional<ProjectDocument> preview) {
  if (!drag_ && !preview) return;
  drag_ = std::move(preview);
  refresh_lists();
}

void EditorSession::show_proposal(std::optional<ProjectDocument> proposal) {
  if (!proposal_ && !proposal) return;
  proposal_ = std::move(proposal);
  drag_.reset();
  refresh();
  update_can();
  emit proposedChanged();
}

std::vector<float> EditorSession::levels_of(const std::string& clip_id, Ms from_ms, Ms to_ms,
                                            int count) const {
  const Clip* clip = find_clip_in(drag_ ? *drag_ : document(), clip_id);
  const auto* loudness = clip ? ready(project_.footage(clip->asset_id).loudness) : nullptr;
  if (!loudness || loudness->windows.empty() || count <= 0) return {};
  constexpr Ms kWindow = 100;
  const auto last = static_cast<Ms>(loudness->windows.size()) - 1;
  const auto window = [&](Ms part) {
    const std::int64_t at = from_ms + std::int64_t{to_ms - from_ms} * part / count;
    return std::clamp<Ms>(source_at(*clip, static_cast<Ms>(at)) / kWindow, 0, last);
  };
  std::vector<float> levels;
  levels.reserve(static_cast<std::size_t>(count));
  for (Ms part = 0; part < count; ++part) {
    // Backwards and over a jump the second one is the earlier.
    const auto [first, second] = std::minmax({window(part), window(part + 1)});
    const int loudest = *std::max_element(loudness->windows.begin() + first,
                                          loudness->windows.begin() + second + 1);
    // From -60 LUFS, nothing, to -6, the full height.
    levels.push_back(std::clamp((static_cast<float>(loudest) / 10 + 60) / 54, 0.0F, 1.0F));
  }
  return levels;
}

// --- the selection ---

const Clip* EditorSession::selected_clip() const {
  return find_clip_in(document(), last_selected());
}
const TextItem* EditorSession::selected_text() const {
  return find_text_in(document(), last_selected());
}
const ShapeItem* EditorSession::selected_shape() const {
  return find_shape_in(document(), last_selected());
}

QStringList EditorSession::selected_ids() const {
  QStringList ids;
  for (const std::string& id : selected_) ids.append(text(id));
  return ids;
}

std::vector<PlacedItem> EditorSession::alike() const {
  std::vector<PlacedItem> items = selected_items();
  if (items.empty()) return items;
  const std::string kind = track_kind(*items.back().track);
  std::erase_if(
      items, [&](const PlacedItem& item) { return !item.clip || track_kind(*item.track) != kind; });
  return items;
}

std::vector<PlacedItem> EditorSession::to_join() const {
  const auto last = last_item();
  return last && last->text ? selected_items() : alike();
}

std::optional<PlacedItem> EditorSession::copied() const {
  const std::vector<PlacedItem> items = find_items(document(), clipboard_);
  return items.empty() ? std::nullopt : std::optional(items.front());
}

void EditorSession::set_selected(std::vector<std::string> ids) {
  if (ids == selected_) return;
  selected_ = std::move(ids);
  if (shown_mask_ != -1) {
    shown_mask_ = -1;
    emit shownMaskChanged();
  }
  update_can();
  emit selectedIdsChanged();
  emit selectionChanged();
}

void EditorSession::toggleSelected(const QString& id) {
  std::vector<std::string> ids = selected_;
  if (std::erase(ids, id.toStdString()) == 0) ids.push_back(id.toStdString());
  set_selected(std::move(ids));
}

void EditorSession::selectAll(const QStringList& ids) {
  std::vector<std::string> wanted;
  for (const QString& id : ids) wanted.push_back(id.toStdString());
  std::erase_if(wanted, [&](const std::string& id) { return !find_item(document(), id); });
  set_selected(std::move(wanted));
}

void EditorSession::selectTo(const QString& id) {
  const std::string to = id.toStdString();
  std::vector<std::string> ids = items_between(document(), last_selected(), to);
  std::erase(ids, to);
  ids.push_back(to);
  set_selected(std::move(ids));
}

void EditorSession::select_first(const std::vector<AppliedOperation>& operations) {
  for (const AppliedOperation& operation : operations) {
    for (const std::string& id : operation.created_ids) {
      if (!find_item(document(), id)) continue;  // a new track
      set_selected({id});
      return;
    }
  }
}

void EditorSession::select(const QString& id) {
  if (id.isEmpty()) {
    set_selected({});
  } else {
    set_selected({id.toStdString()});
  }
}

QVariantMap EditorSession::selection() const {
  int clips = 0;
  int texts = 0;
  int shapes = 0;
  for (const PlacedItem& item : selected_items()) {
    ++(item.clip ? clips : item.text ? texts : shapes);
  }
  const QVariantMap counts{{"clips", clips}, {"texts", texts}, {"shapes", shapes}};
  if (const Clip* clip = selected_clip()) {
    QVariantMap result{{"kind", "clip"},
                       {"id", text(clip->id)},
                       {"startMs", clip->timeline_start_ms},
                       {"inMs", clip->source_in_ms},
                       {"outMs", clip->source_out_ms},
                       {"endMs", end_ms(*clip)}};
    const Ms source_ms = source_at(*clip, playback_.playhead_ms());
    result.insert(properties_of(document(), *clip, source_ms));
    add_animations(clip->animations.value(), ItemKind::clip, source_ms, result);
    result.insert(counts);
    QStringList animated = result["animated"].toStringList();
    for (const PlacedItem& item : alike()) {
      for (const Animation& animation : item.clip->animations.value().value_or(Animations())) {
        const QString name = text(animation.property.name());
        if (!animated.contains(name)) animated.append(name);
      }
    }
    const std::vector<Effect>& own = effects_of(*clip);
    for (std::size_t i = 0; i < own.size(); ++i) {
      if (is_amount_animated(own[i])) animated.append(kAmount + QString::number(i));
    }
    result["animated"] = animated;
    // Types of effects that one of the clips has twice: without a place nobody knows which is
    // meant.
    QStringList twice;
    for (const PlacedItem& item : alike()) {
      const std::vector<Effect>& effects = effects_of(*item.clip);
      for (const Effect& effect : effects) {
        const QString type = text(effect.type.name());
        const bool several = std::ranges::count(effects, effect.type.value(),
                                                [](const Effect& e) { return e.type.value(); }) > 1;
        if (several && !twice.contains(type)) twice.append(type);
      }
    }
    result["twice"] = twice;
    // Types of effects whose strength changes over time in one of the clips.
    QStringList animated_effects;
    for (const PlacedItem& item : alike()) {
      for (const Effect& effect : effects_of(*item.clip)) {
        if (is_amount_animated(effect)) animated_effects.append(text(effect.type.name()));
      }
    }
    result["animatedEffects"] = animated_effects;
    result["blurredFaces"] = std::ranges::any_of(alike(), [](const PlacedItem& item) {
      return std::ranges::any_of(effects_of(*item.clip),
                                 [](const Effect& effect) { return is_searched(effect); });
    });
    // Of all the clips, because stabilising is set for all of them.
    result["maskMoves"] = std::ranges::any_of(
        alike(), [](const PlacedItem& item) { return has_moving_mask(*item.clip); });
    result["effectArea"] = std::ranges::any_of(alike(), [](const PlacedItem& item) {
      return std::ranges::any_of(effects_of(*item.clip), [](const Effect& effect) {
        return effect.mask.value() && !moves(*effect.mask.value()) &&
               !has_person(*effect.mask.value());
      });
    });
    // A person can't be cut out of a photo.
    result["anyStill"] = std::ranges::any_of(alike(), [&](const PlacedItem& item) {
      const MediaEntry* entry = project_.find_media(item.clip->asset_id);
      return entry && entry->info.is_still;
    });
    if (const MediaEntry* entry = project_.find_media(clip->asset_id);
        entry && entry->info.height > 0) {
      result["pictureAspect"] = static_cast<double>(entry->info.width) / entry->info.height;
    }
    const auto& rows = library_.media()->rows();
    const auto row = std::ranges::find(rows, text(clip->asset_id), &MediaRow::id);
    if (row != rows.end()) {
      result["name"] = row->name;
      result["facts"] = row->detail;
      result["still"] = row->is_still;
      result["hasSound"] = !row->silent && !row->is_still;
    }
    return result;
  }
  if (const TextItem* item = selected_text()) {
    QVariantMap result{{"kind", "text"},
                       {"id", text(item->id)},
                       {"startMs", item->timeline_start_ms},
                       {"durationMs", item->duration_ms},
                       {"endMs", end_ms(*item)},
                       {"opacityPercent", 100},
                       {"scalePercent", 100},
                       {"text", text(item->text)},
                       {"caption", is_caption_track(*last_item()->track)},
                       {"timed", item->words.value().has_value()}};
    result.insert(style_for_window(item->style.value()));
    add_animations(item->animations.value(), ItemKind::text,
                   playback_.playhead_ms() - item->timeline_start_ms, result);
    result.insert(counts);
    return result;
  }
  if (const ShapeItem* shape = selected_shape()) {
    QVariantMap result{{"kind", "shape"},
                       {"id", text(shape->id)},
                       {"shape", text(shape->shape.name())},
                       {"startMs", shape->timeline_start_ms},
                       {"durationMs", shape->duration_ms},
                       {"endMs", end_ms(*shape)},
                       {"scalePercent", 100}};
    result.insert(style_for_window(shape->style));
    add_animations(shape->animations.value(), ItemKind::shape,
                   playback_.playhead_ms() - shape->timeline_start_ms, result);
    result.insert(counts);
    return result;
  }
  return {};
}

// --- editing ---

std::optional<std::vector<AppliedOperation>> EditorSession::edit(
    const std::vector<OperationRequest>& requests) {
  if (proposed()) return std::nullopt;
  drag_.reset();
  std::optional<std::vector<AppliedOperation>> applied;
  attempt(this, [&] { applied = project_.commit(Actor::user, requests); });
  refresh();
  return applied;
}

bool EditorSession::apply_proposal(const std::vector<AppliedOperation>& operations,
                                   const ProjectDocument& expected, std::int64_t base_version) {
  bool applied = false;
  attempt(this, [&] { applied = project_.apply_proposal(operations, expected, base_version); });
  if (applied) refresh();
  return applied;
}

void EditorSession::undo() {
  if (!can_undo()) return;
  attempt(this, [&] { project_.undo(); });
  refresh();
}

void EditorSession::redo() {
  if (!can_redo()) return;
  attempt(this, [&] { project_.redo(); });
  refresh();
}

void EditorSession::split() {
  if (proposed()) return;
  if (selected_shape()) {
    emit message(tr("A shape can't be split."));
    return;
  }
  const Ms at = snap_to_frame(playback_.playhead_ms(), fps());
  if (const auto item = last_item(); item && !split_text_at(*item, at).empty()) {
    const auto applied = edit(split_text_at(*item, at));
    if (applied) select(text(applied->front().created_ids.at(0)));
    return;
  }
  const Clip* clip = selected_clip();
  if (!clip || clip->timeline_start_ms >= at || at >= end_ms(*clip)) clip = clip_at(document(), at);
  const Ms shortest = min_duration_ms(document());
  if (!clip || at - clip->timeline_start_ms < shortest || end_ms(*clip) - at < shortest) {
    emit message(tr("Move the playhead inside a clip to split it."));
    return;
  }
  const auto applied = edit({request("split_clip", {{"clip_id", clip->id}, {"at_ms", at}})});
  if (applied) select(text(applied->front().created_ids.at(0)));
}

void EditorSession::deleteSelection(bool ripple) { run(delete_items(selected_items(), ripple)); }

// --- quick edits (plan 22) ---

Ms EditorSession::playhead_frame() const { return snap_to_frame(playback_.playhead_ms(), fps()); }

void EditorSession::run(const Requests& requests) {
  if (!requests.empty()) edit(requests);
}

void EditorSession::update_can() {
  QVariantMap now;
  if (!proposed()) {
    const std::vector<PlacedItem> items = selected_items();
    const std::optional<PlacedItem> last = last_item();
    const bool clip = last && last->clip;
    const Ms at = playhead_frame();
    const std::optional<PlacedItem> from = copied();
    now = {{"clip", clip},
           {"duplicate", !items.empty()},
           {"paste", !clipboard_.empty()},
           {"pasteProperties", from && !paste_properties(*from, items).empty()},
           {"rippleDelete", clip && !delete_items(items, true).empty()},
           {"trim", !trim_to_playhead(document(), context(), last, DragKind::trim_end, at).empty()},
           {"extend", clip && !extend_to_playhead(document(), context(), *last, at).empty()},
           {"splitAll", !split_all_tracks(document(), at).empty()},
           {"roll", clip && !roll_to_playhead(document(), *last, at).empty()},
           {"join", !join_items(document(), to_join()).empty()},
           {"captions", captions_["possible"]}};
  }
  if (now == can_) return;
  can_ = std::move(now);
  emit canChanged();
}

void EditorSession::copy() {
  if (selected_.empty()) return;
  clipboard_ = selected_;
  update_can();
}

void EditorSession::copy_to(const std::vector<std::string>& ids, Ms to) {
  const auto applied = edit(
      {request("copy_items", {{"item_ids", id_list(ids)}, {"to_ms", to}, {"make_room", true}})});
  if (applied) set_selected(applied->front().created_ids);
}

void EditorSession::paste() {
  if (clipboard_.empty() || proposed()) return;
  const std::vector<std::string> ids = ids_of(find_items(document(), clipboard_));
  if (ids.empty()) {
    emit message(tr("The copied clip is no longer in the project."));
    return;
  }
  copy_to(ids, playhead_frame());
}

void EditorSession::duplicate() {
  const std::vector<PlacedItem> items = selected_items();
  if (items.empty()) return;
  copy_to(selected_, std::ranges::max(items, {}, &PlacedItem::end).end());
}

void EditorSession::pasteProperties() {
  if (const auto from = copied()) run(paste_properties(*from, selected_items()));
}

void EditorSession::trimToPlayhead(bool start) {
  run(trim_to_playhead(document(), context(), last_item(),
                       start ? DragKind::trim_start : DragKind::trim_end, playhead_frame()));
}

void EditorSession::extendToPlayhead() {
  if (const auto item = last_item()) {
    run(extend_to_playhead(document(), context(), *item, playhead_frame()));
  }
}

void EditorSession::splitAllTracks() { run(split_all_tracks(document(), playhead_frame())); }

void EditorSession::rollToPlayhead() {
  if (const auto item = last_item()) run(roll_to_playhead(document(), *item, playhead_frame()));
}

void EditorSession::slip(int frames) {
  if (const auto item = last_item()) run(slip_by_frames(document(), *item, frames));
}

void EditorSession::slide(int frames) {
  if (const auto item = last_item()) run(slide_by_frames(document(), *item, frames));
}

void EditorSession::replaceClip(const QString& asset_id) {
  if (!selected_clip()) return;
  edit({request("replace_clip",
                {{"clip_id", last_selected()}, {"asset_id", asset_id.toStdString()}})});
}

void EditorSession::joinItems() { run(join_items(document(), to_join())); }

void EditorSession::closeGaps() {
  const auto item = last_item();
  if (item && item->clip) edit({request("close_gaps", {{"track_id", track_id(*item->track)}})});
}

void EditorSession::toggleDisabled() {
  const Clip* last = selected_clip();
  if (!last) return;
  std::vector<std::string> ids;
  for (const PlacedItem& item : selected_items()) {
    if (item.clip) ids.push_back(item.id());
  }
  edit({request("set_clip_properties",
                {{"clip_ids", id_list(ids)}, {"disabled", !is_disabled(*last)}})});
}

void EditorSession::addText() {
  Requests requests;
  if (!usual_overlay_track(document())) {
    requests.push_back(request("add_track", {{"kind", "overlay"}}));
  }
  requests.push_back(
      request("add_text", {{"text", "Title"},
                           {"timeline_start_ms", snap_to_frame(playback_.playhead_ms(), fps())},
                           {"duration_ms", kOverlayDuration}}));
  const auto applied = edit(requests);
  if (applied) select_first(*applied);
}

void EditorSession::addShape(const QString& kind) {
  const Ms whole = duration_ms(document()) > 0 ? duration_ms(document()) : kBackgroundDuration;
  Requests requests;
  if (kind == "background") {
    requests.push_back(
        request("add_shape", {{"shape", "rectangle"},
                              {"timeline_start_ms", 0},
                              {"duration_ms", whole},
                              {"style", object({{"width_percent", 100}, {"height_percent", 100}})},
                              {"new_track_below", true}}));
  } else if (kind == "bars") {
    constexpr double kCinema = 2.39;
    constexpr double kThinnest = 0.1;  // of a shape
    const double canvas = static_cast<double>(canvas_width()) / canvas_height();
    const bool sides = canvas > kCinema;
    const double thick = (100 - 100 * (sides ? kCinema / canvas : canvas / kCinema)) / 2;
    if (thick < kThinnest) {
      emit message(tr("This picture already has the shape of cinema."));
      return;
    }
    for (const int side : {-1, 1}) {
      requests.push_back(request(
          "add_shape",
          {{"shape", "rectangle"},
           {"timeline_start_ms", 0},
           {"duration_ms", whole},
           {"style", object({{"color", "#000000"},
                             {sides ? "width_percent" : "height_percent", thick},
                             {sides ? "height_percent" : "width_percent", 100},
                             {sides ? "x_percent" : "y_percent", side * (50 - thick / 2)}})}}));
    }
  } else {
    requests.push_back(request("add_shape", {{"shape", kind.toStdString()},
                                             {"timeline_start_ms", playhead_frame()},
                                             {"duration_ms", kOverlayDuration}}));
  }
  const auto applied = edit(requests);
  if (!applied) return;
  std::vector<std::string> made;
  for (const AppliedOperation& operation : *applied) {
    for (const std::string& id : operation.created_ids) {
      if (find_item(document(), id)) made.push_back(id);  // not a new track
    }
  }
  set_selected(std::move(made));
}

void EditorSession::addToTimeline(const QString& asset_id) {
  const MediaEntry* entry = project_.find_media(asset_id.toStdString());
  if (!entry) return;
  OperationRequest add =
      request("add_clip", {{"asset_id", entry->info.id},
                           {"timeline_start_ms", snap_to_frame(playback_.playhead_ms(), fps())},
                           {"make_room", true}});
  if (!entry->info.has_video) {
    auto fields = add.params.to_object().value();
    const auto& tracks = document().tracks;
    const auto track = std::ranges::find_if(tracks, is_audio);
    if (track != tracks.end()) {
      fields["track_id"] = rfl::Generic(track_id(*track));
    } else {
      fields["new_track"] = object({{"kind", "audio"}});
    }
    add.params = rfl::Generic(std::move(fields));
  }
  const auto applied = edit({std::move(add)});
  if (applied) select_first(*applied);
}

void EditorSession::addTrack(const QString& kind) {
  edit({request("add_track", {{"kind", kind.toStdString()}})});
}

void EditorSession::changeTrack(const QString& id, const QVariantMap& changes) {
  edit({{"update_track", with_id("track_id", id.toStdString(), changes)}});
}

void EditorSession::moveTrack(const QString& id, bool up) {
  const std::vector<const Track*> rows = displayed_tracks(document());
  const auto row = std::ranges::find_if(
      rows, [&](const Track* track) { return track_id(*track) == id.toStdString(); });
  if (row == rows.end() || (up && row == rows.begin()) || (!up && row + 1 == rows.end())) return;
  const Track* neighbour = up ? *(row - 1) : *(row + 1);
  const auto index = static_cast<std::int64_t>(neighbour - document().tracks.data());
  edit({request("move_track", {{"track_id", id.toStdString()}, {"index", index}})});
}

void EditorSession::deleteTrack(const QString& id) {
  edit({request("delete_track", {{"track_id", id.toStdString()}, {"force", true}})});
}

void EditorSession::toggleSolo(const QString& id) {
  const std::string track = id.toStdString();
  if (solo_.erase(track) == 0) solo_.insert(track);
  refresh_lists();
  show_made();
}

void EditorSession::moveClip(qint64 start_ms) {
  edit({request("move_clip", {{"clip_id", last_selected()}, {"timeline_start_ms", Ms{start_ms}}})});
}

void EditorSession::trimClip(const QString& edge, qint64 ms, bool ripple) {
  edit({request("trim_clip",
                {{"clip_id", last_selected()}, {edge.toStdString(), Ms{ms}}, {"ripple", ripple}})});
}

void EditorSession::changeClip(const QVariantMap& changes) {
  auto params = generic(QVariant(changes)).to_object().value();
  params["clip_ids"] = id_list(ids_of(alike()));
  edit({{"set_clip_properties", rfl::Generic(std::move(params))}});
}

void EditorSession::changeProcessing(const QVariantMap& changes) {
  auto params = generic(QVariant(changes)).to_object().value();
  params["clip_ids"] = id_list(ids_of(alike()));
  edit({{"set_processing", rfl::Generic(std::move(params))}});
}

void EditorSession::retime(const QVariantMap& params) {
  auto given = generic(QVariant(params)).to_object().value();
  given["clip_id"] = last_selected();
  edit({{"retime_clip", rfl::Generic(std::move(given))}});
}

void EditorSession::changeEffects(const QVariantList& effects, const QString& mode) {
  edit({{"set_effects", object({{"clip_ids", id_list(ids_of(alike()))},
                                {"effects", generic(QVariant(effects))},
                                {"mode", mode.toStdString()}})}});
}

void EditorSession::changeSoundEffects(const QVariantList& effects, const QString& mode) {
  std::vector<PlacedItem> clips = alike();
  const std::vector<AssetInfo> assets = project_.assets();
  std::erase_if(clips, [&](const PlacedItem& item) {
    const auto asset = std::ranges::find(assets, item.clip->asset_id, &AssetInfo::id);
    return asset == assets.end() || !asset->has_audio;
  });
  edit({{"set_sound_effects", object({{"clip_ids", id_list(ids_of(clips))},
                                      {"effects", generic(QVariant(effects))},
                                      {"mode", mode.toStdString()}})}});
}

rfl::Generic::Object EditorSession::mask_params(int effect) const {
  rfl::Generic::Object params;
  const std::vector<PlacedItem> clips = alike();
  params["clip_ids"] = id_list(ids_of(clips));
  const Clip* last = selected_clip();
  if (!last || effect < 0 || effect >= static_cast<int>(effects_of(*last).size())) return params;
  params["effect"] = rfl::Generic(effects_of(*last)[static_cast<std::size_t>(effect)].type.name());
  if (clips.size() == 1) params["effect_index"] = rfl::Generic(effect);
  return params;
}

void EditorSession::changeMask(const QVariantMap& changes, int effect) {
  const Clip* last = selected_clip();
  if (!last || effect >= static_cast<int>(effects_of(*last).size())) return;
  const std::string type =
      effect < 0 ? "" : effects_of(*last)[static_cast<std::size_t>(effect)].type.name();
  const auto has_mask = [&](const PlacedItem& item) {
    if (type.empty()) return item.clip->mask.value().has_value();
    return std::ranges::any_of(effects_of(*item.clip), [&](const Effect& e) {
      return e.type.name() == type && e.mask.value();
    });
  };
  QVariantMap mask =
      mask_for_window(effect < 0 ? last->mask.value()
                                 : effects_of(*last)[static_cast<std::size_t>(effect)].mask.value(),
                      source_at(*last, playback_.playhead_ms()));
  const QString person = QStringLiteral("person");
  const QVariant shape = mask.value("shape");
  const bool was_person = shape == person;
  const bool is_person = changes.value("shape", shape) == person;
  const bool is_new = mask.isEmpty() || was_person;
  const bool fixed = is_new || mask["fixed"].toBool();
  const bool only_edge = std::ranges::all_of(changes.keys(), [](const QString& name) {
    return name == QStringLiteral("feather") || name == QStringLiteral("inverted");
  });
  // The areas of other clips stay if only the edge changes, and so do those that move.
  const bool keeps_areas = !fixed || (only_edge && std::ranges::all_of(alike(), has_mask));
  const bool inverted = mask.value("inverted").toBool();
  if (is_new) {
    mask = {{"shape", "rectangle"}, {"x", 50},      {"y", 50},
            {"width", 60},          {"height", 60}, {"corner", 0},
            {"rotation", 0},        {"feather", 0}, {"inverted", inverted}};
  }
  mask.insert(changes);
  QVariantMap given;
  if (keeps_areas) {
    if (changes.contains("feather")) given["feather_percent"] = changes["feather"];
    if (changes.contains("inverted")) given["inverted"] = changes["inverted"];
  } else if (is_person) {
    given["areas"] = QVariantList{QVariantMap{{"shape", person}}};
    given["inverted"] = mask["inverted"];
  } else {
    given["areas"] = QVariantList{QVariantMap{{"shape", mask["shape"]},
                                              {"x_percent", mask["x"]},
                                              {"y_percent", mask["y"]},
                                              {"width_percent", mask["width"]},
                                              {"height_percent", mask["height"]},
                                              {"corner_percent", mask["corner"]},
                                              {"rotation_degrees", mask["rotation"]}}};
    given["feather_percent"] = mask["feather"];
    given["inverted"] = mask["inverted"];
  }
  auto params = mask_params(effect);
  params["mask"] = generic(QVariant(given));
  edit({{"set_mask", rfl::Generic(std::move(params))}});
}

void EditorSession::removeMask(int effect) {
  auto params = mask_params(effect);
  params["remove"] = rfl::Generic(true);
  edit({{"set_mask", rfl::Generic(std::move(params))}});
}

QPointF EditorSession::toPicture(const QString& clip_id, const QPointF& canvas) const {
  const Clip* clip = find_clip_in(document(), clip_id.toStdString());
  const MediaEntry* entry = clip ? project_.find_media(clip->asset_id) : nullptr;
  if (!entry) return {};
  const Point at = canvas_to_picture(*clip, entry->info, canvas_width(), canvas_height(),
                                     playback_.playhead_ms(), {canvas.x(), canvas.y()});
  return {at[0], at[1]};
}

QPointF EditorSession::fromPicture(const QString& clip_id, const QPointF& percent) const {
  const Clip* clip = find_clip_in(document(), clip_id.toStdString());
  const MediaEntry* entry = clip ? project_.find_media(clip->asset_id) : nullptr;
  if (!entry) return {};
  const Point at = picture_to_canvas(*clip, entry->info, canvas_width(), canvas_height(),
                                     playback_.playhead_ms(), {percent.x(), percent.y()});
  return {at[0], at[1]};
}

void EditorSession::changeTransition(const QVariantMap& transition) {
  const std::vector<PlacedItem> clips = alike();
  std::vector<std::string> ids = with_clip_before(document(), clips);
  if (ids.empty()) ids = ids_of(clips);  // the refusal says why
  auto params = generic(QVariant(transition)).to_object().value();
  params["clip_ids"] = id_list(ids);
  edit({{"set_transition", rfl::Generic(std::move(params))}});
}

void EditorSession::setKeyframe(const QString& property, int value) {
  const AnimatedValue value_of = animated_value(property);
  const std::optional<PlacedItem> item = last_item();
  if (!item || selected_.size() > 1) return;
  const Ms at = std::clamp<Ms>(playhead_frame(), item->start(), item->end());
  const std::vector<Keyframe>* keyframes = nullptr;
  if (value_of.effect) {
    if (!item->clip || *value_of.effect >= effects_of(*item->clip).size()) return;
    keyframes = &amount_keyframes(effects_of(*item->clip)[*value_of.effect]);
  } else {
    keyframes = item->clip   ? keyframes_of(*item->clip, value_of.property)
                : item->text ? keyframes_of(*item->text, value_of.property)
                             : keyframes_of(*item->shape, value_of.property);
  }
  // One that is there already keeps its easing.
  std::string easing = "linear";
  const Ms stored = item->clip ? source_at(*item->clip, at) : at - item->start();
  if (keyframes) {
    const bool backwards = item->clip && direction(*item->clip) == Direction::backwards;
    const std::vector<Keyframe> present = backwards ? in_other_order(*keyframes) : *keyframes;
    const auto same = std::ranges::find(present, stored, &Keyframe::at_ms);
    if (same != present.end()) easing = same->easing.value().name();
  }
  auto params = keyframe_params(last_selected(), value_of, selected_clip());
  params["keyframes"] = rfl::Generic(
      rfl::Generic::Array{object({{"at_ms", at}, {"value", value}, {"easing", easing}})});
  params["mode"] = rfl::Generic("add");
  edit({{"set_keyframes", rfl::Generic(std::move(params))}});
}

void EditorSession::removeAnimation(const QString& property) {
  auto params = keyframe_params(last_selected(), animated_value(property), selected_clip());
  params["keyframes"] = rfl::Generic(rfl::Generic::Array());
  edit({{"set_keyframes", rfl::Generic(std::move(params))}});
}

void EditorSession::changeText(const QVariantMap& changes) {
  QVariantMap own = changes;
  const QVariant style = own.take(QStringLiteral("style"));
  Requests requests;
  if (!own.isEmpty()) requests.push_back({"update_text", with_id("text_id", last_selected(), own)});
  if (style.isValid()) {
    std::vector<std::string> ids;
    for (const PlacedItem& item : selected_items()) {
      if (item.text) ids.push_back(item.id());
    }
    std::ranges::move(style_texts(ids, generic(style)), std::back_inserter(requests));
  }
  run(requests);
}

void EditorSession::changeShape(const QVariantMap& changes) {
  QVariantMap own = changes;
  const QVariant style = own.take(QStringLiteral("style"));
  Requests requests;
  for (const PlacedItem& item : selected_items()) {
    if (!item.shape) continue;
    QVariantMap params;
    if (item.id() == last_selected()) params = own;
    if (style.isValid()) params["style"] = style;
    if (!params.isEmpty()) {
      requests.push_back({"update_shape", with_id("shape_id", item.id(), params)});
    }
  }
  run(requests);
}

void EditorSession::styleTrackLikeThis() {
  const auto item = last_item();
  if (!item || !item->text) return;
  std::vector<PlacedItem> all;
  for (const TextItem& other : *items_of(*item->track)) {
    all.push_back({.track = item->track, .text = &other});
  }
  run(paste_properties(*item, all));
}

void EditorSession::update_captions() {
  QVariantMap now;
  if (!proposed()) {
    bool waiting = false;
    QVariantList tracks;
    for (const Track& track : document().tracks) {
      const Speech speech = speech_on(track, [&](const std::string& asset) -> const FootageLayers& {
        return project_.footage(asset);
      });
      waiting = waiting || speech == Speech::waiting;
      if (speech == Speech::ready) {
        tracks.append(
            QVariantMap{{"value", text(track_id(track))}, {"label", text(track_name(track))}});
      }
    }
    const UsualCaptions usual = usual_captions(document().settings);
    now = {{"possible", !tracks.isEmpty()},
           {"why", !tracks.isEmpty() ? QString()
                   : waiting         ? tr("Captions: the speech is still being transcribed")
                                     : tr("Captions: no speech was found on the timeline")},
           {"exist", caption_track(document()) != nullptr},
           {"tracks", tracks},
           {"look", text(usual.look)},
           {"words", usual.max_words}};
  }
  if (now == captions_) return;
  captions_ = std::move(now);
  emit captionsChanged();
}

FootageIndexes EditorSession::footage() const {
  FootageIndexes footage;
  for (const MediaEntry& entry : project_.media()) {
    footage[entry.info.id] = {entry.info.original_filename, project_.footage(entry.info.id),
                              faces_off_};
  }
  return footage;
}

void EditorSession::apply_planned(
    const std::function<PlannedEdit(const FootageIndexes&)>& plan_edit, const QString& nothing) {
  if (proposed()) return;
  attempt(this, [&] {
    const PlannedEdit plan = plan_edit(footage());
    run(plan.requests);
    const auto note = plan.notes.get("note");
    QString said = note ? text(note->to_string().value_or("")) : QString();
    if (said.isEmpty() && plan.requests.empty()) said = nothing;
    if (said.isEmpty()) return;
    said[0] = said[0].toUpper();
    emit message(said + u'.');
  });
}

void EditorSession::matchLoudness() {
  apply_planned(
      [&](const FootageIndexes& indexes) {
        return plan_levels(document(), indexes, ids_of(alike()), kSpeechLufs);
      },
      tr("no clip with speech was found"));
}

void EditorSession::set_faces_off(bool off) {
  faces_off_ = off;
  library_.set_faces_off(off);
}

std::vector<std::string> EditorSession::clips_with_picture() const {
  const std::vector<PlacedItem> selected = alike();
  if (!selected.empty()) {
    return is_video(*selected.front().track) ? ids_of(selected) : std::vector<std::string>();
  }
  std::vector<std::string> ids;
  for (const Clip& clip : *clips_of(main_track(document()))) ids.push_back(clip.id);
  return ids;
}

void EditorSession::blurFaces() {
  apply_planned([&](const FootageIndexes& indexes) {
    return plan_blur_faces(document(), indexes, context().assets,
                           {.clip_ids = clips_with_picture()});
  });
}

void EditorSession::showFaces() {
  apply_planned([&](const FootageIndexes& indexes) {
    return plan_blur_faces(document(), indexes, context().assets,
                           {.clip_ids = clips_with_picture(), .remove = true});
  });
}

void EditorSession::followFace() {
  apply_planned([&](const FootageIndexes& indexes) {
    PlannedEdit all;
    Notes notes;
    std::set<std::string> said;
    for (const std::string& id : clips_with_picture()) {
      PlannedEdit one = plan_follow_face(document(), indexes, context().assets, {.clip_id = id});
      std::ranges::move(one.requests, std::back_inserter(all.requests));
      const auto note = one.notes.get("note");
      const std::string why = note ? note->to_string().value_or("") : "";
      if (!why.empty() && said.insert(why).second) notes.add(why);
    }
    notes.write(all.notes);
    return all;
  });
}

QVariantMap EditorSession::loudness() const {
  const std::optional<int> now = loudness_now(document(), footage());
  if (now) return {{"known", true}, {"lufs", *now / 10.0}};
  return {{"known", false},
          {"why", tr("Nothing is heard in this project, or its files aren't measured yet.")}};
}

void EditorSession::setLoudness(int target) {
  apply_planned(
      [&](const FootageIndexes& indexes) { return plan_loudness(document(), indexes, target); });
}

void EditorSession::makeCaptions(const QString& track, int words, const QString& look) {
  if (proposed()) return;
  attempt(this, [&] {
    const PlannedEdit plan = plan_captions(document(), footage(),
                                           {.track_id = track.toStdString(),
                                            .max_words = words,
                                            .look = look.toStdString(),
                                            .position = ""});
    if (plan.requests.empty()) {
      emit message(tr("No speech was found on this track."));
    } else {
      edit(plan.requests);
    }
  });
}

void EditorSession::addCaptionsFrom(const QUrl& url) {
  if (proposed()) return;
  const QString name = QFileInfo(url.toLocalFile()).fileName();
  QFile file(url.toLocalFile());
  // Hours of captions have less than a megabyte.
  constexpr qint64 kLargest = 20'000'000;
  if (!file.open(QIODevice::ReadOnly) || file.size() > kLargest) {
    emit message(tr("%1 can't be read.").arg(name));
    return;
  }
  CaptionImport import;
  try {
    import = import_captions(file.readAll().toStdString(), document());
  } catch (const std::exception& error) {
    emit message(name + QStringLiteral(": ") + QString::fromUtf8(error.what()));
    return;
  }
  if (import.count == 0) {
    emit message(tr("There are no captions in %1.").arg(name));
  } else if (edit(import.requests)) {
    emit message(import.shortened == 0
                     ? tr("Added %n caption(s).", nullptr, import.count)
                     : tr("Added %1 captions. %2 were too long and lost their end.")
                           .arg(import.count)
                           .arg(import.shortened));
  }
}

bool EditorSession::canResize(int width, int height) const {
  constexpr int kLeast = 16;
  constexpr int kMost = 3840;
  return std::min(width, height) >= kLeast && std::max(width, height) <= kMost && width % 2 == 0 &&
         height % 2 == 0 && !is_too_heavy(width, height, fps()) &&
         (width != canvas_width() || height != canvas_height());
}

void EditorSession::resize(int width, int height, bool fill) {
  edit({request("resize_project",
                {{"width", width}, {"height", height}, {"clips", fill ? "fill" : "keep"}})});
}

void EditorSession::setBrief(const QString& brief) {
  attempt(this, [&] { project_.set_brief(brief.trimmed().left(kMaxBrief).toStdString()); });
  emit briefChanged();
}

// --- times as text ---

QString EditorSession::formatTime(qint64 ms) const { return text(format_time(ms)); }
QString EditorSession::formatShort(qint64 ms) const { return text(format_short(ms)); }
qint64 EditorSession::parseTime(const QString& input) const {
  const std::optional<Ms> ms = parse_time(input.toStdString());
  return ms ? snap_to_frame(*ms, fps()) : -1;
}

}  // namespace editor
