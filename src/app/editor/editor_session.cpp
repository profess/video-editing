#include "app/editor/editor_session.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

#include "app/editor/attempt.hpp"
#include "document/animation.hpp"
#include "document/effects.hpp"
#include "document/generic.hpp"
#include "document/properties.hpp"
#include "document/transitions.hpp"
#include "operations/describe.hpp"
#include "operations/ids.hpp"
#include "timeline/layout.hpp"

namespace editor {
namespace {

constexpr Ms kTextDuration = 3000;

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
  // All numbers in documents are whole; JavaScript has only one kind.
  return rfl::Generic(static_cast<std::int64_t>(std::llround(value.toDouble())));
}

rfl::Generic with_id(const char* name, const std::string& id, const QVariantMap& changes) {
  auto params = generic(QVariant(changes)).to_object().value();
  params[name] = rfl::Generic(id);
  return rfl::Generic(std::move(params));
}

/// The settings of a type as the window needs them; with their values if there is an effect.
QVariantList settings_of(const EffectKind& kind, const Effect* effect = nullptr) {
  QVariantList result;
  for (const EffectSetting& setting : effect_settings()) {
    const std::optional<SettingRange>& range = kind.*setting.range;
    if (!range) continue;
    QVariantMap entry{{"name", text(setting.name)}, {"label", text(setting.label)},
                      {"unit", text(setting.unit)}, {"from", range->least},
                      {"to", range->most},          {"preset", range->preset}};
    if (effect) entry["value"] = values_of(*effect).*setting.value;
    result.append(entry);
  }
  return result;
}

QVariantList effects_for_window(const Clip& clip) {
  QVariantList result;
  for (const Effect& effect : effects_of(clip)) {
    const EffectKind& kind = kind_of(effect);
    result.append(QVariantMap{{"type", text(kind.type)},
                              {"label", text(kind.label)},
                              {"enabled", is_enabled(effect)},
                              {"settings", settings_of(kind, &effect)}});
  }
  return result;
}

/// Every property of a clip, also those that are as usual.
QVariantMap properties_of(const ProjectDocument& document, const Clip& clip) {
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
  const Clip* before = clip_before(clips, i, min_ms);
  const auto transition = active_transition(clips, i, min_ms);
  return {
      {"trackKind", text(track_kind(track))},
      {"onMainTrack", &track == &main_track(document)},
      {"speedPercent", speed_percent(clip)},
      {"volumePercent", volume_percent(clip)},
      {"muted", is_muted(clip)},
      {"fadeInMs", static_cast<qint64>(fades.in)},
      {"fadeOutMs", static_cast<qint64>(fades.out)},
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
      {"effects", effects_for_window(clip)},
      {"transition", transition ? text(transition->type.name()) : QStringLiteral("none")},
      {"transitionMs", static_cast<qint64>(transition ? transition->duration_ms : 0)},
      // 0 if there is no clip to come from.
      {"longestTransitionMs", static_cast<qint64>(before ? longest_transition(*before, clip) : 0)}};
}

/// For animated properties, their value now instead of a constant one, and their names.
void add_animations(const std::optional<Animations>& animations, Ms at, QVariantMap& result) {
  static const std::map<std::string, const char*> names = {{"opacity_percent", "opacityPercent"},
                                                           {"scale_percent", "scalePercent"},
                                                           {"x_percent", "xPercent"},
                                                           {"y_percent", "yPercent"},
                                                           {"volume_percent", "volumePercent"}};
  QStringList animated;
  for (const Animation& animation : animations.value_or(Animations())) {
    const std::string property = animation.property.name();
    animated.append(text(property));
    result[names.at(property)] = value_at(animation.keyframes, static_cast<double>(at));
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

EditorSession::EditorSession(Project project, QObject* parent)
    : QObject(parent), project_(std::move(project)), library_(&project_) {
  connect(&playback_, &Playback::message, this, &EditorSession::message);
  connect(&playback_, &Playback::playheadChanged, this, [this] {
    const Clip* clip = selected_clip();
    const TextItem* item = selected_text();
    // The values of an animated item are other ones at another time.
    if ((clip && clip->animations.value()) || (item && item->animations.value())) {
      emit selectionChanged();
    }
  });
  connect(&library_, &MediaLibrary::message, this, &EditorSession::message);
  connect(&library_, &MediaLibrary::changed, this, &EditorSession::refresh);
  refresh();
}

// --- showing ---

int EditorSession::canvas_width() const {
  return static_cast<int>(raw(project_.document().settings.width));
}
int EditorSession::canvas_height() const {
  return static_cast<int>(raw(project_.document().settings.height));
}

qint64 EditorSession::duration() const { return duration_ms(document()); }

QVariantList EditorSession::effect_kinds() const {
  QVariantList result;
  for (const EffectKind& kind : ::editor::effect_kinds()) {
    result.append(QVariantMap{
        {"type", text(kind.type)}, {"label", text(kind.label)}, {"settings", settings_of(kind)}});
  }
  return result;
}

EditContext EditorSession::context() const {
  return {.assets = project_.assets(), .new_id = new_uuid};
}

void EditorSession::refresh() {
  std::erase_if(solo_, [&](const std::string& id) { return !find_track(document(), id); });
  if (!selected_.empty() && !selected_clip() && !selected_text()) selected_.clear();
  refresh_lists();
  playback_.show(document(), solo_, project_.media());
  history_.show(project_);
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
  emit proposedChanged();
}

// --- the selection ---

const Clip* EditorSession::selected_clip() const { return find_clip_in(document(), selected_); }
const TextItem* EditorSession::selected_text() const { return find_text_in(document(), selected_); }

void EditorSession::select(const QString& id) {
  if (id.toStdString() == selected_) return;
  selected_ = id.toStdString();
  emit selectionChanged();
}

QVariantMap EditorSession::selection() const {
  if (const Clip* clip = selected_clip()) {
    QVariantMap result{{"kind", "clip"},
                       {"id", text(clip->id)},
                       {"startMs", clip->timeline_start_ms},
                       {"inMs", clip->source_in_ms},
                       {"outMs", clip->source_out_ms},
                       {"endMs", end_ms(*clip)}};
    result.insert(properties_of(document(), *clip));
    add_animations(clip->animations.value(), source_at(*clip, playback_.playhead_ms()), result);
    const auto& rows = library_.media()->rows();
    const auto row = std::ranges::find(rows, text(clip->asset_id), &MediaRow::id);
    if (row != rows.end()) {
      result["name"] = row->name;
      result["facts"] = row->detail;
    }
    return result;
  }
  if (const TextItem* item = selected_text()) {
    const TextStyle& style = item->style.value();
    QVariantMap result{{"kind", "text"},
                       {"id", text(item->id)},
                       {"startMs", item->timeline_start_ms},
                       {"durationMs", item->duration_ms},
                       {"endMs", end_ms(*item)},
                       {"opacityPercent", 100},
                       {"scalePercent", 100},
                       {"text", text(item->text)},
                       {"fontSize", static_cast<int>(raw(style.font_size))},
                       {"color", text(raw(style.color))},
                       {"position", text(style.position.value().name())},
                       {"background", raw(style.background)}};
    add_animations(item->animations.value(), playback_.playhead_ms() - item->timeline_start_ms,
                   result);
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
  const Ms at = snap_to_frame(playback_.playhead_ms(), fps());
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

void EditorSession::deleteSelection(bool ripple) {
  if (selected_clip()) {
    edit({request("delete_clip", {{"clip_id", selected_}, {"ripple", ripple}})});
  } else if (selected_text()) {
    edit({request("delete_text", {{"text_id", selected_}})});
  }
}

void EditorSession::addText() {
  const auto applied = edit(
      {request("add_text", {{"text", "Title"},
                            {"timeline_start_ms", snap_to_frame(playback_.playhead_ms(), fps())},
                            {"duration_ms", kTextDuration}})});
  if (applied && !applied->front().created_ids.empty()) {
    select(text(applied->front().created_ids.back()));
  }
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
  if (applied && !applied->front().created_ids.empty()) {
    select(text(applied->front().created_ids.back()));
  }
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
  playback_.show(document(), solo_, project_.media());
}

void EditorSession::moveClip(qint64 start_ms) {
  edit({request("move_clip", {{"clip_id", selected_}, {"timeline_start_ms", Ms{start_ms}}})});
}

void EditorSession::trimClip(const QString& edge, qint64 ms, bool ripple) {
  edit({request("trim_clip",
                {{"clip_id", selected_}, {edge.toStdString(), Ms{ms}}, {"ripple", ripple}})});
}

void EditorSession::changeClip(const QVariantMap& changes) {
  auto params = generic(QVariant(changes)).to_object().value();
  params["clip_ids"] = rfl::Generic(rfl::Generic::Array{rfl::Generic(selected_)});
  edit({{"set_clip_properties", rfl::Generic(std::move(params))}});
}

void EditorSession::changeEffects(const QVariantList& effects) {
  edit({{"set_effects", object({{"clip_ids", rfl::Generic::Array{rfl::Generic(selected_)}},
                                {"effects", generic(QVariant(effects))},
                                {"mode", "replace"}})}});
}

void EditorSession::changeTransition(const QString& type, qint64 ms) {
  edit({{"set_transition", object({{"clip_ids", rfl::Generic::Array{rfl::Generic(selected_)}},
                                   {"type", type.toStdString()},
                                   {"duration_ms", ms}})}});
}

void EditorSession::setKeyframe(const QString& property, int value) {
  const std::string name = property.toStdString();
  const Clip* clip = selected_clip();
  const TextItem* item = selected_text();
  if (!clip && !item) return;
  const Ms start = clip ? clip->timeline_start_ms : item->timeline_start_ms;
  const Ms end = clip ? end_ms(*clip) : end_ms(*item);
  const Ms at = std::clamp<Ms>(snap_to_frame(playback_.playhead_ms(), fps()), start, end);
  // One that is there already keeps its easing.
  std::string easing = "linear";
  const Ms stored = clip ? source_at(*clip, at) : at - start;
  if (const auto* keyframes = clip ? keyframes_of(*clip, name) : keyframes_of(*item, name)) {
    const auto same = std::ranges::find(*keyframes, stored, &Keyframe::at_ms);
    if (same != keyframes->end()) easing = same->easing.value().name();
  }
  edit({{"set_keyframes",
         object({{"item_id", selected_},
                 {"property", name},
                 {"keyframes", rfl::Generic::Array{object(
                                   {{"at_ms", at}, {"value", value}, {"easing", easing}})}},
                 {"mode", "add"}})}});
}

void EditorSession::removeAnimation(const QString& property) {
  edit({{"set_keyframes", object({{"item_id", selected_},
                                  {"property", property.toStdString()},
                                  {"keyframes", rfl::Generic::Array()}})}});
}

void EditorSession::changeText(const QVariantMap& changes) {
  edit({{"update_text", with_id("text_id", selected_, changes)}});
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
