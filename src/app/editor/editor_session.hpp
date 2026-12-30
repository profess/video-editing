// The open project as the window sees it: the lists, the selection, the playhead, and every
// command (plan 13 §4.2).
#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QObject>
#include <QVariantMap>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "app/editor/media_library.hpp"
#include "app/editor/models.hpp"
#include "app/editor/playback.hpp"
#include "project/project.hpp"

namespace editor {

class EditorSession : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("made by AppController")
  Q_PROPERTY(QString title READ title CONSTANT)
  Q_PROPERTY(int canvasWidth READ canvas_width CONSTANT)
  Q_PROPERTY(int canvasHeight READ canvas_height CONSTANT)
  Q_PROPERTY(int fps READ fps CONSTANT)
  Q_PROPERTY(editor::TrackModel* tracks READ tracks CONSTANT)
  Q_PROPERTY(editor::MediaLibrary* library READ library CONSTANT)
  Q_PROPERTY(editor::Playback* playback READ playback CONSTANT)
  Q_PROPERTY(editor::HistoryModel* history READ history CONSTANT)
  Q_PROPERTY(QString selectedId READ selected_id NOTIFY selectionChanged)
  /// What the inspector shows about the selected clip or text; empty without one.
  Q_PROPERTY(QVariantMap selection READ selection NOTIFY selectionChanged)
  /// Every type of effect: `{type, label, settings}`, each setting with its limits and usual value.
  Q_PROPERTY(QVariantList effectKinds READ effect_kinds CONSTANT)
  Q_PROPERTY(qint64 durationMs READ duration NOTIFY documentChanged)
  Q_PROPERTY(bool canUndo READ can_undo NOTIFY documentChanged)
  Q_PROPERTY(bool canRedo READ can_redo NOTIFY documentChanged)
  /// The agent's proposal is shown instead of the project. Nothing can be edited then.
  Q_PROPERTY(bool proposed READ proposed NOTIFY proposedChanged)
  /// What the video is for. Sent to the agent with every request.
  Q_PROPERTY(QString brief READ brief NOTIFY briefChanged)

 public:
  explicit EditorSession(Project project, QObject* parent = nullptr);
  // --- editing ---
  Q_INVOKABLE void undo();
  Q_INVOKABLE void redo();
  Q_INVOKABLE void select(const QString& id);
  /// Splits the selected clip at the playhead, or else the topmost one there.
  Q_INVOKABLE void split();
  Q_INVOKABLE void deleteSelection(bool ripple);
  Q_INVOKABLE void addText();
  Q_INVOKABLE void addToTimeline(const QString& asset_id);
  Q_INVOKABLE void addTrack(const QString& kind);
  /// `changes` has params of `update_track`.
  Q_INVOKABLE void changeTrack(const QString& id, const QVariantMap& changes);
  Q_INVOKABLE void moveTrack(const QString& id, bool up);
  Q_INVOKABLE void deleteTrack(const QString& id);
  Q_INVOKABLE void toggleSolo(const QString& id);
  /// Moves the selected clip.
  Q_INVOKABLE void moveClip(qint64 start_ms);
  /// Trims the selected clip: `source_in_ms` or `source_out_ms`.
  Q_INVOKABLE void trimClip(const QString& edge, qint64 ms, bool ripple);
  /// Changes the selected clip. `changes` has params of `set_clip_properties`.
  Q_INVOKABLE void changeClip(const QVariantMap& changes);
  /// These are all effects of the selected clip then. Each is as `set_effects` takes it.
  Q_INVOKABLE void changeEffects(const QVariantList& effects);
  /// How the selected clip comes in; `type` as in `set_transition`.
  Q_INVOKABLE void changeTransition(const QString& type, qint64 ms);
  /// Gives a property of the selected clip or text a keyframe at the playhead.
  Q_INVOKABLE void setKeyframe(const QString& property, int value);
  Q_INVOKABLE void removeAnimation(const QString& property);
  /// Changes the selected text. `changes` has params of `update_text`.
  Q_INVOKABLE void changeText(const QVariantMap& changes);

  static constexpr int kMaxBrief = 1000;
  Q_INVOKABLE void setBrief(const QString& brief);

  // --- times as text ---
  Q_INVOKABLE QString formatTime(qint64 ms) const;
  Q_INVOKABLE QString formatShort(qint64 ms) const;
  /// On a whole frame. -1 if it is no time.
  Q_INVOKABLE qint64 parseTime(const QString& text) const;

  QString title() const { return QString::fromStdString(project_.name()); }
  int canvas_width() const;
  int canvas_height() const;
  int fps() const { return fps_of(project_.document()); }
  TrackModel* tracks() { return &tracks_; }
  MediaLibrary* library() { return &library_; }
  Playback* playback() { return &playback_; }
  HistoryModel* history() { return &history_; }
  QString selected_id() const { return QString::fromStdString(selected_); }
  QVariantMap selection() const;
  QVariantList effect_kinds() const;
  qint64 duration() const;
  bool can_undo() const { return project_.can_undo() && !proposed(); }
  bool can_redo() const { return project_.can_redo() && !proposed(); }
  bool proposed() const { return proposal_.has_value(); }
  QString brief() const { return QString::fromStdString(project_.brief()); }

  // --- for the other C++ classes ---

  const Project& project() const { return project_; }
  /// The project's document, or the agent's proposal while that is shown.
  const ProjectDocument& document() const { return proposal_ ? *proposal_ : project_.document(); }
  EditContext context() const;
  MediaFiles files() const { return files_of(project_.media()); }

  /// The only way to edit. Tells the user and returns null if the edit is refused.
  std::optional<std::vector<AppliedOperation>> edit(const std::vector<OperationRequest>& requests);
  /// Saves what the agent did. False if the project has changed since `base_version`, or it failed.
  bool apply_proposal(const std::vector<AppliedOperation>& operations,
                      const ProjectDocument& expected, std::int64_t base_version);
  /// Shows a proposal instead of the project, or the project again. Saves nothing.
  void show_proposal(std::optional<ProjectDocument> proposal);
  /// Shows on the timeline what a drag would do. Null when it is over.
  void show_drag(std::optional<ProjectDocument> preview);

 signals:
  void selectionChanged();
  void documentChanged();
  void proposedChanged();
  void briefChanged();
  /// For the user, for a few seconds.
  void message(const QString& text);

 private:
  const Clip* selected_clip() const;
  const TextItem* selected_text() const;
  /// Shows `document()` everywhere, after any change.
  void refresh();
  void refresh_lists();

  Project project_;
  std::optional<ProjectDocument> proposal_;
  std::optional<ProjectDocument> drag_;
  std::string selected_;
  std::set<std::string> solo_;
  TrackModel tracks_;
  HistoryModel history_;
  MediaLibrary library_;
  Playback playback_;
};

/// The clip or text with this id; null if there is none.
const Clip* find_clip_in(const ProjectDocument& document, const std::string& id);
const TextItem* find_text_in(const ProjectDocument& document, const std::string& id);

}  // namespace editor
