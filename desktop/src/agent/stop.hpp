// Stopping work that takes long: agent runs and footage analysis.
#pragma once

#include <atomic>
#include <stdexcept>

namespace editor {

/// Set from another thread. The work looks at it now and then, so it ends within a second or two.
using StopFlag = std::atomic<bool>;

inline bool is_stopped(const StopFlag* stop) { return stop && *stop; }

struct Stopped : std::runtime_error {
  Stopped() : std::runtime_error("stopped") {}
};

inline void throw_if_stopped(const StopFlag* stop) {
  if (is_stopped(stop)) throw Stopped();
}

}  // namespace editor
