#include "app/editor/editor_session.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "app/editor/attempt.hpp"
#include "document/generic.hpp"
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
    return {{"kind", "text"},
            {"id", text(item->id)},
            {"startMs", item->timeline_start_ms},
            {"durationMs", item->duration_ms},
            {"text", text(item->text)},
            {"fontSize", static_cast<int>(raw(style.font_size))},
            {"color", text(raw(style.color))},
            {"position", text(style.position.value().name())},
            {"background", raw(style.background)}};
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
