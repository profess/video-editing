#include "app/editor/media_library.hpp"

#include <filesystem>
#include <utility>
#include <variant>

#include "app/editor/attempt.hpp"

namespace editor {
namespace {

QString text(const std::string& value) { return QString::fromStdString(value); }

}  // namespace

MediaLibrary::MediaLibrary(Project* project, QObject* parent) : QObject(parent), project_(project) {
  connect(&importer_, &MediaImporter::busyChanged, this, &MediaLibrary::importingChanged);
}

void MediaLibrary::set_faces_off(bool off) {
  faces_off_ = off;
  refresh();
}

void MediaLibrary::refresh() {
  media_.show(*project_, {indexing_, indexing_step_, heard_, faces_off_});
}

void MediaLibrary::addFiles(const QList<QUrl>& files) {
  for (const QUrl& file : files) {
    if (!file.isLocalFile()) continue;
    const std::filesystem::path path = file.toLocalFile().toStdString();
    importer_.probe(path, [this, path](const MediaImporter::Result& result) {
      const QString name = text(path.filename().string());
      if (const auto* reason = std::get_if<QString>(&result)) {
        emit message(name + QStringLiteral(": ") + *reason);
        return;
      }
      attempt(this, [&] {
        const std::size_t before = project_->media().size();
        const std::string id = project_->add_media(path, std::get<MediaFacts>(result));
        if (project_->media().size() == before) {
          emit message(tr("%1 is in the project already.").arg(name));
        }
        emit changed();
        emit mediaAdded(text(id));
      });
    });
  }
}

void MediaLibrary::locate(const QString& asset_id, const QUrl& file) {
  const std::filesystem::path path = file.toLocalFile().toStdString();
  importer_.probe(
      path, [this, id = asset_id.toStdString(), path](const MediaImporter::Result& result) {
        if (const auto* reason = std::get_if<QString>(&result)) {
          emit message(text(path.filename().string()) + QStringLiteral(": ") + *reason);
          return;
        }
        attempt(this, [&] {
          if (const auto refused = project_->locate(id, path, std::get<MediaFacts>(result))) {
            emit message(text(*refused));
          }
          emit changed();
          emit mediaAdded(text(id));
        });
      });
}

void MediaLibrary::checkMedia() {
  attempt(this, [&] {
    if (project_->check_media()) emit changed();
  });
}

void MediaLibrary::put_footage(const std::string& asset_id, FootageLayers layers) {
  attempt(this, [&] { project_->put_footage(asset_id, std::move(layers)); });
  refresh();
  emit footageChanged(text(asset_id));
}

void MediaLibrary::show_indexing(const std::string& asset_id, const QString& step) {
  indexing_ = asset_id;
  indexing_step_ = step;
  refresh();
}

void MediaLibrary::show_heard(const QString& text) {
  if (heard_ == text) return;
  heard_ = text;
  refresh();
}

}  // namespace editor
