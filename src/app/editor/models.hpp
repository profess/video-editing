// The lists that the window shows: tracks with their items, media, and history.
#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QString>
#include <map>
#include <memory>
#include <set>
#include <string>

#include "app/editor/row_model.hpp"
#include "project/project.hpp"

namespace editor {

/// A clip, text or shape on the timeline.
struct ItemRow {
  QString id;
  QString kind;  // "clip", "text" or "shape"
  qint64 start_ms = 0;
  qint64 duration_ms = 0;
  QString label;
  QString detail;
  int hue = 0;
  bool missing = false;
  /// Switched off.
  bool disabled = false;
  /// Its file has sound.
  bool has_sound = false;
  /// Its sound isn't heard: muted, switched off or at another speed.
  bool silent = false;
  /// The icon for a clip that runs backwards ("rewind") or whose speed changes ("activity").
  QString time_sign = {};
  /// Would be new if the drag ended here.
  bool ghost = false;
  /// How long the transition from the clip before it plays, or 0.
  qint64 transition_ms = 0;
  /// It has blurred faces, but shows a part of its file in which nobody has looked for them.
  bool unsearched = false;
  /// Where it has keyframes, in ms from its start.
  QVariantList keyframes;
  static const std::vector<Role<ItemRow>>& roles();
  bool operator==(const ItemRow&) const = default;
};

/// The items of one track, from back to front.
class ItemModel : public RowModel<ItemRow> {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("made by TrackModel")
 public:
  using RowModel::RowModel;
};

struct TrackRow {
  QString id;
  QString name;
  QString kind;  // "video", "audio" or "overlay"
  bool locked = false;
  bool sync_lock = false;
  bool hidden = false;
  bool muted = false;
  bool solo = false;
  bool is_main = false;
  bool can_delete = false;
  bool can_move_up = false;
  bool can_move_down = false;
  bool empty = false;
  int volume_percent = 100;
  int pan_percent = 0;
  int duck_percent = 0;
  ItemModel* items = nullptr;
  static const std::vector<Role<TrackRow>>& roles();
  bool operator==(const TrackRow&) const = default;
};

/// In the order they are shown: video and overlay tracks from top to bottom, then audio.
class TrackModel : public RowModel<TrackRow> {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("made by EditorSession")
 public:
  using RowModel::RowModel;

  void show(const ProjectDocument& document, const std::vector<MediaEntry>& media,
            const std::set<std::string>& solo);

 private:
  std::map<std::string, std::unique_ptr<ItemModel>> items_;
};

struct MediaRow {
  QString id;
  QString name;
  QString detail;
  bool has_video = false;
  bool is_still = false;
  bool silent = false;
  bool missing = false;
  /// Of the footage index: "", "busy", "ready", "waiting" or "failed".
  QString index_state;
  QString index_label;
  QString index_detail;
  /// What the speech recognizer just heard, while it works on this file.
  QString heard;
  static const std::vector<Role<MediaRow>>& roles();
  bool operator==(const MediaRow&) const = default;
};

class MediaModel : public RowModel<MediaRow> {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("made by EditorSession")
 public:
  using RowModel::RowModel;

  /// The asset whose index is being made, if any.
  struct Indexing {
    std::string asset_id;
    QString steps;
    QString heard;
    /// The user doesn't want faces to be looked for, so nobody waits for them.
    bool faces_off = false;
  };
  void show(const Project& project, const Indexing& indexing);
};

struct HistoryRow {
  int id = 0;
  bool by_agent = false;
  QString text;
  QString time;
  bool undone = false;
  static const std::vector<Role<HistoryRow>>& roles();
  bool operator==(const HistoryRow&) const = default;
};

/// Newest first.
class HistoryModel : public RowModel<HistoryRow> {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("made by EditorSession")
 public:
  using RowModel::RowModel;

  void show(const Project& project);
};

}  // namespace editor
