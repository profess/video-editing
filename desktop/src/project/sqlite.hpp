// A thin layer over SQLite. Every error becomes a ProjectFileError.
#pragma once

#include <sqlite3.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "project/project_file_error.hpp"

namespace editor::sqlite {

using Code = ProjectFileError::Code;

/// Throws the reason for `result`, or `otherwise` if it says nothing special.
[[noreturn]] void fail(int result, Code otherwise);

/// One SQL statement. Values are bound in order.
class Statement {
 public:
  Statement(sqlite3* database, const char* sql, Code on_error) : on_error_(on_error) {
    sqlite3_stmt* statement = nullptr;
    const int result = sqlite3_prepare_v2(database, sql, -1, &statement, nullptr);
    if (result != SQLITE_OK) fail(result, on_error);
    statement_.reset(statement);
  }

  Statement& bind(const std::string& text) {
    sqlite3_bind_text(statement_.get(), ++bound_, text.data(), static_cast<int>(text.size()),
                      SQLITE_TRANSIENT);
    return *this;
  }
  Statement& bind(std::int64_t number) {
    sqlite3_bind_int64(statement_.get(), ++bound_, number);
    return *this;
  }

  /// The next row. False at the end.
  bool step() {
    const int result = sqlite3_step(statement_.get());
    if (result == SQLITE_ROW) return true;
    if (result != SQLITE_DONE) fail(result, on_error_);
    return false;
  }

  std::string text(int column) const {
    const auto* data = sqlite3_column_text(statement_.get(), column);
    const int size = sqlite3_column_bytes(statement_.get(), column);
    return data ? std::string(reinterpret_cast<const char*>(data), static_cast<std::size_t>(size))
                : std::string();
  }
  std::int64_t integer(int column) const { return sqlite3_column_int64(statement_.get(), column); }
  int number(int column) const { return sqlite3_column_int(statement_.get(), column); }

 private:
  std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> statement_{nullptr, sqlite3_finalize};
  Code on_error_;
  int bound_ = 0;
};

void run(sqlite3* database, const char* sql, Code on_error = Code::write_failed);

/// All of `write` or nothing.
void transaction(sqlite3* database, const std::function<void()>& write,
                 Code on_error = Code::write_failed);

/// A pragma's value; 0 if it has none.
std::int64_t pragma(sqlite3* database, const char* sql);

}  // namespace editor::sqlite
