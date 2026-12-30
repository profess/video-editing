#include "app/background/export_controller.hpp"

#include <QProcess>
#include <QStringList>
#include <exception>
#include <set>
#include <utility>

#include "document/properties.hpp"
#include "export/export_video.hpp"

namespace editor {

ExportController::~ExportController() { stop(); }

void ExportController::stop() {
  cancelled_ = true;
  if (thread_.joinable()) thread_.join();
}

void ExportController::set_session(EditorSession* session) {
  if (session_ == session) return;
  stop();
  if (session_) session_->disconnect(this);
  session_ = session;
  if (session_) {
    connect(session_, &EditorSession::documentChanged, this, &ExportController::blockerChanged);
  }
  emit sessionChanged();
  emit blockerChanged();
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
  if (missing.isEmpty()) return {};
  return tr("These files are missing: %1. Locate them in the library first.")
      .arg(missing.join(QStringLiteral(", ")));
}

void ExportController::start(const QUrl& file) {
  if (!session_ || state_ == QStringLiteral("running") || !blocker().isEmpty()) return;
  stop();
  cancelled_ = false;
  file_ = file;
  progress_ = 0;
  error_.clear();
  state_ = QStringLiteral("running");
  emit progressChanged();
  emit changed();
  ExportRequest request{.document = session_->project().document(),
                        .assets = session_->project().assets(),
                        .files = session_->files(),
                        .output = file.toLocalFile().toStdString()};
  thread_ = std::thread([this, request = std::move(request)] {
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
  if (thread_.joinable()) thread_.join();
  state_ = state;
  error_ = error;
  emit changed();
}

void ExportController::cancel() { cancelled_ = true; }

void ExportController::showInFinder() const {
  QProcess::startDetached(QStringLiteral("/usr/bin/open"),
                          {QStringLiteral("-R"), file_.toLocalFile()});
}

}  // namespace editor
