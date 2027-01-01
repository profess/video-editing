// What a run is working on, and how many tokens it has used, while it is under way.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include "model/llm.hpp"

namespace editor {

/// How far a run is.
struct AgentProgress {
  /// What it is working on, for the user: "Cutting out parts". Empty until that is known.
  std::string activity;
  /// New ones so far (`TokenUsage::fresh`), partly estimated. Never less than in the report before.
  std::int64_t tokens = 0;

  bool operator==(const AgentProgress&) const = default;
};
using OnProgress = std::function<void(const AgentProgress&)>;

/// What a tool does, in a few words. Empty for an unknown one.
std::string activity_of(const std::string& tool);

/// Adds up the tokens of a run and says what it is working on. Every call is reported.
///
/// The exact counts come at the end of a model call. Until then it adds what the call has written,
/// estimated by its size and a little low. What the call sent is added at its end, because only
/// then is known how much of it was cached. If the end never comes, it counts as much as in the
/// call before.
class ProgressTracker {
 public:
  /// `first_request_bytes` is the size of the first request as JSON. `on_progress` may be empty.
  ProgressTracker(std::size_t first_request_bytes, OnProgress on_progress);

  /// During a model call.
  void writing(const Writing& writing);
  /// A model call ended with this, or broke off. Returns the usage of the run so far.
  TokenUsage answered(const std::optional<TokenUsage>& usage);
  TokenUsage broke_off();
  void working_on(std::string activity);

 private:
  /// The call under way, from its first piece on.
  struct Call {
    int attempt = 0;
    std::int64_t written = 0;
    std::size_t tools = 0;
    /// The model says itself what it does.
    bool explained = false;
  };

  TokenUsage estimate() const;
  void report();

  OnProgress on_progress_;
  AgentProgress progress_;
  TokenUsage spent_;      // in calls that ended
  TokenUsage last_call_;  // the last exact one; before that, an estimate of the first request
  std::optional<Call> call_;
};

}  // namespace editor
