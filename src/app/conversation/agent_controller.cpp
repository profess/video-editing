#include "app/conversation/agent_controller.hpp"

#include <QLocale>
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

/// The names that QML uses.
QString name_of(Conversation::Status status) {
  switch (status) {
    case Conversation::Status::none:
      return {};
    case Conversation::Status::undone:
      return QStringLiteral("undone");
    case Conversation::Status::applied:
      return QStringLiteral("applied");
    case Conversation::Status::current:
      return QStringLiteral("current");
    case Conversation::Status::out_of_date:
      return QStringLiteral("outOfDate");
    case Conversation::Status::broken:
      return QStringLiteral("broken");
  }
  return {};
}

/// "Sent 31,200 (27,000 cached) · Written 940"
QString describe(const TokenUsage& usage) {
  if (usage.sent + usage.written == 0) return {};
  const QLocale locale;
  QString sent = AgentController::tr("Sent %1").arg(locale.toString(qint64{usage.sent}));
  if (usage.cached > 0) {
    sent += AgentController::tr(" (%1 cached)").arg(locale.toString(qint64{usage.cached}));
  }
  const QString all =
      AgentController::tr("%1 · Written %2").arg(sent, locale.toString(qint64{usage.written}));
  return usage.estimated ? AgentController::tr("About: %1").arg(all) : all;
}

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

const std::vector<Role<TurnRow>>& TurnRow::roles() {
  static const std::vector<Role<TurnRow>> all = {
      {"turn", [](const TurnRow& row) { return QVariant::fromValue(row); }}};
  return all;
}

TurnRow AgentController::row(const Turn& turn) const {
  TurnRow row;
  row.id = turn.id;
  row.prompt = text(turn.prompt);
  row.plan = turn.plan;
  row.revision = turn.revision.has_value();
  row.status = name_of(conversation_.status(turn, session_->project()));
  row.open = conversation_.is_open(turn);
  row.followed_up = conversation_.followed_up(turn);
  row.can_undo = conversation_.can_undo(turn, session_->project());
  if (turn.state == Turn::State::running) {
    row.state = QStringLiteral("running");
    return row;
  }
  row.state = turn.state == Turn::State::done ? QStringLiteral("done") : QStringLiteral("failed");
  row.reply = turn.state == Turn::State::done ? text(turn.result.reply) : text(turn.error);
  row.tokens = turn.result.usage.fresh();
  row.token_details = describe(turn.result.usage);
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
    } else if (change.item == DocumentChange::Item::shape) {
      what = tr("%1 · %2 · %3").arg(text(change.text), what, text(format_short(change.start_ms)));
    } else if (change.item == DocumentChange::Item::captions) {
      what = change.count == 1 ? tr("1 caption") : tr("%1 captions").arg(change.count);
    } else if (change.item == DocumentChange::Item::project) {
      what = text(change.text);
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
  rows.reserve(conversation_.turns().size());
  for (const Turn& turn : conversation_.turns()) rows.push_back(row(turn));
  model_.set_rows(std::move(rows));
}

// --- running ---

AgentController::AgentController(EditorSession* session, const ModelSettings* settings)
    : session_(session), settings_(settings), plan_(QSettings().value(kPlan).toBool()) {
  connect(session_, &EditorSession::documentChanged, this, &AgentController::refresh);
  connect(settings_, &ModelSettings::changed, this, &AgentController::availableChanged);
  clock_.setInterval(250);
  connect(&clock_, &QTimer::timeout, this, &AgentController::update_progress);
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
  const Turn* turn = conversation_.find(id);
  if (!turn || turn->state == Turn::State::running) return;
  start(turn->prompt, turn->plan, turn->revision,
        conversation_.is_open(*turn) ? id : turn->from_review);
}

bool AgentController::revise(const QString& feedback) {
  const std::string wish = feedback.trimmed().left(kMaxPrompt).toStdString();
  std::optional<Conversation::Revision> revision = conversation_.revise(wish);
  if (!revision || wish.empty()) return false;
  const int of = revision->of;
  return start(wish, true, std::move(revision), of);
}

bool AgentController::start(std::string prompt, bool plan,
                            std::optional<Conversation::Revision> revision, int from_review) {
  // A Normal run saves, and nothing may be saved while a proposal is shown.
  if (prompt.empty() || busy() || (!plan && session_->proposed())) return false;
  const Project& project = session_->project();
  if (revision) {
    const Turn* proposal = conversation_.find(revision->of);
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
  conversation_.begin({.prompt = std::move(prompt),
                       .plan = plan,
                       .revision = std::move(revision),
                       .from_review = from_review,
                       .base_version = project.version(),
                       .before = project.document()});

  PerceptionContext perception{.view_calls_left = kViewCalls};
  for (const MediaEntry& entry : project.media()) {
    perception.footage[entry.info.id] = {entry.info.original_filename,
                                         project.footage(entry.info.id), !settings_->find_faces()};
  }
  std::shared_ptr<AssetFrames> frames;
  if (settings_->agent_sees_images()) frames = std::make_shared<AssetFrames>(session_->files());

  started_.start();
  reported_ = {};  // no thread uses it now
  update_progress();

  // The thread works on copies. The destructor waits for it, so `this` outlives every call here.
  thread_ = std::thread([this, question, llm = std::move(llm), frames = std::move(frames),
                         perception = std::move(perception), document = project.document(),
                         context = session_->context(),
                         mode = plan ? AgentMode::propose : AgentMode::apply,
                         brief = project.brief()]() mutable {
    perception.frames = frames.get();
    const auto report = [this](const AgentProgress& progress) {
      const std::scoped_lock lock(reported_mutex_);
      reported_ = progress;
    };
    QString error;
    TokenUsage usage;
    try {
      AgentResult result =
          run_agent(question, document, std::move(context), *llm, perception,
                    {.mode = mode, .brief = brief, .stop = &stop_, .on_progress = report});
      QMetaObject::invokeMethod(
          this, [this, result = std::move(result)] { finish(result); }, Qt::QueuedConnection);
      return;
    } catch (const AgentFailed& failed) {
      error = explain(failed);
      usage = failed.so_far.usage;
    } catch (const std::exception& problem) {
      error =
          tr("The agent failed. Nothing was changed.\n%1").arg(QString::fromUtf8(problem.what()));
    }
    QMetaObject::invokeMethod(
        this, [this, error, usage] { fail(error, usage); }, Qt::QueuedConnection);
  });
  clock_.start();
  refresh();
  emit busyChanged();
  return true;
}

void AgentController::update_progress() {
  const int seconds = static_cast<int>(started_.elapsed() / 1000);
  AgentProgress progress;
  {
    const std::scoped_lock lock(reported_mutex_);
    progress = reported_;
  }
  if (seconds == elapsed_seconds_ && progress == progress_) return;
  elapsed_seconds_ = seconds;
  progress_ = std::move(progress);
  emit progressChanged();
}

void AgentController::end_run() {
  thread_.join();
  clock_.stop();
}

void AgentController::fail(const QString& error, const TokenUsage& usage) {
  end_run();
  conversation_.fail(error.toStdString(), usage);
  refresh();
  emit busyChanged();
}

void AgentController::finish(AgentResult result) {
  end_run();
  conversation_.finish(std::move(result));
  const Turn& turn = conversation_.turns().back();
  // If the project was edited meanwhile, the result stays as a proposal that is out of date.
  if (!turn.plan && Conversation::is_proposal(turn)) commit(turn);
  if (conversation_.opens_by_itself()) openReview(turn.id);
  refresh();
  emit busyChanged();
}

// --- reviewing ---

bool AgentController::commit(const Turn& turn) {
  if (turn.base_version != session_->project().version()) return false;
  if (!session_->apply_proposal(turn.result.operations, turn.result.document, turn.base_version)) {
    conversation_.broke(turn.id);
    return false;
  }
  const Project& project = session_->project();
  const HistoryEntry& entry = project.history().back();
  conversation_.saved(turn.id, {entry.seq, entry.at_ms, project.version()});
  return true;
}

bool AgentController::is_current(const Turn& turn) const {
  return conversation_.status(turn, session_->project()) == Conversation::Status::current;
}

void AgentController::openReview(int id) {
  const Turn* turn = conversation_.find(id);
  if (!turn || !Conversation::is_proposal(*turn)) return;
  showProposed(false);
  conversation_.open(id);
  refresh();
}

void AgentController::discard() {
  showProposed(false);
  conversation_.discard();
  refresh();
}

void AgentController::showProposed(bool proposed) {
  if (proposed == session_->proposed()) return;
  session_->playback()->pause();
  if (!proposed) {
    session_->show_proposal(std::nullopt);
    return;
  }
  const Turn* turn = conversation_.opened();
  if (turn && !editing() && is_current(*turn)) {
    session_->show_proposal(turn->result.document);
  }
}

void AgentController::apply() {
  const Turn* turn = conversation_.opened();
  if (!turn || !is_current(*turn) || conversation_.followed_up(*turn)) return;
  showProposed(false);
  if (commit(*turn)) conversation_.close_applied();
  refresh();
}

void AgentController::undo(int id) {
  const Turn* turn = conversation_.find(id);
  if (turn && conversation_.can_undo(*turn, session_->project())) session_->undo();
}

}  // namespace editor
