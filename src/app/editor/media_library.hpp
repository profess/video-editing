// The files of the open project: adding them, finding them again, and the state of their index.
#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QObject>
#include <QUrl>
#include <string>

#include "app/editor/media_importer.hpp"
#include "app/editor/models.hpp"
#include "project/project.hpp"

namespace editor {

class MediaLibrary : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("made by EditorSession")
  Q_PROPERTY(editor::MediaModel* media READ media CONSTANT)
  Q_PROPERTY(bool importing READ importing NOTIFY importingChanged)

 public:
  /// `project` must outlive it.
  explicit MediaLibrary(Project* project, QObject* parent = nullptr);

  Q_INVOKABLE void addFiles(const QList<QUrl>& files);
  Q_INVOKABLE void locate(const QString& asset_id, const QUrl& file);
  /// Looks whether files have gone or come back.
  Q_INVOKABLE void checkMedia();

  MediaModel* media() { return &media_; }
  const MediaModel* media() const { return &media_; }
  bool importing() const { return importer_.busy(); }

  void put_footage(const std::string& asset_id, FootageLayers layers);
  /// Which file is being indexed, and what to call the step; empty if none.
  void show_indexing(const std::string& asset_id, const QString& step);
  /// The newest words of the file being indexed; empty for none. Never saved.
  void show_heard(const QString& text);
  /// Shows the project's files as they are now.
  void refresh();
  /// Faces are not looked for, so a file without them is indexed all the same.
  void set_faces_off(bool off);

 signals:
  void importingChanged();
  /// Files were added, found again or lost.
  void changed();
  /// After `changed`: this file can be used now.
  void mediaAdded(const QString& asset_id);
  /// More is known about this file.
  void footageChanged(const QString& asset_id);
  /// For the user, for a few seconds.
  void message(const QString& text);

 private:
  Project* project_;
  MediaModel media_;
  std::string indexing_;
  QString indexing_step_;
  bool faces_off_ = false;
  QString heard_;
  MediaImporter importer_;
};

}  // namespace editor
