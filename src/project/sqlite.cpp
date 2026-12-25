#include "project/sqlite.hpp"

namespace editor::sqlite {

void fail(int result, Code otherwise) {
  switch (result & 0xFF) {
    case SQLITE_BUSY:
    case SQLITE_LOCKED:
      throw ProjectFileError(Code::in_use, "The project is open in another window or app.");
    case SQLITE_NOTADB:
    case SQLITE_CORRUPT:
      throw ProjectFileError(Code::not_a_project, "This file is not a project, or it is damaged.");
    case SQLITE_READONLY:
    case SQLITE_PERM:
      throw ProjectFileError(otherwise, "The project file or its folder is read-only.");
    case SQLITE_FULL:
      throw ProjectFileError(otherwise, "The disk is full.");
    default:
      throw ProjectFileError(otherwise, otherwise == Code::cannot_open
                                            ? "The project file can't be opened."
                                            : "The project can't be saved.");
  }
}

void run(sqlite3* database, const char* sql, Code on_error) {
  const int result = sqlite3_exec(database, sql, nullptr, nullptr, nullptr);
  if (result != SQLITE_OK) fail(result, on_error);
}

void transaction(sqlite3* database, const std::function<void()>& write, Code on_error) {
  run(database, "BEGIN IMMEDIATE", on_error);
  try {
    write();
    run(database, "COMMIT", on_error);
  } catch (...) {
    sqlite3_exec(database, "ROLLBACK", nullptr, nullptr, nullptr);
    throw;
  }
}

std::int64_t pragma(sqlite3* database, const char* sql) {
  Statement statement(database, sql, Code::cannot_open);
  return statement.step() ? statement.integer(0) : 0;
}

}  // namespace editor::sqlite
