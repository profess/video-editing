#include "operations/support/params.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <locale>
#include <optional>
#include <regex>
#include <rfl/json.hpp>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace editor {
namespace {

using Generic = rfl::Generic;
using Object = Generic::Object;
using Array = Generic::Array;

/// The largest integer JSON carries exactly. Also keeps sums of times far from overflowing.
constexpr std::int64_t kMaxInteger = (std::int64_t{1} << 53) - 1;

template <class T>
const T* get(const Generic& value) {
  return std::get_if<T>(&value.variant());
}

bool is_null(const Generic& value) {
  return !get<bool>(value) && !get<std::int64_t>(value) && !get<double>(value) &&
         !get<std::string>(value) && !get<Object>(value) && !get<Array>(value);
}

const Generic* find(const Object& object, std::string_view key) {
  for (const auto& [name, value] : object) {
    if (name == key) return &value;
  }
  return nullptr;
}

void set(Object& object, const std::string& key, const Generic& value) {
  for (auto& [name, existing] : object) {
    if (name == key) {
      existing = value;
      return;
    }
  }
  object.insert(key, value);
}

// --- flattening the generated schema ---

Generic flatten(const Generic& node, const Object& defs) {
  if (const auto* array = get<Array>(node)) {
    Array out;
    for (const Generic& item : *array) out.push_back(flatten(item, defs));
    return Generic(out);
  }
  const auto* object = get<Object>(node);
  if (!object) return node;

  Object out;
  const auto merge = [&](const Generic& part) {
    const Generic flat = flatten(part, defs);
    for (const auto& [key, value] : *get<Object>(flat)) set(out, key, value);
  };
  if (const Generic* ref = find(*object, "$ref")) {
    const std::string& path = *get<std::string>(*ref);
    const Generic* target = find(defs, path.substr(path.rfind('/') + 1));
    if (!target) throw std::logic_error("unresolved schema reference " + path);
    merge(*target);
  }
  if (const Generic* all = find(*object, "allOf")) {
    for (const Generic& part : *get<Array>(*all)) merge(part);
  }
  for (const auto& [key, value] : *object) {
    if (key == "$ref" || key == "$defs" || key == "$schema" || key == "allOf") continue;
    if (key == "properties") {  // its keys are field names, not schema keywords
      Object properties;
      for (const auto& [name, field] : *get<Object>(value)) {
        properties.insert(name, flatten(field, defs));
      }
      set(out, key, Generic(properties));
      continue;
    }
    if (key == "required" && get<Array>(value)->empty()) continue;
    if (key == "default" && get<Object>(value)) continue;  // a struct's own defaults cover it
    set(out, key, flatten(value, defs));
  }
  if (find(out, "anyOf") && !find(out, "default")) set(out, "default", Generic(std::nullopt));
  return Generic(out);
}

// --- checking params ---

std::string lower_trimmed(std::string_view text) {
  const auto space = [](unsigned char c) { return std::isspace(c) != 0; };
  while (!text.empty() && space(text.front())) text.remove_prefix(1);
  while (!text.empty() && space(text.back())) text.remove_suffix(1);
  std::string out(text);
  for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

/// An integer, or a value that plainly means one: 5.0, "5", "5.0", true.
std::optional<std::int64_t> to_integer(const Generic& value) {
  if (const auto* number = get<std::int64_t>(value)) return *number;
  if (const auto* flag = get<bool>(value)) return *flag ? 1 : 0;
  if (const auto* number = get<double>(value)) {
    if (std::trunc(*number) != *number) return std::nullopt;
    // Out of range either way; the caller reports it.
    if (std::abs(*number) > static_cast<double>(kMaxInteger)) return kMaxInteger + 1;
    return static_cast<std::int64_t>(*number);
  }
  if (const auto* text = get<std::string>(value)) {
    std::string digits = lower_trimmed(*text);
    if (const auto dot = digits.find('.'); dot != std::string::npos) {
      if (digits.find_first_not_of('0', dot + 1) != std::string::npos) return std::nullopt;
      digits.resize(dot);
    }
    if (digits.size() > 1 && digits[0] == '+') {
      digits.erase(0, 1);
      if (digits[0] == '-') return std::nullopt;
    }
    std::int64_t parsed = 0;
    const char* end = digits.data() + digits.size();
    const auto [stop, error] = std::from_chars(digits.data(), end, parsed);
    if (stop != end || digits.empty()) return std::nullopt;
    if (error == std::errc::result_out_of_range) return kMaxInteger + 1;
    if (error == std::errc{}) return parsed;
  }
  return std::nullopt;
}

/// A number, or a value that plainly means one: "1.5", true.
std::optional<double> to_number(const Generic& value) {
  if (const auto* number = get<double>(value)) {
    return std::isfinite(*number) ? std::optional(*number) : std::nullopt;
  }
  if (const auto whole = to_integer(value)) return static_cast<double>(*whole);
  const auto* text = get<std::string>(value);
  if (!text) return std::nullopt;
  const std::string digits = lower_trimmed(*text);
  // Nothing like "inf", "nan" or "0x1" either.
  if (digits.empty() || digits.find_first_not_of("+-.e0123456789") != std::string::npos) {
    return std::nullopt;
  }
  std::istringstream stream(digits);
  stream.imbue(std::locale::classic());
  double number = 0;
  if (!(stream >> number) || stream.peek() != std::istringstream::traits_type::eof()) {
    return std::nullopt;
  }
  return number;
}

/// 0.1 and not 0.100000.
std::string number_text(double number) {
  std::ostringstream stream;
  stream.imbue(std::locale::classic());
  stream << number;
  return stream.str();
}

/// A boolean, or a value that plainly means one: 0, 1, "true", "no".
std::optional<bool> to_boolean(const Generic& value) {
  if (const auto* flag = get<bool>(value)) return *flag;
  if (const auto* number = get<std::int64_t>(value)) {
    if (*number == 0 || *number == 1) return *number == 1;
  }
  if (const auto* number = get<double>(value)) {
    if (*number == 0.0 || *number == 1.0) return *number == 1.0;
  }
  if (const auto* text = get<std::string>(value)) {
    std::string word = *text;
    for (char& c : word) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (const char* yes : {"1", "true", "t", "yes", "y", "on"}) {
      if (word == yes) return true;
    }
    for (const char* no : {"0", "false", "f", "no", "n", "off"}) {
      if (word == no) return false;
    }
  }
  return std::nullopt;
}

struct Checker {
  const std::string& op;
  const ItemCheck& check_item;

  [[noreturn]] void fail(const std::string& path, const std::string& message) const {
    throw OperationError(op, "params_invalid", message,
                         path.empty() ? std::nullopt : std::optional(path));
  }

  static std::string join(const std::string& path, const std::string& part) {
    return path.empty() ? part : path + "." + part;
  }

  static std::optional<std::int64_t> limit(const Object& schema, std::string_view key) {
    const Generic* value = find(schema, key);
    return value ? to_integer(*value) : std::nullopt;
  }

  Generic check(const Object& schema, const Generic& value, const std::string& path) const {
    if (const Generic* any = find(schema, "anyOf")) {  // always [T, null]: an optional field
      if (is_null(value)) return value;
      return check(*get<Object>(get<Array>(*any)->front()), value, path);
    }
    const std::string& type = *get<std::string>(*find(schema, "type"));
    if (type == "object") return check_object(schema, value, path);
    if (type == "array") return check_array(schema, value, path);
    if (type == "string") return check_string(schema, value, path);
    if (type == "integer") return check_integer(schema, value, path);
    if (type == "number") return check_number(schema, value, path);
    if (type == "boolean") {
      const auto flag = to_boolean(value);
      if (!flag) fail(path, "Input should be a valid boolean");
      return Generic(*flag);
    }
    throw std::logic_error("schema type not supported in params: " + type);
  }

  Generic check_object(const Object& schema, const Generic& value, const std::string& path) const {
    const auto* object = get<Object>(value);
    if (!object) fail(path, "Input should be an object");
    const Generic* required = find(schema, "required");
    const auto is_required = [&](const std::string& name) {
      return required && std::ranges::any_of(*get<Array>(*required), [&](const Generic& entry) {
               return *get<std::string>(entry) == name;
             });
    };
    Object out;
    for (const auto& [name, field] : *get<Object>(*find(schema, "properties"))) {
      if (const Generic* given = find(*object, name)) {
        out.insert(name, check(*get<Object>(field), *given, join(path, name)));
      } else if (is_required(name)) {
        fail(join(path, name), "Field required");
      } else if (const Generic* preset = find(*get<Object>(field), "default")) {
        out.insert(name, *preset);
      }
    }
    return Generic(out);
  }

  Generic check_array(const Object& schema, const Generic& value, const std::string& path) const {
    const auto* array = get<Array>(value);
    if (!array) fail(path, "Input should be a valid list");
    const auto size = static_cast<std::int64_t>(array->size());
    if (const auto max = limit(schema, "maxItems"); max && size > *max) {
      fail(path, "List should have at most " + std::to_string(*max) + " items, not " +
                     std::to_string(size));
    }
    Array out;
    const Object& items = *get<Object>(*find(schema, "items"));
    for (std::size_t i = 0; i < array->size(); ++i) {
      const std::string item_path = join(path, std::to_string(i));
      out.push_back(check(items, (*array)[i], item_path));
      if (check_item) check_item(op, item_path, out.back());
    }
    if (const auto min = limit(schema, "minItems"); min && size < *min) {
      fail(path, "List should have at least " + std::to_string(*min) + " item(s), not " +
                     std::to_string(size));
    }
    return Generic(out);
  }

  Generic check_string(const Object& schema, const Generic& value, const std::string& path) const {
    const auto* text = get<std::string>(value);
    if (!text) fail(path, "Input should be a valid string");
    if (const Generic* values = find(schema, "enum")) {
      std::string allowed;
      for (const Generic& entry : *get<Array>(*values)) {
        const std::string& name = *get<std::string>(entry);
        if (name == *text) return value;
        allowed += (allowed.empty() ? "'" : ", '") + name + "'";
      }
      fail(path, "Input should be one of " + allowed);
    }
    const auto length = static_cast<std::int64_t>(character_count(*text));
    if (const auto min = limit(schema, "minLength"); min && length < *min) {
      fail(path, "String should have at least " + std::to_string(*min) + " character(s)");
    }
    if (const auto max = limit(schema, "maxLength"); max && length > *max) {
      fail(path, "String should have at most " + std::to_string(*max) + " characters");
    }
    if (const Generic* pattern = find(schema, "pattern")) {
      const std::string& expression = *get<std::string>(*pattern);
      if (!std::regex_search(*text, std::regex(expression))) {
        fail(path, "String should match pattern '" + expression + "'");
      }
    }
    return value;
  }

  Generic check_number(const Object& schema, const Generic& value, const std::string& path) const {
    const auto number = to_number(value);
    if (!number) fail(path, "Input should be a valid number");
    const auto decimal = [&](std::string_view key) {
      const Generic* given = find(schema, key);
      return given ? to_number(*given) : std::nullopt;
    };
    if (const auto min = decimal("minimum"); min && *number < *min) {
      fail(path, "Input should be greater than or equal to " + number_text(*min));
    }
    if (const auto max = decimal("maximum"); max && *number > *max) {
      fail(path, "Input should be less than or equal to " + number_text(*max));
    }
    return Generic(*number);
  }

  Generic check_integer(const Object& schema, const Generic& value, const std::string& path) const {
    const auto number = to_integer(value);
    if (!number) fail(path, "Input should be a valid integer");
    if (const auto min = limit(schema, "minimum"); min && *number < *min) {
      fail(path, "Input should be greater than or equal to " + std::to_string(*min));
    }
    if (const auto max = limit(schema, "maximum"); max && *number > *max) {
      fail(path, "Input should be less than or equal to " + std::to_string(*max));
    }
    if (*number > kMaxInteger || *number < -kMaxInteger) {
      fail(path, "Input is too large for a time or position");
    }
    return Generic(*number);
  }
};

}  // namespace

rfl::Generic flat_schema(const std::string& generated) {
  const Generic schema = rfl::json::read<Generic>(generated).value();
  const Object& root = *get<Object>(schema);
  return flatten(schema, *get<Object>(*find(root, "$defs")));
}

rfl::Generic check_params(const std::string& op, const rfl::Generic& schema,
                          const rfl::Generic& params, const ItemCheck& check_item) {
  return Checker{op, check_item}.check(*get<Object>(schema), params, "");
}

}  // namespace editor
