// Looks into media files on a thread of its own, one at a time.
#pragma once

#include <QObject>
#include <QThreadPool>
#include <filesystem>
#include <functional>
#include <variant>

#include "media/media_file.hpp"

namespace editor {

class MediaImporter : public QObject {
  Q_OBJECT
 public:
  /// The facts, or for the user why the file can't be used.
  using Result = std::variant<MediaFacts, QString>;

  explicit MediaImporter(QObject* parent = nullptr);
  ~MediaImporter() override;

  /// Calls `done` on the UI thread, in the order of the calls, unless this object is gone.
  void probe(const std::filesystem::path& path, std::function<void(const Result&)> done);
  bool busy() const { return waiting_ > 0; }

 signals:
  void busyChanged();

 private:
  void finish(const std::function<void(const Result&)>& done, const Result& result);

  QThreadPool pool_;
  int waiting_ = 0;
};

}  // namespace editor
