// The real window, driven with made-up mouse and key events. SCREENSHOTS=<folder> keeps pictures.
#include <gtest/gtest.h>
#include <unistd.h>

#include <QDir>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSettings>
#include <QStandardPaths>
#include <QTest>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <set>
#include <thread>

#include "app/app_controller.hpp"
#include "app/editor/timeline_controller.hpp"
#include "document/effects.hpp"
#include "document/generic.hpp"
#include "document/masks.hpp"

namespace {

namespace fs = std::filesystem;

const fs::path kMedia = fs::path(FIXTURES_DIR) / "media";
QStringList warnings;

/// Tests must never touch the user's Keychain.
struct FakeKeys : editor::KeyStore {
  bool has_key() const override { return true; }
  std::optional<std::string> key() const override { return "secret"; }
  bool set_key(const std::string&) override { return false; }
};

class Application : public testing::Environment {
  void SetUp() override {
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    static int count = 1;
    static char name[] = "window_tests";
    static char* arguments[] = {name};
    new QGuiApplication(count, arguments);  // never deleted: Qt can't be taken down after main()
    QCoreApplication::setOrganizationName(QStringLiteral("video-editor-tests"));
    QCoreApplication::setApplicationName(QString::number(getpid()));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    // No downloaded speech model, no real language model.
    QStandardPaths::setTestModeEnabled(true);
    for (const char* name : {"NRP_BASE_URL", "WHISPER_CPP_MODEL", "WHISPER_CPP_VAD_MODEL"}) {
      qputenv(name, "");
    }
    QQuickStyle::setStyle(QStringLiteral("Basic"));
  }
  void TearDown() override {
    QFile::remove(QSettings().fileName());
    QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation)).removeRecursively();
  }
};
const auto* const kApplication = testing::AddGlobalTestEnvironment(new Application);

QUrl url(const fs::path& path) {
  return QUrl::fromLocalFile(QString::fromStdString(path.string()));
}

/// Adds a title, however often it is asked. Its answer arrives in part first, and the rest waits
/// while `hold` is set.
struct TitleModel : editor::LlmClient {
  static inline std::atomic<bool> hold = false;

  editor::LlmResponse complete(const std::vector<editor::Message>& messages,
                               const std::vector<rfl::Generic>& tools, editor::Deadline,
                               const editor::OnWriting& on_writing) override {
    if (tools.empty()) return {.content = "A test picture.", .tool_calls = {}};
    if (messages.size() > 2) return {.content = "I added the title “Intro”.", .tool_calls = {}};
    const editor::LlmResponse answer = {
        .content = "Adding a title so that it starts well.",
        .tool_calls = {{"1", "add_text",
                        R"({"text": "Intro", "timeline_start_ms": 4000, "duration_ms": 2000})"}},
        .usage = editor::TokenUsage{.sent = 15'788, .cached = 12'000, .written = 93}};
    on_writing({.so_far = answer, .bytes = 400});
    while (hold) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    return answer;
  }
};

class Window : public testing::Test {
 protected:
  void SetUp() override {
    folder = fs::temp_directory_path() / ("window-test-" + std::to_string(getpid()));
    fs::remove_all(folder);
    fs::create_directories(folder);
    app.settings()->set_connect([](const auto&...) { return std::make_unique<TitleModel>(); });
    QObject::connect(&engine, &QQmlEngine::warnings, [](const QList<QQmlError>& errors) {
      for (const QQmlError& error : errors) warnings << error.toString();
    });
    warnings.clear();
    engine.setInitialProperties({{"app", QVariant::fromValue(&app)}});
    engine.loadFromModule("Editor", "Main");
    ASSERT_FALSE(engine.rootObjects().isEmpty());
    window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    ASSERT_TRUE(QTest::qWaitForWindowExposed(window));
  }
  void TearDown() override {
    app.closeProject();
    fs::remove_all(folder);
    EXPECT_EQ(warnings.join("\n").toStdString(), "");
  }

  editor::EditorSession& session() { return *app.session(); }

  /// A project with the fixture files, one clip and one text.
  void open_example() {
    ASSERT_TRUE(app.create(url(folder / "Holiday"), 1280, 720, 30));
    session().library()->addFiles({url(kMedia / "footage.mkv"), url(kMedia / "sound.m4a")});
    ASSERT_TRUE(QTest::qWaitFor([&] { return session().library()->media()->rowCount() == 2; }));
    session().addToTimeline(session().library()->media()->rows()[0].id);
    session().addText();
    QTest::qWait(300);
  }

  void screenshot(const char* name) {
    const QString target = qEnvironmentVariable("SCREENSHOTS");
    if (target.isEmpty()) return;
    QTest::qWait(300);
    window->grabWindow().save(target + "/" + name + ".png");
  }

  QPoint scene(const QQuickItem* item, QPointF at) const { return item->mapToScene(at).toPoint(); }

  void type(const char* text) {
    for (; *text; ++text) QTest::keyClick(window, *text);
  }

  /// Also finds what a Repeater made, which has no parent but the item it is shown in.
  QQuickItem* named(const QString& name) const {
    std::function<QQuickItem*(QQuickItem*)> look = [&](QQuickItem* item) -> QQuickItem* {
      if (item->objectName() == name) return item;
      for (QQuickItem* child : item->childItems()) {
        if (QQuickItem* found = look(child)) return found;
      }
      return nullptr;
    };
    return look(window->contentItem());
  }

  template <class T>
  T* find() const {
    std::function<T*(QQuickItem*)> look = [&](QQuickItem* item) -> T* {
      if (auto* found = qobject_cast<T*>(item)) return found;
      for (QQuickItem* child : item->childItems()) {
        if (T* found = look(child)) return found;
      }
      return nullptr;
    };
    return look(window->contentItem());
  }
  /// Where the tracks begin.
  QPoint tracks() const {
    auto* controller = window->findChild<editor::TimelineController*>();
    auto* panel = qobject_cast<QQuickItem*>(controller->parent());
    return scene(panel, {188, 38 + 1 + 28 + 1});
  }

  fs::path folder;
  editor::AppController app{std::make_unique<FakeKeys>()};
  QQmlApplicationEngine engine;
  QQuickWindow* window = nullptr;
};

TEST_F(Window, ShowsTheProjects) {
  screenshot("start");
  open_example();
  screenshot("editor");
  app.closeProject();
  QTest::qWait(100);
  screenshot("start-with-recent");
}

TEST_F(Window, OpensOnTheAgent) {
  const auto shown = [&](const char* name) {
    auto* item = window->findChild<QQuickItem*>(QString::fromLatin1(name));
    return item && item->isVisible();
  };
  open_example();
  EXPECT_TRUE(shown("briefButton"));
  EXPECT_FALSE(shown("inspector"));

  // No text field has the focus, so keys still edit.
  const int steps = session().history()->rowCount();
  QTest::keyClick(window, Qt::Key_T);
  EXPECT_EQ(session().history()->rowCount(), steps + 1);

  QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);
  EXPECT_TRUE(shown("inspector"));
  EXPECT_FALSE(shown("briefButton"));

  // Another project starts on the agent again.
  app.closeProject();
  QTest::qWait(100);
  ASSERT_TRUE(app.create(url(folder / "Second"), 1280, 720, 30));
  QTest::qWait(300);
  EXPECT_TRUE(shown("briefButton"));
  EXPECT_FALSE(shown("inspector"));
}

TEST_F(Window, TalksWithTheAgent) {
  open_example();
  editor::AgentController& agent = *app.agent();
  const auto done = [&] { return !agent.busy(); };
  const auto turn = [&](std::size_t i) { return agent.turns()->rows().at(i); };
  agent.set_plan(false);

  QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
  screenshot("agent-empty");
  auto* brief = window->findChild<QQuickItem*>(QStringLiteral("brief"));
  ASSERT_NE(brief, nullptr);
  brief->setVisible(true);
  brief->forceActiveFocus();
  type("short and calm");
  screenshot("agent-brief");
  brief->setVisible(false);
  EXPECT_EQ(session().brief(), "short and calm");
  auto* request = window->findChild<QQuickItem*>(QStringLiteral("agentRequest"));
  ASSERT_NE(request, nullptr);
  request->forceActiveFocus();
  type("add a title");
  EXPECT_EQ(session().history()->rowCount(), 2);  // typing T or S edits nothing
  QTest::keyClick(window, Qt::Key_Return, Qt::ControlModifier);
  ASSERT_TRUE(QTest::qWaitFor(done));
  ASSERT_EQ(agent.turns()->rowCount(), 1);
  EXPECT_EQ(turn(0).prompt, "add a title");
  EXPECT_EQ(session().history()->rowCount(), 3);
  EXPECT_EQ(request->property("text").toString(), "");
  screenshot("agent-normal");

  QTest::keyClick(window, Qt::Key_Backtab, Qt::ShiftModifier);
  EXPECT_TRUE(agent.plan());
  type("another");
  TitleModel::hold = true;
  QTest::keyClick(window, Qt::Key_Return, Qt::ControlModifier);
  EXPECT_TRUE(QTest::qWaitFor([&] { return agent.tokens() > 0; }));
  EXPECT_EQ(agent.activity(), "Adding a title so that it starts well.");
  screenshot("agent-running");
  TitleModel::hold = false;
  ASSERT_TRUE(QTest::qWaitFor(done));
  EXPECT_TRUE(turn(1).open);
  agent.showProposed(true);
  screenshot("agent-review");
  EXPECT_EQ(turn(1).issues.size(), 0);
  agent.apply();
  EXPECT_EQ(turn(1).status, "applied");
  screenshot("agent-applied");
}

TEST_F(Window, DrawsNewPicturesWhilePlaying) {
  if (QGuiApplication::platformName() == "offscreen") {
    GTEST_SKIP() << "nothing is drawn here; run with QT_QPA_PLATFORM=cocoa";
  }
  open_example();
  session().playback()->togglePlaying();
  if (!session().playback()->playing()) GTEST_SKIP() << "this machine has no sound output";
  // Red for two seconds, then a test picture, then blue.
  std::set<QRgb> colours;
  std::string seen;
  const QPoint middle(window->width() / 2, window->height() / 4);
  while (session().playback()->playing() && session().playback()->playhead_ms() < 5000) {
    QTest::qWait(500);
    const QImage picture = window->grabWindow();
    const QRgb colour = picture.pixel(middle * picture.devicePixelRatio());
    colours.insert(colour);
    seen += std::to_string(session().playback()->playhead_ms()) + " " +
            QColor(colour).name().toStdString() + "; ";
  }
  EXPECT_GE(colours.size(), 2U) << seen;
}

TEST_F(Window, HasSettings) {
  QTest::keyClick(window, Qt::Key_Comma, Qt::ControlModifier);
  QTest::qWait(300);
  screenshot("settings");
  auto* limit = window->findChild<QObject*>("madeLimit");
  ASSERT_TRUE(limit);
  EXPECT_EQ(limit->property("displayText"), "20 GB");
}

TEST_F(Window, EditsWithTheMouseAndKeys) {
  open_example();
  QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);  // the inspector
  const QPoint main_row = tracks() + QPoint(100, 28 + 64 + 32);
  QTest::mouseClick(window, Qt::LeftButton, {}, main_row);
  EXPECT_EQ(session().selection()["kind"], "clip");
  screenshot("clip-selected");
  session().changeClip({{"speed_percent", 50}, {"ripple", true}, {"scale_percent", 40}});
  screenshot("clip-changed");
  EXPECT_EQ(session().selection()["speedPercent"], 50);
  session().undo();
  session().playback()->seek(2000);
  QTest::keyClick(window, Qt::Key_S);
  EXPECT_EQ(session().history()->rowCount(), 3);
  const auto& tracks_shown = session().tracks()->rows();
  const auto main = std::ranges::find(tracks_shown, true, &editor::TrackRow::is_main);
  ASSERT_NE(main, tracks_shown.end());
  session().select(main->items->rows()[1].id);
  session().changeTransition({{"type", "dissolve"}, {"duration_ms", 1500}});
  session().setKeyframe("scale_percent", 100);
  session().playback()->seek(4000);
  session().setKeyframe("scale_percent", 60);
  EXPECT_EQ(session().selection()["scalePercent"], 60.0);
  auto* panel = window->findChild<QQuickItem*>("inspector");
  ASSERT_TRUE(panel);
  QTest::qWait(100);  // until the new heights are known
  panel->setProperty("contentY", 900);
  screenshot("animated");
  session().undo();
  session().undo();
  session().playback()->seek(2000);
  EXPECT_EQ(session().selection()["transitionMs"], 1500);
  QTest::qWait(100);
  panel->setProperty("contentY", panel->property("contentHeight").toDouble() - panel->height());
  screenshot("transition");
  session().undo();
  session().changeEffects({QVariantMap{{"type", "grain"}, {"amount_percent", 60}},
                           QVariantMap{{"type", "glow"}, {"enabled", true}},
                           QVariantMap{{"type", "blur"}, {"enabled", false}}});
  const QVariantList effects = session().selection()["effects"].toList();
  ASSERT_EQ(effects.size(), 3);
  EXPECT_EQ(effects[0].toMap()["type"], "grain");
  EXPECT_EQ(effects[1].toMap()["type"], "glow");
  EXPECT_EQ(effects[0].toMap()["settings"].toList()[0].toMap()["value"], 60);
  EXPECT_EQ(effects[2].toMap()["enabled"], false);
  QTest::qWait(100);
  auto* add = window->findChild<QQuickItem*>("addEffect");
  ASSERT_TRUE(add);
  panel->setProperty("contentY", add->mapToItem(panel, {0, 0}).y() +
                                     panel->property("contentY").toDouble() - panel->height() + 60);
  QTest::qWait(100);
  screenshot("effects");
  const QPoint button = add->mapToScene({add->width() / 2, add->height() / 2}).toPoint();
  QTest::mouseClick(window, Qt::LeftButton, {}, button);
  QTest::qWait(100);
  screenshot("effect-menu");
  auto* menu = window->findChild<QObject*>("effectMenu");
  ASSERT_TRUE(menu);
  QQuickItem* first = nullptr;
  QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem*, first), Q_ARG(int, 0));
  ASSERT_TRUE(first);
  QTest::mouseClick(window, Qt::LeftButton, {},
                    first->mapToScene({first->width() / 2, first->height() / 2}).toPoint());
  const auto shown = [&] {
    QStringList types;
    for (const QVariant& effect : session().selection()["effects"].toList()) {
      types << effect.toMap()["type"].toString();
    }
    return types.join(" ").toStdString();
  };
  EXPECT_EQ(shown(), "grain glow blur exposure");  // the first type of the table, at the end
  // What the buttons and sliders of a row call.
  QQuickItem* section = add->parentItem();
  QMetaObject::invokeMethod(section, "move", Q_ARG(QVariant, 3), Q_ARG(QVariant, 2));
  EXPECT_EQ(shown(), "grain glow exposure blur");
  QMetaObject::invokeMethod(section, "change", Q_ARG(QVariant, 1), Q_ARG(QVariant, "size_percent"),
                            Q_ARG(QVariant, 77));
  EXPECT_EQ(
      session().selection()["effects"].toList()[1].toMap()["settings"].toList()[1].toMap()["value"],
      77);
  QMetaObject::invokeMethod(section, "remove", Q_ARG(QVariant, 0));
  EXPECT_EQ(shown(), "glow exposure blur");
  for (int i = 0; i < 4; ++i) session().undo();
  EXPECT_EQ(shown(), "grain glow blur");
  session().undo();
  EXPECT_TRUE(session().selection()["effects"].toList().isEmpty());
  QTest::qWait(100);
  session().select("");
  QTest::mouseClick(window, Qt::LeftButton, {}, main_row);
  QTest::keyClick(window, Qt::Key_Backspace, Qt::ShiftModifier);
  EXPECT_EQ(session().history()->rowCount(), 4);
  QTest::keyClick(window, Qt::Key_Left);
  EXPECT_EQ(session().playback()->playhead_ms(), 1967);
}

TEST_F(Window, ImprovesAClip) {
  open_example();
  QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);  // the inspector
  QTest::mouseClick(window, Qt::LeftButton, {}, tracks() + QPoint(100, 28 + 64 + 32));
  auto* panel = window->findChild<QQuickItem*>("inspector");
  auto* slider = window->findChild<QQuickItem*>("stabilise");
  auto* smooth = window->findChild<QQuickItem*>("smoothMotion");
  auto* state = window->findChild<QQuickItem*>("improveState");
  ASSERT_TRUE(panel && slider && smooth && state);
  EXPECT_FALSE(smooth->isVisible());  // at full speed there is nothing to do
  QTest::qWait(100);
  panel->setProperty("contentY", slider->mapToItem(panel, {0, 0}).y() - 100);
  QMetaObject::invokeMethod(slider, "commit", Q_ARG(QVariant, 50));
  EXPECT_EQ(session().selection()["stabilisePercent"], 50);
  EXPECT_TRUE(state->isVisible());
  screenshot("improving");
  // The bar on the clip goes when the file is there.
  EXPECT_TRUE(QTest::qWaitFor([&] { return !state->isVisible(); }, 30'000));

  // An area over something in the picture may be off now; one that moves isn't possible at all.
  auto* note = window->findChild<QQuickItem*>("stabiliseNote");
  ASSERT_TRUE(note);
  EXPECT_EQ(note->property("text"), "Cuts off 11 % of the width and height");
  session().changeEffects({QVariantMap{{"type", "blur"}}}, "add");
  session().changeMask({}, 0);
  EXPECT_EQ(note->property("text"),
            "Cuts off 11 % of the width and height. Check the areas of effects: the picture moves");
  EXPECT_EQ(slider->property("readOnly"), false);
  QMetaObject::invokeMethod(slider, "commit", Q_ARG(QVariant, 0));
  const auto place = [](int at, int x) {
    return editor::object({{"at_ms", at},
                           {"x_percent", x},
                           {"y_percent", 50},
                           {"width_percent", 20},
                           {"height_percent", 20}});
  };
  ASSERT_TRUE(session().edit(
      {{"set_mask",
        editor::object(
            {{"clip_ids", rfl::Generic::Array{session().selected_id().toStdString()}},
             {"mask", editor::object({{"areas", rfl::Generic::Array{editor::object(
                                                    {{"shape", "ellipse"},
                                                     {"places", rfl::Generic::Array{
                                                                    place(0, 20),
                                                                    place(1000, 80)}}})}}})}})}}));
  EXPECT_EQ(slider->property("readOnly"), true);
  EXPECT_EQ(note->property("text"), "Not together with blurred faces or moving masks");
  session().changeClip({{"speed_percent", 25}});
  EXPECT_TRUE(smooth->isVisible());
  EXPECT_EQ(smooth->property("possible"), session().can_smooth_motion());
}

TEST_F(Window, ShowsBlurredFacesOfSeveralClips) {
  open_example();
  ASSERT_TRUE(QTest::qWaitFor([&] { return !app.indexer()->busy(); }, 20'000));
  editor::Face face{.id = 1};
  for (int at = 0; at <= 2000; at += 200) {
    face.boxes.push_back({.at_ms = at, .x = 500, .y = 500, .width = 100, .height = 200});
  }
  editor::FootageLayers layers;
  layers.faces = editor::Layer<editor::FacesData>{.status = editor::LayerStatus::ready,
                                                  .data = editor::FacesData{.faces = {face}}};
  const auto file = session().library()->media()->rows()[0].id;
  session().library()->put_footage(file.toStdString(), layers);
  session().playback()->seek(4000);
  const auto clips = [&] { return *editor::clips_of(editor::main_track(session().document())); };
  session().select(QString::fromStdString(clips()[0].id));
  session().split();
  ASSERT_EQ(clips().size(), 2U);
  const QString first = QString::fromStdString(clips()[0].id);
  const QString second = QString::fromStdString(clips()[1].id);
  session().select(first);
  session().blurFaces();
  ASSERT_EQ(editor::effects_of(clips()[0]).size(), 1U);

  QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);  // the inspector
  session().select(first);
  auto* row = named("blurredFaces");
  ASSERT_TRUE(row);
  EXPECT_FALSE(row->isVisible());  // with one clip it is in the list
  // The clip selected last has none.
  session().toggleSelected(second);
  QTest::qWait(100);
  EXPECT_TRUE(row->isVisible());
  screenshot("blurred-faces");
  QMetaObject::invokeMethod(named("showFaces"), "clicked");
  EXPECT_TRUE(editor::effects_of(clips()[0]).empty());
  EXPECT_FALSE(row->isVisible());
}

TEST_F(Window, AddsAPictureAndAShape) {
  open_example();
  session().library()->addFiles({url(kMedia / "turned.jpg")});
  const auto* media = session().library()->media();
  ASSERT_TRUE(QTest::qWaitFor([&] { return media->rowCount() == 3; }));
  session().playback()->seek(session().duration());
  session().addToTimeline(media->rows()[2].id);
  QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);  // the inspector
  screenshot("picture");

  const int steps = session().history()->rowCount();
  auto* button = window->findChild<QQuickItem*>("shapeButton");
  ASSERT_TRUE(button);
  QTest::mouseClick(window, Qt::LeftButton, {},
                    scene(button, {button->width() / 2, button->height() / 2}));
  QTest::qWait(100);
  screenshot("shape-menu");
  auto* menu = window->findChild<QObject*>("shapeMenu");
  ASSERT_TRUE(menu);
  QQuickItem* first = nullptr;
  QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem*, first), Q_ARG(int, 0));
  ASSERT_TRUE(first);
  QTest::mouseClick(window, Qt::LeftButton, {},
                    scene(first, {first->width() / 2, first->height() / 2}));
  QTest::qWait(100);
  EXPECT_EQ(session().history()->rowCount(), steps + 1);
  EXPECT_EQ(session().selection()["shape"], "rectangle");

  // A field that takes decimals: typed, and left untouched.
  auto* height = window->findChild<QQuickItem*>("shapeHeight");
  ASSERT_TRUE(height);
  auto* field = height->findChild<QQuickItem*>("valueField");
  ASSERT_TRUE(field);
  field->forceActiveFocus();
  QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
  type("1.5");
  QTest::keyClick(window, Qt::Key_Return);
  EXPECT_EQ(session().selection()["heightPercent"], 1.5);
  EXPECT_EQ(field->property("text"), "1.5");
  field->forceActiveFocus();
  QTest::keyClick(window, Qt::Key_Return);
  EXPECT_EQ(session().history()->rowCount(), steps + 2);
  screenshot("shape");

  for (int i = 0; i < 3; ++i) session().undo();
  EXPECT_EQ(session().history()->rowCount(), steps + 2);  // undone ones stay listed
  EXPECT_TRUE(session().can_redo());
  for (const editor::TrackRow& track : session().tracks()->rows()) {
    EXPECT_EQ(track.items->rowCount(), track.kind == "audio" ? 0 : 1);
  }
}

TEST_F(Window, EveryMenuEntryOfAClipWorks) {
  open_example();
  const auto main = [&]() -> const std::vector<editor::ItemRow>& {
    const auto& shown = session().tracks()->rows();
    return std::ranges::find(shown, true, &editor::TrackRow::is_main)->items->rows();
  };
  const auto entry = [&](const char* text) -> QObject* {
    for (QObject* found : engine.rootObjects().first()->findChildren<QObject*>()) {
      if (found->inherits("QQuickAction") && found->property("text") == text) return found;
    }
    return nullptr;
  };
  // The clip is split at 2 and 5 s; the middle part is selected for each entry.
  for (const char* text :
       {"Duplicate", "Split All Tracks at Playhead", "Trim Start to Playhead",
        "Trim End to Playhead", "Extend to Playhead", "Roll Nearest Cut to Playhead",
        "Slip One Frame Earlier", "Slip One Frame Later", "Slide One Frame Earlier",
        "Slide One Frame Later", "Join With the One Before", "Switch Off"}) {
    SCOPED_TRACE(text);
    session().select(main()[0].id);  // not the title, which S would split
    for (const int at : {2000, 5000}) {
      session().playback()->seek(at);
      session().split();
    }
    ASSERT_EQ(main().size(), 3U);
    session().select(main()[1].id);
    session().playback()->seek(3000);
    QObject* action = entry(text);
    ASSERT_TRUE(action);
    EXPECT_TRUE(action->property("enabled").toBool());
    const auto edits = session().history()->rowCount();
    QMetaObject::invokeMethod(action, "trigger");
    EXPECT_EQ(session().history()->rowCount(), edits + 1);
    for (int i = 0; i < 3; ++i) session().undo();
    ASSERT_EQ(main().size(), 1U);
  }
  // The menu of files: the first can replace the clip, the sound can't.
  session().select(main()[0].id);
  auto* menu = window->findChild<QObject*>("replaceMenu");
  ASSERT_TRUE(menu);
  EXPECT_TRUE(entry("footage.mkv")->property("enabled").toBool());
  EXPECT_FALSE(entry("sound.m4a")->property("enabled").toBool());
}

TEST_F(Window, CutsOutAPartOfThePicture) {
  open_example();
  QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);  // the inspector
  const QPoint main_row = tracks() + QPoint(60, 28 + 64 + 32);
  const auto clips = [&] {
    std::vector<editor::Clip> result;
    for (const editor::Track& track : session().document().tracks) {
      const auto* clips = editor::clips_of(track);
      if (clips && editor::is_video(track)) {
        result.insert(result.end(), clips->begin(), clips->end());
      }
    }
    return result;
  };
  const auto place = [](const std::optional<editor::Mask>& mask) {
    return mask ? mask->areas.at(0).places.at(0) : editor::AreaPlace{.width = -1};
  };
  QTest::mouseClick(window, Qt::LeftButton, {}, main_row);
  session().changeMask({{"shape", "ellipse"}, {"width", 33.4}, {"height", 50}});
  EXPECT_EQ(place(clips()[0].mask.value()).width, 334);
  auto* panel = window->findChild<QQuickItem*>("inspector");
  const auto show = [&](const QQuickItem* item) {
    QTest::qWait(100);
    panel->setProperty("contentY", item->mapToItem(panel, {0, 0}).y() +
                                       panel->property("contentY").toDouble() - 60);
    QTest::qWait(100);
  };
  show(window->findChild<QQuickItem*>("crop"));
  screenshot("crop");

  // The middle handle, dragged by a quarter of the canvas to the left.
  auto* handle = named("maskHandle11");
  ASSERT_TRUE(handle);
  auto* outline = handle->parentItem()->parentItem();
  const QPoint from = scene(handle, {handle->width() / 2, handle->height() / 2});
  const int by = static_cast<int>(outline->width() / 4);
  QTest::mousePress(window, Qt::LeftButton, {}, from);
  QTest::mouseMove(window, from - QPoint(by / 2, 0));
  QTest::mouseMove(window, from - QPoint(by, 0));
  QTest::mouseRelease(window, Qt::LeftButton, {}, from - QPoint(by, 0));
  EXPECT_NEAR(place(clips()[0].mask.value()).x, 250, 3);
  EXPECT_EQ(place(clips()[0].mask.value()).y, 500);
  EXPECT_EQ(place(clips()[0].mask.value()).width, 334);

  // The lower right corner: the upper left one stays.
  QTest::qWait(50);
  auto* corner = named("maskHandle22");
  ASSERT_TRUE(corner);
  const auto before = place(clips()[0].mask.value());
  const QPoint start = scene(corner, {corner->width() / 2, corner->height() / 2});
  const QPoint to = start + QPoint(static_cast<int>(outline->width() / 10), 0);
  QTest::mousePress(window, Qt::LeftButton, {}, start);
  QTest::mouseMove(window, start + QPoint(5, 0));
  QTest::mouseMove(window, to);
  QTest::mouseRelease(window, Qt::LeftButton, {}, to);
  const auto after = place(clips()[0].mask.value());
  EXPECT_NEAR(after.width, 434, 4);
  EXPECT_NEAR(after.height, 500, 2);
  EXPECT_NEAR(after.x - after.width / 2, before.x - before.width / 2, 3);

  session().changeMask({{"feather", 20}});
  EXPECT_EQ(place(clips()[0].mask.value()).width, after.width);
  session().removeMask();
  EXPECT_FALSE(clips()[0].mask.value());

  // Of two blurs the second is limited. It keeps its mask when it is changed, and when the first
  // goes.
  session().changeEffects({QVariantMap{{"type", "blur"}, {"amount_percent", 10}},
                           QVariantMap{{"type", "blur"}, {"amount_percent", 50}}});
  QTest::qWait(50);
  auto* only_here = named("onlyHere1");
  ASSERT_TRUE(only_here);
  QMetaObject::invokeMethod(only_here, "clicked");
  const auto masks = [&](std::size_t clip) {
    std::string result;
    const std::vector<editor::Clip> all = clips();
    for (const editor::Effect& effect : editor::effects_of(all[clip])) {
      result += effect.mask.value() ? "m" : "-";
    }
    return result;
  };
  EXPECT_TRUE(only_here->isEnabled());  // with one clip it is clear which blur is meant
  EXPECT_EQ(masks(0), "-m");
  EXPECT_EQ(session().property("shownMask"), 1);
  show(only_here);
  screenshot("only-here");
  QQuickItem* section = window->findChild<QQuickItem*>("addEffect")->parentItem();
  QMetaObject::invokeMethod(section, "change", Q_ARG(QVariant, 1),
                            Q_ARG(QVariant, "amount_percent"), Q_ARG(QVariant, 70));
  EXPECT_EQ(masks(0), "-m");
  QMetaObject::invokeMethod(section, "remove", Q_ARG(QVariant, 0));
  EXPECT_EQ(masks(0), "m");
  EXPECT_EQ(session().property("shownMask"), -1);

  // For two clips "Only here" names the type, which must be there once in each.
  session().playback()->seek(3000);
  QTest::keyClick(window, Qt::Key_S, Qt::ShiftModifier);
  ASSERT_EQ(clips().size(), 2U);
  QTest::mouseClick(window, Qt::LeftButton, {}, main_row);
  QTest::mouseClick(window, Qt::LeftButton, Qt::ControlModifier, main_row + QPoint(120, 0));
  session().removeMask(0);
  EXPECT_EQ(masks(0) + masks(1), "--");
  QTest::qWait(50);
  only_here = named("onlyHere0");
  ASSERT_TRUE(only_here);
  EXPECT_TRUE(only_here->isEnabled());
  QMetaObject::invokeMethod(only_here, "clicked");
  EXPECT_EQ(masks(0) + masks(1), "mm");
}

TEST_F(Window, CutsOutAPerson) {
  open_example();
  QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);  // the inspector
  QTest::mouseClick(window, Qt::LeftButton, {}, tracks() + QPoint(60, 28 + 64 + 32));
  const auto clip = [&] {
    const auto id = session().selected_id().toStdString();
    return *editor::find_clip_in(session().document(), id);
  };
  const auto shape = [](const std::optional<editor::Mask>& mask) {
    return mask ? mask->areas.at(0).shape.name() : std::string();
  };
  auto* crop = window->findChild<QQuickItem*>("crop");
  ASSERT_TRUE(crop);
  const auto choose = [&](const char* value) {
    std::function<QQuickItem*(QQuickItem*)> look = [&](QQuickItem* item) -> QQuickItem* {
      if (item->objectName() == "maskShape") return item;
      for (QQuickItem* child : item->childItems()) {
        if (QQuickItem* found = look(child)) return found;
      }
      return nullptr;
    };
    QMetaObject::invokeMethod(look(crop), "chosen", Q_ARG(QVariant, QString(value)));
    QTest::qWait(50);
  };
  session().changeMask({{"shape", "ellipse"}, {"feather", 20}});
  QTest::qWait(50);
  ASSERT_TRUE(named("maskHandle11"));
  choose("person");
  ASSERT_EQ(shape(clip().mask.value()), "person");
  EXPECT_TRUE(clip().mask.value()->areas[0].places.empty());
  EXPECT_FALSE(clip().mask.value()->feather_percent.value());
  // Nothing is to be dragged or set but the other way round.
  const auto* handle = named("maskHandle11");
  EXPECT_TRUE(!handle || !handle->isVisible());
  session().changeMask({{"inverted", true}});
  EXPECT_TRUE(editor::is_inverted(*clip().mask.value()));
  auto* panel = window->findChild<QQuickItem*>("inspector");
  panel->setProperty("contentY", crop->mapToItem(panel, {0, 0}).y() - 60);
  screenshot("person");
  choose("rectangle");
  ASSERT_EQ(shape(clip().mask.value()), "rectangle");
  EXPECT_EQ(clip().mask.value()->areas[0].places.at(0).width, 600);
  choose("none");
  EXPECT_FALSE(clip().mask.value());

  // An effect behind one that moves the picture.
  session().changeEffects({QVariantMap{{"type", "mirror"}}, QVariantMap{{"type", "blur"}}});
  session().changeMask({{"shape", "person"}}, 1);
  EXPECT_EQ(shape(editor::effects_of(clip()).at(1).mask.value()), "person");
  const auto hint = [&] {
    std::function<QString(QQuickItem*)> look = [&](QQuickItem* item) -> QString {
      if (item->objectName() == "personOrder" && item->isVisible()) {
        return item->property("text").toString();
      }
      for (QQuickItem* child : item->childItems()) {
        if (QString found = look(child); !found.isEmpty()) return found;
      }
      return {};
    };
    return look(window->contentItem());
  };
  session().setProperty("shownMask", 1);
  QTest::qWait(100);
  EXPECT_EQ(hint(), "Move it above Mirror, or the outline lies beside the person");
  session().changeEffects(
      {QVariantMap{{"type", "mirror"}, {"enabled", false}}, QVariantMap{{"type", "blur"}}});
  session().changeMask({{"shape", "person"}}, 1);
  QTest::qWait(100);
  EXPECT_EQ(hint(), "");
}

TEST_F(Window, AnimatesTheStrengthOfAnEffect) {
  open_example();
  QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);  // the inspector
  const QPoint main_row = tracks() + QPoint(60, 28 + 64 + 32);
  QTest::mouseClick(window, Qt::LeftButton, {}, main_row);
  session().changeEffects({QVariantMap{{"type", "blur"}}, QVariantMap{{"type", "blur"}}});
  const auto blur = [&](int place) {
    const QVariantMap effect = session().selection()["effects"].toList().value(place).toMap();
    return effect["settings"].toList().value(0).toMap()["value"].toDouble();
  };
  session().setKeyframe("effect_amount:1", 0);
  session().playback()->seek(2000);
  session().setKeyframe("effect_amount:1", 80);
  EXPECT_EQ(session().selection()["animated"], QStringList("effect_amount:1"));
  EXPECT_EQ(blur(1), 80);
  session().playback()->seek(1000);
  EXPECT_NEAR(blur(1), 40, 1e-9);  // the slider follows the playhead
  EXPECT_EQ(blur(0), 30);
  const auto& tracks_shown = session().tracks()->rows();
  const auto& row =
      std::ranges::find(tracks_shown, true, &editor::TrackRow::is_main)->items->rows().at(0);
  EXPECT_EQ(row.keyframes, (QVariantList{0LL, 2000LL}));

  // Other changes of the list keep the keyframes, also when the first blur goes.
  QQuickItem* section = window->findChild<QQuickItem*>("addEffect")->parentItem();
  QMetaObject::invokeMethod(section, "change", Q_ARG(QVariant, 1), Q_ARG(QVariant, "enabled"),
                            Q_ARG(QVariant, false));
  EXPECT_EQ(session().selection()["animated"], QStringList("effect_amount:1"));
  QMetaObject::invokeMethod(section, "change", Q_ARG(QVariant, 1), Q_ARG(QVariant, "enabled"),
                            Q_ARG(QVariant, true));
  QMetaObject::invokeMethod(section, "remove", Q_ARG(QVariant, 0));
  EXPECT_EQ(session().selection()["animated"], QStringList("effect_amount:0"));

  // The rotation has keyframes like the size.
  session().setKeyframe("rotation_degrees", 90);
  EXPECT_EQ(session().selection()["rotationDegrees"], 90.0);
  session().removeAnimation("rotation_degrees");

  // Two clips, of which one has an animated amount.
  session().playback()->seek(3000);
  QTest::keyClick(window, Qt::Key_S, Qt::ShiftModifier);
  QTest::mouseClick(window, Qt::LeftButton, {}, main_row + QPoint(120, 0));
  session().removeAnimation("effect_amount:0");
  QTest::mouseClick(window, Qt::LeftButton, {}, main_row);
  QTest::mouseClick(window, Qt::LeftButton, Qt::ControlModifier, main_row + QPoint(120, 0));
  ASSERT_EQ(session().selected_ids().size(), 2);
  QTest::qWait(100);
  const QQuickItem* effect = named("effect0");
  ASSERT_TRUE(effect);
  EXPECT_TRUE(effect->property("frozen").toBool());
  const auto inside = [&](const char* name) {
    std::function<QQuickItem*(QQuickItem*)> look = [&](QQuickItem* item) -> QQuickItem* {
      if (item->objectName() == name) return item;
      for (QQuickItem* child : item->childItems()) {
        if (QQuickItem* found = look(child)) return found;
      }
      return nullptr;
    };
    return look(const_cast<QQuickItem*>(effect));
  };
  EXPECT_FALSE(inside("switch")->isEnabled());
  EXPECT_TRUE(inside("valueField")->property("readOnly").toBool());

  QTest::mouseClick(window, Qt::LeftButton, {}, main_row);
  session().removeAnimation("effect_amount:0");
  EXPECT_EQ(session().selection()["animated"], QStringList());
  EXPECT_EQ(blur(0), 30);
}

TEST_F(Window, ChangesHowTimeRuns) {
  open_example();
  const auto main = [&] {
    const auto& shown = session().tracks()->rows();
    return std::ranges::find(shown, true, &editor::TrackRow::is_main)->items->rows()[0];
  };
  const auto entry = [&](const char* text) -> QObject* {
    for (QObject* found : engine.rootObjects().first()->findChildren<QObject*>()) {
      if (found->inherits("QQuickAction") && found->property("text") == text) return found;
    }
    return nullptr;
  };
  session().select(main().id);
  session().playback()->seek(2000);
  const qint64 length = main().duration_ms;
  for (const auto& [text, expected] : std::vector<std::pair<const char*, qint64>>{
           {"Speed up", length / 2},  // from 100 to 300 %: 200 on average
           {"Backwards", length},
           {"Forwards and back", 2 * length},
           {"3 times", 3 * length + 2},
           {"Freeze here for 1 s", length + 1000}}) {
    SCOPED_TRACE(text);
    QObject* action = entry(text);
    ASSERT_TRUE(action);
    EXPECT_TRUE(action->property("enabled").toBool());
    QMetaObject::invokeMethod(action, "trigger");
    EXPECT_NEAR(static_cast<double>(main().duration_ms), static_cast<double>(expected), 1);
    EXPECT_NE(main().time_sign, "");
    session().undo();
  }
  session().retime({{"mode", "reverse"}});
  EXPECT_FALSE(entry("Slow in the middle")->property("enabled").toBool());
  EXPECT_FALSE(entry("Speed up")->property("enabled").toBool());
  auto* inspector = window->findChild<QQuickItem*>("inspector");
  ASSERT_TRUE(inspector);
  inspector->parentItem()->setProperty("currentIndex", 0);
  screenshot("time-backwards");
  session().retime({{"mode", "normal"}});
  QMetaObject::invokeMethod(entry("Slow in the middle"), "trigger");
  EXPECT_GT(main().duration_ms, length);
  screenshot("time-ramp");
}

TEST_F(Window, SelectsSeveralAndKnowsTheKeys) {
  open_example();
  QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);  // the inspector
  const QPoint main_row = tracks() + QPoint(60, 28 + 64 + 32);
  const auto main = [&]() -> const std::vector<editor::ItemRow>& {
    const auto& shown = session().tracks()->rows();
    return std::ranges::find(shown, true, &editor::TrackRow::is_main)->items->rows();
  };
  QTest::mouseClick(window, Qt::LeftButton, {}, main_row);
  session().playback()->seek(3000);
  QTest::keyClick(window, Qt::Key_S, Qt::ShiftModifier);
  ASSERT_EQ(main().size(), 2U);
  QTest::mouseClick(window, Qt::LeftButton, {}, main_row);
  QTest::mouseClick(window, Qt::LeftButton, Qt::ControlModifier, main_row + QPoint(120, 0));
  EXPECT_EQ(session().selected_ids().size(), 2);
  session().changeEffects({QVariantMap{{"type", "glow"}}});
  session().changeClip({{"flip_x", true}});
  screenshot("several");

  // What the section of the effects sends for several clips leaves the others alone.
  auto* add = window->findChild<QQuickItem*>("addEffect");
  ASSERT_TRUE(add);
  QMetaObject::invokeMethod(add->parentItem(), "add", Q_ARG(QVariant, "blur"));
  EXPECT_EQ(session().selection()["effects"].toList().size(), 2);
  QMetaObject::invokeMethod(add->parentItem(), "remove", Q_ARG(QVariant, 0));
  EXPECT_EQ(session().selection()["effects"].toList().size(), 1);

  QTest::keyClick(window, Qt::Key_D);
  EXPECT_TRUE(main()[0].disabled && main()[1].disabled);
  screenshot("switched-off");
  QTest::keyClick(window, Qt::Key_Backspace);
  EXPECT_TRUE(main().empty());
  QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
  EXPECT_EQ(main().size(), 2U);

  session().select(main()[1].id);
  QTest::keyClick(window, Qt::Key_D, Qt::ControlModifier);
  ASSERT_EQ(main().size(), 3U);
  EXPECT_EQ(session().selected_id(), main()[2].id);
  QTest::keyClick(window, Qt::Key_C, Qt::ControlModifier);
  QTest::keyClick(window, Qt::Key_V, Qt::ControlModifier);
  EXPECT_EQ(main().size(), 4U);
  session().playback()->seek(1000);
  QTest::keyClick(window, Qt::Key_W);
  EXPECT_EQ(main()[0].duration_ms, 1000);
  QTest::keyClick(window, Qt::Key_F1);
  screenshot("quick-edits");

  // Letters go to a text field that has the focus.
  const auto edits = session().history()->rowCount();
  const auto& shown = session().tracks()->rows();
  session().select(shown[0].items->rows()[0].id);
  QTest::qWait(100);
  QQuickItem* field = nullptr;
  std::function<void(QQuickItem*)> look = [&](QQuickItem* item) {
    if (!field && item->isVisible() && item->inherits("QQuickTextArea")) field = item;
    for (QQuickItem* child : item->childItems()) look(child);
  };
  look(window->contentItem());
  ASSERT_TRUE(field);
  field->forceActiveFocus();
  type("qwerds");
  QTest::keyClick(window, Qt::Key_Left, Qt::AltModifier);
  EXPECT_TRUE(field->property("text").toString().contains("qwerds"));
  EXPECT_EQ(session().history()->rowCount(), edits);
}

TEST_F(Window, ChangesTheSound) {
  open_example();
  ASSERT_TRUE(QTest::qWaitFor([&] { return !app.indexer()->busy(); }, 20'000));
  const auto click = [&](QQuickItem* item) {
    ASSERT_TRUE(item);
    QTest::mouseClick(window, Qt::LeftButton, {},
                      scene(item, {item->width() / 2, item->height() / 2}));
    QTest::qWait(300);
  };
  QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);  // the inspector
  const auto& tracks = session().tracks()->rows();
  session().select(
      std::ranges::find(tracks, true, &editor::TrackRow::is_main)->items->rows()[0].id);
  QTest::qWait(200);
  auto* panel = window->findChild<QQuickItem*>("inspector");
  auto* add = window->findChild<QQuickItem*>("addSoundEffect");
  ASSERT_TRUE(panel && add);
  panel->setProperty("contentY", add->mapToItem(panel, {0, 0}).y() +
                                     panel->property("contentY").toDouble() - panel->height() + 60);
  QTest::qWait(100);
  click(add);
  auto* menu = window->findChild<QObject*>("soundEffectMenu");
  ASSERT_TRUE(menu);
  EXPECT_EQ(menu->property("count"), 14);
  QQuickItem* first = nullptr;
  QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem*, first), Q_ARG(int, 0));
  click(first);
  QMetaObject::invokeMethod(add->parentItem(), "add", Q_ARG(QVariant, "compress"));
  QMetaObject::invokeMethod(add->parentItem(), "change", Q_ARG(QVariant, 0),
                            Q_ARG(QVariant, "amount_percent"), Q_ARG(QVariant, 70));
  const auto effects = [&] { return session().selection()["soundEffects"].toList(); };
  ASSERT_EQ(effects().size(), 2);
  EXPECT_EQ(effects()[0].toMap()["type"], "reduce_noise");
  EXPECT_EQ(effects()[0].toMap()["settings"].toList()[0].toMap()["value"], 70);
  EXPECT_EQ(effects()[1].toMap()["type"], "compress");
  EXPECT_TRUE(session().selection()["effects"].toList().isEmpty());  // those of the picture
  QTest::qWait(100);
  panel->setProperty("contentY", 560);
  screenshot("clip-sound");

  // The button of the main track; those of a Repeater aren't children of the window.
  QQuickItem* button = nullptr;
  std::function<void(QQuickItem*)> look = [&](QQuickItem* at) {
    if (at->objectName() == "trackSound" && at->isVisible()) button = at;
    for (QQuickItem* child : at->childItems()) look(child);
  };
  look(window->contentItem());
  click(button);
  auto* popup = button->findChild<QObject*>("trackSoundPopup");
  ASSERT_TRUE(popup);
  EXPECT_EQ(popup->property("opened"), true);
  screenshot("track-sound");
  QMetaObject::invokeMethod(popup, "close");

  auto* dialog = window->findChild<QObject*>("loudnessDialog");
  ASSERT_TRUE(dialog);
  QMetaObject::invokeMethod(dialog, "open");
  QTest::qWait(300);
  screenshot("loudness");
  ASSERT_EQ(dialog->property("now").toMap()["known"], true);
  const int steps = session().history()->rowCount();
  click(window->findChild<QQuickItem*>("applyLoudness"));
  EXPECT_EQ(session().history()->rowCount(), steps + 1);
  EXPECT_NEAR(session().loudness()["lufs"].toDouble(), -14, 0.11);
}

TEST_F(Window, MakesCaptionsWithTheDialog) {
  open_example();
  ASSERT_TRUE(QTest::qWaitFor([&] { return !app.indexer()->busy(); }, 20'000));
  auto* button = window->findChild<QQuickItem*>("captionsButton");
  ASSERT_TRUE(button);
  EXPECT_FALSE(button->isEnabled());  // no speech yet
  editor::TranscriptData transcript{"en", {{0, 7000, "x", {}}}};
  const std::vector<std::string> words = {" Nobody", " expected", " captions", " that", " move"};
  for (int i = 0; i < 14; ++i) {
    transcript.sentences[0].words.push_back({i * 500, i * 500 + 400, words[i % words.size()]});
  }
  session().library()->put_footage(
      session().library()->media()->rows()[0].id.toStdString(),
      {.transcript = {.status = editor::LayerStatus::ready, .data = transcript}});
  ASSERT_TRUE(button->isEnabled());

  const auto click = [&](const char* name) {
    QTest::qWait(300);
    QQuickItem* item = nullptr;  // those of a Repeater aren't children of the window
    std::function<void(QQuickItem*)> look = [&](QQuickItem* at) {
      if (at->objectName() == QLatin1String(name)) item = at;
      for (QQuickItem* child : at->childItems()) look(child);
    };
    look(window->contentItem());
    ASSERT_TRUE(item) << name;
    QTest::mouseClick(window, Qt::LeftButton, {},
                      scene(item, {item->width() / 2, item->height() / 2}));
  };
  QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);  // the inspector
  session().playback()->seek(1100);
  const int steps = session().history()->rowCount();
  for (const char* look : {"plain", "box", "highlight"}) {
    click("captionsButton");
    click((std::string("look_") + look).c_str());
    screenshot((std::string("captions-dialog-") + look).c_str());
    click("makeCaptions");
    QTest::qWait(300);
    session().select(session().tracks()->rows()[0].items->rows()[0].id);
    screenshot((std::string("captions-") + look).c_str());
  }
  EXPECT_EQ(session().history()->rowCount(), steps + 3);
  EXPECT_EQ(session().selection()["highlightColor"], "#FFD60A");
}

TEST_F(Window, ExportsWithOptions) {
  QSettings().clear();
  open_example();
  const auto item = [&](const char* name) {
    QQuickItem* found = nullptr;  // what a Loader or Repeater made isn't a child of the window
    std::function<void(QQuickItem*)> look = [&](QQuickItem* at) {
      if (at->objectName() == QLatin1String(name)) found = at;
      for (QQuickItem* child : at->childItems()) look(child);
    };
    look(window->contentItem());
    return found;
  };
  const auto click = [&](const char* name) {
    QTest::qWait(300);
    QQuickItem* at = item(name);
    ASSERT_TRUE(at) << name;
    QTest::mouseClick(window, Qt::LeftButton, {}, scene(at, {at->width() / 2, at->height() / 2}));
  };
  const auto choose = [&](const char* name, const QVariant& value) {
    QTest::qWait(100);
    ASSERT_TRUE(item(name)) << name;
    QMetaObject::invokeMethod(item(name), "chosen", Q_ARG(QVariant, value));
  };
  const auto facts = [&] { return item("exportFacts")->property("text").toString(); };

  QTest::keyClick(window, Qt::Key_E, Qt::ControlModifier);
  QTest::qWait(300);
  ASSERT_TRUE(item("exportFacts"));
  EXPECT_EQ(facts().toStdString(), "1280 × 720 · 30 fps · 0:07.533 · MP4 (H.264)");
  screenshot("export");
  click("exportMore");
  QTest::qWait(200);
  EXPECT_TRUE(item("exportQuality")->isVisible());
  choose("exportCaptions", "in_file");
  screenshot("export-more");
  for (const char* format : {"small", "hevc", "prores", "sound", "gif"}) {
    choose("exportFormat", format);
    screenshot((std::string("export-") + format).c_str());
  }
  EXPECT_EQ(facts().toStdString(), "640 × 360 · 15 fps · 0:07.533 · GIF");
  EXPECT_FALSE(item("exportCaptions")->isVisible());
  EXPECT_TRUE(item("exportStart")->isEnabled());
  choose("exportPart", false);
  choose("exportFormat", "sound");
  EXPECT_TRUE(item("exportSound")->isVisible());
  EXPECT_FALSE(item("exportSize")->isVisible());
  screenshot("export-part");
}

TEST_F(Window, ChangesTheSizeInTheInspector) {
  open_example();
  session().select(QString());
  QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);
  QTest::qWait(300);
  auto* button = window->findChild<QQuickItem*>("canvasSize");
  ASSERT_TRUE(button);
  EXPECT_EQ(button->property("text"), "1280 × 720");
  QTest::mouseClick(window, Qt::LeftButton, {},
                    scene(button, {button->width() / 2, button->height() / 2}));
  QTest::qWait(200);
  screenshot("size-menu");
  auto* menu = window->findChild<QObject*>("canvasMenu");
  ASSERT_TRUE(menu);
  QQuickItem* vertical = nullptr;
  QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem*, vertical), Q_ARG(int, 1));
  ASSERT_TRUE(vertical);
  EXPECT_EQ(vertical->property("text"), "9:16   720 × 1280");
  QTest::mouseClick(window, Qt::LeftButton, {},
                    scene(vertical, {vertical->width() / 2, vertical->height() / 2}));
  QTest::qWait(300);
  EXPECT_EQ(session().canvas_height(), 1280);
  EXPECT_EQ(button->property("text"), "720 × 1280");
  screenshot("vertical");
  session().undo();
  EXPECT_EQ(button->property("text"), "1280 × 720");

  QTest::mouseClick(window, Qt::LeftButton, {},
                    scene(button, {button->width() / 2, button->height() / 2}));
  QTest::qWait(200);
  QQuickItem* other = nullptr;
  QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem*, other), Q_ARG(int, 4));
  ASSERT_TRUE(other);
  QTest::mouseClick(window, Qt::LeftButton, {},
                    scene(other, {other->width() / 2, other->height() / 2}));
  QTest::qWait(300);
  auto* width = window->findChild<QQuickItem*>("canvasWidthField");
  auto* apply = window->findChild<QQuickItem*>("canvasApply");
  ASSERT_TRUE(width && apply);
  EXPECT_FALSE(apply->isEnabled());  // the same size
  width->setProperty("text", "801");
  EXPECT_FALSE(apply->isEnabled());
  width->setProperty("text", "800");
  EXPECT_TRUE(apply->isEnabled());
  screenshot("size-dialog");
  QTest::mouseClick(window, Qt::LeftButton, {},
                    scene(apply, {apply->width() / 2, apply->height() / 2}));
  QTest::qWait(100);
  EXPECT_EQ(session().canvas_width(), 800);
  EXPECT_EQ(session().canvas_height(), 720);
}

}  // namespace
