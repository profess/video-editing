// Operations, their errors and times in plain words, for the user.
#pragma once

#include <optional>
#include <string>

#include "operations/operation.hpp"

namespace editor {

/// "Trimmed a clip (in 0:05), ripple". `params` as the operation used them.
std::string describe_operation(const std::string& op, const rfl::Generic& params);

/// Why an edit was refused, without ids or parameter names.
std::string plain_message(const OperationError& error);

/// 62000 as "1:02.000", and from one hour on "1:02:03.000".
std::string format_time(Ms ms);
/// Without trailing zeros: "0:12" or "0:12.5".
std::string format_short(Ms ms);
/// Reads "1:02:03", "1:02.5", "12.5" or "12.5s". Null if it is no time.
std::optional<Ms> parse_time(const std::string& text);

}  // namespace editor
