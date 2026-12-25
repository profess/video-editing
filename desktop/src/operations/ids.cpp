#include "operations/ids.hpp"

#include <random>

namespace editor {

std::string new_uuid() {
  thread_local std::random_device random;
  constexpr const char* digits = "0123456789abcdef";
  std::string id = "xxxxxxxx-xxxx-4xxx-yxxx-xxxxxxxxxxxx";
  for (char& c : id) {
    if (c == 'x') c = digits[random() & 0xF];
    if (c == 'y') c = digits[8 + (random() & 0x3)];
  }
  return id;
}

}  // namespace editor
