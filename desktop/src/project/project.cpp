#include "project/project.hpp"

#include <sys/stat.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <utility>

#include "document/document_json.hpp"
#include "operations/ids.hpp"

namespace editor {
namespace {

namespace fs = std::filesystem;

struct FileState {
  std::int64_t size_bytes = 0;
  std::int64_t modified_ns = 0;
};

/// Null if there is no such file.
std::optional<FileState> look_at(const fs::path& path) {
  struct stat info{};
  if (path.empty() || stat(path.c_str(), &info) != 0 || !S_ISREG(info.st_mode)) {
    return std::nullopt;
  }
  return FileState{info.st_size,
                   info.st_mtimespec.tv_sec * 1'000'000'000LL + info.st_mtimespec.tv_nsec};
}

fs::path absolute_path(const fs::path& path) {
  std::error_code error;
  fs::path result = fs::weakly_canonical(path, error);
  return error ? fs::absolute(path).lexically_normal() : result;
}

/// Finds the media file: first next to the project, then where it was. A file of the recorded
/// size is preferred, because another file can have the same name.
void find_file(MediaEntry& entry, const fs::path& project) {
  const std::vector<fs::path> places = {
      entry.relative.empty() ? fs::path()
                             : (project.parent_path() / entry.relative).lexically_normal(),
      entry.path};
  for (const bool same_size : {true, false}) {
    for (const fs::path& place : places) {
      const auto state = look_at(place);
      if (!state || (same_size && state->size_bytes != entry.size_bytes)) continue;
      entry.path = place;
      entry.missing = false;
      return;
    }
  }
  entry.missing = true;
}

void set_facts(AssetInfo& info, const MediaFacts& facts) {
  info.width = facts.width;
  info.height = facts.height;
  info.fps_num = facts.fps_num;
  info.fps_den = facts.fps_den;
  info.has_audio = facts.has_audio;
  info.has_video = facts.has_video;
}

void set_file(MediaEntry& entry, const fs::path& path, const fs::path& project) {
  const FileState state = look_at(path).value_or(FileState());
  entry.path = path;
  entry.relative = relative_to_project(path, project);
  entry.size_bytes = state.size_bytes;
  entry.modified_ns = state.modified_ns;
  entry.missing = false;
}

std::int64_t now_ms() {
  using namespace std::chrono;
  return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

}  // namespace

ProjectDocument empty_document(const ProjectSettings& settings) {
  VideoTrack main;
  main.id = new_uuid();
  OverlayTrack text;
  text.id = new_uuid();
  ProjectDocument document;
  document.settings = settings;
  document.tracks = {main, text};
  return document;
}

Project::Project(ProjectFile file) : file_(std::move(file)) {
  ProjectFile::State state = file_.load();
  document_ = std::move(state.document);
  head_ = state.head;
  version_ = state.version;
  history_ = file_.history();
  brief_ = file_.brief();
  media_ = file_.media();
  for (const MediaEntry& entry : media_) footage_[entry.info.id] = file_.footage(entry.info.id);
  check_media();
}

Project Project::create(const fs::path& path, const ProjectSettings& settings) {
  const fs::path place = absolute_path(path);
  return Project(ProjectFile::create(place, empty_document(settings)));
}

Project Project::open(const fs::path& path) {
  return Project(ProjectFile::open(absolute_path(path)));
}

const MediaEntry* Project::find_media(const std::string& asset_id) const {
  const auto found =
      std::ranges::find(media_, asset_id, [](const MediaEntry& entry) { return entry.info.id; });
  return found == media_.end() ? nullptr : &*found;
}

std::vector<AssetInfo> Project::assets() const {
  std::vector<AssetInfo> assets;
  assets.reserve(media_.size());
  for (const MediaEntry& entry : media_) assets.push_back(entry.info);
  return assets;
}

std::vector<AppliedOperation> Project::commit(Actor actor,
                                              const std::vector<OperationRequest>& requests) {
  GroupResult result =
      apply_group(document_, requests, {.assets = assets(), .new_id = new_uuid, .actor = actor});
  std::vector<AppliedOperation> done = result.operations;
  if (!done.empty()) record(actor, std::move(result));
  return done;
}

bool Project::apply_proposal(const std::vector<AppliedOperation>& operations,
                             const ProjectDocument& expected, std::int64_t base_version) {
  if (base_version != version_) return false;
  if (operations.empty()) return true;
  GroupResult result;
  try {
    result = replay_group(document_, operations, assets(), Actor::agent);
  } catch (const ReplayMismatch& error) {
    throw ProposalMismatch(error.what());
  } catch (const OperationError& error) {
    throw ProposalMismatch(error.what());
  }
  if (write_document(result.document) != write_document(expected)) {
    throw ProposalMismatch("the operations lead to another document");
  }
  record(Actor::agent, std::move(result));
  return true;
}

void Project::record(Actor actor, GroupResult result) {
  HistoryEntry entry{.seq = head_ + 1,
                     .actor = actor,
                     .operations = std::move(result.operations),
                     .at_ms = now_ms()};
  file_.append(head_, entry, result.document, version_ + 1);
  history_.resize(static_cast<std::size_t>(head_));
  history_.push_back(std::move(entry));
  document_ = std::move(result.document);
  ++head_;
  ++version_;
}

void Project::go_to(int seq) {
  document_ = file_.move_head(seq, version_ + 1);
  head_ = seq;
  ++version_;
}

void Project::undo() {
  if (can_undo()) go_to(head_ - 1);
}

void Project::redo() {
  if (can_redo()) go_to(head_ + 1);
}

std::string Project::add_media(const fs::path& path, const MediaFacts& facts) {
  const fs::path place = absolute_path(path);
  for (const MediaEntry& entry : media_) {
    if (entry.path == place) return entry.info.id;
  }
  MediaEntry entry;
  entry.info.id = new_uuid();
  entry.info.duration_ms = facts.duration_ms;
  entry.info.original_filename = place.filename().string();
  set_facts(entry.info, facts);
  set_file(entry, place, file_.path());
  file_.put_media(entry);
  footage_[entry.info.id] = {};
  media_.push_back(std::move(entry));
  return media_.back().info.id;
}

std::optional<std::string> Project::locate(const std::string& asset_id, const fs::path& path,
                                           const MediaFacts& facts) {
  constexpr Ms kTolerance = 50;
  const auto found =
      std::ranges::find(media_, asset_id, [](const MediaEntry& entry) { return entry.info.id; });
  if (found == media_.end()) return "This file is not part of the project.";
  if (std::abs(facts.duration_ms - found->info.duration_ms) > kTolerance) {
    return "This file has a different length than " + found->info.original_filename + ".";
  }
  if (found->info.has_video && !facts.has_video) return "This file has no picture.";
  if (found->info.has_audio && !facts.has_audio) return "This file has no sound.";
  MediaEntry entry = *found;
  set_facts(entry.info, facts);  // keeps the duration, so that existing edits stay valid
  set_file(entry, absolute_path(path), file_.path());
  file_.put_media(entry);
  *found = std::move(entry);
  return std::nullopt;
}

bool Project::check_media() {
  bool changed = false;
  for (MediaEntry& entry : media_) {
    MediaEntry now = entry;
    find_file(now, file_.path());
    if (now.path == entry.path && now.missing == entry.missing) continue;
    entry = std::move(now);
    changed = true;
    if (entry.missing) continue;
    entry.relative = relative_to_project(entry.path, file_.path());
    file_.put_media(entry);
  }
  return changed;
}

void Project::set_brief(const std::string& brief) {
  if (brief == brief_) return;
  file_.set_brief(brief);
  brief_ = brief;
}

const FootageLayers& Project::footage(const std::string& asset_id) const {
  static const FootageLayers none;
  const auto found = footage_.find(asset_id);
  return found == footage_.end() ? none : found->second;
}

void Project::put_footage(const std::string& asset_id, FootageLayers layers) {
  file_.put_footage(asset_id, layers);
  footage_[asset_id] = std::move(layers);
}

}  // namespace editor
