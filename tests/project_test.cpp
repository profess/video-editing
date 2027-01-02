// The project file and the open project: saving, undo across reopening, media that moves, and
// what happens when something fails.
#include "project/project.hpp"

#include <gtest/gtest.h>
#include <signal.h>
#include <sqlite3.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <functional>
#include <string>

#include "document/document_json.hpp"
#include "operations/ids.hpp"

namespace {

namespace fs = std::filesystem;
using editor::Actor;
using editor::MediaFacts;
using editor::Ms;
using editor::Project;
using editor::ProjectFileError;
using editor::request;
using Code = ProjectFileError::Code;

const MediaFacts kTalk{.duration_ms = 10'000,
                       .width = 1920,
                       .height = 1080,
                       .fps_num = 30,
                       .fps_den = 1,
                       .has_audio = true,
                       .has_video = true};

class ProjectTest : public testing::Test {
 protected:
  void SetUp() override {
    folder_ = fs::canonical(fs::temp_directory_path()) / ("project_test_" + editor::new_uuid());
    fs::create_directories(folder_);
  }
  void TearDown() override {
    fs::permissions(folder_, fs::perms::owner_all);
    fs::remove_all(folder_);
  }

  fs::path file(const std::string& name = "edit.vproj") const { return folder_ / name; }

  fs::path media(const std::string& name, const std::string& content = "media") const {
    fs::create_directories((folder_ / name).parent_path());
    std::ofstream(folder_ / name) << content;
    return folder_ / name;
  }

  static std::string json(const Project& project) {
    return editor::write_document(project.document());
  }

  /// Places the asset at the end and returns the clip's id.
  static std::string add_clip(Project& project, const std::string& asset) {
    return project.commit(Actor::user, {request("add_clip", {{"asset_id", asset}})})
        .front()
        .created_ids.front();
  }

  static std::size_t clip_count(const Project& project) {
    return editor::clips_of(editor::main_track(project.document()))->size();
  }

  fs::path folder_;
};

Code code_of(const std::function<void()>& action) {
  try {
    action();
  } catch (const ProjectFileError& error) {
    return error.code;
  }
  throw std::runtime_error("no error");
}

TEST_F(ProjectTest, StartsWithAVideoAndATextTrack) {
  const Project project = Project::create(file(), {});
  ASSERT_EQ(project.document().tracks.size(), 2);
  EXPECT_EQ(editor::track_name(project.document().tracks[0]), "Main");
  EXPECT_EQ(editor::track_name(project.document().tracks[1]), "Text");
  EXPECT_EQ(project.name(), "edit");
  EXPECT_FALSE(project.can_undo());
}

TEST_F(ProjectTest, KeepsEverythingWhenReopened) {
  std::string before;
  std::string undone;
  {
    Project project = Project::create(file(), {});
    const std::string asset = project.add_media(media("talk.mp4"), kTalk);
    add_clip(project, asset);
    before = json(project);
    add_clip(project, asset);
    undone = json(project);
    project.undo();
    project.put_footage(asset, {.silences = {.status = editor::LayerStatus::ready,
                                             .data = editor::SilencesData{{{100, 900}}}},
                                .transcript = {.status = editor::LayerStatus::running,
                                               .data = editor::TranscriptData{"", {}},
                                               .covered_ms = 60'000}});
  }
  EXPECT_FALSE(fs::exists(folder_ / "edit.vproj-journal"));
  EXPECT_FALSE(fs::exists(folder_ / "edit.vproj-wal"));
  Project project = Project::open(file());
  EXPECT_EQ(json(project), before);
  EXPECT_EQ(project.version(), 3);
  ASSERT_EQ(project.media().size(), 1);
  EXPECT_FALSE(project.media().front().missing);
  EXPECT_EQ(project.media().front().info.original_filename, "talk.mp4");
  EXPECT_EQ(project.footage(project.media().front().info.id).silences.ready()->items[0].end_ms,
            900);
  const auto& speech = project.footage(project.media().front().info.id).transcript;
  EXPECT_TRUE(speech.is_pending());  // begun: goes on from here
  EXPECT_TRUE(speech.available());
  EXPECT_EQ(speech.covered_ms, 60'000);
  // Stored without the layers of plan 10, as in older projects.
  EXPECT_FALSE(project.footage(project.media().front().info.id).loudness);
  ASSERT_EQ(project.history().size(), 2);
  EXPECT_EQ(project.history()[0].operations[0].op, "add_clip");
  ASSERT_TRUE(project.can_redo());
  project.redo();
  EXPECT_EQ(json(project), undone);
  EXPECT_FALSE(project.can_redo());
}

TEST_F(ProjectTest, ChangesItsSize) {
  std::string before;
  std::string after;
  {
    Project project = Project::create(file(), {});
    add_clip(project, project.add_media(media("talk.mp4"), kTalk));
    before = json(project);
    project.commit(Actor::user, {request("resize_project", {{"width", 1080}, {"height", 1920}})});
    after = json(project);
    EXPECT_NE(before, after);
  }
  Project project = Project::open(file());
  EXPECT_EQ(json(project), after);
  EXPECT_EQ(editor::raw(project.document().settings.height), 1920);
  project.undo();
  EXPECT_EQ(json(project), before);
}

TEST_F(ProjectTest, DropsTheRedoEntriesAfterAnEdit) {
  Project project = Project::create(file(), {});
  const std::string asset = project.add_media(media("talk.mp4"), kTalk);
  add_clip(project, asset);
  add_clip(project, asset);
  project.undo();
  project.undo();
  add_clip(project, asset);
  EXPECT_FALSE(project.can_redo());
  EXPECT_EQ(project.history().size(), 1);
  EXPECT_EQ(clip_count(project), 1);
}

TEST_F(ProjectTest, ChangesNothingIfOneOperationIsRefused) {
  Project project = Project::create(file(), {});
  const std::string asset = project.add_media(media("talk.mp4"), kTalk);
  const std::string before = json(project);
  EXPECT_THROW(project.commit(Actor::user, {request("add_clip", {{"asset_id", asset}}),
                                            request("delete_clip", {{"clip_id", "nothing"}})}),
               editor::OperationError);
  EXPECT_EQ(json(project), before);
  EXPECT_EQ(project.version(), 0);
  EXPECT_FALSE(project.can_undo());
}

TEST_F(ProjectTest, SwitchesSmoothMotionOnOnlyWhereItCanBeMade) {
  Project project = Project::create(file(), {});
  const std::string clip = add_clip(project, project.add_media(media("talk.mp4"), kTalk));
  const auto set = [&](bool smooth) {
    return request("set_processing",
                   {{"clip_ids", rfl::Generic::Array{clip}}, {"smooth_motion", smooth}});
  };
  EXPECT_THROW(project.commit(Actor::user, {set(true)}), editor::OperationError);
  // A proposal of the agent was checked when it was made; here it is repeated.
  const editor::ProjectDocument before = project.document();
  const auto run = editor::apply_group(before, {set(true)},
                                       {.assets = project.assets(),
                                        .new_id = editor::new_uuid,
                                        .actor = Actor::agent,
                                        .can_smooth_motion = true});
  EXPECT_TRUE(project.apply_proposal(run.operations, run.document, project.version()));
  EXPECT_NE(json(project), editor::write_document(before));
  project.commit(Actor::user, {set(false)});  // can always be taken away
  EXPECT_EQ(json(project), editor::write_document(before));
  project.set_can_smooth_motion(true);
  project.commit(Actor::user, {set(true)});
  EXPECT_NE(json(project), editor::write_document(before));
}

TEST_F(ProjectTest, ChangesNothingIfSavingFails) {
  Project project = Project::create(file(), {});
  const std::string asset = project.add_media(media("talk.mp4"), kTalk);
  add_clip(project, asset);
  const std::string before = json(project);
  // A limit on file sizes stands in for a full disk.
  rlimit old{};
  getrlimit(RLIMIT_FSIZE, &old);
  signal(SIGXFSZ, SIG_IGN);
  const rlimit tight{.rlim_cur = 1, .rlim_max = old.rlim_max};
  setrlimit(RLIMIT_FSIZE, &tight);
  EXPECT_THROW(add_clip(project, asset), ProjectFileError);
  EXPECT_THROW(project.undo(), ProjectFileError);
  setrlimit(RLIMIT_FSIZE, &old);
  EXPECT_EQ(json(project), before);
  EXPECT_EQ(project.version(), 1);
  add_clip(project, asset);
  EXPECT_EQ(clip_count(project), 2);
}

TEST_F(ProjectTest, OpensAfterTheAppWasKilledWhileSaving) {
  {
    Project::create(file(), {}).add_media(media("talk.mp4"), kTalk);
  }
  for (const int milliseconds : {5, 20, 60}) {
    const pid_t child = fork();
    if (child == 0) {
      Project project = Project::open(file());
      const std::string asset = project.media().front().info.id;
      while (true) add_clip(project, asset);
    }
    usleep(static_cast<useconds_t>(milliseconds) * 1000);
    kill(child, SIGKILL);
    waitpid(child, nullptr, 0);
    const Project project = Project::open(file());
    EXPECT_EQ(clip_count(project), project.history().size());
  }
}

TEST_F(ProjectTest, RefusesAProjectThatIsOpen) {
  const Project project = Project::create(file(), {});
  EXPECT_EQ(code_of([&] { Project::open(file()); }), Code::in_use);
  EXPECT_EQ(code_of([&] { Project::create(file(), {}); }), Code::in_use);
}

TEST_F(ProjectTest, RefusesFilesItCantRead) {
  EXPECT_EQ(code_of([&] { Project::open(file("nothing.vproj")); }), Code::cannot_open);
  EXPECT_EQ(code_of([&] { Project::open(media("notes.txt", std::string(5000, 'x'))); }),
            Code::not_a_project);
  // Never replaces something else than a project.
  EXPECT_EQ(code_of([&] { Project::create(file("notes.txt"), {}); }), Code::not_a_project);
  EXPECT_EQ(fs::file_size(file("notes.txt")), 5000);

  {
    Project::create(file(), {});
  }
  sqlite3* database = nullptr;
  sqlite3_open(file().c_str(), &database);
  sqlite3_exec(database, "PRAGMA user_version = 99", nullptr, nullptr, nullptr);
  sqlite3_close(database);
  EXPECT_EQ(code_of([&] { Project::open(file()); }), Code::newer_format);
}

TEST_F(ProjectTest, FindsMediaInAFolderThatMoved) {
  {
    Project project =
        Project::create((fs::create_directory(file("old")), file("old/edit.vproj")), {});
    project.add_media(media("old/clips/talk.mp4"), kTalk);
  }
  fs::rename(file("old"), file("new"));
  const Project project = Project::open(file("new/edit.vproj"));
  EXPECT_FALSE(project.media().front().missing);
  EXPECT_EQ(project.media().front().path, file("new/clips/talk.mp4"));
}

TEST_F(ProjectTest, PrefersTheFileOfTheSameSize) {
  fs::create_directory(file("a"));
  {
    Project project = Project::create(file("a/edit.vproj"), {});
    project.add_media(media("a/talk.mp4", "the right one"), kTalk);
  }
  media("b/talk.mp4", "wrong");
  fs::rename(file("a/edit.vproj"), file("b/edit.vproj"));
  EXPECT_EQ(Project::open(file("b/edit.vproj")).media().front().path, file("a/talk.mp4"));
}

TEST_F(ProjectTest, LocatesAMissingFileThatFits) {
  Project project = Project::create(file(), {});
  const std::string asset = project.add_media(media("talk.mp4"), kTalk);
  fs::rename(file("talk.mp4"), file("moved.mp4"));
  EXPECT_TRUE(project.check_media());
  EXPECT_TRUE(project.media().front().missing);

  MediaFacts other = kTalk;
  other.duration_ms += 51;
  EXPECT_TRUE(project.locate(asset, file("moved.mp4"), other));
  other = kTalk;
  other.has_audio = false;
  EXPECT_TRUE(project.locate(asset, file("moved.mp4"), other));
  other = kTalk;
  other.duration_ms += 50;
  EXPECT_EQ(project.locate(asset, file("moved.mp4"), other), std::nullopt);
  EXPECT_FALSE(project.media().front().missing);
  EXPECT_EQ(project.media().front().info.duration_ms, kTalk.duration_ms);
}

TEST_F(ProjectTest, AddsAFileOnlyOnce) {
  Project project = Project::create(file(), {});
  const std::string asset = project.add_media(media("talk.mp4"), kTalk);
  EXPECT_EQ(project.add_media(file("talk.mp4"), kTalk), asset);
  EXPECT_EQ(project.media().size(), 1);
}

TEST_F(ProjectTest, DuplicatesWithPathsThatFitTheNewPlace) {
  Project project = Project::create(file(), {});
  add_clip(project, project.add_media(media("talk.mp4"), kTalk));
  fs::create_directory(file("sub"));
  project.duplicate_to(file("sub/copy.vproj"));
  add_clip(project, project.media().front().info.id);
  const Project copy = Project::open(file("sub/copy.vproj"));
  EXPECT_EQ(clip_count(copy), 1);
  EXPECT_TRUE(copy.can_undo());
  EXPECT_EQ(copy.media().front().relative, "../talk.mp4");
  EXPECT_FALSE(copy.media().front().missing);
}

// --- pictures ---

const MediaFacts kPicture{.duration_ms = 5000,
                          .width = 4,
                          .height = 2,
                          .fps_num = 1,
                          .fps_den = 1,
                          .has_video = true,
                          .is_still = true,
                          .transparent_permille = 125};

TEST_F(ProjectTest, KeepsWhatIsKnownAboutPictures) {
  {
    Project project = Project::create(file(), {});
    project.add_media(media("logo.png"), kPicture);
    project.add_media(media("talk.mp4"), kTalk);
  }
  const Project project = Project::open(file());
  EXPECT_TRUE(project.assets().at(0).is_still);
  EXPECT_EQ(project.assets().at(0).transparent_permille, 125);
  EXPECT_FALSE(project.assets().at(1).is_still);
}

TEST_F(ProjectTest, LocatesAPictureByItsSize) {
  Project project = Project::create(file(), {});
  const std::string picture = project.add_media(media("logo.png"), kPicture);
  const std::string talk = project.add_media(media("talk.mp4"), kTalk);
  MediaFacts other = kPicture;
  other.width = 5;
  EXPECT_TRUE(project.locate(picture, media("other.png"), other));
  MediaFacts video = kTalk;
  video.duration_ms = 5000;
  EXPECT_TRUE(project.locate(picture, media("other.mp4"), video));
  MediaFacts long_picture = kPicture;
  long_picture.duration_ms = kTalk.duration_ms;
  EXPECT_TRUE(project.locate(talk, media("other.png"), long_picture));
  other = kPicture;
  other.transparent_permille = 0;
  EXPECT_EQ(project.locate(picture, media("other.png"), other), std::nullopt);
  EXPECT_EQ(project.assets().at(0).transparent_permille, 0);
}

TEST_F(ProjectTest, UpgradesFilesFromBeforePictures) {
  {
    Project project = Project::create(file(), {});
    add_clip(project, project.add_media(media("talk.mp4"), kTalk));
    project.set_brief("Short.");
  }
  sqlite3* database = nullptr;
  sqlite3_open(file().c_str(), &database);
  EXPECT_EQ(sqlite3_exec(database,
                         "ALTER TABLE media DROP COLUMN is_still; ALTER TABLE media DROP COLUMN "
                         "transparent_permille; PRAGMA user_version = 2",
                         nullptr, nullptr, nullptr),
            SQLITE_OK);
  sqlite3_close(database);
  {
    Project project = Project::open(file());
    EXPECT_EQ(project.brief(), "Short.");
    EXPECT_EQ(clip_count(project), 1);
    EXPECT_FALSE(project.assets().at(0).is_still);
    project.add_media(media("logo.png"), kPicture);
  }
  EXPECT_TRUE(Project::open(file()).assets().at(1).is_still);
}

// --- the brief ---

TEST_F(ProjectTest, KeepsTheBriefOutsideTheHistory) {
  {
    Project project = Project::create(file(), {});
    EXPECT_EQ(project.brief(), "");
    add_clip(project, project.add_media(media("talk.mp4"), kTalk));
    const auto version = project.version();
    project.set_brief("For “kids”.");
    EXPECT_EQ(project.version(), version);
    project.undo();
    EXPECT_EQ(project.brief(), "For “kids”.");
    project.duplicate_to(file("copy.vproj"));
  }
  EXPECT_EQ(Project::open(file()).brief(), "For “kids”.");
  EXPECT_EQ(Project::open(file("copy.vproj")).brief(), "For “kids”.");
}

TEST_F(ProjectTest, UpgradesFilesFromBeforeTheBrief) {
  {
    Project project = Project::create(file(), {});
    add_clip(project, project.add_media(media("talk.mp4"), kTalk));
  }
  const auto change = [&](const char* sql) {
    sqlite3* database = nullptr;
    sqlite3_open(file().c_str(), &database);
    EXPECT_EQ(sqlite3_exec(database, sql, nullptr, nullptr, nullptr), SQLITE_OK);
    sqlite3_close(database);
  };
  change(
      "ALTER TABLE project DROP COLUMN brief; ALTER TABLE media DROP COLUMN is_still; ALTER TABLE "
      "media DROP COLUMN transparent_permille; PRAGMA user_version = 1");
  {
    Project project = Project::open(file());
    EXPECT_EQ(project.brief(), "");
    EXPECT_EQ(clip_count(project), 1);
    EXPECT_TRUE(project.can_undo());
    project.set_brief("Short.");
  }
  EXPECT_EQ(Project::open(file()).brief(), "Short.");
}

// --- agent runs ---

/// What an agent would do on a copy: place a clip, then trim the clip it just made.
editor::GroupResult agent_run(const Project& project) {
  const editor::EditContext context{
      .assets = project.assets(), .new_id = editor::new_uuid, .actor = Actor::agent};
  editor::GroupResult run = editor::apply_group(
      project.document(),
      {request("add_clip", {{"asset_id", project.media().front().info.id},
                            {"new_track", editor::object({{"kind", "video"}})}})},
      context);
  const std::string clip = run.operations.front().created_ids.back();
  editor::GroupResult trim = editor::apply_group(
      run.document, {request("trim_clip", {{"clip_id", clip}, {"source_in_ms", Ms{1000}}})},
      context);
  run.document = trim.document;
  run.operations.push_back(trim.operations.front());
  return run;
}

TEST_F(ProjectTest, AppliesAnAgentRunAsOneStepWithItsIds) {
  Project project = Project::create(file(), {});
  project.add_media(media("talk.mp4"), kTalk);
  const editor::GroupResult run = agent_run(project);
  EXPECT_TRUE(project.apply_proposal(run.operations, run.document, project.version()));
  EXPECT_EQ(json(project), editor::write_document(run.document));
  ASSERT_EQ(project.history().size(), 1);
  EXPECT_EQ(project.history().front().actor, Actor::agent);
  project.undo();
  EXPECT_FALSE(project.can_undo());
}

TEST_F(ProjectTest, RefusesAnAgentRunThatIsOutOfDateOrDoesNotFit) {
  Project project = Project::create(file(), {});
  const std::string asset = project.add_media(media("talk.mp4"), kTalk);
  editor::GroupResult run = agent_run(project);
  const std::int64_t base = project.version();
  const auto apply = [&] { project.apply_proposal(run.operations, run.document, base); };

  auto good = run;
  run.operations.front().created_ids.pop_back();
  EXPECT_THROW(apply(), editor::ProposalMismatch);
  run = good;
  run.operations.front().created_ids.emplace_back("extra");
  EXPECT_THROW(apply(), editor::ProposalMismatch);
  run = good;
  run.document = project.document();
  EXPECT_THROW(apply(), editor::ProposalMismatch);
  EXPECT_EQ(project.version(), base);

  add_clip(project, asset);
  EXPECT_FALSE(project.apply_proposal(good.operations, good.document, base));
  EXPECT_EQ(project.history().size(), 1);
}

}  // namespace
