#include "app/app_controller.hpp"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QFileOpenEvent>
#include <QSettings>
#include <exception>
#include <utility>

namespace editor {
namespace {

const QString kRecent = QStringLiteral("recentProjects");
constexpr qsizetype kMaxRecent = 20;

QStringList recent_paths() { return QSettings().value(kRecent).toStringList(); }

/// The file with our extension, which a dialog may leave out.
QString project_path(const QUrl& file) {
  const QString path = file.isLocalFile() ? file.toLocalFile() : file.toString();
  const QString extension = QStringLiteral(".") + QString::fromLatin1(kProjectExtension);
  return path.endsWith(extension, Qt::CaseInsensitive) ? path : path + extension;
}

}  // namespace

AppController::AppController(std::unique_ptr<KeyStore> keys, QObject* parent)
    : QObject(parent), settings_(std::move(keys)) {
  qApp->installEventFilter(this);
  connect(&settings_, &ModelSettings::changed, this, [this] {
    if (session()) session()->set_faces_off(!settings_.find_faces());
  });
}

AppController::~AppController() = default;

void AppController::set_session(std::unique_ptr<EditorSession> session) {
  OpenProject next;
  if (session) {
    session->set_faces_off(!settings_.find_faces());
    next.agent = std::make_unique<AgentController>(session.get(), &settings_);
    next.indexer = std::make_unique<Indexer>(session.get(), &settings_, &speech_);
    next.maker = std::make_unique<MadeFilesMaker>(session.get(), &made_files_, next.indexer.get());
    next.session = std::move(session);
  }
  // QML lets go of the old one before it is deleted.
  const OpenProject old = std::exchange(open_, std::move(next));
  emit sessionChanged();
}

bool AppController::create(const QUrl& file, int width, int height, int fps) {
  const QString path = project_path(file);
  if (session() && session()->project().path() == path.toStdString()) closeProject();
  try {
    ProjectSettings settings;
    settings.width = width;
    settings.height = height;
    settings.fps = fps;
    set_session(std::make_unique<EditorSession>(Project::create(path.toStdString(), settings)));
  } catch (const std::exception& error) {
    emit message(QString::fromUtf8(error.what()));
    return false;
  }
  remember(path);
  return true;
}

bool AppController::open(const QUrl& file) {
  const QString path = file.isLocalFile() ? file.toLocalFile() : file.toString();
  if (session() && session()->project().path() == path.toStdString()) return true;
  try {
    set_session(std::make_unique<EditorSession>(Project::open(path.toStdString())));
  } catch (const std::exception& error) {
    emit message(QString::fromUtf8(error.what()));
    emit recentProjectsChanged();  // it may be gone
    return false;
  }
  remember(path);
  return true;
}

bool AppController::copy_to(const QString& path) {
  try {
    session()->project().duplicate_to(path.toStdString());
  } catch (const std::exception& error) {
    emit message(QString::fromUtf8(error.what()));
    return false;
  }
  return true;
}

void AppController::duplicateResized(const QUrl& file, int width, int height) {
  const QString path = project_path(file);
  if (!session() || !copy_to(path) || !open(QUrl::fromLocalFile(path))) return;
  session()->resize(width, height);
}

void AppController::duplicate(const QUrl& file) {
  const QString path = project_path(file);
  if (!session() || !copy_to(path)) return;
  remember(path);
  emit message(tr("Saved a copy as %1.").arg(QFileInfo(path).fileName()));
}

void AppController::moveToTrash(const QUrl& file) {
  const QString path = file.toLocalFile();
  if (session() && session()->project().path() == path.toStdString()) closeProject();
  if (QFileInfo::exists(path) && !QFile::moveToTrash(path)) {
    emit message(tr("The project could not be moved to the Trash."));
    return;
  }
  forget(file);
}

void AppController::closeProject() {
  if (session()) set_session(nullptr);
}

QVariantList AppController::recent_projects() const {
  QVariantList result;
  for (const QString& path : recent_paths()) {
    const QFileInfo info(path);
    result << QVariantMap{{"name", info.completeBaseName()},
                          {"folder", info.absolutePath()},
                          {"url", QUrl::fromLocalFile(path)},
                          {"missing", !info.exists()}};
  }
  return result;
}

void AppController::remember(const QString& path) {
  QStringList paths = recent_paths();
  paths.removeAll(path);
  paths.prepend(path);
  QSettings().setValue(kRecent, paths.mid(0, kMaxRecent));
  emit recentProjectsChanged();
}

void AppController::forget(const QUrl& file) {
  QStringList paths = recent_paths();
  paths.removeAll(file.toLocalFile());
  QSettings().setValue(kRecent, paths);
  emit recentProjectsChanged();
}

bool AppController::eventFilter(QObject* watched, QEvent* event) {
  if (event->type() == QEvent::FileOpen) {
    open(static_cast<QFileOpenEvent*>(event)->url());
    return true;
  }
  return QObject::eventFilter(watched, event);
}

}  // namespace editor
