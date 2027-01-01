#include "project/project_file.hpp"

#include <sqlite3.h>

#include <rfl/json.hpp>
#include <utility>

#include "document/document_json.hpp"
#include "project/media_files.hpp"
#include "project/sqlite.hpp"

namespace editor {
namespace {

namespace fs = std::filesystem;
using Code = ProjectFileError::Code;

/// 2: the brief. 3: pictures.
constexpr int kFormat = 3;
constexpr int kApplicationId = 0x5650524A;  // "VPRJ"

constexpr const char* kTables = R"(
  CREATE TABLE project (
    head INTEGER NOT NULL, version INTEGER NOT NULL, brief TEXT NOT NULL DEFAULT '');
  CREATE TABLE history (
    seq INTEGER PRIMARY KEY, actor TEXT NOT NULL, operations TEXT NOT NULL,
    document TEXT NOT NULL, at_ms INTEGER NOT NULL);
  CREATE TABLE media (
    id TEXT PRIMARY KEY, position INTEGER NOT NULL, filename TEXT NOT NULL,
    path TEXT NOT NULL, relative_path TEXT NOT NULL,
    size_bytes INTEGER NOT NULL, modified_ns INTEGER NOT NULL,
    duration_ms INTEGER NOT NULL, width INTEGER NOT NULL, height INTEGER NOT NULL,
    fps_num INTEGER NOT NULL, fps_den INTEGER NOT NULL,
    has_audio INTEGER NOT NULL, has_video INTEGER NOT NULL,
    is_still INTEGER NOT NULL DEFAULT 0, transparent_permille INTEGER NOT NULL DEFAULT 0);
  CREATE TABLE footage (asset_id TEXT PRIMARY KEY, layers TEXT NOT NULL);
)";

void insert_history(sqlite3* database, const HistoryEntry& entry, const ProjectDocument& after) {
  sqlite::Statement(database, "INSERT INTO history VALUES (?, ?, ?, ?, ?)", Code::write_failed)
      .bind(entry.seq)
      .bind(entry.actor == Actor::agent ? "agent" : "user")
      .bind(rfl::json::write(entry.operations))
      .bind(write_document(after))
      .bind(entry.at_ms)
      .step();
}

void set_head(sqlite3* database, int head, std::int64_t version) {
  sqlite::Statement(database, "UPDATE project SET head = ?, version = ?", Code::write_failed)
      .bind(head)
      .bind(version)
      .step();
}

}  // namespace

void ProjectFile::Close::operator()(sqlite3* database) const { sqlite3_close_v2(database); }

ProjectFile::ProjectFile(fs::path path, Database database)
    : path_(std::move(path)), database_(std::move(database)) {}

ProjectFile::Database ProjectFile::connect(const fs::path& path, int flags) {
  sqlite3* database = nullptr;
  const int result = sqlite3_open_v2(path.c_str(), &database, flags, nullptr);
  Database connection(database);
  if (result != SQLITE_OK) sqlite::fail(result, Code::cannot_open);
  // Keeps the file locked until it is closed, and leaves no second file next to it then.
  sqlite::run(database, "PRAGMA locking_mode = EXCLUSIVE; PRAGMA journal_mode = DELETE",
              Code::cannot_open);
  return connection;
}

ProjectFile ProjectFile::create(const fs::path& path, const ProjectDocument& document) {
  std::error_code error;
  if (fs::exists(path, error)) {
    open(path);  // throws if it is in use or no project
    if (!fs::remove(path, error)) {
      throw ProjectFileError(Code::cannot_open, "The existing file can't be replaced.");
    }
  }
  Database database = connect(path, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE);
  sqlite3* const db = database.get();
  sqlite::transaction(
      db,
      [&] {
        const std::string marks = "PRAGMA user_version = " + std::to_string(kFormat) +
                                  "; PRAGMA application_id = " + std::to_string(kApplicationId);
        sqlite::run(db, marks.c_str());
        sqlite::run(db, kTables);
        sqlite::run(db, "INSERT INTO project (head, version) VALUES (0, 0)");
        insert_history(db, {}, document);
      },
      Code::cannot_open);
  return {path, std::move(database)};
}

ProjectFile ProjectFile::open(const fs::path& path) {
  Database database = connect(path, SQLITE_OPEN_READWRITE);
  sqlite3* const db = database.get();
  if (sqlite::pragma(db, "PRAGMA application_id") != kApplicationId) {
    throw ProjectFileError(Code::not_a_project, "This file is not a project.");
  }
  const std::int64_t format = sqlite::pragma(db, "PRAGMA user_version");
  if (format > kFormat) {
    throw ProjectFileError(Code::newer_format,
                           "This project was made by a newer version of the app.");
  }
  // Takes the lock now, not only at the first edit.
  sqlite::transaction(
      db,
      [&] {
        sqlite::run(db, "UPDATE project SET version = version");
        if (format < 2)
          sqlite::run(db, "ALTER TABLE project ADD COLUMN brief TEXT NOT NULL DEFAULT ''");
        if (format < 3) {
          sqlite::run(db,
                      "ALTER TABLE media ADD COLUMN is_still INTEGER NOT NULL DEFAULT 0;"
                      "ALTER TABLE media ADD COLUMN transparent_permille INTEGER NOT NULL "
                      "DEFAULT 0");
        }
        if (format < kFormat) {
          sqlite::run(db, ("PRAGMA user_version = " + std::to_string(kFormat)).c_str());
        }
      },
      Code::cannot_open);
  return {path, std::move(database)};
}

ProjectDocument ProjectFile::document_at(int seq) const {
  sqlite::Statement row(database_.get(), "SELECT document FROM history WHERE seq = ?",
                        Code::cannot_open);
  row.bind(seq);
  if (!row.step()) throw ProjectFileError(Code::not_a_project, "The project file is damaged.");
  auto document = parse_document(row.text(0));
  if (!document) throw ProjectFileError(Code::not_a_project, "The project file is damaged.");
  return std::move(*document);
}

ProjectFile::State ProjectFile::load() const {
  sqlite::Statement row(database_.get(), "SELECT head, version FROM project", Code::cannot_open);
  if (!row.step()) throw ProjectFileError(Code::not_a_project, "The project file is damaged.");
  const int head = row.number(0);
  return {.document = document_at(head), .head = head, .version = row.integer(1)};
}

std::vector<MediaEntry> ProjectFile::media() const {
  sqlite::Statement row(
      database_.get(),
      "SELECT id, filename, path, relative_path, size_bytes, modified_ns, duration_ms, "
      "width, height, fps_num, fps_den, has_audio, has_video, is_still, transparent_permille "
      "FROM media ORDER BY position",
      Code::cannot_open);
  std::vector<MediaEntry> entries;
  while (row.step()) {
    entries.push_back({.info = {.id = row.text(0),
                                .duration_ms = row.integer(6),
                                .width = row.number(7),
                                .height = row.number(8),
                                .fps_num = row.number(9),
                                .fps_den = row.number(10),
                                .has_audio = row.number(11) != 0,
                                .original_filename = row.text(1),
                                .has_video = row.number(12) != 0,
                                .is_still = row.number(13) != 0,
                                .transparent_permille = row.number(14)},
                       .path = row.text(2),
                       .relative = row.text(3),
                       .size_bytes = row.integer(4),
                       .modified_ns = row.integer(5)});
  }
  return entries;
}

std::vector<HistoryEntry> ProjectFile::history() const {
  sqlite::Statement row(
      database_.get(),
      "SELECT seq, actor, operations, at_ms FROM history WHERE seq > 0 ORDER BY seq",
      Code::cannot_open);
  std::vector<HistoryEntry> entries;
  while (row.step()) {
    auto operations = rfl::json::read<std::vector<AppliedOperation>>(row.text(2));
    if (!operations) throw ProjectFileError(Code::not_a_project, "The project file is damaged.");
    entries.push_back({.seq = row.number(0),
                       .actor = row.text(1) == "agent" ? Actor::agent : Actor::user,
                       .operations = std::move(*operations),
                       .at_ms = row.integer(3)});
  }
  return entries;
}

void ProjectFile::append(int head, const HistoryEntry& entry, const ProjectDocument& after,
                         std::int64_t version) {
  sqlite3* const db = database_.get();
  sqlite::transaction(db, [&] {
    sqlite::Statement(db, "DELETE FROM history WHERE seq > ?", Code::write_failed)
        .bind(head)
        .step();
    insert_history(db, entry, after);
    set_head(db, entry.seq, version);
  });
}

ProjectDocument ProjectFile::move_head(int seq, std::int64_t version) {
  ProjectDocument document = document_at(seq);
  sqlite::transaction(database_.get(), [&] { set_head(database_.get(), seq, version); });
  return document;
}

void ProjectFile::put_media(const MediaEntry& entry) {
  sqlite3* const db = database_.get();
  sqlite::transaction(db, [&] {
    sqlite::Statement(
        db,
        "INSERT INTO media VALUES (?1, (SELECT coalesce(max(position), 0) + 1 FROM media), "
        "?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12, ?13, ?14, ?15) "
        "ON CONFLICT (id) DO UPDATE SET filename = ?2, path = ?3, relative_path = ?4, "
        "size_bytes = ?5, modified_ns = ?6, duration_ms = ?7, width = ?8, height = ?9, "
        "fps_num = ?10, fps_den = ?11, has_audio = ?12, has_video = ?13, is_still = ?14, "
        "transparent_permille = ?15",
        Code::write_failed)
        .bind(entry.info.id)
        .bind(entry.info.original_filename)
        .bind(entry.path.string())
        .bind(entry.relative.string())
        .bind(entry.size_bytes)
        .bind(entry.modified_ns)
        .bind(entry.info.duration_ms)
        .bind(entry.info.width)
        .bind(entry.info.height)
        .bind(entry.info.fps_num)
        .bind(entry.info.fps_den)
        .bind(static_cast<std::int64_t>(entry.info.has_audio))
        .bind(static_cast<std::int64_t>(entry.info.has_video))
        .bind(static_cast<std::int64_t>(entry.info.is_still))
        .bind(entry.info.transparent_permille)
        .step();
  });
}

std::string ProjectFile::brief() const {
  sqlite::Statement row(database_.get(), "SELECT brief FROM project", Code::cannot_open);
  return row.step() ? row.text(0) : std::string();
}

void ProjectFile::set_brief(const std::string& brief) {
  sqlite::Statement(database_.get(), "UPDATE project SET brief = ?", Code::write_failed)
      .bind(brief)
      .step();
}

FootageLayers ProjectFile::footage(const std::string& asset_id) const {
  sqlite::Statement row(database_.get(), "SELECT layers FROM footage WHERE asset_id = ?",
                        Code::cannot_open);
  row.bind(asset_id);
  if (!row.step()) return {};
  // An index that can't be read is simply made again.
  return rfl::json::read<FootageLayers>(row.text(0)).value_or(FootageLayers());
}

void ProjectFile::put_footage(const std::string& asset_id, const FootageLayers& layers) {
  sqlite3* const db = database_.get();
  sqlite::transaction(db, [&] {
    sqlite::Statement(db, "INSERT OR REPLACE INTO footage VALUES (?, ?)", Code::write_failed)
        .bind(asset_id)
        .bind(rfl::json::write(layers))
        .step();
  });
}

void ProjectFile::copy_to(const fs::path& path) const {
  create(path, document_at(0));  // checks that the place is free, and leaves a closed file
  {
    const Database copy = connect(path, SQLITE_OPEN_READWRITE);
    sqlite3_backup* backup = sqlite3_backup_init(copy.get(), "main", database_.get(), "main");
    if (!backup) sqlite::fail(sqlite3_errcode(copy.get()), Code::write_failed);
    const int step = sqlite3_backup_step(backup, -1);
    const int result = sqlite3_backup_finish(backup);
    if (step != SQLITE_DONE) sqlite::fail(result == SQLITE_OK ? step : result, Code::write_failed);
  }
  ProjectFile copied = open(path);
  for (MediaEntry& entry : copied.media()) {
    entry.relative = relative_to_project(entry.path, path);
    copied.put_media(entry);
  }
}

}  // namespace editor
