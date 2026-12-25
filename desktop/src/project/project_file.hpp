// The project on disk: one SQLite file with the document, its history, the media list and the
// footage index (plan 13 §2.3).
#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "footage/footage.hpp"
#include "operations/apply_group.hpp"

struct sqlite3;

namespace editor {

struct MediaEntry {
  AssetInfo info;
  std::filesystem::path path;      // absolute, as last seen
  std::filesystem::path relative;  // from the project file's folder
  std::int64_t size_bytes = 0;
  std::int64_t modified_ns = 0;
  bool missing = false;  // found out when looking for the file; not stored
};

struct HistoryEntry {
  int seq = 0;
  Actor actor = Actor::user;
  std::vector<AppliedOperation> operations;
  std::int64_t at_ms = 0;  // Unix time
};

struct ProjectFileError : std::runtime_error {
  enum class Code { cannot_open, in_use, newer_format, not_a_project, write_failed };

  ProjectFileError(Code code, const std::string& message)
      : std::runtime_error(message), code(code) {}

  Code code;
};

/// Reads and writes the file. Knows no editing rules. Every writing method is one transaction,
/// and no other window or copy of the app can open the file meanwhile. Throws ProjectFileError.
class ProjectFile {
 public:
  /// Replaces an existing project file, but no file of another kind.
  static ProjectFile create(const std::filesystem::path& path, const ProjectDocument& document);
  static ProjectFile open(const std::filesystem::path& path);

  const std::filesystem::path& path() const { return path_; }

  struct State {
    ProjectDocument document;
    int head = 0;
    int last = 0;
    std::int64_t version = 0;
  };
  State load() const;
  std::vector<MediaEntry> media() const;
  /// Without entry 0, which is the new project.
  std::vector<HistoryEntry> history() const;

  /// Deletes the entries after `head`, adds this one, and moves the head to it.
  void append(int head, const HistoryEntry& entry, const ProjectDocument& after,
              std::int64_t version);
  /// Undo and redo. Returns the document of that entry.
  ProjectDocument move_head(int seq, std::int64_t version);
  /// Adds the entry or replaces the one with its id.
  void put_media(const MediaEntry& entry);

  std::string brief() const;
  void set_brief(const std::string& brief);

  FootageLayers footage(const std::string& asset_id) const;
  void put_footage(const std::string& asset_id, const FootageLayers& layers);

  /// A copy whose relative media paths fit its own folder.
  void copy_to(const std::filesystem::path& path) const;

 private:
  struct Close {
    void operator()(sqlite3* database) const;
  };
  using Database = std::unique_ptr<sqlite3, Close>;

  ProjectFile(std::filesystem::path path, Database database);
  static Database connect(const std::filesystem::path& path, int flags);
  ProjectDocument document_at(int seq) const;

  std::filesystem::path path_;
  Database database_;
};

/// The path from the project file's folder to a media file.
std::filesystem::path relative_to_project(const std::filesystem::path& media,
                                          const std::filesystem::path& project);

}  // namespace editor
