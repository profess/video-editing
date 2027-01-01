// The conversation with the agent: runs, reviews of proposals, and undoing what it did
// (plan 13 §2.6).
#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QElapsedTimer>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "app/conversation/conversation.hpp"
#include "app/editor/editor_session.hpp"
#include "app/editor/row_model.hpp"
#include "app/settings/model_settings.hpp"

namespace editor {

/// One request and what came of it, as the panel shows it.
class TurnRow {
  Q_GADGET
  QML_VALUE_TYPE(agentTurn)
  Q_PROPERTY(int id MEMBER id)
  Q_PROPERTY(QString prompt MEMBER prompt)
  Q_PROPERTY(bool plan MEMBER plan)
  Q_PROPERTY(bool revision MEMBER revision)
  /// "running", "failed" or "done".
  Q_PROPERTY(QString state MEMBER state)
  /// The agent's answer, or why it failed.
  Q_PROPERTY(QString reply MEMBER reply)
  Q_PROPERTY(qint64 tokens MEMBER tokens)
  /// What they were used for.
  Q_PROPERTY(QString tokenDetails MEMBER token_details)
  Q_PROPERTY(QStringList operations MEMBER operations)
  /// Of a proposal: `kind` ("Added") and `text` each.
  Q_PROPERTY(QVariantList changes MEMBER changes)
  /// Likely mistakes the agent left: `text` and `atMs` each.
  Q_PROPERTY(QVariantList issues MEMBER issues)
  /// "" (nothing to say), "undone", "applied", "current" (a proposal that can be applied),
  /// "outOfDate" or "broken" (a proposal that can't).
  Q_PROPERTY(QString status MEMBER status)
  Q_PROPERTY(bool open MEMBER open)
  Q_PROPERTY(bool canUndo MEMBER can_undo)
  /// A revision or a new run of this proposal is under way.
  Q_PROPERTY(bool followedUp MEMBER followed_up)

 public:
  int id = 0;
  QString prompt;
  bool plan = false;
  bool revision = false;
  QString state;
  QString reply;
  qint64 tokens = 0;
  QString token_details;
  QStringList operations;
  QVariantList changes;
  QVariantList issues;
  QString status;
  bool open = false;
  bool can_undo = false;
  bool followed_up = false;
  static const std::vector<Role<TurnRow>>& roles();
  bool operator==(const TurnRow&) const = default;
};

/// Oldest first; one role, `turn`.
class TurnModel : public RowModel<TurnRow> {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("made by AgentController")
 public:
  using RowModel::RowModel;
};

class AgentController : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("made by AppController")
  Q_PROPERTY(editor::TurnModel* turns READ turns CONSTANT)
  /// Plan mode: requests lead to proposals. Normal mode edits right away.
  Q_PROPERTY(bool plan READ plan WRITE set_plan NOTIFY planChanged)
  /// There is a key for the model.
  Q_PROPERTY(bool available READ available NOTIFY availableChanged)
  Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
  /// A Normal run is under way: edits made now make its result out of date.
  Q_PROPERTY(bool editing READ editing NOTIFY busyChanged)
  /// Of the run under way. Not part of its row, because they change several times a second and a
  /// changed row means comparing documents.
  Q_PROPERTY(int elapsedSeconds READ elapsed_seconds NOTIFY progressChanged)
  /// What it is working on. Empty until that is known.
  Q_PROPERTY(QString activity READ activity NOTIFY progressChanged)
  Q_PROPERTY(qint64 tokens READ tokens NOTIFY progressChanged)

 public:
  static constexpr int kMaxPrompt = 2000;

  /// Both must outlive it.
  AgentController(EditorSession* session, const ModelSettings* settings);
  /// Stops a run, and waits until it has ended.
  ~AgentController() override;

  /// In the current mode. Returns whether it was sent.
  Q_INVOKABLE bool send(const QString& prompt);
  Q_INVOKABLE void stop();
  /// The same request again: after a failure, or because the proposal is out of date.
  Q_INVOKABLE void again(int turn);

  // --- reviewing: at most one proposal is open ---
  Q_INVOKABLE void openReview(int turn);
  /// Closes the review; the proposal stays in the conversation.
  Q_INVOKABLE void discard();
  /// Shows the open proposal instead of the project, or the project again.
  Q_INVOKABLE void showProposed(bool proposed);
  Q_INVOKABLE void apply();
  Q_INVOKABLE bool revise(const QString& feedback);
  Q_INVOKABLE void undo(int turn);

  TurnModel* turns() { return &model_; }
  bool plan() const { return plan_; }
  void set_plan(bool plan);
  bool available() const { return settings_->has_key(); }
  bool busy() const { return thread_.joinable(); }
  bool editing() const { return busy() && !conversation_.turns().back().plan; }
  int elapsed_seconds() const { return elapsed_seconds_; }
  QString activity() const { return QString::fromStdString(progress_.activity); }
  qint64 tokens() const { return progress_.tokens; }

 signals:
  void planChanged();
  void availableChanged();
  void busyChanged();
  void progressChanged();

 private:
  using Turn = Conversation::Turn;

  bool start(std::string prompt, bool plan, std::optional<Conversation::Revision> revision,
             int from_review);
  void finish(AgentResult result);
  void fail(const QString& error, const TokenUsage& usage);
  /// Takes over how far the run is.
  void update_progress();
  /// Saves a turn's result as one step of the history. False if it can't be.
  bool commit(const Turn& turn);
  void end_run();
  bool is_current(const Turn& turn) const;
  TurnRow row(const Turn& turn) const;
  void refresh();

  EditorSession* session_;
  const ModelSettings* settings_;
  Conversation conversation_;
  TurnModel model_;
  bool plan_ = false;
  QTimer clock_;
  QElapsedTimer started_;
  int elapsed_seconds_ = 0;
  AgentProgress progress_;
  std::mutex reported_mutex_;
  AgentProgress reported_;  // by the run's thread
  StopFlag stop_ = false;
  std::thread thread_;
};

}  // namespace editor
