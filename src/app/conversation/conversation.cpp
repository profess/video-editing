#include "app/conversation/conversation.hpp"

#include <algorithm>
#include <utility>

namespace editor {
namespace {

bool is_undone(const Conversation::Commit& commit, const Project& project) {
  const auto& history = project.history();
  const auto entry = std::ranges::find(history, commit.seq, &HistoryEntry::seq);
  // Another edit after undoing takes its number.
  return entry == history.end() || entry->at_ms != commit.at_ms || entry->seq > project.head();
}

}  // namespace

const Conversation::Turn* Conversation::find(int id) const {
  const auto found = std::ranges::find(turns_, id, &Turn::id);
  return found == turns_.end() ? nullptr : &*found;
}

bool Conversation::is_proposal(const Turn& turn) {
  return turn.state == Turn::State::done && !turn.result.operations.empty() && !turn.commit;
}

bool Conversation::followed_up(const Turn& turn) const {
  return turns_.back().state == Turn::State::running && turns_.back().from_review == turn.id;
}

Conversation::Status Conversation::status(const Turn& turn, const Project& project) const {
  if (turn.commit) {
    if (is_undone(*turn.commit, project)) return Status::undone;
    return turn.plan ? Status::applied : Status::none;
  }
  if (!is_proposal(turn)) return Status::none;
  if (turn.broken) return Status::broken;
  return turn.base_version == project.version() ? Status::current : Status::out_of_date;
}

bool Conversation::can_undo(const Turn& turn, const Project& project) const {
  return turn.commit && turn.commit->version == project.version();
}

std::optional<Conversation::Revision> Conversation::revise(const std::string& wish) const {
  const Turn* turn = opened();
  if (!turn) return std::nullopt;
  Revision revision{.of = turn->id, .base_version = turn->base_version};
  // A revision of a revision still starts from what was asked first.
  revision.request.root_prompt =
      turn->revision ? turn->revision->request.root_prompt : turn->prompt;
  if (turn->revision) revision.request.feedback = turn->revision->request.feedback;
  revision.request.feedback.push_back(wish);
  revision.request.previous_reply = turn->result.reply;
  revision.request.previous_operations = turn->result.operations;
  return revision;
}

void Conversation::begin(Turn turn) {
  turn.id = turns_.empty() ? 1 : turns_.back().id + 1;
  if (turn.plan) owner_ = turn.id;
  turns_.push_back(std::move(turn));
}

void Conversation::fail(std::string error, const TokenUsage& usage) {
  turns_.back().state = Turn::State::failed;
  turns_.back().error = std::move(error);
  turns_.back().result.usage = usage;
}

void Conversation::finish(AgentResult result) {
  turns_.back().state = Turn::State::done;
  turns_.back().result = std::move(result);
}

bool Conversation::opens_by_itself() const {
  const Turn& turn = turns_.back();
  return is_proposal(turn) && turn.plan && owner_ == turn.id;
}

void Conversation::saved(int id, const Commit& commit) {
  std::ranges::find(turns_, id, &Turn::id)->commit = commit;
}

void Conversation::broke(int id) { std::ranges::find(turns_, id, &Turn::id)->broken = true; }

bool Conversation::open(int id) {
  const Turn* turn = find(id);
  if (!turn || !is_proposal(*turn)) return false;
  open_ = id;
  owner_ = id;
  return true;
}

void Conversation::discard() {
  // A request typed after it keeps the right to open its own review.
  const Turn* owner = find(owner_);
  if (owner_ == open_ || (owner && owner->from_review == open_)) owner_ = 0;
  open_ = 0;
}

void Conversation::close_applied() {
  if (owner_ == open_) owner_ = 0;
  open_ = 0;
}

}  // namespace editor
