#include "app/conversation/agent_controller.hpp"

#include <QSettings>
#include <algorithm>
#include <memory>
#include <utility>

#include "media/frames.hpp"
#include "operations/compare.hpp"
#include "operations/describe.hpp"

namespace editor {
namespace {

const QString kPlan = QStringLiteral("agent/plan");
constexpr int kViewCalls = 6;  // as in the web app

QString text(const std::string& value) { return QString::fromStdString(value); }

QString explain(const AgentFailed& failed) {
  switch (failed.code) {
    case AgentFailed::Code::timeout:
      return AgentController::tr(
          "The agent took too long and stopped. Nothing was changed. Try a simpler request.");
    case AgentFailed::Code::step_limit:
      return AgentController::tr(
          "The agent could not finish within its step limit. Nothing was changed.");
    case AgentFailed::Code::llm_error:
      return AgentController::tr("The language model did not answer. Nothing was changed.\n%1")
          .arg(QString::fromUtf8(failed.what()));
    case AgentFailed::Code::stopped:
      return AgentController::tr("Stopped. Nothing was changed.");
  }
  return {};
}

}  // namespace

// --- the list ---

QHash<int, QByteArray> TurnModel::roleNames() const { return {{Qt::UserRole, "turn"}}; }

QVariant TurnModel::data(const QModelIndex& index, int role) const {
  const TurnRow* row = row_at(index);
  return row && role == Qt::UserRole ? QVariant::fromValue(*row) : QVariant();
}

AgentController::Turn* AgentController::find(int id) {
  const auto found = std::ranges::find(turns_, id, &Turn::id);
  return found == turns_.end() ? nullptr : &*found;
}

/// Something that has not been saved, but could be reviewed.
bool AgentController::is_proposal(const Turn& turn) const {
  return turn.state == Turn::State::done && !turn.result.operations.empty() && !turn.commit;
}

bool AgentController::is_undone(const Turn& turn) const {
  const Project& project = session_->project();
  if (!turn.commit) return false;
  const auto& history = project.history();
  const auto entry = std::ranges::find(history, turn.commit->seq, &HistoryEntry::seq);
  // Another edit after undoing takes its number.
  return entry == history.end() || entry->at_ms != turn.commit->at_ms ||
         entry->seq > project.head();
}

QString AgentController::status(const Turn& turn) const {
  if (turn.commit) {
    if (is_undone(turn)) return QStringLiteral("undone");
    return turn.plan ? QStringLiteral("applied") : QString();
  }
  if (!is_proposal(turn)) return {};
  if (turn.broken) return QStringLiteral("broken");
  return turn.base_version == session_->project().version() ? QStringLiteral("current")
                                                            : QStringLiteral("outOfDate");
}

TurnRow AgentController::row(const Turn& turn) const {
  TurnRow row;
  row.id = turn.id;
  row.prompt = text(turn.prompt);
  row.plan = turn.plan;
  row.revision = turn.revision.has_value();
  row.status = status(turn);
  row.open = turn.id == open_;
  row.followed_up = busy() && turns_.back().from_review == turn.id;
  row.can_undo = turn.commit && turn.commit->version == session_->project().version();
  if (turn.state == Turn::State::running) {
    row.state = QStringLiteral("running");
    return row;
  }
  row.state = turn.state == Turn::State::done ? QStringLiteral("done") : QStringLiteral("failed");
  row.reply = turn.state == Turn::State::done ? text(turn.result.reply) : turn.error;
  if (turn.state == Turn::State::failed) return row;
  for (const AppliedOperation& operation : turn.result.operations) {
    row.operations << text(describe_operation(operation.op, operation.params));
  }
  for (const EditIssue& issue : turn.result.issues) {
    // Ids mean nothing to the user.
    const QString what = text(issue.message).remove(QStringLiteral(" ") + text(issue.item_id));
    row.issues << QVariantMap{{"text", what}, {"atMs", static_cast<qint64>(issue.start_ms)}};
  }
  if (!row.open) return row;
  for (const DocumentChange& change : compare_documents(turn.before, turn.result.document)) {
    QString what = text(change.track);
    if (change.item == DocumentChange::Item::text) {
      what = tr("text “%1” · %2 · %3")
                 .arg(text(change.text), what, text(format_short(change.start_ms)));
    } else if (change.item == DocumentChange::Item::clip) {
      const MediaEntry* media = session_->project().find_media(change.asset_id);
      what = tr("clip %1 · %2 · %3")
                 .arg(media ? text(media->info.original_filename) : QString(), what,
                      text(format_short(change.start_ms)));
    }
    if (change.also_moved) what += tr(" (changed, moved)");
    const QString kinds[] = {tr("Added"), tr("Removed"), tr("Changed"), tr("Moved")};
    row.changes << QVariantMap{{"kind", kinds[static_cast<int>(change.kind)]}, {"text", what}};
  }
  return row;
}

void AgentController::refresh() {
  // The project can only change while it is shown itself, so this never hides a proposal.
  std::vector<TurnRow> rows;
  rows.reserve(turns_.size());
  for (const Turn& turn : turns_) rows.push_back(row(turn));
  model_.set_rows(std::move(rows));
}

// --- running ---

AgentController::AgentController(EditorSession* session, const ModelSettings* settings)
    : session_(session), settings_(settings), plan_(QSettings().value(kPlan).toBool()) {
  connect(session_, &EditorSession::documentChanged, this, &AgentController::refresh);
  connect(settings_, &ModelSettings::changed, this, &AgentController::availableChanged);
  clock_.setInterval(250);
  connect(&clock_, &QTimer::timeout, this, [this] {
    const int seconds = static_cast<int>(started_.elapsed() / 1000);
    if (std::exchange(elapsed_seconds_, seconds) != seconds) emit elapsedChanged();
  });
}

AgentController::~AgentController() {
  stop_ = true;
  if (thread_.joinable()) thread_.join();
}

void AgentController::set_plan(bool plan) {
  if (plan_ == plan) return;
  plan_ = plan;
  QSettings().setValue(kPlan, plan);
  emit planChanged();
}

bool AgentController::send(const QString& prompt) {
  return start(prompt.trimmed().left(kMaxPrompt).toStdString(), plan_, std::nullopt, 0);
}

void AgentController::stop() { stop_ = true; }

void AgentController::again(int id) {
  const Turn* turn = find(id);
  if (!turn || turn->state == Turn::State::running) return;
  start(turn->prompt, turn->plan, turn->revision, id == open_ ? id : turn->from_review);
}

bool AgentController::revise(const QString& feedback) {
  const Turn* turn = find(open_);
  const std::string wish = feedback.trimmed().left(kMaxPrompt).toStdString();
  if (!turn || wish.empty()) return false;
  Revision revision{.of = turn->id, .base_version = turn->base_version};
  // A revision of a revision still starts from what was asked first.
  revision.request.root_prompt =
      turn->revision ? turn->revision->request.root_prompt : turn->prompt;
  if (turn->revision) revision.request.feedback = turn->revision->request.feedback;
  revision.request.feedback.push_back(wish);
  revision.request.previous_reply = turn->result.reply;
  revision.request.previous_operations = turn->result.operations;
  return start(wish, true, std::move(revision), turn->id);
}

bool AgentController::start(std::string prompt, bool plan, std::optional<Revision> revision,
                            int from_review) {
  // A Normal run saves, and nothing may be saved while a proposal is shown.
  if (prompt.empty() || busy() || (!plan && session_->proposed())) return false;
  const Project& project = session_->project();
  if (revision) {
    const Turn* proposal = find(revision->of);
    if (proposal && proposal->commit) {
      emit session_->message(tr("That proposal was applied. Send a new request instead."));
      return false;
    }
    revision->request.stale = revision->base_version != project.version();
  }
  stop_ = false;
  std::shared_ptr<LlmClient> llm = settings_->agent_client(&stop_);
  if (!llm) {
    emit session_->message(tr("The agent needs an API key. Set it in Settings."));
    return false;
  }

  const std::string question = revision ? build_revise_prompt(revision->request) : prompt;
  turns_.push_back({.id = turns_.empty() ? 1 : turns_.back().id + 1,
                    .prompt = std::move(prompt),
                    .plan = plan,
                    .revision = std::move(revision),
                    .from_review = from_review,
                    .base_version = project.version(),
                    .before = project.document()});
  if (plan) owner_ = turns_.back().id;

  PerceptionContext perception{.view_calls_left = kViewCalls};
  for (const MediaEntry& entry : project.media()) {
    perception.footage[entry.info.id] = {entry.info.original_filename,
                                         project.footage(entry.info.id)};
  }
  std::shared_ptr<AssetFrames> frames;
  if (settings_->agent_sees_images()) frames = std::make_shared<AssetFrames>(session_->files());

  // The thread works on copies. The destructor waits for it, so `this` outlives every call here.
  thread_ = std::thread([this, question, llm = std::move(llm), frames = std::move(frames),
                         perception = std::move(perception), document = project.document(),
                         context = session_->context(),
                         mode = plan ? AgentMode::propose : AgentMode::apply,
                         brief = project.brief()]() mutable {
    perception.frames = frames.get();
    QString error;
    try {
      AgentResult result = run_agent(question, document, std::move(context), *llm, perception,
                                     {.mode = mode, .brief = brief, .stop = &stop_});
      QMetaObject::invokeMethod(
          this, [this, result = std::move(result)] { finish(result); }, Qt::QueuedConnection);
      return;
    } catch (const AgentFailed& failed) {
      error = explain(failed);
    } catch (const std::exception& problem) {
      error =
          tr("The agent failed. Nothing was changed.\n%1").arg(QString::fromUtf8(problem.what()));
    }
    QMetaObject::invokeMethod(this, [this, error] { fail(error); }, Qt::QueuedConnection);
  });
  started_.start();
  elapsed_seconds_ = 0;
  clock_.start();
  refresh();
  emit elapsedChanged();
  emit busyChanged();
  return true;
}

void AgentController::end_run() {
  thread_.join();
  clock_.stop();
}

void AgentController::fail(const QString& error) {
  end_run();
  turns_.back().state = Turn::State::failed;
  turns_.back().error = error;
  refresh();
  emit busyChanged();
}

void AgentController::finish(AgentResult result) {
  end_run();
  Turn& turn = turns_.back();
  turn.state = Turn::State::done;
  turn.result = std::move(result);
  // If the project was edited meanwhile, the result stays as a proposal that is out of date.
  if (!turn.plan && is_proposal(turn)) commit(turn);
  if (is_proposal(turn) && turn.plan && owner_ == turn.id) openReview(turn.id);
  refresh();
  emit busyChanged();
}

// --- reviewing ---

bool AgentController::commit(Turn& turn) {
  if (turn.base_version != session_->project().version()) return false;
  if (!session_->apply_proposal(turn.result.operations, turn.result.document, turn.base_version)) {
    turn.broken = true;
    return false;
  }
  const Project& project = session_->project();
  turn.commit = {project.history().back().seq, project.history().back().at_ms, project.version()};
  return true;
}

void AgentController::openReview(int id) {
  const Turn* turn = find(id);
  if (!turn || !is_proposal(*turn)) return;
  showProposed(false);
  open_ = id;
  owner_ = id;
  refresh();
}

void AgentController::discard() {
  showProposed(false);
  // A request typed after it keeps the right to open its own review.
  const Turn* owner = find(owner_);
  if (owner_ == open_ || (owner && owner->from_review == open_)) owner_ = 0;
  open_ = 0;
  refresh();
}

void AgentController::showProposed(bool proposed) {
  if (proposed == session_->proposed()) return;
  session_->pause();
  if (!proposed) {
    session_->show_proposal(std::nullopt);
    return;
  }
  const Turn* turn = find(open_);
  if (turn && !editing() && status(*turn) == QStringLiteral("current")) {
    session_->show_proposal(turn->result.document);
  }
}

void AgentController::apply() {
  Turn* turn = find(open_);
  if (!turn || status(*turn) != QStringLiteral("current") ||
      (busy() && turns_.back().from_review == turn->id)) {
    return;
  }
  showProposed(false);
  if (commit(*turn)) {
    if (owner_ == open_) owner_ = 0;
    open_ = 0;
  }
  refresh();
}

void AgentController::undo(int id) {
  const Turn* turn = find(id);
  if (turn && turn->commit && turn->commit->version == session_->project().version()) {
    session_->undo();
  }
}

}  // namespace editor
