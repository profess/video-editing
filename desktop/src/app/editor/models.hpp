// The lists that the window shows: tracks with their clips and texts, media, and history.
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

/// A clip or text on the timeline.
struct ItemRow {
  QString id;
  bool is_text = false;
  qint64 start_ms = 0;
  qint64 duration_ms = 0;
  QString label;
  QString detail;
  int hue = 0;
  bool missing = false;
  /// Would be new if the drag ended here.
  bool ghost = false;
  bool operator==(const ItemRow&) const = default;
};

/// The clips or texts of one track.
class ItemModel : public RowModel<ItemRow> {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("made by TrackModel")
 public:
  using RowModel::RowModel;
  QVariant data(const QModelIndex& index, int role) const override;
  QHash<int, QByteArray> roleNames() const override;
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
  ItemModel* items = nullptr;
  bool operator==(const TrackRow&) const = default;
};

/// In the order they are shown: video and overlay tracks from top to bottom, then audio.
class TrackModel : public RowModel<TrackRow> {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("made by EditorSession")
 public:
  using RowModel::RowModel;
  QVariant data(const QModelIndex& index, int role) const override;
  QHash<int, QByteArray> roleNames() const override;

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
  bool silent = false;
  bool missing = false;
  /// Of the footage index: "", "busy", "ready", "waiting" or "failed".
  QString index_state;
  QString index_label;
  QString index_detail;
  bool operator==(const MediaRow&) const = default;
};

class MediaModel : public RowModel<MediaRow> {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("made by EditorSession")
 public:
  using RowModel::RowModel;
  QVariant data(const QModelIndex& index, int role) const override;
  QHash<int, QByteArray> roleNames() const override;

  /// `busy` is the asset whose index is being made, with a word for the layer.
  void show(const Project& project, const std::string& busy, const QString& layer);
};

struct HistoryRow {
  int id = 0;
  bool by_agent = false;
  QString text;
  QString time;
  bool undone = false;
  bool operator==(const HistoryRow&) const = default;
};

/// Newest first.
class HistoryModel : public RowModel<HistoryRow> {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("made by EditorSession")
 public:
  using RowModel::RowModel;
  QVariant data(const QModelIndex& index, int role) const override;
  QHash<int, QByteArray> roleNames() const override;

  void show(const Project& project);
};

/// The tracks in display order.
std::vector<const Track*> displayed_tracks(const ProjectDocument& document);

}  // namespace editor
