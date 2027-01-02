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
  if (!session_ || state_ == QStringLiteral("running") || !blocker().isEmpty()) return;
  stop();
  cancelled_ = false;
  file_ = file;
  const ExportOptions wanted = export_options(options);
  single_picture_ = wanted.kind == ExportOptions::Kind::picture;
  if (!single_picture_) remember_export_options(options);
  progress_ = 0;
  error_.clear();
  state_ = QStringLiteral("running");
  emit progressChanged();
  emit changed();
  ExportRequest request{.document = session_->project().document(),
                        .assets = session_->project().assets(),
                        .files = session_->files(),
                        .output = file.toLocalFile().toStdString(),
                        .options = wanted};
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
  if (single_picture_) {
    state_.clear();
    if (session_ && !state.isEmpty()) {
      emit session_->message(state == QStringLiteral("done")
                                 ? tr("Saved the picture as %1.").arg(file_.fileName())
                                 : tr("The picture could not be saved: %1").arg(error));
    }
  }
  emit changed();
}

void ExportController::cancel() { cancelled_ = true; }

void ExportController::showInFinder() const {
  QProcess::startDetached(QStringLiteral("/usr/bin/open"),
                          {QStringLiteral("-R"), file_.toLocalFile()});
}

}  // namespace editor
