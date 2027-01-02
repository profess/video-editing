#include "app/editor/models.hpp"

#include <QDateTime>
#include <QLocale>
#include <QStringList>
#include <array>
#include <cmath>
#include <cstdlib>
#include <set>
#include <type_traits>

#include "document/animation.hpp"
#include "document/effects.hpp"
#include "document/generic.hpp"
#include "document/masks.hpp"
#include "document/properties.hpp"
#include "document/time_map.hpp"
#include "document/transitions.hpp"
#include "operations/describe.hpp"
#include "timeline/layout.hpp"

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

/// "50 % · muted · ", or nothing. In front, because a short clip cuts off the end.
QString badge(const Clip& clip) {
  QString result;
  const auto speed = constant_speed(clip);
  if (speed && (*speed != 100 || has_time_map(clip))) {
    result += QStringLiteral("%1 % · ").arg(*speed);
  }
  if (is_muted(clip)) result += QStringLiteral("muted · ");
  return result;
}

QString time_sign(const Clip& clip) {
  if (direction(clip) == Direction::backwards) return QStringLiteral("rewind");
  return constant_speed(clip) ? QString() : QStringLiteral("activity");
}

/// Of all properties together, those inside the item.
template <class Item>
QVariantList keyframe_places(const Item& item) {
  std::set<Ms> places;
  const auto add = [&](const std::vector<Keyframe>& keyframes) {
    for (const Keyframe& keyframe : keyframes) {
      if constexpr (std::is_same_v<Item, Clip>) {
        if (keyframe.at_ms < item.source_in_ms || keyframe.at_ms > item.source_out_ms) continue;
        places.insert(timeline_at(item, keyframe.at_ms) - item.timeline_start_ms);
      } else if (keyframe.at_ms <= item.duration_ms) {
        places.insert(keyframe.at_ms);
      }
    }
  };
  for (const Animation& animation : item.animations.value().value_or(Animations())) {
    add(animation.keyframes);
  }
  if constexpr (std::is_same_v<Item, Clip>) {
    for (const Effect& effect : effects_of(item)) add(amount_keyframes(effect));
  }
  QVariantList result;
  for (const Ms place : places) result.append(static_cast<qint64>(place));
  return result;
}

std::vector<ItemRow> item_rows(const Track& track, const std::vector<MediaEntry>& media,
                               Ms min_ms) {
  std::vector<ItemRow> rows;
  if (const std::vector<Clip>* clips = clips_of(track)) {
    for (std::size_t i = 0; i < clips->size(); ++i) {
      const Clip& clip = (*clips)[i];
      const auto transition = active_transition(*clips, i, min_ms);
      const auto entry =
          std::ranges::find(media, clip.asset_id, [](const MediaEntry& m) { return m.info.id; });
      const bool is_still = entry != media.end() && entry->info.is_still;
      const std::string source =
          format_short(clip.source_in_ms) + "–" + format_short(clip.source_out_ms);
      rows.push_back({.id = text(clip.id),
                      .kind = QStringLiteral("clip"),
                      .start_ms = clip.timeline_start_ms,
                      .duration_ms = duration_ms(clip),
                      .label = entry == media.end() ? QStringLiteral("clip")
                                                    : text(entry->info.original_filename),
                      .detail = badge(clip) + (is_still ? QString() : text(source)),
                      .hue = hue_of(clip.asset_id),
                      .missing = entry != media.end() && entry->missing,
                      .disabled = is_disabled(clip),
                      .has_sound = entry != media.end() && entry->info.has_audio,
                      .silent = is_silent(clip) || is_disabled(clip),
                      .time_sign = time_sign(clip),
                      .ghost = is_preview(clip.id),
                      .transition_ms = transition ? transition->duration_ms : 0,
                      .unsearched = shows_unsearched(clip),
                      .keyframes = keyframe_places(clip)});
    }
  } else {
    for (const ShapeItem* shape : shapes_back_to_front(track)) {
      QString name = text(shape->shape.name());
      name[0] = name[0].toUpper();
      rows.push_back({.id = text(shape->id),
                      .kind = QStringLiteral("shape"),
                      .start_ms = shape->timeline_start_ms,
                      .duration_ms = shape->duration_ms,
                      .label = name,
                      .keyframes = keyframe_places(*shape)});
    }
    for (const TextItem& item : *items_of(track)) {
      rows.push_back({.id = text(item.id),
                      .kind = QStringLiteral("text"),
                      .start_ms = item.timeline_start_ms,
                      .duration_ms = item.duration_ms,
                      .label = text("“" + item.text + "”"),
                      .keyframes = keyframe_places(item)});
    }
  }
  return rows;
}

/// The badge of a file whose index is not being made at the moment.
void describe_index(const FootageLayers& layers, Ms duration_ms, bool faces_off, MediaRow& row) {
  QStringList details;
  bool failed = false;
  bool waiting = false;
  bool some = false;
  const auto add = [&](const char* name, const auto& layer, const QString& how_far = {}) {
    const char* state = "waiting";
    if (layer.status == LayerStatus::ready) state = "ready";
    if (layer.status == LayerStatus::failed) state = "failed";
    if (layer.status == LayerStatus::skipped) state = "skipped";
    QString line = QStringLiteral("%1: %2").arg(QLatin1String(name), QLatin1String(state));
    if (layer.error) line += QStringLiteral(" (%1)").arg(text(*layer.error));
    if (!layer.ready() && !how_far.isEmpty()) {
      line += QStringLiteral(", ") + how_far;
      some = true;
    }
    details << line;
    failed |= layer.status == LayerStatus::failed;
    waiting |= layer.is_pending();
    some |= layer.status == LayerStatus::ready;
  };
  add("Silences", layers.silences);
  QString heard;
  if (const auto& covered = layers.transcript.covered_ms) {
    heard = QStringLiteral("up to %1 of %2")
                .arg(text(format_short(*covered)), text(format_short(duration_ms)));
  }
  add("Transcript", layers.transcript, heard);
  add("Shots", layers.shots);
  QString described;
  if (const CaptionsData* data = layers.captions.available()) {
    const auto count = std::ranges::count_if(
        data->captions, [](const auto& caption) { return caption.has_value(); });
    described = QStringLiteral("%1 of %2").arg(count).arg(data->captions.size());
  }
  add("Captions", layers.captions, described);
  const auto measured = [&](const char* name, const auto& layer) {
    add(name, layer ? *layer : std::remove_cvref_t<decltype(*layer)>());
  };
  measured("Loudness", layers.loudness);
  measured("Motion", layers.motion);
  measured("Beats", layers.beats);
  if (!faces_off || !is_pending(layers.faces)) measured("Faces", layers.faces);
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

// --- clips, texts and shapes ---

const std::vector<Role<ItemRow>>& ItemRow::roles() {
  static const std::vector<Role<ItemRow>> all = {
      {"itemId", field<&ItemRow::id>},
      {"kind", field<&ItemRow::kind>},
      {"startMs", field<&ItemRow::start_ms>},
      {"durationMs", field<&ItemRow::duration_ms>},
      {"label", field<&ItemRow::label>},
      {"detail", field<&ItemRow::detail>},
      {"hue", field<&ItemRow::hue>},
      {"missing", field<&ItemRow::missing>},
      {"disabled", field<&ItemRow::disabled>},
      {"hasSound", field<&ItemRow::has_sound>},
      {"silent", field<&ItemRow::silent>},
      {"timeSign", field<&ItemRow::time_sign>},
      {"unsearched", field<&ItemRow::unsearched>},
      {"ghost", field<&ItemRow::ghost>},
      {"transitionMs", field<&ItemRow::transition_ms>},
      {"keyframes", field<&ItemRow::keyframes>},
  };
  return all;
}

// --- tracks ---

const std::vector<Role<TrackRow>>& TrackRow::roles() {
  static const std::vector<Role<TrackRow>> all = {
      {"trackId", field<&TrackRow::id>},
      {"name", field<&TrackRow::name>},
      {"kind", field<&TrackRow::kind>},
      {"locked", field<&TrackRow::locked>},
      {"syncLock", field<&TrackRow::sync_lock>},
      {"hidden", field<&TrackRow::hidden>},
      {"muted", field<&TrackRow::muted>},
      {"solo", field<&TrackRow::solo>},
      {"isMain", field<&TrackRow::is_main>},
      {"canDelete", field<&TrackRow::can_delete>},
      {"canMoveUp", field<&TrackRow::can_move_up>},
      {"canMoveDown", field<&TrackRow::can_move_down>},
      {"empty", field<&TrackRow::empty>},
      {"volumePercent", field<&TrackRow::volume_percent>},
      {"panPercent", field<&TrackRow::pan_percent>},
      {"duckPercent", field<&TrackRow::duck_percent>},
      {"items", field<&TrackRow::items>},
  };
  return all;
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
    std::vector<ItemRow> contents = item_rows(track, media, min_duration_ms(document));
    const bool empty = contents.empty();
    items->set_rows(std::move(contents));
    // Audio tracks stay below the others.
    const auto same_group = [&](std::size_t other) {
      return other < tracks.size() && is_audio(*tracks[other]) == is_audio(track);
    };
    const bool is_main = id == main;
    const TrackSound sound = sound_of(track);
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
                    .volume_percent = sound.volume_percent,
                    .pan_percent = sound.pan_percent,
                    .duck_percent = sound.duck_percent,
                    .items = items.get()});
  }
  set_rows(std::move(rows));
  std::erase_if(items_, [&](const auto& entry) { return !present.contains(entry.first); });
}

// --- media ---

const std::vector<Role<MediaRow>>& MediaRow::roles() {
  static const std::vector<Role<MediaRow>> all = {
      {"assetId", field<&MediaRow::id>},
      {"name", field<&MediaRow::name>},
      {"detail", field<&MediaRow::detail>},
      {"hasVideo", field<&MediaRow::has_video>},
      {"isStill", field<&MediaRow::is_still>},
      {"silent", field<&MediaRow::silent>},
      {"missing", field<&MediaRow::missing>},
      {"indexState", field<&MediaRow::index_state>},
      {"indexLabel", field<&MediaRow::index_label>},
      {"indexDetail", field<&MediaRow::index_detail>},
      {"heard", field<&MediaRow::heard>},
  };
  return all;
}

void MediaModel::show(const Project& project, const Indexing& indexing) {
  std::vector<MediaRow> rows;
  for (const MediaEntry& entry : project.media()) {
    const AssetInfo& info = entry.info;
    QString detail = text(format_short(info.duration_ms));
    if (info.is_still) {
      detail = QStringLiteral("Picture · %1 × %2").arg(info.width).arg(info.height);
    } else if (info.has_video) {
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
                 .is_still = info.is_still,
                 .silent = !info.has_audio && !info.is_still,
                 .missing = entry.missing};
    describe_index(project.footage(info.id), info.duration_ms, indexing.faces_off, row);
    if (info.id == indexing.asset_id) {
      row.index_state = QStringLiteral("busy");
      row.index_label = indexing.steps;
      row.heard = indexing.heard;
    }
    rows.push_back(std::move(row));
  }
  set_rows(std::move(rows));
}

// --- history ---

const std::vector<Role<HistoryRow>>& HistoryRow::roles() {
  static const std::vector<Role<HistoryRow>> all = {
      {"byAgent", field<&HistoryRow::by_agent>},
      {"text", field<&HistoryRow::text>},
      {"time", field<&HistoryRow::time>},
      {"undone", field<&HistoryRow::undone>},
  };
  return all;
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
