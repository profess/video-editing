// Where the user's model key is kept: the macOS Keychain, never a file (plan 13 §2.7).
#pragma once

#include <memory>
#include <optional>
#include <string>

namespace editor {

struct KeyStore {
  virtual ~KeyStore() = default;
  /// Without reading the key itself, so that macOS doesn't ask the user for permission.
  virtual bool has_key() const = 0;
  /// Null if there is none, or the user doesn't let the app read it.
  virtual std::optional<std::string> key() const = 0;
  /// An empty key removes it. Returns whether that worked.
  virtual bool set_key(const std::string& key) = 0;
};

std::unique_ptr<KeyStore> keychain();

}  // namespace editor
