// Makes the files that the open project needs from its originals in the background, one at a time
// (plan 29 §4.4).
#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QObject>
#include <QThreadPool>
#include <QTimer>
#include <QVariantMap>
#include <atomic>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "app/background/indexer.hpp"
#include "app/background/made_storage.hpp"
#include "app/editor/editor_session.hpp"
#include "processing/needed_files.hpp"

namespace editor {

/// Starts by itself when the document changes, also for a proposal that is shown.
class MadeFilesMaker : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("made by AppController")
  /// Changes whenever `stateOf` may say something else.
  Q_PROPERTY(int revision READ revision NOTIFY changed)

 public:
  /// All three must outlive it.
  MadeFilesMaker(EditorSession* session, MadeStorage* storage, const Indexer* indexer);
  /// Stops the work under way, which leaves no file.
  ~MadeFilesMaker() override;

  /// What is done for a clip, or empty: `{progress, text, failed}`, the progress from 0 to 1. Also
  /// if nobody was found in it: then with `nobody`.
  Q_INVOKABLE QVariantMap stateOf(const QString& clip_id) const;
  int revision() const { return revision_; }

  // --- for the export ---

  struct Failure {
    std::string clip_id;
    /// "could not be stabilised: …"
    QString text;
    /// It is the outline of the persons. Without it the clip can't be exported at all.
    bool person = false;
  };
  struct Outlook {
    /// Clips whose files are still to be made.
    std::set<std::string> waiting;
    std::vector<Failure> failed;
  };
  Outlook outlook(const std::vector<NeededFile>& needed) const;
  /// Makes and keeps these too, until the next call, whatever happens to the project.
  void hold(std::vector<NeededFile> needed);
  MadeByClip made(const std::vector<NeededFile>& needed) const {
    return find_made(storage_->cache(), settled(needed));
  }

 signals:
  void changed();

 private:
  void look_again();
  void tell();
  /// Starts with the next file, unless one is being made.
  void next();
  void learn(std::set<std::filesystem::path> originals);
  void start(const NeededFile& file, const std::string& name);
  void finish(const std::string& error);
  /// In the order they should be made.
  std::vector<NeededFile> in_order() const;
  /// Where the picture could not be made the original is shown, so persons are found in that.
  std::vector<NeededFile> settled(std::vector<NeededFile> needed) const;
  /// Why it can't be made, or null.
  const std::string* failure_of(const NeededFile& file) const;
  /// Playback goes first if the pictures come too late.
  void give_way();

  EditorSession* session_;
  MadeStorage* storage_;
  const Indexer* indexer_;
  std::vector<NeededFile> needed_;  // of the session
  std::vector<NeededFile> held_;    // of an export
  /// The name of the file being made, or empty.
  std::string current_;
  bool learning_ = false;
  double progress_ = 0;
  int revision_ = 0;
  /// A file was finished while playing. It is shown after that, so that nothing jumps.
  bool show_later_ = false;
  QTimer watch_;  // for `give_way`
  std::atomic<bool> stop_ = false;
  std::atomic<bool> paused_ = false;
  QThreadPool pool_;
};

}  // namespace editor
