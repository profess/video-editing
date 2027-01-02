// The files made from originals on this Mac: where they are, how much room they may take, and why
// some could not be made (plan 29 §4.2).
#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QObject>
#include <QVariantList>
#include <filesystem>
#include <functional>
#include <map>
#include <set>
#include <string>

#include "processing/made_files.hpp"

namespace editor {

/// Shared by all projects that are opened while the app runs.
class MadeStorage : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("made by AppController")
  /// In GB.
  Q_PROPERTY(int limit READ limit WRITE set_limit NOTIFY changed)
  Q_PROPERTY(QList<int> limits READ limits CONSTANT)
  /// How much it holds, as text.
  Q_PROPERTY(QString used READ used NOTIFY changed)

 public:
  explicit MadeStorage(QObject* parent = nullptr);

  /// Deletes all but what is in use. Returns whether something was.
  Q_INVOKABLE bool emptyNow();
  /// Looks again how much it holds.
  Q_INVOKABLE void refresh() { emit changed(); }

  int limit() const;
  void set_limit(int gigabytes);
  QList<int> limits() const { return {5, 10, 20, 50, 100}; }
  QString used() const;

  // --- for the other C++ classes ---

  MadeCache& cache() { return cache_; }
  const MadeCache& cache() const { return cache_; }
  /// Deletes the longest unused files beyond the limit.
  void trim();
  /// Which files must stay: those of the open project and of an export. Empty: none.
  void set_in_use(std::function<std::set<std::filesystem::path>()> in_use);
  /// Why a file could not be made, by its name in the cache. Remembered until the app ends.
  std::map<std::string, std::string>& failures() { return failures_; }

 signals:
  void changed();

 private:
  std::set<std::filesystem::path> in_use() const;

  MadeCache cache_;
  std::function<std::set<std::filesystem::path>()> in_use_;
  std::map<std::string, std::string> failures_;
};

}  // namespace editor
