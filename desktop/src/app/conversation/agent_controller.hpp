// The conversation with the agent: runs, reviews of proposals, and undoing what it did
// (plan 13 §2.6).
#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QElapsedTimer>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "agent/agent_loop.hpp"
#include "agent/prompts/revise_prompt.hpp"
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
  QStringList operations;
  QVariantList changes;
  QVariantList issues;
  QString status;
  bool open = false;
  bool can_undo = false;
  bool followed_up = false;
  bool operator==(const TurnRow&) const = default;
};

/// Oldest first; one role, `turn`.
class TurnModel : public RowModel<TurnRow> {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("made by AgentController")
 public:
  using RowModel::RowModel;
  QVariant data(const QModelIndex& index, int role) const override;
  QHash<int, QByteArray> roleNames() const override;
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
  Q_PROPERTY(int elapsedSeconds READ elapsed_seconds NOTIFY elapsedChanged)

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
  bool editing() const { return busy() && !turns_.back().plan; }
  int elapsed_seconds() const { return elapsed_seconds_; }

 signals:
  void planChanged();
  void availableChanged();
  void busyChanged();
  void elapsedChanged();

 private:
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
  struct Turn {
    int id = 0;
    std::string prompt;  // or the feedback, for a revision
    bool plan = false;
    std::optional<Revision> revision;
    /// The review it was started from; 0 if none.
    int from_review = 0;
    enum class State { running, failed, done } state = State::running;
    QString error;
    std::int64_t base_version = 0;
    ProjectDocument before;
    AgentResult result;
    std::optional<Commit> commit;
    bool broken = false;
  };

  bool start(std::string prompt, bool plan, std::optional<Revision> revision, int from_review);
  void finish(AgentResult result);
  void fail(const QString& error);
  /// Saves a turn's result as one step of the history. False if it can't be.
  bool commit(Turn& turn);
  void end_run();
  Turn* find(int id);
  bool is_proposal(const Turn& turn) const;
  bool is_undone(const Turn& turn) const;
  QString status(const Turn& turn) const;
  TurnRow row(const Turn& turn) const;
  void refresh();

  EditorSession* session_;
  const ModelSettings* settings_;
  std::vector<Turn> turns_;
  TurnModel model_;
  int open_ = 0;
  /// The newest Plan request. Its proposal opens by itself, unless the user discarded it.
  int owner_ = 0;
  bool plan_ = false;
  QTimer clock_;
  QElapsedTimer started_;
  int elapsed_seconds_ = 0;
  StopFlag stop_ = false;
  std::thread thread_;
};

}  // namespace editor
