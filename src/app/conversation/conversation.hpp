// The conversation with the agent as data: requests, results, and which proposal is under review.
// Plain C++: no threads, no signals, and nothing here changes the project.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "agent/agent_loop.hpp"
#include "agent/prompts/revise_prompt.hpp"
#include "project/project.hpp"

namespace editor {

class Conversation {
 public:
  struct Revision {
    int of = 0;  // the turn with the proposal
    ReviseRequest request;
    std::int64_t base_version = 0;  // of that proposal
  };
  /// Where the history has the agent's edit.
  struct Commit {
    int seq = 0;
    std::int64_t at_ms = 0;
    std::int64_t version = 0;
  };
  /// One request and what came of it.
  struct Turn {
    int id = 0;
    std::string prompt;  // or the feedback, for a revision
    bool plan = false;
    std::optional<Revision> revision;
    /// The review it was started from; 0 if none.
    int from_review = 0;
    enum class State { running, failed, done } state = State::running;
    std::string error;
    std::int64_t base_version = 0;
    ProjectDocument before;
    AgentResult result;
    std::optional<Commit> commit;
    bool broken = false;
  };
  /// `current` can be applied. `out_of_date` and `broken` are proposals that can't.
  enum class Status { none, undone, applied, current, out_of_date, broken };

  /// Oldest first.
  const std::vector<Turn>& turns() const { return turns_; }
  const Turn* find(int id) const;
  /// The turn whose proposal is under review, or null. At most one is.
  const Turn* opened() const { return find(open_); }
  bool is_open(const Turn& turn) const { return turn.id == open_; }
  /// A revision or a new run of this turn is under way.
  bool followed_up(const Turn& turn) const;
  Status status(const Turn& turn, const Project& project) const;
  /// It is the project's newest edit.
  bool can_undo(const Turn& turn, const Project& project) const;

  /// The request that asks to change the open proposal. Null if none is open.
  std::optional<Revision> revise(const std::string& wish) const;

  /// Adds a running turn and gives it its id.
  void begin(Turn turn);
  /// The newest turn ended. Of a failed run only the tokens are kept.
  void fail(std::string error, const TokenUsage& usage);
  void finish(AgentResult result);
  /// The newest turn has a proposal that opens by itself: it answers the newest Plan request, and
  /// the user has not discarded that.
  bool opens_by_itself() const;

  void saved(int id, const Commit& commit);
  void broke(int id);

  /// Opens a review. Returns false if the turn has no proposal.
  bool open(int id);
  /// Closes the review; the proposal stays in the conversation.
  void discard();
  /// Closes the review of a proposal that was applied.
  void close_applied();

  /// Something that has not been saved, but could be reviewed.
  static bool is_proposal(const Turn& turn);

 private:
  std::vector<Turn> turns_;
  int open_ = 0;
  /// The newest Plan request.
  int owner_ = 0;
};

}  // namespace editor
