// The open project: the document, its undo history and its media. The only way to edit it
// (plan 13 §2.2).
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "media/media_file.hpp"
#include "project/project_file.hpp"

namespace editor {

/// The agent's operations did not lead to the document it proposed. Nothing was changed.
struct ProposalMismatch : std::runtime_error {
  using std::runtime_error::runtime_error;
};

/// UI thread only: other threads get copies of the document. Every change is saved before it
/// counts, so if saving fails nothing has changed. Throws ProjectFileError.
class Project {
 public:
  static Project create(const std::filesystem::path& path, const ProjectSettings& settings);
  static Project open(const std::filesystem::path& path);

  const std::filesystem::path& path() const { return file_.path(); }
  /// The file's name without its extension.
  std::string name() const { return path().stem().string(); }
  const ProjectDocument& document() const { return document_; }
  /// Goes up with every commit, undo and redo.
  std::int64_t version() const { return version_; }
  const std::vector<MediaEntry>& media() const { return media_; }
  const MediaEntry* find_media(const std::string& asset_id) const;
  /// For EditContext.
  std::vector<AssetInfo> assets() const;

  /// Whether this Mac can make pictures in between for slow motion, for new edits. Off until it is
  /// said. What `apply_proposal`, `undo` and `redo` repeat was checked before.
  void set_can_smooth_motion(bool can) { can_smooth_motion_ = can; }
  bool can_smooth_motion() const { return can_smooth_motion_; }

  /// Applies the group and saves it as one step of the history. Throws OperationError too.
  std::vector<AppliedOperation> commit(Actor actor, const std::vector<OperationRequest>& requests);

  /// Commits what an agent did on a copy, with the ids it used, as one step. Returns false and
  /// does nothing if the project was edited after `base_version`. Throws ProposalMismatch if the
  /// operations don't lead to `expected`.
  bool apply_proposal(const std::vector<AppliedOperation>& operations,
                      const ProjectDocument& expected, std::int64_t base_version);

  bool can_undo() const { return head_ > 0; }
  bool can_redo() const { return head_ < static_cast<int>(history_.size()); }
  void undo();
  void redo();
  /// Oldest first. Those after `head` are undone.
  const std::vector<HistoryEntry>& history() const { return history_; }
  int head() const { return head_; }

  /// Returns the asset's id; the existing one if this file is in the project already.
  std::string add_media(const std::filesystem::path& path, const MediaFacts& facts);
  /// Null if it worked, else why this file doesn't fit.
  std::optional<std::string> locate(const std::string& asset_id, const std::filesystem::path& path,
                                    const MediaFacts& facts);
  /// Looks for every file again. Returns whether anything changed.
  bool check_media();

  /// What the video is for, in the user's words. Not part of the document: it can't be undone and
  /// doesn't raise the version.
  const std::string& brief() const { return brief_; }
  void set_brief(const std::string& brief);

  const FootageLayers& footage(const std::string& asset_id) const;
  void put_footage(const std::string& asset_id, FootageLayers layers);

  void duplicate_to(const std::filesystem::path& path) const { file_.copy_to(path); }

 private:
  explicit Project(ProjectFile file);
  void record(Actor actor, GroupResult result);
  void go_to(int seq);

  ProjectFile file_;
  ProjectDocument document_;
  std::int64_t version_ = 0;
  int head_ = 0;
  std::vector<HistoryEntry> history_;
  std::string brief_;
  bool can_smooth_motion_ = false;
  std::vector<MediaEntry> media_;
  std::map<std::string, FootageLayers> footage_;
};

/// A new project's document: video track "Main" below overlay track "Text".
ProjectDocument empty_document(const ProjectSettings& settings);

}  // namespace editor
