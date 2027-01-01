// The agent in the app: runs, reviews, undoing, indexing and the model's settings. The language
// model is a script.
#include <atomic>
#include <deque>
#include <mutex>
#include <thread>

#include "editor_fixture.hpp"

namespace {

using editor::AgentController;
using editor::LlmResponse;
using editor::TurnRow;

/// Shared by all clients the app makes. Runs wait in `complete` while `hold` is set.
struct Script {
  std::mutex mutex;
  std::deque<LlmResponse> replies;
  std::vector<std::string> prompts;  // the user's part of each run's first message
  std::string system;                // of the last run
  std::atomic<bool> hold = false;
  std::atomic<bool> writing = false;  // answers begin to arrive before they are held
  std::atomic<int> captions = 1000;   // after these, captions wait until they are stopped
};

struct ScriptedLlm : editor::LlmClient {
  std::shared_ptr<Script> script;
  const editor::StopFlag* stop = nullptr;

  LlmResponse complete(const std::vector<editor::Message>& messages,
                       const std::vector<rfl::Generic>& tools, editor::Deadline,
                       const editor::OnWriting& on_writing) override {
    if (tools.empty()) {  // a shot caption
      const bool answers = !script || script->captions-- > 0;
      while (!answers && !editor::is_stopped(stop)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
      }
      if (!answers) throw editor::LlmError("the request was cut off");
      return {.content = "A picture.", .tool_calls = {}};
    }
    if (script->writing) {
      const LlmResponse half = {.content = "", .tool_calls = {{"call", "cut_silences", ""}}};
      on_writing({.so_far = half, .bytes = 4500});
    }
    while (script->hold && !editor::is_stopped(stop)) {
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    if (editor::is_stopped(stop)) throw editor::LlmError("the request was cut off");
    const std::scoped_lock lock(script->mutex);
    if (messages.size() == 2) {
      script->system = messages[0].to_object()->at("content").to_string().value();
      script->prompts.push_back(messages[1].to_object()->at("content").to_string().value());
    }
    if (script->replies.empty()) throw editor::LlmError("the server is busy");
    LlmResponse reply = script->replies.front();
    script->replies.pop_front();
    return reply;
  }
};

LlmResponse calls(const std::string& tool, const std::string& arguments) {
  return {.content = std::nullopt, .tool_calls = {{"call", tool, arguments}}};
}
LlmResponse says(const std::string& reply) { return {.content = reply, .tool_calls = {}}; }

/// The project of `Editor` with one clip on the timeline, and a model behind a key.
class Agent : public Editor {
 protected:
  void SetUp() override {
    QSettings().clear();
    app.settings()->set_connect(
        [this](const QString&, const QString&, const std::string&, const editor::StopFlag* stop) {
          auto llm = std::make_unique<ScriptedLlm>();
          llm->script = script;
          llm->stop = stop;
          return llm;
        });
    ASSERT_EQ(app.settings()->save({}, {}, {}, false, "secret"), "");
    Editor::SetUp();
    session().addToTimeline(footage);
    session().playback()->seek(0);
  }

  AgentController& agent() { return *app.agent(); }
  TurnRow turn(int id) { return agent().turns()->rows().at(static_cast<std::size_t>(id - 1)); }
  void answer(std::initializer_list<LlmResponse> replies) {
    const std::scoped_lock lock(script->mutex);
    script->replies.insert(script->replies.end(), replies);
  }
  /// A run that adds a title and says so.
  void answer_with_title(const std::string& title, const std::string& reply = "Added a title.") {
    answer({calls("add_text",
                  R"({"text": ")" + title + R"(", "timeline_start_ms": 0, "duration_ms": 2000})"),
            says(reply)});
  }
  void finish_run() {
    script->hold = false;
    ASSERT_TRUE(wait([&] { return !agent().busy(); }));
  }
  void ask(const char* prompt) {
    ASSERT_TRUE(agent().send(prompt));
    finish_run();
  }
  /// Texts on the timeline as it is shown.
  QStringList titles() {
    QStringList result;
    for (const TrackRow& track : rows()) {
      for (const ItemRow& item : track.items->rows()) {
        if (item.kind == "text") result << item.label.mid(1, item.label.size() - 2);  // “Intro”
      }
    }
    return result;
  }

  std::shared_ptr<Script> script = std::make_shared<Script>();
};

TEST_F(Agent, NormalModeEditsInOneStepThatCanBeUndone) {
  answer_with_title("Intro");
  ASSERT_TRUE(agent().send("  Add a title  "));
  EXPECT_TRUE(agent().editing());
  EXPECT_EQ(turn(1).state, "running");
  finish_run();

  EXPECT_EQ(turn(1).prompt, "Add a title");
  EXPECT_EQ(turn(1).reply, "Added a title.");
  EXPECT_EQ(turn(1).operations.size(), 1);
  EXPECT_EQ(turn(1).status, "");
  EXPECT_EQ(titles(), QStringList{"Intro"});
  EXPECT_TRUE(session().history()->rows()[0].by_agent);

  ASSERT_TRUE(turn(1).can_undo);
  agent().undo(1);
  EXPECT_TRUE(titles().isEmpty());
  EXPECT_EQ(turn(1).status, "undone");
  EXPECT_FALSE(turn(1).can_undo);
  session().redo();
  EXPECT_EQ(turn(1).status, "");
  session().undo();
  session().addText();  // takes the undone edit's place in the history
  EXPECT_EQ(turn(1).status, "undone");
}

TEST_F(Agent, AnswersWithoutEditingLeaveNoTrace) {
  answer({says("There is one clip.")});
  const auto version = session().project().version();
  ask("What is on the timeline?");
  EXPECT_EQ(turn(1).reply, "There is one clip.");
  EXPECT_EQ(turn(1).status, "");
  EXPECT_FALSE(turn(1).can_undo);
  EXPECT_EQ(session().project().version(), version);
}

TEST_F(Agent, KeepsAResultThatCameTooLate) {
  answer_with_title("Late");
  script->hold = true;
  ASSERT_TRUE(agent().send("Add a title"));
  EXPECT_FALSE(agent().send("And another"));  // one at a time
  session().addText();
  finish_run();
  EXPECT_EQ(titles(), QStringList{"Title"});
  EXPECT_EQ(turn(1).status, "outOfDate");

  agent().openReview(1);
  EXPECT_FALSE(turn(1).changes.isEmpty());
  agent().showProposed(true);
  EXPECT_FALSE(session().proposed());
  agent().apply();
  EXPECT_EQ(titles(), QStringList{"Title"});

  answer_with_title("Again");
  agent().again(1);
  finish_run();
  EXPECT_EQ(turn(2).prompt, "Add a title");
  EXPECT_TRUE(titles().contains("Again"));
}

TEST_F(Agent, PlanModeProposesAndAppliesAfterReview) {
  agent().set_plan(true);
  answer_with_title("Intro");
  ASSERT_TRUE(agent().send("Add a title"));
  EXPECT_FALSE(agent().editing());
  finish_run();
  EXPECT_TRUE(titles().isEmpty());
  ASSERT_TRUE(turn(1).open);
  EXPECT_EQ(turn(1).status, "current");
  ASSERT_EQ(turn(1).changes.size(), 1);
  EXPECT_EQ(turn(1).changes[0].toMap()["kind"], "Added");
  EXPECT_EQ(turn(1).changes[0].toMap()["text"], "text “Intro” · Text (overlay) · 0:00");

  agent().showProposed(true);
  EXPECT_EQ(titles(), QStringList{"Intro"});
  EXPECT_FALSE(session().can_undo());
  session().addText();  // refused
  EXPECT_EQ(titles(), QStringList{"Intro"});
  agent().set_plan(false);
  EXPECT_FALSE(agent().send("Something else"));  // a Normal run would save

  agent().apply();
  EXPECT_FALSE(session().proposed());
  EXPECT_EQ(titles(), QStringList{"Intro"});
  EXPECT_EQ(turn(1).status, "applied");
  EXPECT_FALSE(turn(1).open);
  agent().undo(1);
  EXPECT_TRUE(titles().isEmpty());
}

TEST_F(Agent, RevisesAProposalWithAllFeedback) {
  agent().set_plan(true);
  answer_with_title("One", "First try.");
  ask("Add a title");
  answer_with_title("Two", "Second try.");
  ASSERT_TRUE(agent().revise("Shorter"));
  EXPECT_TRUE(turn(1).followed_up);
  finish_run();
  answer_with_title("Three");
  session().addText();
  ASSERT_TRUE(agent().revise("Louder"));
  finish_run();

  EXPECT_TRUE(turn(3).revision);
  EXPECT_TRUE(turn(3).open);
  EXPECT_EQ(turn(1).status, "outOfDate");
  EXPECT_EQ(turn(3).status, "current");
  const std::string& prompt = script->prompts.back();
  EXPECT_NE(prompt.find("Original request:\nAdd a title"), std::string::npos) << prompt;
  EXPECT_NE(prompt.find("1. Shorter\n2. Louder"), std::string::npos) << prompt;
  EXPECT_NE(prompt.find("Second try."), std::string::npos) << prompt;
  EXPECT_NE(prompt.find("edited after the previous proposal"), std::string::npos) << prompt;
}

TEST_F(Agent, DiscardedReviewsDoNotComeBack) {
  agent().set_plan(true);
  answer_with_title("One");
  ask("Add a title");
  answer_with_title("Two");
  script->hold = true;
  ASSERT_TRUE(agent().revise("Shorter"));
  agent().discard();
  finish_run();
  EXPECT_FALSE(turn(1).open);
  EXPECT_FALSE(turn(2).open);
  EXPECT_EQ(turn(2).status, "current");  // it can still be opened by hand
  agent().openReview(2);
  EXPECT_TRUE(turn(2).open);
}

TEST_F(Agent, SendsTheBrief) {
  session().setBrief("  Two minutes, for beginners.  ");
  EXPECT_EQ(session().brief(), "Two minutes, for beginners.");
  answer({says("Hi.")});
  ask("Hello");
  EXPECT_NE(script->system.find("\nTwo minutes, for beginners.\n"), std::string::npos);
}

TEST_F(Agent, ListsWhatIsWorthChecking) {
  // The title stays after the picture ends, also after the model was asked about it.
  answer({calls("add_text", R"({"text": "End", "timeline_start_ms": 7000, "duration_ms": 2000})"),
          says("Added."), says("It should stay on black.")});
  ask("Add an end title");
  EXPECT_EQ(turn(1).reply, "It should stay on black.");
  ASSERT_EQ(turn(1).issues.size(), 1);
  const QVariantMap issue = turn(1).issues[0].toMap();
  EXPECT_EQ(issue["atMs"].toLongLong(), kLength);
  EXPECT_EQ(issue["text"], "Text ends at 9000 ms, after the last picture at 7521 ms.");
}

TEST_F(Agent, SaysWhatWentWrongAndRetries) {
  ask("Add a title");
  EXPECT_EQ(turn(1).state, "failed");
  EXPECT_TRUE(turn(1).reply.contains("Nothing was changed")) << turn(1).reply.toStdString();
  EXPECT_TRUE(turn(1).reply.contains("the server is busy")) << turn(1).reply.toStdString();
  answer_with_title("Intro");
  agent().again(1);
  finish_run();
  EXPECT_EQ(titles(), QStringList{"Intro"});
}

TEST_F(Agent, ShowsWhatARunDoesWithoutChangingItsRow) {
  script->hold = true;
  script->writing = true;
  answer_with_title("Intro");
  ASSERT_TRUE(agent().send("Add a title"));
  EXPECT_EQ(agent().activity(), "");
  int changed_rows = 0;
  QObject::connect(agent().turns(), &QAbstractItemModel::dataChanged, [&] { ++changed_rows; });
  ASSERT_TRUE(wait([&] { return agent().tokens() >= 1000; }));
  EXPECT_EQ(agent().activity(), "Cutting the pauses");
  EXPECT_EQ(changed_rows, 0);
  EXPECT_EQ(turn(1).tokens, 0);
  finish_run();
  EXPECT_GT(turn(1).tokens, 2000);
  EXPECT_TRUE(turn(1).token_details.startsWith("About: Sent "))
      << turn(1).token_details.toStdString();

  // A new run begins at 0, and one that is stopped keeps its tokens.
  script->hold = true;
  ASSERT_TRUE(agent().send("Again"));
  EXPECT_EQ(agent().tokens(), 0);
  EXPECT_EQ(agent().activity(), "");
  ASSERT_TRUE(wait([&] { return agent().tokens() >= 1000; }));
  agent().stop();
  ASSERT_TRUE(wait([&] { return !agent().busy(); }));
  EXPECT_EQ(turn(2).state, "failed");
  EXPECT_GT(turn(2).tokens, 1000);
}

TEST_F(Agent, SaysWhatTheTokensWereFor) {
  QLocale::setDefault(QLocale::c());
  LlmResponse reply = says("Hi.");
  reply.usage = {.sent = 31'200, .cached = 27'000, .written = 940};
  answer({reply});
  ask("Hello");
  EXPECT_EQ(turn(1).tokens, 5140);
  EXPECT_EQ(turn(1).token_details, "Sent 31200 (27000 cached) · Written 940");
}

TEST_F(Agent, CanBeStopped) {
  script->hold = true;
  ASSERT_TRUE(agent().send("Add a title"));
  agent().stop();
  ASSERT_TRUE(wait([&] { return !agent().busy(); }));
  EXPECT_EQ(turn(1).reply, "Stopped. Nothing was changed.");
  ASSERT_TRUE(agent().send("Add a title"));
  app.closeProject();  // must not wait for the model
  EXPECT_EQ(app.agent(), nullptr);
}

TEST_F(Agent, NeedsAKey) {
  app.settings()->removeKey();
  EXPECT_FALSE(agent().available());
  EXPECT_FALSE(agent().send("Add a title"));
  EXPECT_TRUE(said.last().contains("API key")) << said.last().toStdString();
}

// --- indexing ---

TEST_F(Agent, IndexesFilesByItself) {
  const auto index = [&] { return session().library()->media()->rows()[0].index_state; };
  // Without a speech model the transcript stays open.
  ASSERT_TRUE(wait([&] { return !app.indexer()->busy(); }));
  EXPECT_EQ(index(), "waiting");
  EXPECT_EQ(session().library()->media()->rows()[0].index_label, "Partly indexed");
  const editor::FootageLayers& layers = session().project().footage(footage.toStdString());
  EXPECT_TRUE(layers.silences.ready());
  ASSERT_TRUE(layers.captions.ready());
  EXPECT_EQ(layers.captions.ready()->captions.at(0), "A picture.");
  EXPECT_TRUE(layers.transcript.is_pending());

  const QUrl file = url(session().project().path());
  app.closeProject();
  ASSERT_TRUE(app.open(file));
  EXPECT_FALSE(app.indexer()->busy());  // nothing to do again
  EXPECT_TRUE(session().project().footage(footage.toStdString()).shots.ready());
}

TEST_F(Agent, GoesOnWithAnIndexThatWasInterrupted) {
  ASSERT_TRUE(wait([&] { return !app.indexer()->busy(); }));
  script->captions = 1;
  session().library()->put_footage(footage.toStdString(),
                                   {.transcript = {.status = editor::LayerStatus::skipped}});
  app.indexer()->retry(footage);
  const auto row = [&] { return session().library()->media()->rows()[0]; };
  ASSERT_TRUE(wait([&] { return script->captions < 0; }));  // one described, another under way
  ASSERT_TRUE(wait([&] { return row().index_label.startsWith("Descriptions"); }));
  const QUrl file = url(session().project().path());
  app.closeProject();  // sooner than captions are saved while they are made
  script->captions = 1000;

  auto project = editor::Project::open(file.toLocalFile().toStdString());
  const auto captions = project.footage(footage.toStdString()).captions;
  EXPECT_EQ(captions.status, editor::LayerStatus::running);
  ASSERT_TRUE(captions.data);
  EXPECT_EQ(std::ranges::count(captions.data->captions, std::optional<std::string>("A picture.")),
            1);
}

TEST_F(Editor, ShowsHowFarAnIndexGoes) {
  ASSERT_TRUE(wait([&] { return !app.indexer()->busy(); }));
  session().library()->put_footage(
      footage.toStdString(),
      {.silences = {.status = editor::LayerStatus::ready, .data = editor::SilencesData{}},
       .transcript = {.status = editor::LayerStatus::running,
                      .data = editor::TranscriptData{},
                      .covered_ms = 5000}});
  const auto row = [&] { return session().library()->media()->rows()[0]; };
  EXPECT_EQ(row().index_label, "Partly indexed");
  EXPECT_TRUE(row().index_detail.contains("Transcript: waiting, up to 0:05"))
      << row().index_detail.toStdString();
  session().library()->show_indexing(footage.toStdString(), "Speech 66 %");
  session().library()->show_heard("and then");
  EXPECT_EQ(row().heard, "and then");
  EXPECT_EQ(session().library()->media()->rows()[1].heard, "");
}

TEST_F(Editor, CaptionsWaitForAKey) {
  app.settings()->set_connect(
      [](const QString&, const QString&, const std::string&, const editor::StopFlag*) {
        return std::make_unique<ScriptedLlm>();
      });
  ASSERT_TRUE(wait([&] { return !app.indexer()->busy(); }));
  const auto captions = [&]() -> const auto& {
    return session().project().footage(footage.toStdString()).captions;
  };
  EXPECT_TRUE(captions().is_pending());
  app.settings()->save({}, {}, {}, false, "secret");
  ASSERT_TRUE(wait([&] { return !app.indexer()->busy(); }));
  EXPECT_TRUE(captions().ready());
}

// --- settings ---

TEST(ModelSettings, KeepsTheKeyOutOfThePreferences) {
  QSettings().clear();
  auto keys = std::make_unique<FakeKeys>();
  const FakeKeys& store = *keys;
  editor::ModelSettings settings(std::move(keys));
  EXPECT_FALSE(settings.has_key());
  EXPECT_EQ(settings.save("https://example.com/v1/", "big-model", "", true, " secret "), "");
  EXPECT_EQ(store.stored, "secret");
  EXPECT_EQ(settings.server(), "https://example.com/v1");
  EXPECT_EQ(settings.agent_model(), "big-model");
  EXPECT_EQ(settings.vision_model(), "claude-haiku-5-5");  // the default
  EXPECT_TRUE(settings.agent_sees_images());
  for (const QString& name : QSettings().allKeys()) {
    EXPECT_FALSE(QSettings().value(name).toString().contains("secret")) << name.toStdString();
  }
  settings.save("", "big-model", "", true, "");
  EXPECT_EQ(store.stored, "secret");  // an empty field changes nothing
  settings.removeKey();
  EXPECT_FALSE(settings.has_key());
  QSettings().clear();
}

TEST(ModelSettings, RefusesServersThatWouldLeakTheKey) {
  editor::ModelSettings settings(std::make_unique<FakeKeys>());
  for (const char* bad :
       {"http://example.com/v1", "example.com", "ftp://example.com", "https://"}) {
    EXPECT_NE(settings.save(bad, "", "", false, "secret"), "") << bad;
  }
  EXPECT_FALSE(settings.has_key());
  EXPECT_EQ(settings.save("http://localhost:8080/v1", "", "", false, ""), "");
  QSettings().clear();
}

TEST(ModelSettings, TestsWithoutSaving) {
  editor::ModelSettings settings(std::make_unique<FakeKeys>());
  settings.test("https://example.com/v1", "m", "");
  EXPECT_EQ(settings.test_state(), "failed");
  std::string used;
  settings.set_connect(
      [&](const QString&, const QString&, const std::string& key, const editor::StopFlag*) {
        used = key;
        return std::make_unique<ScriptedLlm>();
      });
  settings.test("https://example.com/v1", "m", "secret");
  ASSERT_TRUE(wait([&] { return settings.test_state() != "running"; }));
  EXPECT_EQ(settings.test_state(), "ok");
  EXPECT_EQ(used, "secret");
  EXPECT_FALSE(settings.has_key());
}

// --- the speech model ---

class SpeechDownload : public testing::Test {
 protected:
  void SetUp() override {
    fs::remove_all(target());
    fs::create_directories(source);
    std::ofstream(source / "model.bin") << "hello";
    std::ofstream(source / "vad.bin") << "";
  }
  void TearDown() override {
    fs::remove_all(target());
    fs::remove_all(source);
  }
  static fs::path target() {
    return fs::path(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
                        .toStdString()) /
           "models";
  }
  std::vector<editor::SpeechModel::File> files(const char* hash) const {
    return {{"model.bin", url(source / "model.bin"), hash, 5},
            {"vad.bin", url(source / "vad.bin"),
             "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", 0}};
  }
  fs::path source = fs::temp_directory_path() / ("speech-test-" + std::to_string(getpid()));
};

TEST_F(SpeechDownload, KeepsCompleteFiles) {
  editor::SpeechModel speech(
      files("2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"));
  EXPECT_FALSE(speech.ready());
  speech.download();
  ASSERT_TRUE(wait([&] { return !speech.downloading(); }));
  EXPECT_EQ(speech.error(), "");
  EXPECT_TRUE(speech.ready());
  EXPECT_DOUBLE_EQ(speech.progress(), 1);
  EXPECT_TRUE(editor::SpeechModel(files("")).ready());  // found again
}

TEST_F(SpeechDownload, RefusesDamagedFiles) {
  editor::SpeechModel speech(files("0000"));
  speech.download();
  ASSERT_TRUE(wait([&] { return !speech.downloading(); }));
  EXPECT_FALSE(speech.ready());
  EXPECT_TRUE(speech.error().contains("damaged")) << speech.error().toStdString();
  EXPECT_FALSE(fs::exists(speech.model()));
}

}  // namespace
