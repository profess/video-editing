// Opens and closes projects, and remembers the recent ones. Owns what the projects share.
#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QObject>
#include <QUrl>
#include <QVariantList>
#include <memory>

#include "app/background/indexer.hpp"
#include "app/background/made_storage.hpp"
#include "app/background/maker.hpp"
#include "app/background/speech_model.hpp"
#include "app/conversation/agent_controller.hpp"
#include "app/editor/editor_session.hpp"
#include "app/settings/model_settings.hpp"

namespace editor {

/// The file extension until the app has a name (plan 13 §4.2).
inline constexpr const char* kProjectExtension = "vproj";

class AppController : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("made by main")
  /// The open project, or null.
  Q_PROPERTY(editor::EditorSession* session READ session NOTIFY sessionChanged)
  /// The agent and the indexer of the open project, or null.
  Q_PROPERTY(editor::AgentController* agent READ agent NOTIFY sessionChanged)
  Q_PROPERTY(editor::Indexer* indexer READ indexer NOTIFY sessionChanged)
  /// Makes files from the originals of the open project, or null.
  Q_PROPERTY(editor::MadeFilesMaker* maker READ maker NOTIFY sessionChanged)
  Q_PROPERTY(editor::MadeStorage* madeFiles READ made_files CONSTANT)
  Q_PROPERTY(editor::ModelSettings* settings READ settings CONSTANT)
  Q_PROPERTY(editor::SpeechModel* speech READ speech CONSTANT)
  /// Newest first: `name`, `folder`, `url`, `missing`.
  Q_PROPERTY(QVariantList recentProjects READ recent_projects NOTIFY recentProjectsChanged)
  Q_PROPERTY(QString projectExtension READ project_extension CONSTANT)

 public:
  explicit AppController(std::unique_ptr<KeyStore> keys = keychain(), QObject* parent = nullptr);
  ~AppController() override;

  /// Closes the open project first. Replaces an existing project file.
  Q_INVOKABLE bool create(const QUrl& file, int width, int height, int fps);
  Q_INVOKABLE bool open(const QUrl& file);
  /// Writes a copy and goes on with the original.
  Q_INVOKABLE void duplicate(const QUrl& file);
  /// Writes a copy, opens it and gives it another size, such as for a vertical version.
  Q_INVOKABLE void duplicateResized(const QUrl& file, int width, int height);
  /// Never touches the media.
  Q_INVOKABLE void moveToTrash(const QUrl& file);
  Q_INVOKABLE void forget(const QUrl& file);
  Q_INVOKABLE void closeProject();

  EditorSession* session() const { return open_.session.get(); }
  AgentController* agent() const { return open_.agent.get(); }
  Indexer* indexer() const { return open_.indexer.get(); }
  MadeFilesMaker* maker() const { return open_.maker.get(); }
  MadeStorage* made_files() { return &made_files_; }
  ModelSettings* settings() { return &settings_; }
  SpeechModel* speech() { return &speech_; }
  QVariantList recent_projects() const;
  QString project_extension() const { return QString::fromLatin1(kProjectExtension); }

 signals:
  void sessionChanged();
  void recentProjectsChanged();
  void message(const QString& text);

 protected:
  /// Projects opened from the Finder.
  bool eventFilter(QObject* watched, QEvent* event) override;

 private:
  void set_session(std::unique_ptr<EditorSession> session);
  /// False if it failed and the user was told.
  bool copy_to(const QString& path);
  void remember(const QString& path);

  /// In this order, because the others use the session.
  struct OpenProject {
    std::unique_ptr<EditorSession> session;
    std::unique_ptr<AgentController> agent;
    std::unique_ptr<Indexer> indexer;
    std::unique_ptr<MadeFilesMaker> maker;  // uses the indexer too
  };

  ModelSettings settings_;
  SpeechModel speech_;
  MadeStorage made_files_;
  OpenProject open_;
};

}  // namespace editor
