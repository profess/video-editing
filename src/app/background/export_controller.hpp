// Exports the open project in the background, for the export dialog.
#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QObject>
#include <QPointer>
#include <QUrl>
#include <atomic>
#include <thread>

#include "app/editor/editor_session.hpp"

namespace editor {

class ExportController : public QObject {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(editor::EditorSession* session READ session WRITE set_session NOTIFY sessionChanged)
  /// "", "running", "done" or "failed".
  Q_PROPERTY(QString state READ state NOTIFY changed)
  Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
  /// Why it failed.
  Q_PROPERTY(QString error READ error NOTIFY changed)
  /// What must be done before exporting, or empty.
  Q_PROPERTY(QString blocker READ blocker NOTIFY blockerChanged)
  Q_PROPERTY(QUrl file READ file NOTIFY changed)

 public:
  explicit ExportController(QObject* parent = nullptr) : QObject(parent) {}
  ~ExportController() override;

  /// Always the saved project, never a proposal.
  Q_INVOKABLE void start(const QUrl& file);
  Q_INVOKABLE void cancel();
  Q_INVOKABLE void showInFinder() const;

  EditorSession* session() const { return session_; }
  void set_session(EditorSession* session);
  QString state() const { return state_; }
  double progress() const { return progress_; }
  QString error() const { return error_; }
  QString blocker() const;
  QUrl file() const { return file_; }

 signals:
  void sessionChanged();
  void changed();
  void progressChanged();
  void blockerChanged();

 private:
  void stop();
  void finish(const QString& state, const QString& error);

  QPointer<EditorSession> session_;
  QString state_;
  double progress_ = 0;
  QString error_;
  QUrl file_;
  std::atomic<bool> cancelled_ = false;
  std::thread thread_;
};

}  // namespace editor
