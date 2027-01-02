#include "app/background/maker.hpp"

#include <pthread.h>

#include <algorithm>
#include <chrono>
#include <exception>
#include <thread>
#include <utility>

#include "document/properties.hpp"

namespace editor {
namespace {

/// What went wrong, for a sentence about the clip.
QString undone(const NeededFile& file) {
  const std::string& recipe = file.request.recipe;
  if (file.request.kind == MadeKind::sound) {
    return MadeFilesMaker::tr("could not be freed from all but the voice");
  }
  if (file.request.kind == MadeKind::person) return MadeFilesMaker::tr("could not be cut out");
  if (recipe.starts_with("stabilise=")) return MadeFilesMaker::tr("could not be stabilised");
  if (recipe.starts_with("smooth=")) return MadeFilesMaker::tr("could not be made smooth");
  return MadeFilesMaker::tr("could not be improved");
}

}  // namespace

MadeFilesMaker::MadeFilesMaker(EditorSession* session, MadeStorage* storage, const Indexer* indexer)
    : session_(session), storage_(storage), indexer_(indexer) {
  pool_.setMaxThreadCount(1);
  watch_.setInterval(250);
  connect(&watch_, &QTimer::timeout, this, &MadeFilesMaker::give_way);
  connect(session_, &EditorSession::documentChanged, this, &MadeFilesMaker::look_again);
  connect(indexer_, &Indexer::finished, this, &MadeFilesMaker::next);
  connect(session_->playback(), &Playback::outlineErrorsChanged, this, &MadeFilesMaker::tell);
  connect(session_->playback(), &Playback::playingChanged, this, [this] {
    if (session_->playback()->playing() || !std::exchange(show_later_, false)) return;
    session_->show_made();
  });
  storage_->set_in_use([this] {
    std::set<std::filesystem::path> paths;
    for (const std::vector<NeededFile>& files : {settled(needed_), settled(held_)}) {
      for (const NeededFile& file : files) {
        if (const auto made = storage_->cache().find(file.request)) paths.insert(made->path);
      }
    }
    return paths;
  });
  session_->use_made([this](const std::vector<NeededFile>& needed) { return made(needed); });
  look_again();
}

MadeFilesMaker::~MadeFilesMaker() {
  stop_ = true;
  pool_.waitForDone();
  storage_->set_in_use({});
  session_->use_made({});
}

void MadeFilesMaker::tell() {
  ++revision_;
  emit changed();
}

void MadeFilesMaker::look_again() {
  needed_ = session_->needed_files(session_->document());
  if (!current_.empty()) {
    const auto wants = [&](const NeededFile& file) {
      return storage_->cache().name(file.request) == current_;
    };
    if (std::ranges::none_of(settled(needed_), wants) &&
        std::ranges::none_of(settled(held_), wants)) {
      stop_ = true;
    }
  }
  tell();
  next();
}

void MadeFilesMaker::hold(std::vector<NeededFile> needed) {
  held_ = std::move(needed);
  look_again();
}

std::vector<NeededFile> MadeFilesMaker::settled(std::vector<NeededFile> needed) const {
  std::set<std::string> originals;
  for (const NeededFile& file : needed) {
    if (file.request.kind == MadeKind::picture && failure_of(file)) originals.insert(file.clip_id);
  }
  find_in_originals(needed, originals);
  return needed;
}

std::vector<NeededFile> MadeFilesMaker::in_order() const {
  const std::string selected = session_->selected_id().toStdString();
  const Ms playhead = session_->playback()->playhead_ms();
  // First the selected clip, then from the playhead on, then what lies before it.
  const auto place = [&](const NeededFile& file) -> std::pair<int, Ms> {
    if (file.clip_id == selected) return {0, 0};
    const Clip* clip = find_clip_in(session_->document(), file.clip_id);
    if (!clip) return {2, 0};
    if (end_ms(*clip) <= playhead) return {2, playhead - end_ms(*clip)};
    return {1, std::max<Ms>(clip->timeline_start_ms - playhead, 0)};
  };
  std::vector<NeededFile> files = settled(needed_);
  std::ranges::stable_sort(files, {}, place);
  const std::vector<NeededFile> held = settled(held_);
  files.insert(files.end(), held.begin(), held.end());
  return files;
}

const std::string* MadeFilesMaker::failure_of(const NeededFile& file) const {
  auto& failures = storage_->failures();
  const auto name = storage_->cache().name(file.request);
  // An original that can't be read has no name yet.
  const auto found = failures.find(name ? *name : file.request.original.string());
  return found == failures.end() ? nullptr : &found->second;
}

void MadeFilesMaker::next() {
  if (!current_.empty() || learning_) return;
  const MadeCache& cache = storage_->cache();
  const std::vector<NeededFile> files = in_order();
  std::set<std::filesystem::path> unknown;
  for (const NeededFile& file : files) {
    if (!cache.name(file.request) && !failure_of(file)) unknown.insert(file.request.original);
  }
  if (!unknown.empty()) {
    learn(std::move(unknown));
    return;
  }
  for (const NeededFile& file : files) {
    const auto name = cache.name(file.request);
    if (!name || failure_of(file) || cache.find(file.request)) continue;
    // An outline is found in the made picture, so that comes first.
    const auto picture = picture_of(file.request);
    if (picture && !cache.find(*picture)) continue;
    // The agent waits for the index, so that goes first.
    if (indexer_->wants(file.asset_id)) continue;
    start(file, *name);
    return;
  }
}

void MadeFilesMaker::learn(std::set<std::filesystem::path> originals) {
  learning_ = true;
  pool_.start([this, originals = std::move(originals)] {
    std::map<std::string, std::string> failed;
    for (const std::filesystem::path& original : originals) {
      try {
        storage_->cache().learn(original);
      } catch (const std::exception& error) {
        failed[original.string()] = error.what();
      }
    }
    QMetaObject::invokeMethod(
        this,
        [this, failed = std::move(failed)] {
          learning_ = false;
          for (const auto& [original, why] : failed) storage_->failures()[original] = why;
          session_->show_made();  // files from earlier may be there
          tell();
          next();
        },
        Qt::QueuedConnection);
  });
}

void MadeFilesMaker::start(const NeededFile& file, const std::string& name) {
  current_ = name;
  progress_ = 0;
  stop_ = false;
  paused_ = false;
  watch_.start();
  tell();
  pool_.start([this, request = file.request] {
    pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0);
    // The destructor waits for this thread, so `this` outlives every call here.
    auto told = std::chrono::steady_clock::now();
    const auto on_progress = [&](double share) {
      if (const auto now = std::chrono::steady_clock::now();
          now - told > std::chrono::milliseconds(300)) {
        told = now;
        QMetaObject::invokeMethod(
            this,
            [this, share] {
              progress_ = share;
              tell();
            },
            Qt::QueuedConnection);
      }
      while (paused_ && !stop_) std::this_thread::sleep_for(std::chrono::milliseconds(50));
      return !stop_;
    };
    std::string error;
    try {
      storage_->cache().make(request, on_progress);
    } catch (const std::exception& problem) {
      error = problem.what();
    }
    QMetaObject::invokeMethod(this, [this, error] { finish(error); }, Qt::QueuedConnection);
  });
}

void MadeFilesMaker::finish(const std::string& error) {
  watch_.stop();
  const std::string name = std::exchange(current_, {});
  if (!error.empty()) storage_->failures()[name] = error;
  storage_->trim();
  if (session_->playback()->playing()) {
    show_later_ = true;
  } else {
    session_->show_made();
  }
  tell();
  next();
}

void MadeFilesMaker::give_way() {
  const Playback& playback = *session_->playback();
  paused_ = playback.playing() && (paused_ || playback.falling_behind());
}

QVariantMap MadeFilesMaker::stateOf(const QString& clip_id) const {
  const std::string id = clip_id.toStdString();
  const MadeCache& cache = storage_->cache();
  bool waiting = false;
  bool nobody = false;
  const auto failure = [](const QString& text) -> QVariantMap {
    return {{"progress", 0.0}, {"failed", true}, {"text", text}};
  };
  for (const NeededFile& file : settled(needed_)) {
    if (file.clip_id != id) continue;
    const bool person = file.request.kind == MadeKind::person;
    if (const std::string* why = failure_of(file)) {
      const QString text = undone(file) + QStringLiteral(": ") + QString::fromStdString(*why);
      return failure(person ? tr("The person %1").arg(text) : tr("The clip %1").arg(text));
    }
    const auto name = cache.name(file.request);
    if (name && *name == current_) {
      return {{"progress", progress_},
              {"failed", false},
              {"text", tr("Preparing, %1 %").arg(static_cast<int>(progress_ * 100))}};
    }
    const auto found = cache.find(file.request);
    waiting = waiting || !found;
    nobody = nobody || (found && found->nobody);
  }
  if (const QString why = session_->playback()->outline_error(id); !why.isEmpty()) {
    return failure(tr("The outline of the person can't be read: %1").arg(why));
  }
  if (!waiting && nobody) {
    return {
        {"progress", 0.0}, {"failed", false}, {"nobody", true}, {"text", tr("No person found")}};
  }
  if (!waiting) return {};
  return {{"progress", 0.0}, {"failed", false}, {"text", tr("Waiting to be prepared")}};
}

MadeFilesMaker::Outlook MadeFilesMaker::outlook(const std::vector<NeededFile>& needed) const {
  Outlook result;
  for (const NeededFile& file : settled(needed)) {
    if (const std::string* why = failure_of(file)) {
      result.failed.push_back({file.clip_id,
                               undone(file) + QStringLiteral(": ") + QString::fromStdString(*why),
                               file.request.kind == MadeKind::person});
    } else if (!storage_->cache().find(file.request)) {
      result.waiting.insert(file.clip_id);
    }
  }
  return result;
}

}  // namespace editor
