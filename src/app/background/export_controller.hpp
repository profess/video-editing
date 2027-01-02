// Exports the open project in the background, for the export dialog.
#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QObject>
#include <QPointer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <atomic>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "app/background/maker.hpp"
#include "app/editor/editor_session.hpp"
#include "export/export_video.hpp"

namespace editor {

class ExportController : public QObject {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(editor::EditorSession* session READ session WRITE set_session NOTIFY sessionChanged)
  /// Makes the files that clips need. Without it a project that needs some can't be exported.
  Q_PROPERTY(editor::MadeFilesMaker* maker READ maker WRITE set_maker NOTIFY makerChanged)
  /// "", "waiting" for files that are still being made, "running", "done" or "failed".
  Q_PROPERTY(QString state READ state NOTIFY changed)
  Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
  /// Why it failed.
  Q_PROPERTY(QString error READ error NOTIFY changed)
  /// It failed because of files that could not be made; `exportWithOriginal` goes on without them.
  Q_PROPERTY(bool canUseOriginal READ can_use_original NOTIFY changed)
  /// What must be done before exporting, or empty.
  Q_PROPERTY(QString blocker READ blocker NOTIFY blockerChanged)
  /// The blocker, or the error of an export that failed for persons who could not be cut out, is
  /// about clips that `selectBlocking` selects.
  Q_PROPERTY(bool canSelectBlocking READ can_select_blocking NOTIFY blockerChanged)
  /// For how many clips an export would have to wait, as text, or empty.
  Q_PROPERTY(QString preparing READ preparing NOTIFY preparingChanged)
  Q_PROPERTY(QUrl file READ file NOTIFY changed)
  /// Overlay tracks with texts: `{value, label, captions}`. The most likely one is first.
  Q_PROPERTY(QVariantList captionTracks READ caption_tracks NOTIFY blockerChanged)

 public:
  explicit ExportController(QObject* parent = nullptr) : QObject(parent) {}
  ~ExportController() override;

  /// Always the saved project, never a proposal, and as it is now: if it has to wait for files,
  /// later edits change nothing. `options`: see export_settings.hpp.
  /// A single picture isn't remembered, and the user gets a message instead of `state`.
  Q_INVOKABLE void start(const QUrl& file, const QVariantMap& options = {});
  /// What these options give: `width`, `height`, `fps`, `duration_ms`, `extension`, `problem` (why
  /// it isn't possible, or empty), `sizes` (`{value, label}` for `short_side`), and whether the
  /// caption file beside `file` exists already (`caption_file_exists`).
  Q_INVOKABLE QVariantMap describe(const QVariantMap& options, const QUrl& file = {}) const;
  /// Those of the last export.
  Q_INVOKABLE QVariantMap lastOptions() const;
  Q_INVOKABLE void exportWithOriginal();
  Q_INVOKABLE void cancel();
  Q_INVOKABLE void selectBlocking();
  Q_INVOKABLE void showInFinder() const;

  EditorSession* session() const { return session_; }
  void set_session(EditorSession* session);
  MadeFilesMaker* maker() const { return maker_; }
  void set_maker(MadeFilesMaker* maker);
  QString state() const { return state_; }
  double progress() const { return progress_; }
  QString error() const { return error_; }
  bool can_use_original() const { return !failed_clips_.empty(); }
  QString blocker() const;
  QVariantList caption_tracks() const;
  bool can_select_blocking() const { return !blocking_clips().empty(); }
  QString preparing() const;
  QUrl file() const { return file_; }

 signals:
  void sessionChanged();
  void makerChanged();
  void changed();
  void progressChanged();
  void blockerChanged();
  void preparingChanged();

 private:
  /// Ends everything, also an export that waits.
  void stop();
  /// Waits for the files of `request_`.
  void wait();
  /// Starts to write if all files are there.
  void go_on();
  void write();
  void finish(const QString& state, const QString& error);
  /// Clips that need smooth slow motion if this Mac can't make it.
  std::vector<std::string> smooth_clips_to_change() const;
  std::vector<std::string> blocking_clips() const;

  QPointer<EditorSession> session_;
  QPointer<MadeFilesMaker> maker_;
  QString state_;
  double progress_ = 0;
  QString error_;
  QUrl file_;
  bool single_picture_ = false;
  /// As it was at the click.
  std::optional<ExportRequest> request_;
  std::vector<NeededFile> needed_;  // of `request_`
  std::set<std::string> failed_clips_;
  /// Clips of whose persons there is no outline. Their original would show the background.
  std::set<std::string> failed_persons_;
  std::atomic<bool> cancelled_ = false;
  std::thread thread_;
};

}  // namespace editor
