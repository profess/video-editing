#include "app/editor/editor_session.hpp"

#include <QCoreApplication>
#include <QStringList>
#include <algorithm>
#include <cmath>
#include <utility>

#include "operations/describe.hpp"
#include "operations/ids.hpp"
#include "operations/support/params.hpp"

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
    : QObject(parent), project_(std::move(project)) {
  // Called on decoding threads, so it only asks the UI thread for a new picture.
  preview_ = std::make_shared<Preview>([session = QPointer(this)] {
    QMetaObject::invokeMethod(
        qApp,
        [session] {
          if (!session) return;
          if (session->view_) session->view_->update();
          session->update_note();
        },
        Qt::QueuedConnection);
  });
  timer_.setInterval(16);
  connect(&timer_, &QTimer::timeout, this, &EditorSession::tick);
  connect(&importer_, &MediaImporter::busyChanged, this, &EditorSession::importingChanged);
  refresh();
}

EditorSession::~EditorSession() {
  preview_->pause();
  if (view_) view_->set_preview(nullptr);
}

void EditorSession::setView(PreviewItem* view) {
  view_ = view;
  if (view_) view_->set_preview(preview_);
}

// --- playing ---

void EditorSession::set_playhead(Ms at) {
  if (playhead_ == at) return;
  playhead_ = at;
  emit playheadChanged();
}

void EditorSession::seek(qint64 ms) {
  const Ms at = std::clamp<Ms>(snap_to_frame(ms, fps()), 0, duration());
  preview_->show(at);
  set_playhead(at);
  if (view_) view_->update();
  update_note();
}

void EditorSession::step(int frames) {
  pause();
  seek(frame_time(std::max<std::int64_t>(project_frame(playhead_, fps()) + frames, 0), fps()));
}

void EditorSession::togglePlaying() {
  if (playing()) {
    pause();
    return;
  }
  if (duration() == 0) return;
  if (playhead_ >= duration()) seek(0);
  try {
    preview_->play();
  } catch (const std::exception& error) {
    report(error);
    return;
  }
  timer_.start();
  if (view_) view_->update();
  emit playingChanged();
}

void EditorSession::pause() {
  if (!playing()) return;
  preview_->pause();
  timer_.stop();
  emit playingChanged();
  seek(preview_->position());  // onto a frame
}

void EditorSession::tick() {
  const Ms at = preview_->position();
  if (at >= duration()) {
    pause();
    seek(duration());
    return;
  }
  set_playhead(at);
  update_note();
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

MediaFiles EditorSession::files() const {
  MediaFiles files;
  for (const MediaEntry& entry : project_.media()) {
    if (!entry.missing) files[entry.info.id] = entry.path;
  }
  return files;
}

void EditorSession::refresh() {
  std::erase_if(solo_, [&](const std::string& id) { return !find_track(document(), id); });
  if (!selected_.empty() && !selected_clip() && !selected_text()) selected_.clear();
  refresh_lists();
  refresh_preview();
  history_.show(project_);
  emit documentChanged();
  emit selectionChanged();
  if (playhead_ > duration()) seek(duration());
  update_note();
}

void EditorSession::refresh_lists() {
  tracks_.show(drag_ ? *drag_ : document(), project_.media(), solo_);
  media_.show(project_, indexing_, indexing_step_);
}

void EditorSession::refresh_preview() {
  try {
    preview_->set_project(with_solo(document(), solo_), project_.assets(), files());
  } catch (const std::exception& error) {
    timer_.stop();
    emit playingChanged();
    report(error);
  }
  if (view_) view_->update();
}

void EditorSession::update_note() {
  QStringList notes;
  std::set<std::string> named;
  for (const Track& track : document().tracks) {
    const std::vector<Clip>* clips = clips_of(track);
    if (!clips) continue;
    for (const Clip& clip : *clips) {
      if (playhead_ < clip.timeline_start_ms || playhead_ >= end_ms(clip)) continue;
      if (!named.insert(clip.asset_id).second) continue;
      const MediaEntry* entry = project_.find_media(clip.asset_id);
      if (!entry) continue;
      const QString name = text(entry->info.original_filename);
      const auto error = preview_->errors().find(clip.asset_id);
      if (entry->missing) {
        notes << tr("%1: file missing").arg(name);
      } else if (error != preview_->errors().end()) {
        notes << name + QStringLiteral(": ") + text(error->second);
      }
    }
  }
  if (preview_->falling_behind()) notes << tr("The pictures can't keep up with the sound");
  const QString note = notes.join(QStringLiteral(" · "));
  if (note == note_) return;
  note_ = note;
  emit previewNoteChanged();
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

void EditorSession::report(const std::exception& error) {
  const auto* refused = dynamic_cast<const OperationError*>(&error);
  emit message(refused ? text(plain_message(*refused)) : QString::fromUtf8(error.what()));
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
    const auto& rows = media_.rows();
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
  try {
    applied = project_.commit(Actor::user, requests);
  } catch (const std::exception& error) {
    report(error);
  }
  refresh();
  return applied;
}

bool EditorSession::apply_proposal(const std::vector<AppliedOperation>& operations,
                                   const ProjectDocument& expected, std::int64_t base_version) {
  try {
    if (!project_.apply_proposal(operations, expected, base_version)) return false;
  } catch (const std::exception& error) {
    report(error);
    return false;
  }
  refresh();
  return true;
}

void EditorSession::undo() {
  if (!can_undo()) return;
  try {
    project_.undo();
  } catch (const std::exception& error) {
    report(error);
  }
  refresh();
}

void EditorSession::redo() {
  if (!can_redo()) return;
  try {
    project_.redo();
  } catch (const std::exception& error) {
    report(error);
  }
  refresh();
}

void EditorSession::split() {
  if (proposed()) return;
  const Ms at = snap_to_frame(playhead_, fps());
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
  const auto applied =
      edit({request("add_text", {{"text", "Title"},
                                 {"timeline_start_ms", snap_to_frame(playhead_, fps())},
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
                           {"timeline_start_ms", snap_to_frame(playhead_, fps())},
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
  refresh_preview();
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

// --- media ---

void EditorSession::addFiles(const QList<QUrl>& files) {
  for (const QUrl& file : files) {
    if (!file.isLocalFile()) continue;
    const std::filesystem::path path = file.toLocalFile().toStdString();
    importer_.probe(path, [this, path](const MediaImporter::Result& result) {
      const QString name = text(path.filename().string());
      if (const auto* reason = std::get_if<QString>(&result)) {
        emit message(name + QStringLiteral(": ") + *reason);
        return;
      }
      try {
        const std::size_t before = project_.media().size();
        const std::string id = project_.add_media(path, std::get<MediaFacts>(result));
        if (project_.media().size() == before) {
          emit message(tr("%1 is in the project already.").arg(name));
        }
        refresh();
        emit mediaAdded(text(id));
      } catch (const std::exception& error) {
        report(error);
      }
    });
  }
}

void EditorSession::locate(const QString& asset_id, const QUrl& file) {
  const std::filesystem::path path = file.toLocalFile().toStdString();
  importer_.probe(
      path, [this, id = asset_id.toStdString(), path](const MediaImporter::Result& result) {
        if (const auto* reason = std::get_if<QString>(&result)) {
          emit message(text(path.filename().string()) + QStringLiteral(": ") + *reason);
          return;
        }
        try {
          if (const auto refused = project_.locate(id, path, std::get<MediaFacts>(result))) {
            emit message(text(*refused));
          }
          refresh();
          emit mediaAdded(text(id));
        } catch (const std::exception& error) {
          report(error);
        }
      });
}

void EditorSession::checkMedia() {
  try {
    if (project_.check_media()) refresh();
  } catch (const std::exception& error) {
    report(error);
  }
}

void EditorSession::setBrief(const QString& brief) {
  try {
    project_.set_brief(brief.trimmed().left(kMaxBrief).toStdString());
  } catch (const std::exception& error) {
    report(error);
  }
  emit briefChanged();
}

void EditorSession::put_footage(const std::string& asset_id, FootageLayers layers) {
  try {
    project_.put_footage(asset_id, std::move(layers));
  } catch (const std::exception& error) {
    report(error);
  }
  refresh_lists();
}

void EditorSession::show_indexing(const std::string& asset_id, const QString& step) {
  indexing_ = asset_id;
  indexing_step_ = step;
  refresh_lists();
}

// --- times as text ---

QString EditorSession::formatTime(qint64 ms) const { return text(format_time(ms)); }
QString EditorSession::formatShort(qint64 ms) const { return text(format_short(ms)); }
qint64 EditorSession::parseTime(const QString& input) const {
  const std::optional<Ms> ms = parse_time(input.toStdString());
  return ms ? snap_to_frame(*ms, fps()) : -1;
}

}  // namespace editor
