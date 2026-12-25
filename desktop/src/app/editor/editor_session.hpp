// The open project as the window sees it: the lists, the selection, the playhead, and every
// command (plan 13 §4.2).
#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "app/editor/media_importer.hpp"
#include "app/editor/models.hpp"
#include "engine/preview.hpp"
#include "engine/preview_item.hpp"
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
  Q_PROPERTY(editor::MediaModel* media READ media CONSTANT)
  Q_PROPERTY(editor::HistoryModel* history READ history CONSTANT)
  Q_PROPERTY(QString selectedId READ selected_id NOTIFY selectionChanged)
  /// What the inspector shows about the selected clip or text; empty without one.
  Q_PROPERTY(QVariantMap selection READ selection NOTIFY selectionChanged)
  Q_PROPERTY(qint64 playheadMs READ playhead_ms NOTIFY playheadChanged)
  Q_PROPERTY(qint64 durationMs READ duration NOTIFY documentChanged)
  Q_PROPERTY(bool playing READ playing NOTIFY playingChanged)
  Q_PROPERTY(bool canUndo READ can_undo NOTIFY documentChanged)
  Q_PROPERTY(bool canRedo READ can_redo NOTIFY documentChanged)
  /// The agent's proposal is shown instead of the project. Nothing can be edited then.
  Q_PROPERTY(bool proposed READ proposed NOTIFY proposedChanged)
  Q_PROPERTY(bool importing READ importing NOTIFY importingChanged)
  /// What is wrong with the picture, or empty.
  /// What the video is for. Sent to the agent with every request.
  Q_PROPERTY(QString brief READ brief NOTIFY briefChanged)
  Q_PROPERTY(QString previewNote READ preview_note NOTIFY previewNoteChanged)

 public:
  explicit EditorSession(Project project, QObject* parent = nullptr);
  ~EditorSession() override;

  /// The item that draws the preview.
  Q_INVOKABLE void setView(editor::PreviewItem* view);

  // --- playing ---
  Q_INVOKABLE void seek(qint64 ms);
  /// Moves by whole frames; pauses.
  Q_INVOKABLE void step(int frames);
  Q_INVOKABLE void togglePlaying();
  Q_INVOKABLE void pause();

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
  /// Changes the selected text. `changes` has params of `update_text`.
  Q_INVOKABLE void changeText(const QVariantMap& changes);

  static constexpr int kMaxBrief = 1000;
  Q_INVOKABLE void setBrief(const QString& brief);

  // --- media ---
  Q_INVOKABLE void addFiles(const QList<QUrl>& files);
  Q_INVOKABLE void locate(const QString& asset_id, const QUrl& file);
  /// Looks whether files have gone or come back.
  Q_INVOKABLE void checkMedia();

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
  MediaModel* media() { return &media_; }
  HistoryModel* history() { return &history_; }
  QString selected_id() const { return QString::fromStdString(selected_); }
  QVariantMap selection() const;
  qint64 playhead_ms() const { return playhead_; }
  qint64 duration() const;
  bool playing() const { return preview_->playing(); }
  bool can_undo() const { return project_.can_undo() && !proposed(); }
  bool can_redo() const { return project_.can_redo() && !proposed(); }
  bool proposed() const { return proposal_.has_value(); }
  bool importing() const { return importer_.busy(); }
  QString brief() const { return QString::fromStdString(project_.brief()); }
  QString preview_note() const { return note_; }

  // --- for the other C++ classes ---

  const Project& project() const { return project_; }
  /// The project's document, or the agent's proposal while that is shown.
  const ProjectDocument& document() const { return proposal_ ? *proposal_ : project_.document(); }
  EditContext context() const;
  MediaFiles files() const;

  /// The only way to edit. Tells the user and returns null if the edit is refused.
  std::optional<std::vector<AppliedOperation>> edit(const std::vector<OperationRequest>& requests);
  /// Saves what the agent did. False if the project has changed since `base_version`, or it failed.
  bool apply_proposal(const std::vector<AppliedOperation>& operations,
                      const ProjectDocument& expected, std::int64_t base_version);
  /// Shows a proposal instead of the project, or the project again. Saves nothing.
  void show_proposal(std::optional<ProjectDocument> proposal);
  /// Shows on the timeline what a drag would do. Null when it is over.
  void show_drag(std::optional<ProjectDocument> preview);

  void put_footage(const std::string& asset_id, FootageLayers layers);
  /// Which file is being indexed, and what to call the step; empty if none.
  void show_indexing(const std::string& asset_id, const QString& step);

 signals:
  void selectionChanged();
  void playheadChanged();
  void playingChanged();
  void documentChanged();
  void proposedChanged();
  void importingChanged();
  void previewNoteChanged();
  void briefChanged();
  /// For the user, for a few seconds.
  void message(const QString& text);
  void mediaAdded(const QString& asset_id);

 private:
  const Clip* selected_clip() const;
  const TextItem* selected_text() const;
  /// Shows `document()` everywhere, after any change.
  void refresh();
  void refresh_lists();
  void refresh_preview();
  void set_playhead(Ms at);
  void update_note();
  void tick();
  void report(const std::exception& error);

  Project project_;
  std::optional<ProjectDocument> proposal_;
  std::optional<ProjectDocument> drag_;
  std::string selected_;
  std::set<std::string> solo_;
  Ms playhead_ = 0;
  QString note_;
  std::string indexing_;
  QString indexing_step_;

  TrackModel tracks_;
  MediaModel media_;
  HistoryModel history_;
  MediaImporter importer_;
  QTimer timer_;
  QPointer<PreviewItem> view_;
  std::shared_ptr<Preview> preview_;  // shared with the view
};

/// The clip or text with this id; null if there is none.
const Clip* find_clip_in(const ProjectDocument& document, const std::string& id);
const TextItem* find_text_in(const ProjectDocument& document, const std::string& id);

}  // namespace editor
