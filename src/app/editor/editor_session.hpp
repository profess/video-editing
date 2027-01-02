// The open project as the window sees it: the lists, the selection, the playhead, and every
// command (plan 13 §4.2).
#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QObject>
#include <QPointF>
#include <QUrl>
#include <QVariantMap>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "agent/tools/planned_edits.hpp"
#include "app/editor/media_library.hpp"
#include "app/editor/models.hpp"
#include "app/editor/playback.hpp"
#include "processing/needed_files.hpp"
#include "project/project.hpp"
#include "timeline/quick_edits.hpp"

namespace editor {

class EditorSession : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("made by AppController")
  Q_PROPERTY(QString title READ title CONSTANT)
  /// As it is shown: of the proposal, if there is one.
  Q_PROPERTY(int canvasWidth READ canvas_width NOTIFY documentChanged)
  Q_PROPERTY(int canvasHeight READ canvas_height NOTIFY documentChanged)
  Q_PROPERTY(int fps READ fps CONSTANT)
  Q_PROPERTY(editor::TrackModel* tracks READ tracks CONSTANT)
  Q_PROPERTY(editor::MediaLibrary* library READ library CONSTANT)
  Q_PROPERTY(editor::Playback* playback READ playback CONSTANT)
  Q_PROPERTY(editor::HistoryModel* history READ history CONSTANT)
  /// The one selected last, or empty.
  Q_PROPERTY(QString selectedId READ selected_id NOTIFY selectionChanged)
  /// All that are selected, the last one at the end.
  Q_PROPERTY(QStringList selectedIds READ selected_ids NOTIFY selectedIdsChanged)
  /// What the inspector shows about the one selected last; empty without one. `clips`, `texts`
  /// and `shapes` say how many are selected, and `animated` has the properties animated on any of
  /// them.
  Q_PROPERTY(QVariantMap selection READ selection NOTIFY selectionChanged)
  /// Whether captions can be made: `{possible, why, exist, tracks: [{value, label}], look, words}`,
  /// with what is usual for this project.
  Q_PROPERTY(QVariantMap captions READ captions NOTIFY captionsChanged)
  /// Every type of effect: `{type, label, settings}`, each setting with its limits and usual value.
  Q_PROPERTY(QVariantList effectKinds READ effect_kinds CONSTANT)
  /// The same for the effects of the sound.
  Q_PROPERTY(QVariantList soundEffectKinds READ sound_effect_kinds CONSTANT)
  /// Every type of transition: `{type, label, group, angles, hasColor, easing}`; `easing` is empty
  /// if it has no curve.
  Q_PROPERTY(QVariantList transitionKinds READ transition_kinds CONSTANT)
  Q_PROPERTY(qint64 durationMs READ duration NOTIFY documentChanged)
  Q_PROPERTY(bool canUndo READ can_undo NOTIFY documentChanged)
  Q_PROPERTY(bool canRedo READ can_redo NOTIFY documentChanged)
  /// Which commands are possible now: `paste`, `pasteProperties`, `rippleDelete`, `trim`, `extend`,
  /// `splitAll`, `roll`, `join`, `duplicate`, `clip` (one that has the selection).
  Q_PROPERTY(QVariantMap can READ can NOTIFY canChanged)
  /// Whose mask the preview shows: the effect at this place of the clip selected last, or -1 for
  /// the clip's own.
  Q_PROPERTY(int shownMask MEMBER shown_mask_ NOTIFY shownMaskChanged)
  /// The agent's proposal is shown instead of the project. Nothing can be edited then.
  Q_PROPERTY(bool proposed READ proposed NOTIFY proposedChanged)
  /// Whether this Mac can make pictures in between for slow motion.
  Q_PROPERTY(bool canSmoothMotion READ can_smooth_motion CONSTANT)
  /// What the video is for. Sent to the agent with every request.
  Q_PROPERTY(QString brief READ brief NOTIFY briefChanged)

 public:
  explicit EditorSession(Project project, QObject* parent = nullptr);
  // --- editing ---
  Q_INVOKABLE void undo();
  Q_INVOKABLE void redo();
  Q_INVOKABLE void select(const QString& id);
  /// Adds it to the selection, or takes it out.
  Q_INVOKABLE void toggleSelected(const QString& id);
  /// Selects everything on its track between the one selected last and this one.
  Q_INVOKABLE void selectTo(const QString& id);
  Q_INVOKABLE void selectAll(const QStringList& ids);
  /// Splits the selected clip or text at the playhead (a shape can't be split), or else the topmost
  /// clip there.
  Q_INVOKABLE void split();
  /// Closing the gaps is only possible if all are on one track.
  Q_INVOKABLE void deleteSelection(bool ripple);
  /// Remembers which items to paste. They are copied as they are when they are pasted.
  Q_INVOKABLE void copy();
  /// At the playhead.
  Q_INVOKABLE void paste();
  Q_INVOKABLE void pasteProperties();
  /// Right after the selection.
  Q_INVOKABLE void duplicate();
  /// Cuts off what lies before (`start`) or after the playhead.
  Q_INVOKABLE void trimToPlayhead(bool start);
  Q_INVOKABLE void extendToPlayhead();
  Q_INVOKABLE void splitAllTracks();
  Q_INVOKABLE void rollToPlayhead();
  Q_INVOKABLE void slip(int frames);
  Q_INVOKABLE void slide(int frames);
  Q_INVOKABLE void replaceClip(const QString& asset_id);
  /// Clips, or texts, with what comes right before them.
  Q_INVOKABLE void joinItems();
  Q_INVOKABLE void closeGaps();
  /// Switches all selected clips off, or on if the last one is off.
  Q_INVOKABLE void toggleDisabled();
  Q_INVOKABLE void addText();
  /// One of the five shapes at the playhead, or for the whole project "background" or "bars", those
  /// of cinema.
  Q_INVOKABLE void addShape(const QString& kind);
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
  /// Changes the selected clips on the kind of track of the last one. `changes` has params of
  /// `set_clip_properties`.
  Q_INVOKABLE void changeClip(const QVariantMap& changes);
  /// Changes how time runs in the clip selected last. `params` has those of `retime_clip`.
  Q_INVOKABLE void retime(const QVariantMap& params);
  /// Effects of the same clips. The params are those of `set_effects`.
  Q_INVOKABLE void changeEffects(const QVariantList& effects,
                                 const QString& mode = QStringLiteral("replace"));
  /// The same for the effects of their sound, for those that have some: `set_sound_effects`.
  Q_INVOKABLE void changeSoundEffects(const QVariantList& effects,
                                      const QString& mode = QStringLiteral("replace"));
  /// Cuts out the same clips, or limits one of their effects: the one at `effect` in the list of
  /// the clip selected last, or -1 for the clips themselves. `changes` has fields of `mask` in
  /// `selection`; the others stay, or are as usual for a new mask.
  Q_INVOKABLE void changeMask(const QVariantMap& changes, int effect = -1);
  Q_INVOKABLE void removeMask(int effect = -1);
  /// Between percent of the clip's own picture and canvas pixels, at the playhead.
  Q_INVOKABLE QPointF toPicture(const QString& clip_id, const QPointF& canvas) const;
  Q_INVOKABLE QPointF fromPicture(const QString& clip_id, const QPointF& percent) const;
  /// How the files of the same clips are improved. `changes` has params of `set_processing`.
  Q_INVOKABLE void changeProcessing(const QVariantMap& changes);
  /// How the same clips come in, but for those without one before them. The params are
  /// those of `set_transition`; what is left out gets its usual value.
  Q_INVOKABLE void changeTransition(const QVariantMap& transition);
  /// Gives a property of the selected item a keyframe at the playhead.
  /// `property` is a name from `selection.animated`: one of `AnimatedProperty`, or
  /// "effect_amount:2" for the amount of the clip's third effect.
  Q_INVOKABLE void setKeyframe(const QString& property, int value);
  Q_INVOKABLE void removeAnimation(const QString& property);
  /// Changes the selected text. `changes` has params of `update_text`; `style` can have all fields
  /// of `set_text_style`, and goes to all selected texts.
  Q_INVOKABLE void changeText(const QVariantMap& changes);
  /// Changes the selected shape. `changes` has params of `update_shape`; `style` goes to all
  /// selected shapes.
  Q_INVOKABLE void changeShape(const QVariantMap& changes);
  /// Gives the whole track of the selected text its look.
  Q_INVOKABLE void styleTrackLikeThis();
  /// Replaces the captions by new ones of what is said on a track.
  Q_INVOKABLE void makeCaptions(const QString& track, int words, const QString& look);
  /// Replaces the captions by those of an SRT or VTT file.
  Q_INVOKABLE void addCaptionsFrom(const QUrl& file);
  /// Whether the limits allow this size, and it is another one.
  Q_INVOKABLE bool canResize(int width, int height) const;
  /// Another size for the whole project. With `fill` pictures are enlarged until they cover it.
  Q_INVOKABLE void resize(int width, int height, bool fill = true);
  /// Makes the selected clips equally loud, or without one all clips of the main track with speech.
  Q_INVOKABLE void matchLoudness();
  /// How loud the whole video is about: `{known, lufs, why}`.
  Q_INVOKABLE QVariantMap loudness() const;
  /// Brings the whole video to this loudness, in LUFS.
  Q_INVOKABLE void setLoudness(int target);

  /// Blurs the faces in the selected clips, or without one in all clips of the main track.
  Q_INVOKABLE void blurFaces();
  /// Takes the blur off the faces in the selected clips.
  Q_INVOKABLE void showFaces();
  /// Keeps the largest face of each shot in the picture, in the selected clips.
  Q_INVOKABLE void followFace();
  /// Whether the user has switched off looking for faces; then the commands above say so.
  void set_faces_off(bool off);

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
  QString selected_id() const { return QString::fromStdString(last_selected()); }
  QStringList selected_ids() const;
  QVariantMap can() const { return can_; }
  QVariantMap captions() const { return captions_; }
  QVariantMap selection() const;
  QVariantList effect_kinds() const;
  QVariantList sound_effect_kinds() const;
  QVariantList transition_kinds() const;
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

  bool can_smooth_motion() const { return project_.can_smooth_motion(); }
  /// For tests: as on another Mac.
  void set_can_smooth_motion(bool can) { project_.set_can_smooth_motion(can); }
  /// The files to be made for a version of this project.
  std::vector<NeededFile> needed_files(const ProjectDocument& document) const;
  /// Shows files made from originals in their place: `find` says which of them are there. Null:
  /// never.
  void use_made(std::function<MadeByClip(const std::vector<NeededFile>&)> find);
  /// Looks again which of them are there.
  void show_made();

  /// The only way to edit. Tells the user and returns null if the edit is refused.
  std::optional<std::vector<AppliedOperation>> edit(const std::vector<OperationRequest>& requests);
  /// Saves what the agent did. False if the project has changed since `base_version`, or it failed.
  bool apply_proposal(const std::vector<AppliedOperation>& operations,
                      const ProjectDocument& expected, std::int64_t base_version);
  /// Shows a proposal instead of the project, or the project again. Saves nothing.
  void show_proposal(std::optional<ProjectDocument> proposal);
  /// Shows on the timeline what a drag would do. Null when it is over.
  void show_drag(std::optional<ProjectDocument> preview);
  /// Selects the first new item of an edit. Others can be the rest of a clip that was cut.
  void select_first(const std::vector<AppliedOperation>& operations);
  /// How loud a clip's file is in `count` equal parts of the timeline from `from_ms` to `to_ms`,
  /// from 0 to 1. Empty if it isn't known. Also follows a drag.
  std::vector<float> levels_of(const std::string& clip_id, Ms from_ms, Ms to_ms, int count) const;

 signals:
  void selectionChanged();
  void selectedIdsChanged();
  void canChanged();
  void shownMaskChanged();
  void captionsChanged();
  void documentChanged();
  void proposedChanged();
  void briefChanged();
  /// For the user, for a few seconds.
  void message(const QString& text);

 private:
  std::string last_selected() const { return selected_.empty() ? std::string() : selected_.back(); }
  void set_selected(std::vector<std::string> ids);
  std::optional<PlacedItem> last_item() const { return find_item(document(), last_selected()); }
  std::vector<PlacedItem> selected_items() const { return find_items(document(), selected_); }
  /// The selected clips on tracks of the kind of the last one's.
  std::vector<PlacedItem> alike() const;
  /// What joining works on: `alike`, or all selected if the last one is a text.
  std::vector<PlacedItem> to_join() const;
  /// The first copied one that is still there.
  std::optional<PlacedItem> copied() const;
  const Clip* selected_clip() const;
  /// Params of `set_mask` for the same clips, without what changes.
  rfl::Generic::Object mask_params(int effect) const;
  const TextItem* selected_text() const;
  const ShapeItem* selected_shape() const;
  Ms playhead_frame() const;
  /// What is known about the sound and picture of every file.
  FootageIndexes footage() const;
  /// Applies what was worked out, and tells the user what couldn't be done.
  void apply_planned(const std::function<PlannedEdit(const FootageIndexes&)>& plan,
                     const QString& nothing = {});
  /// The selected clips, or without one all of the main track. Empty if there is no picture.
  std::vector<std::string> clips_with_picture() const;
  /// Edits unless there is nothing to do.
  void run(const Requests& requests);
  void copy_to(const std::vector<std::string>& ids, Ms to);
  void update_can();
  void update_captions();
  /// Shows `document()` everywhere, after any change.
  void refresh();
  void refresh_lists();

  std::function<MadeByClip(const std::vector<NeededFile>&)> made_;
  Project project_;
  std::optional<ProjectDocument> proposal_;
  std::optional<ProjectDocument> drag_;
  std::vector<std::string> selected_;
  std::vector<std::string> clipboard_;
  QVariantMap can_;
  QVariantMap captions_;
  std::set<std::string> solo_;
  int shown_mask_ = -1;
  bool faces_off_ = false;
  TrackModel tracks_;
  HistoryModel history_;
  MediaLibrary library_;
  Playback playback_;
};

/// The item with this id; null if there is none.
const Clip* find_clip_in(const ProjectDocument& document, const std::string& id);
const TextItem* find_text_in(const ProjectDocument& document, const std::string& id);
const ShapeItem* find_shape_in(const ProjectDocument& document, const std::string& id);

}  // namespace editor
