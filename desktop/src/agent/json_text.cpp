#include "agent/json_text.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <type_traits>
#include <utility>
#include <vector>

#include "document/text.hpp"

namespace editor {
namespace {

using Object = rfl::Generic::Object;
using Array = rfl::Generic::Array;

struct Writer {
  JsonStyle style;
  std::string out;

  void line(int depth) {
    if (style != JsonStyle::indented) return;
    out += '\n';
    out.append(static_cast<std::size_t>(depth), ' ');
  }

  void separator(int depth) {
    out += style == JsonStyle::spaced ? ", " : ",";
    line(depth);
  }

  void unit(unsigned code) {  // \uXXXX
    constexpr const char* digits = "0123456789abcdef";
    out += "\\u";
    for (int shift = 12; shift >= 0; shift -= 4) out += digits[(code >> shift) & 0xF];
  }

  void write(const std::string& text) {
    out += '"';
    for (const char32_t c : decode_utf8(text)) {
      switch (c) {
        case U'"':
          out += "\\\"";
          break;
        case U'\\':
          out += "\\\\";
          break;
        case U'\n':
          out += "\\n";
          break;
        case U'\r':
          out += "\\r";
          break;
        case U'\t':
          out += "\\t";
          break;
        case U'\b':
          out += "\\b";
          break;
        case U'\f':
          out += "\\f";
          break;
        default:
          if (c >= 0x20 && c < 0x7F) {
            out += static_cast<char>(c);
          } else if (c < 0x10000) {
            unit(c);
          } else {  // a surrogate pair
            unit(0xD800 + ((c - 0x10000) >> 10));
            unit(0xDC00 + ((c - 0x10000) & 0x3FF));
          }
      }
    }
    out += '"';
  }

  /// The shortest digits that read back as the same number. (std::to_chars needs macOS 13.3.)
  void write(double number) {
    std::array<char, 40> text{};
    int precision = 0;
    do {
      std::snprintf(text.data(), text.size(), "%.*e", precision, number);
    } while (std::strtod(text.data(), nullptr) != number && ++precision < 17);
    const double size = std::abs(number);
    if (size == 0 || (size >= 1e-4 && size < 1e16)) {
      const std::string scientific = text.data();
      const int exponent = std::stoi(scientific.substr(scientific.find('e') + 1));
      std::snprintf(text.data(), text.size(), "%.*f", std::max(1, precision - exponent), number);
    }
    out += text.data();
  }

  void write(const Array& array, int depth) {
    out += '[';
    for (std::size_t i = 0; i < array.size(); ++i) {
      i == 0 ? line(depth + 1) : separator(depth + 1);
      write(array[i], depth + 1);
    }
    if (!array.empty()) line(depth);
    out += ']';
  }

  void write(const Object& object, int depth) {
    std::vector<const std::pair<std::string, rfl::Generic>*> fields;
    for (const auto& field : object) fields.push_back(&field);
    if (style == JsonStyle::compact) {
      std::ranges::sort(fields, {}, [](const auto* field) { return field->first; });
    }
    out += '{';
    for (std::size_t i = 0; i < fields.size(); ++i) {
      i == 0 ? line(depth + 1) : separator(depth + 1);
      write(fields[i]->first);
      out += style == JsonStyle::compact ? ":" : ": ";
      write(fields[i]->second, depth + 1);
    }
    if (!fields.empty()) line(depth);
    out += '}';
  }

  void write(const rfl::Generic& value, int depth) {
    std::visit(
        [&](const auto& v) {
          using T = std::decay_t<decltype(v)>;
          if constexpr (std::is_same_v<T, bool>) {
            out += v ? "true" : "false";
          } else if constexpr (std::is_same_v<T, std::int64_t>) {
            out += std::to_string(v);
          } else if constexpr (std::is_same_v<T, std::nullopt_t>) {
            out += "null";
          } else if constexpr (std::is_same_v<T, Object> || std::is_same_v<T, Array>) {
            write(v, depth);
          } else {
            write(v);
          }
        },
        value.variant());
  }
};

}  // namespace

std::string json_text(const rfl::Generic& value, JsonStyle style) {
  Writer writer{style, {}};
  writer.write(value, 0);
  return std::move(writer.out);
}

}  // namespace editor
