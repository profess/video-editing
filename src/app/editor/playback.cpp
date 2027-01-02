#include "app/editor/playback.hpp"

#include <QCoreApplication>
#include <QStringList>
#include <algorithm>

#include "app/editor/attempt.hpp"
#include "document/properties.hpp"

namespace editor {
namespace {

QString text(const std::string& value) { return QString::fromStdString(value); }

}  // namespace

Playback::Playback(QObject* parent) : QObject(parent) {
  // Called on decoding threads, so it only asks the UI thread for a new picture.
  preview_ = std::make_shared<Preview>([playback = QPointer(this)] {
    QMetaObject::invokeMethod(
        qApp,
        [playback] {
          if (!playback) return;
          if (playback->view_) playback->view_->update();
          playback->update_note();
        },
        Qt::QueuedConnection);
  });
  timer_.setInterval(16);
  connect(&timer_, &QTimer::timeout, this, &Playback::tick);
}

Playback::~Playback() {
  preview_->pause();
  if (view_) view_->set_preview(nullptr);
}

void Playback::setView(PreviewItem* view) {
  view_ = view;
  if (view_) view_->set_preview(preview_);
}

void Playback::set_playhead(Ms at) {
  if (playhead_ == at) return;
  playhead_ = at;
  emit playheadChanged();
}

void Playback::seek(qint64 ms) {
  const Ms at = std::clamp<Ms>(snap_to_frame(ms, fps()), 0, duration());
  preview_->show(at);
  set_playhead(at);
  if (view_) view_->update();
  update_note();
}

void Playback::step(int frames) {
  pause();
  seek(frame_time(std::max<std::int64_t>(project_frame(playhead_, fps()) + frames, 0), fps()));
}

void Playback::togglePlaying() {
  if (playing()) {
    pause();
    return;
  }
  if (duration() == 0) return;
  if (playhead_ >= duration()) seek(0);
  if (!attempt(this, [&] { preview_->play(); })) return;
  timer_.start();
  if (view_) view_->update();
  emit playingChanged();
}

void Playback::pause() {
  if (!playing()) return;
  preview_->pause();
  timer_.stop();
  emit playingChanged();
  seek(preview_->position());  // onto a frame
}

void Playback::tick() {
  const Ms at = preview_->position();
  if (at >= duration()) {
    pause();
    seek(duration());
    return;
  }
  set_playhead(at);
  update_note();
}

QString Playback::outline_error(const std::string& clip_id) const {
  const auto error = preview_->outline_errors().find(clip_id);
  return error == preview_->outline_errors().end() ? QString() : text(error->second);
}

void Playback::update_note() {
  if (const std::size_t count = preview_->outline_errors().size(); count != outline_errors_) {
    outline_errors_ = count;
    emit outlineErrorsChanged();
  }
  QStringList notes;
  std::set<std::string> named;
  for (const Track& track : document_.tracks) {
    const std::vector<Clip>* clips = clips_of(track);
    if (!clips) continue;
    for (const Clip& clip : *clips) {
      if (is_disabled(clip) || playhead_ < clip.timeline_start_ms || playhead_ >= end_ms(clip))
        continue;
      if (!named.insert(clip.asset_id).second) continue;
      const auto entry =
          std::ranges::find(media_, clip.asset_id, [](const MediaEntry& m) { return m.info.id; });
      if (entry == media_.end()) continue;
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
  emit noteChanged();
}

void Playback::show(const ProjectDocument& document, const std::set<std::string>& solo,
                    const std::vector<MediaEntry>& media, MadeByClip made) {
  document_ = document;
  media_ = media;
  std::vector<AssetInfo> assets;
  assets.reserve(media.size());
  for (const MediaEntry& entry : media) assets.push_back(entry.info);
  if (!attempt(this, [&] {
        preview_->set_project(with_solo(document, solo), assets, files_of(media), std::move(made));
      })) {
    timer_.stop();
    emit playingChanged();
  }
  if (view_) view_->update();
  update_note();
}

void Playback::stay_inside() {
  if (playhead_ > duration()) seek(duration());
}

MediaFiles files_of(const std::vector<MediaEntry>& media) {
  MediaFiles files;
  for (const MediaEntry& entry : media) {
    if (!entry.missing) files[entry.info.id] = entry.path;
  }
  return files;
}

}  // namespace editor
