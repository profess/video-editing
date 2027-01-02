// Words for the answers of planned edits.
#pragma once

#include <algorithm>
#include <rfl.hpp>
#include <string>
#include <vector>

namespace editor {

/// "c1, c2 and 5 more"
inline std::string listed(const std::vector<std::string>& ids) {
  constexpr std::size_t kMost = 10;
  std::string text;
  for (std::size_t i = 0; i < std::min(ids.size(), kMost); ++i) {
    text += (i == 0 ? "" : ", ") + ids[i];
  }
  if (ids.size() > kMost) text += " and " + std::to_string(ids.size() - kMost) + " more";
  return text;
}

/// Several notes in one field.
class Notes {
 public:
  void add(const std::string& note) { text_ += (text_.empty() ? "" : "; ") + note; }
  void write(rfl::Generic::Object& notes) const {
    if (!text_.empty()) notes["note"] = rfl::Generic(text_);
  }

 private:
  std::string text_;
};

}  // namespace editor
