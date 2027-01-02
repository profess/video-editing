// Makes the footage index of the project's files in the background, one file at a time.
#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QObject>
#include <QThreadPool>
#include <memory>
#include <set>
#include <string>

#include "analysis/analyze.hpp"
#include "app/background/speech_model.hpp"
#include "app/editor/editor_session.hpp"
#include "app/settings/model_settings.hpp"

namespace editor {

/// Starts by itself: when files are added or found again, and when a missing model becomes
/// available. What can't be made without one stays pending.
class Indexer : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("made by AppController")
 public:
  /// All three must outlive it.
  Indexer(EditorSession* session, const ModelSettings* settings, const SpeechModel* speech);
  /// Stops, which takes up to two seconds, and saves what is there. The next one goes on from it.
  ~Indexer() override;

  /// Goes on with what failed.
  Q_INVOKABLE void retry(const QString& asset_id);
  bool busy() const { return !current_.empty(); }
  /// Whether it is working on this file or will.
  bool wants(const std::string& asset_id) const;

 signals:
  /// It has done what it can for now, or gave up on the file.
  void finished(const QString& asset_id);

 private:
  bool wants(const MediaEntry& entry) const;
  /// Starts with the next file that needs it, unless one is being indexed.
  void next();
  void start(const MediaEntry& entry);
  void finish(const FootageLayers& layers);

  EditorSession* session_;
  const ModelSettings* settings_;
  const SpeechModel* speech_;
  std::string current_;
  /// Whether faces are looked for in the current file.
  bool with_faces_ = true;
  std::set<std::string> retry_;
  /// Tried, but still not done. They wait for a change.
  std::set<std::string> given_up_;
  std::unique_ptr<Transcriber> transcriber_;  // keeps the loaded model for the next file
  StopFlag stop_ = false;
  QThreadPool pool_;
};

}  // namespace editor
