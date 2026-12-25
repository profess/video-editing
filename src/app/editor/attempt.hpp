// Telling the user what went wrong.
#pragma once

#include <QString>
#include <exception>

#include "operations/describe.hpp"

namespace editor {

/// Runs something that may throw. If it does, `owner` emits its signal `message` with the reason,
/// and this returns false.
template <class Owner, class Action>
bool attempt(Owner* owner, const Action& action) {
  try {
    action();
    return true;
  } catch (const OperationError& refused) {
    emit owner->message(QString::fromStdString(plain_message(refused)));
  } catch (const std::exception& error) {
    emit owner->message(QString::fromUtf8(error.what()));
  }
  return false;
}

}  // namespace editor
