#include "app/editor/models.hpp"

#include <QDateTime>
#include <QLocale>
#include <QStringList>
#include <array>
#include <cmath>
#include <cstdlib>

#include "operations/describe.hpp"
#include "operations/support/params.hpp"
#include "timeline/drag.hpp"

namespace editor {
namespace {

QString text(const std::string& value) { return QString::fromStdString(value); }

/// The same colours as in the web app.
int hue_of(const std::string& asset_id) {
  constexpr std::array kHues = {210, 150, 30, 280, 340, 90, 190, 0};
  std::int32_t hash = 0;
  for (const char c : asset_id) {
    hash = static_cast<std::int32_t>(static_cast<std::uint32_t>(hash) * 31U +
                                     static_cast<unsigned char>(c));
  }
  return kHues[static_cast<std::size_t>(std::abs(static_cast<std::int64_t>(hash))) % kHues.size()];
}

bool is_preview(const std::string& id) { return id.starts_with(kPreviewId); }

bool hidden(const Track& track) {
  return track.visit([](const auto& t) {
    if constexpr (requires { t.hidden; }) return raw(t.hidden);
    return false;
  });
}

bool muted(const Track& track) {
  return track.visit([](const auto& t) {
    if constexpr (requires { t.muted; }) return raw(t.muted);
    return false;
  });
}

std::vector<ItemRow> item_rows(const Track& track, const std::vector<MediaEntry>& media) {
  std::vector<ItemRow> rows;
  if (const std::vector<Clip>* clips = clips_of(track)) {
    for (const Clip& clip : *clips) {
      const auto entry =
          std::ranges::find(media, clip.asset_id, [](const MediaEntry& m) { return m.info.id; });
      rows.push_back(
          {.id = text(clip.id),
           .start_ms = clip.timeline_start_ms,
           .duration_ms = duration_ms(clip),
           .label =
               entry == media.end() ? QStringLiteral("clip") : text(entry->info.original_filename),
           .detail = text(format_short(clip.source_in_ms) + "–" + format_short(clip.source_out_ms)),
           .hue = hue_of(clip.asset_id),
           .missing = entry != media.end() && entry->missing,
           .ghost = is_preview(clip.id)});
    }
  } else {
    for (const TextItem& item : *items_of(track)) {
      rows.push_back({.id = text(item.id),
                      .is_text = true,
                      .start_ms = item.timeline_start_ms,
                      .duration_ms = item.duration_ms,
                      .label = text("“" + item.text + "”")});
    }
  }
  return rows;
}

/// The badge of a file whose index is not being made at the moment.
void describe_index(const FootageLayers& layers, MediaRow& row) {
  QStringList details;
  bool failed = false;
  bool waiting = false;
  bool some = false;
  const auto add = [&](const char* name, const auto& layer) {
    const char* state = "waiting";
    if (layer.status == LayerStatus::ready) state = "ready";
    if (layer.status == LayerStatus::failed) state = "failed";
    if (layer.status == LayerStatus::skipped) state = "skipped";
    QString line = QStringLiteral("%1: %2").arg(QLatin1String(name), QLatin1String(state));
    if (layer.error) line += QStringLiteral(" (%1)").arg(text(*layer.error));
    details << line;
    failed |= layer.status == LayerStatus::failed;
    waiting |= layer.is_pending();
    some |= layer.status == LayerStatus::ready;
  };
  add("Silences", layers.silences);
  add("Transcript", layers.transcript);
  add("Shots", layers.shots);
  add("Captions", layers.captions);
  row.index_detail = details.join(u'\n');
  row.index_state = failed    ? QStringLiteral("failed")
                    : waiting ? QStringLiteral("waiting")
                              : QStringLiteral("ready");
  row.index_label = failed ? QStringLiteral("Index incomplete")
                    : waiting
                        ? (some ? QStringLiteral("Partly indexed") : QStringLiteral("Not indexed"))
                        : QStringLiteral("Indexed");
}

}  // namespace

std::vector<const Track*> displayed_tracks(const ProjectDocument& document) {
  std::vector<const Track*> tracks;
  for (auto track = document.tracks.rbegin(); track != document.tracks.rend(); ++track) {
    if (!is_audio(*track)) tracks.push_back(&*track);
  }
  for (const Track& track : document.tracks) {
    if (is_audio(track)) tracks.push_back(&track);
  }
  // A track that only the drag in progress would add: rows must not jump under the pointer.
  std::erase_if(tracks, [](const Track* track) { return is_preview(track_id(*track)); });
  return tracks;
}

// --- clips and texts ---

namespace item_role {
enum { id = Qt::UserRole, is_text, start, duration, label, detail, hue, missing, ghost };
}

QHash<int, QByteArray> ItemModel::roleNames() const {
  return {{item_role::id, "itemId"},     {item_role::is_text, "isText"},
          {item_role::start, "startMs"}, {item_role::duration, "durationMs"},
          {item_role::label, "label"},   {item_role::detail, "detail"},
          {item_role::hue, "hue"},       {item_role::missing, "missing"},
          {item_role::ghost, "ghost"}};
}

QVariant ItemModel::data(const QModelIndex& index, int role) const {
  const ItemRow* row = row_at(index);
  if (!row) return {};
  switch (role) {
    case item_role::id:
      return row->id;
    case item_role::is_text:
      return row->is_text;
    case item_role::start:
      return row->start_ms;
    case item_role::duration:
      return row->duration_ms;
    case item_role::label:
      return row->label;
    case item_role::detail:
      return row->detail;
    case item_role::hue:
      return row->hue;
    case item_role::missing:
      return row->missing;
    case item_role::ghost:
      return row->ghost;
    default:
      return {};
  }
}

// --- tracks ---

namespace track_role {
enum {
  id = Qt::UserRole,
  name,
  kind,
  locked,
  sync_lock,
  hidden,
  muted,
  solo,
  is_main,
  can_delete,
  can_move_up,
  can_move_down,
  empty,
  items
};
}

QHash<int, QByteArray> TrackModel::roleNames() const {
  return {{track_role::id, "trackId"},
          {track_role::name, "name"},
          {track_role::kind, "kind"},
          {track_role::locked, "locked"},
          {track_role::sync_lock, "syncLock"},
          {track_role::hidden, "hidden"},
          {track_role::muted, "muted"},
          {track_role::solo, "solo"},
          {track_role::is_main, "isMain"},
          {track_role::can_delete, "canDelete"},
          {track_role::can_move_up, "canMoveUp"},
          {track_role::can_move_down, "canMoveDown"},
          {track_role::empty, "empty"},
          {track_role::items, "items"}};
}

QVariant TrackModel::data(const QModelIndex& index, int role) const {
  const TrackRow* row = row_at(index);
  if (!row) return {};
  switch (role) {
    case track_role::id:
      return row->id;
    case track_role::name:
      return row->name;
    case track_role::kind:
      return row->kind;
    case track_role::locked:
      return row->locked;
    case track_role::sync_lock:
      return row->sync_lock;
    case track_role::hidden:
      return row->hidden;
    case track_role::muted:
      return row->muted;
    case track_role::solo:
      return row->solo;
    case track_role::is_main:
      return row->is_main;
    case track_role::can_delete:
      return row->can_delete;
    case track_role::can_move_up:
      return row->can_move_up;
    case track_role::can_move_down:
      return row->can_move_down;
    case track_role::empty:
      return row->empty;
    case track_role::items:
      return QVariant::fromValue(row->items);
    default:
      return {};
  }
}

void TrackModel::show(const ProjectDocument& document, const std::vector<MediaEntry>& media,
                      const std::set<std::string>& solo) {
  const std::vector<const Track*> tracks = displayed_tracks(document);
  const auto video_tracks = std::ranges::count_if(document.tracks, is_video);
  const std::string& main = track_id(main_track(document));
  std::vector<TrackRow> rows;
  std::set<std::string> present;
  for (std::size_t i = 0; i < tracks.size(); ++i) {
    const Track& track = *tracks[i];
    const std::string& id = track_id(track);
    present.insert(id);
    auto& items = items_[id];
    if (!items) items = std::make_unique<ItemModel>();
    std::vector<ItemRow> contents = item_rows(track, media);
    const bool empty = contents.empty();
    items->set_rows(std::move(contents));
    // Audio tracks stay below the others.
    const auto same_group = [&](std::size_t other) {
      return other < tracks.size() && is_audio(*tracks[other]) == is_audio(track);
    };
    const bool is_main = id == main;
    rows.push_back({.id = text(id),
                    .name = text(track_name(track)),
                    .kind = text(track_kind(track)),
                    .locked = is_locked(track),
                    .sync_lock = is_sync_locked(track),
                    .hidden = hidden(track),
                    .muted = muted(track),
                    .solo = solo.contains(id),
                    .is_main = is_main,
                    .can_delete = !is_locked(track) && (!is_main || video_tracks > 1),
                    .can_move_up = i > 0 && same_group(i - 1),
                    .can_move_down = same_group(i + 1),
                    .empty = empty,
                    .items = items.get()});
  }
  set_rows(std::move(rows));
  std::erase_if(items_, [&](const auto& entry) { return !present.contains(entry.first); });
}

// --- media ---

namespace media_role {
enum {
  id = Qt::UserRole,
  name,
  detail,
  has_video,
  silent,
  missing,
  index_state,
  index_label,
  index_detail
};
}

QHash<int, QByteArray> MediaModel::roleNames() const {
  return {{media_role::id, "assetId"},
          {media_role::name, "name"},
          {media_role::detail, "detail"},
          {media_role::has_video, "hasVideo"},
          {media_role::silent, "silent"},
          {media_role::missing, "missing"},
          {media_role::index_state, "indexState"},
          {media_role::index_label, "indexLabel"},
          {media_role::index_detail, "indexDetail"}};
}

QVariant MediaModel::data(const QModelIndex& index, int role) const {
  const MediaRow* row = row_at(index);
  if (!row) return {};
  switch (role) {
    case media_role::id:
      return row->id;
    case media_role::name:
      return row->name;
    case media_role::detail:
      return row->detail;
    case media_role::has_video:
      return row->has_video;
    case media_role::silent:
      return row->silent;
    case media_role::missing:
      return row->missing;
    case media_role::index_state:
      return row->index_state;
    case media_role::index_label:
      return row->index_label;
    case media_role::index_detail:
      return row->index_detail;
    default:
      return {};
  }
}

void MediaModel::show(const Project& project, const std::string& busy, const QString& layer) {
  std::vector<MediaRow> rows;
  for (const MediaEntry& entry : project.media()) {
    const AssetInfo& info = entry.info;
    QString detail = text(format_short(info.duration_ms));
    if (info.has_video) {
      detail += QStringLiteral(" · %1×%2 · %3 fps")
                    .arg(info.width)
                    .arg(info.height)
                    .arg(std::lround(static_cast<double>(info.fps_num) / info.fps_den));
    } else {
      detail += QStringLiteral(" · audio only");
    }
    MediaRow row{.id = text(info.id),
                 .name = text(info.original_filename),
                 .detail = detail,
                 .has_video = info.has_video,
                 .silent = !info.has_audio,
                 .missing = entry.missing};
    describe_index(project.footage(info.id), row);
    if (info.id == busy) {
      row.index_state = QStringLiteral("busy");
      row.index_label = layer;
    }
    rows.push_back(std::move(row));
  }
  set_rows(std::move(rows));
}

// --- history ---

namespace history_role {
enum { by_agent = Qt::UserRole, text, time, undone };
}

QHash<int, QByteArray> HistoryModel::roleNames() const {
  return {{history_role::by_agent, "byAgent"},
          {history_role::text, "text"},
          {history_role::time, "time"},
          {history_role::undone, "undone"}};
}

QVariant HistoryModel::data(const QModelIndex& index, int role) const {
  const HistoryRow* row = row_at(index);
  if (!row) return {};
  switch (role) {
    case history_role::by_agent:
      return row->by_agent;
    case history_role::text:
      return row->text;
    case history_role::time:
      return row->time;
    case history_role::undone:
      return row->undone;
    default:
      return {};
  }
}

void HistoryModel::show(const Project& project) {
  std::vector<HistoryRow> rows;
  const std::vector<HistoryEntry>& history = project.history();
  for (auto entry = history.rbegin(); entry != history.rend(); ++entry) {
    QStringList lines;
    for (const AppliedOperation& operation : entry->operations) {
      lines << text(describe_operation(operation.op, operation.params));
    }
    const QDateTime at = QDateTime::fromMSecsSinceEpoch(entry->at_ms);
    const bool today = at.date() == QDate::currentDate();
    rows.push_back({.id = entry->seq,
                    .by_agent = entry->actor == Actor::agent,
                    .text = lines.join(u'\n'),
                    .time = today ? QLocale().toString(at.time(), QLocale::ShortFormat)
                                  : QLocale().toString(at, QLocale::ShortFormat),
                    .undone = entry->seq > project.head()});
  }
  set_rows(std::move(rows));
}

}  // namespace editor
