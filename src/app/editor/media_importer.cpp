#include "app/editor/media_importer.hpp"

#include <exception>
#include <utility>

namespace editor {

MediaImporter::MediaImporter(QObject* parent) : QObject(parent) { pool_.setMaxThreadCount(1); }

MediaImporter::~MediaImporter() {
  pool_.clear();
  pool_.waitForDone();
}

void MediaImporter::probe(const std::filesystem::path& path,
                          std::function<void(const Result&)> done) {
  if (++waiting_ == 1) emit busyChanged();
  pool_.start([this, path, done = std::move(done)] {
    Result result;
    try {
      result = editor::probe(path);
    } catch (const std::exception& error) {
      result = QString::fromUtf8(error.what());
    }
    // The destructor waits for this thread, and drops calls that have not run yet.
    QMetaObject::invokeMethod(
        this, [this, done, result] { finish(done, result); }, Qt::QueuedConnection);
  });
}

void MediaImporter::finish(const std::function<void(const Result&)>& done, const Result& result) {
  if (--waiting_ == 0) emit busyChanged();
  done(result);
}

}  // namespace editor
