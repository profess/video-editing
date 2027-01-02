#include "app/background/export_controller.hpp"

#include <QProcess>
#include <QStringList>
#include <exception>
#include <set>
#include <utility>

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

void ExportController::selectBlocking() {
  QStringList ids;
  for (const std::string& id : smooth_clips_to_change()) ids << QString::fromStdString(id);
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

void ExportController::start(const QUrl& file) {
  if (!session_ || state_ == QStringLiteral("running") || state_ == QStringLiteral("waiting") ||
      !blocker().isEmpty()) {
    return;
  }
  stop();
  file_ = file;
  const Project& project = session_->project();
  request_ = ExportRequest{.document = project.document(),
                           .assets = project.assets(),
                           .files = session_->files(),
                           .output = file.toLocalFile().toStdString(),
                           .made = {},
                           .use_original = {},
                           .can_smooth_motion = session_->can_smooth_motion()};
  needed_ = session_->needed_files(project.document());
  wait();
}

void ExportController::exportWithOriginal() {
  if (!request_ || state_ != QStringLiteral("failed")) return;
  request_->use_original.merge(failed_clips_);
  failed_clips_.clear();
  wait();
}

void ExportController::wait() {
  error_.clear();
  state_ = QStringLiteral("waiting");
  emit changed();
  if (maker_) {
    maker_->hold(needed_);  // tells at once how far it is
  } else {
    go_on();
  }
}

void ExportController::go_on() {
  if (state_ != QStringLiteral("waiting") || !request_) return;
  if (maker_) {
    MadeFilesMaker::Outlook outlook = maker_->outlook(needed_);
    std::erase_if(outlook.failed, [&](const MadeFilesMaker::Failure& failure) {
      return request_->use_original.contains(failure.clip_id);
    });
    if (!outlook.failed.empty()) {
      for (const auto& failure : outlook.failed) failed_clips_.insert(failure.clip_id);
      state_ = QStringLiteral("failed");
      const QString& why = outlook.failed.front().text;
      error_ =
          failed_clips_.size() == 1
              ? tr("One clip %1").arg(why)
              : tr("%1 clips can't be prepared. The first %2").arg(failed_clips_.size()).arg(why);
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
