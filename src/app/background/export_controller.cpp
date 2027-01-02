#include "app/background/export_controller.hpp"

#include <QProcess>
#include <QStringList>
#include <algorithm>
#include <exception>
#include <filesystem>
#include <set>
#include <utility>

#include "app/background/export_settings.hpp"
#include "document/generic.hpp"
#include "document/made_needs.hpp"
#include "document/properties.hpp"
#include "export/export_video.hpp"

namespace editor {

ExportController::~ExportController() { stop(); }

void ExportController::stop() {
  cancelled_ = true;
  if (thread_.joinable()) thread_.join();
  request_.reset();
  needed_.clear();
  failed_clips_.clear();
  failed_persons_.clear();
  if (maker_) maker_->hold({});
}

void ExportController::set_session(EditorSession* session) {
  if (session_ == session) return;
  stop();
  if (state_ == QStringLiteral("waiting")) {
    state_.clear();
    emit changed();
  }
  if (session_) session_->disconnect(this);
  session_ = session;
  if (session_) {
    connect(session_, &EditorSession::documentChanged, this, &ExportController::blockerChanged);
  }
  emit sessionChanged();
  emit blockerChanged();
}

void ExportController::set_maker(MadeFilesMaker* maker) {
  if (maker_ == maker) return;
  if (maker_) maker_->disconnect(this);
  maker_ = maker;
  if (maker_) {
    connect(maker_, &MadeFilesMaker::changed, this, &ExportController::preparingChanged);
    connect(maker_, &MadeFilesMaker::changed, this, &ExportController::go_on);
  }
  emit makerChanged();
  emit preparingChanged();
}

std::vector<std::string> ExportController::smooth_clips_to_change() const {
  if (!session_ || session_->can_smooth_motion()) return {};
  return clips_with_smooth_motion(session_->project().document(), session_->project().assets());
}

std::vector<std::string> ExportController::blocking_clips() const {
  std::vector<std::string> clips = smooth_clips_to_change();
  if (!clips.empty() || !session_) return clips;
  std::ranges::copy_if(failed_persons_, std::back_inserter(clips), [&](const std::string& id) {
    return find_clip_in(session_->project().document(), id) != nullptr;
  });
  return clips;
}

void ExportController::selectBlocking() {
  QStringList ids;
  for (const std::string& id : blocking_clips()) ids << QString::fromStdString(id);
  if (session_ && !ids.isEmpty()) session_->selectAll(ids);
}

QString ExportController::preparing() const {
  if (!session_ || !maker_) return {};
  const auto needed = request_ ? needed_ : session_->needed_files(session_->project().document());
  const std::size_t count = maker_->outlook(needed).waiting.size();
  if (count == 0) return {};
  return count == 1 ? tr("Still preparing 1 clip…") : tr("Still preparing %1 clips…").arg(count);
}

QString ExportController::blocker() const {
  if (!session_) return {};
  const Project& project = session_->project();
  if (duration_ms(project.document()) == 0) return tr("Add a clip or text first.");
  std::set<std::string> used;
  for (const Track& track : project.document().tracks) {
    if (const std::vector<Clip>* clips = clips_of(track)) {
      for (const Clip& clip : *clips) {
        if (!is_disabled(clip)) used.insert(clip.asset_id);
      }
    }
  }
  QStringList missing;
  for (const MediaEntry& entry : project.media()) {
    if (entry.missing && used.contains(entry.info.id)) {
      missing << QString::fromStdString(entry.info.original_filename);
    }
  }
  if (!missing.isEmpty()) {
    return tr("These files are missing: %1. Locate them in the library first.")
        .arg(missing.join(QStringLiteral(", ")));
  }
  const std::size_t smooth = smooth_clips_to_change().size();
  if (smooth == 0) return {};
  return smooth == 1
             ? tr("Smooth slow motion needs macOS 15.4. Switch it off for 1 clip to export.")
             : tr("Smooth slow motion needs macOS 15.4. Switch it off for %1 clips to "
                  "export.")
                   .arg(smooth);
}

QVariantList ExportController::caption_tracks() const {
  if (!session_) return {};
  std::vector<const Track*> tracks;
  for (const Track& track : session_->project().document().tracks) {
    if (is_overlay(track) && !items_of(track)->empty()) tracks.push_back(&track);
  }
  std::ranges::stable_sort(tracks, [](const Track* a, const Track* b) {
    if (is_caption_track(*a) != is_caption_track(*b)) return is_caption_track(*a);
    return items_of(*a)->size() > items_of(*b)->size();
  });
  QVariantList result;
  for (const Track* track : tracks) {
    result.append(QVariantMap{{"value", QString::fromStdString(track_id(*track))},
                              {"label", QString::fromStdString(track_name(*track))},
                              {"captions", is_caption_track(*track)}});
  }
  return result;
}

QVariantMap ExportController::describe(const QVariantMap& given, const QUrl& file) const {
  if (!session_) return {};
  const ProjectDocument& document = session_->project().document();
  const ExportOptions options = export_options(given);
  const Size size = output_size(document.settings, options.short_side);
  QString problem;
  try {
    check_export(document, session_->project().assets(), options);
  } catch (const std::exception& error) {
    problem = QString::fromUtf8(error.what());
  }
  QVariantList sizes;
  const auto add = [&](int short_side, const QString& name) {
    const Size pixels = output_size(document.settings, short_side);
    if (!can_encode(options, pixels)) return;
    sizes.append(QVariantMap{
        {"value", short_side},
        {"label", QStringLiteral("%1 (%2 × %3)").arg(name).arg(pixels.width).arg(pixels.height)}});
  };
  add(0, tr("As the project"));
  for (const int side : {2160, 1440, 1080, 720, 480}) add(side, QString::number(side));
  if (options.kind == ExportOptions::Kind::gif) add(360, QStringLiteral("360"));
  const std::filesystem::path captions =
      file.isEmpty() ? std::filesystem::path()
                     : caption_file_of(file.toLocalFile().toStdString(), options);
  std::error_code ignored;
  return {{"width", size.width},
          {"height", size.height},
          {"fps", static_cast<int>(raw(document.settings.fps))},
          {"duration_ms", static_cast<qint64>(length_of(options, document))},
          {"extension", QString::fromStdString(extension_of(options))},
          {"problem", problem},
          {"sizes", sizes},
          {"caption_file_exists", !captions.empty() && std::filesystem::exists(captions, ignored)}};
}

QVariantMap ExportController::lastOptions() const { return last_export_options(); }

void ExportController::start(const QUrl& file, const QVariantMap& options) {
  if (!session_ || state_ == QStringLiteral("running") || state_ == QStringLiteral("waiting") ||
      !blocker().isEmpty()) {
    return;
  }
  stop();
  file_ = file;
  const ExportOptions wanted = export_options(options);
  single_picture_ = wanted.kind == ExportOptions::Kind::picture;
  if (!single_picture_) remember_export_options(options);
  const Project& project = session_->project();
  request_ = ExportRequest{.document = project.document(),
                           .assets = project.assets(),
                           .files = session_->files(),
                           .output = file.toLocalFile().toStdString(),
                           .made = {},
                           .use_original = {},
                           .can_smooth_motion = session_->can_smooth_motion(),
                           .options = wanted};
  needed_ = session_->needed_files(project.document());
  std::erase_if(needed_, [&](const NeededFile& file) {
    return !uses_made(wanted, request_->document, file.clip_id, file.request.kind);
  });
  wait();
}

void ExportController::exportWithOriginal() {
  if (!request_ || state_ != QStringLiteral("failed")) return;
  request_->use_original.merge(failed_clips_);
  failed_clips_.clear();
  // With a person they get the whole original, and the outline that fits it.
  const std::set<std::string>& originals = request_->use_original;
  find_in_originals(needed_, originals);
  std::set<std::string> with_person;
  for (const NeededFile& file : needed_) {
    if (file.request.kind == MadeKind::person) with_person.insert(file.clip_id);
  }
  std::erase_if(needed_, [&](const NeededFile& file) {
    return file.request.kind == MadeKind::picture && originals.contains(file.clip_id) &&
           with_person.contains(file.clip_id);
  });
  wait();
}

void ExportController::wait() {
  error_.clear();
  state_ = QStringLiteral("waiting");
  emit changed();
  if (maker_) {
    maker_->hold(needed_);  // tells at once how far it is
    if (single_picture_ && state_ == QStringLiteral("waiting")) {
      emit session_->message(tr("The picture is saved as soon as its clips are prepared."));
    }
  } else {
    go_on();
  }
}

void ExportController::go_on() {
  if (state_ != QStringLiteral("waiting") || !request_) return;
  if (maker_) {
    MadeFilesMaker::Outlook outlook = maker_->outlook(needed_);
    std::erase_if(outlook.failed, [&](const MadeFilesMaker::Failure& failure) {
      return !failure.person && request_->use_original.contains(failure.clip_id);
    });
    const auto person = std::ranges::find(outlook.failed, true, &MadeFilesMaker::Failure::person);
    if (person != outlook.failed.end()) {
      for (const auto& failure : outlook.failed) {
        if (failure.person) failed_persons_.insert(failure.clip_id);
      }
      state_ = QStringLiteral("failed");
      const std::size_t count = failed_persons_.size();
      error_ = count == 1
                   ? tr("The person in 1 clip %1. Remove the mask to export.").arg(person->text)
                   : tr("The person in %1 clips %2. Remove the mask to export.")
                         .arg(count)
                         .arg(person->text);
      if (single_picture_) return finish(state_, QString(error_));
      emit changed();
      emit blockerChanged();
      return;
    }
    if (!outlook.failed.empty()) {
      for (const auto& failure : outlook.failed) failed_clips_.insert(failure.clip_id);
      state_ = QStringLiteral("failed");
      const QString& why = outlook.failed.front().text;
      error_ =
          failed_clips_.size() == 1
              ? tr("One clip %1").arg(why)
              : tr("%1 clips can't be prepared. The first %2").arg(failed_clips_.size()).arg(why);
      if (single_picture_) return finish(state_, QString(error_));  // as a message
      emit changed();
      return;
    }
    if (!outlook.waiting.empty()) return;
    request_->made = maker_->made(needed_);
  }
  write();
}

void ExportController::write() {
  cancelled_ = false;
  progress_ = 0;
  state_ = QStringLiteral("running");
  emit progressChanged();
  emit changed();
  thread_ = std::thread([this, request = *request_] {
    // The destructor waits for this thread, so `this` outlives every call here.
    QString state = QStringLiteral("done");
    QString error;
    int told = -1;
    try {
      const bool finished = export_video(request, [&](double progress) {
        if (const int percent = static_cast<int>(progress * 200);
            percent != std::exchange(told, percent)) {
          QMetaObject::invokeMethod(
              this,
              [this, progress] {
                progress_ = progress;
                emit progressChanged();
              },
              Qt::QueuedConnection);
        }
        return !cancelled_;
      });
      if (!finished) state.clear();
    } catch (const std::exception& problem) {
      state = QStringLiteral("failed");
      error = QString::fromUtf8(problem.what());
    }
    QMetaObject::invokeMethod(
        this, [this, state, error] { finish(state, error); }, Qt::QueuedConnection);
  });
}

void ExportController::finish(const QString& state, const QString& error) {
  stop();
  state_ = state;
  error_ = error;
  if (single_picture_) {
    state_.clear();
    if (session_ && !state.isEmpty()) {
      emit session_->message(state == QStringLiteral("done")
                                 ? tr("Saved the picture as %1.").arg(file_.fileName())
                                 : tr("The picture could not be saved: %1").arg(error));
    }
  }
  emit changed();
  emit preparingChanged();
}

void ExportController::cancel() {
  cancelled_ = true;
  if (state_ == QStringLiteral("waiting")) finish({}, {});
}

void ExportController::showInFinder() const {
  QProcess::startDetached(QStringLiteral("/usr/bin/open"),
                          {QStringLiteral("-R"), file_.toLocalFile()});
}

}  // namespace editor
