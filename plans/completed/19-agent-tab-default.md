# 19: The Agent tab is open by default

## Plan tracking

| Field | Value |
|---|---|
| kind | spec |
| status | completed |
| goldfish | not-run (the user asked to build it at once) |
| reviewed_revision | not-recorded |
| review_evidence | None. [Results](../results/19-agent-tab-default.md) |
| blocked_by | none |
| next_action | none |

**Read first:** the root [AGENTS.md](../../AGENTS.md), [src/app/AGENTS.md](../../src/app/AGENTS.md) and [tests/AGENTS.md](../../tests/AGENTS.md).

## 1. Problem

The panel at the right of the editor has two tabs, Inspector and Agent. A project always opens on Inspector, which says only "Select a clip or text to edit its properties." until something is selected. The agent, half of what the app is about, is hidden behind a small tab, so a new user may not notice it.

**Done when** every project, new or opened, starts with the Agent tab showing, and nothing else about the tabs has changed.

**Not included:** showing both panels at once, remembering the last tab, changing the tabs' order, look or size, and anything inside the two panels.

## 2. Technical plan

The tabs are a `StackLayout` with the id `side` in `src/app/qml/EditorView.qml`. It sets no `currentIndex`, so Qt starts with the first child, the inspector. Give it a starting index of 1.

That covers every way to open a project: `Main.qml` builds a new `EditorView` for each one (`loader` in `onSessionChanged`), so the starting index applies each time.

What follows from it:

- **The tab buttons need no change.** Their `checked` is bound to `side.currentIndex`.
- **⌘1 and ⌘2 need no change.** They call `showTab(0)` and `showTab(1)`, and the order stays.
- **Selecting a clip still changes no tab.** Today its properties appear at once, because Inspector happens to be open. From now on the user presses ⌘1 or clicks Inspector first (A3).
- **Nothing may take the keyboard focus.** While a text field has it, `Main.qml` switches off Space, S, T, the arrows and Delete (`typing`). Showing the panel doesn't focus its text field; don't add a `focus: true` or `forceActiveFocus()`.
- **Without an API key** the tab shows "The agent needs an API key…" and "Open Settings…". That is what a new user should see first, and it exists already.

Tried on 2026-12-29 with Qt 6.10.3 in a small QML file: with `currentIndex: 1` the second child shows from the start, the first is hidden, a text field in the second gets no focus, and a later change of `currentIndex` works.

## 3. Alternatives

| Alternative | Why not |
|---|---|
| Call `showTab(1)` when the editor is loaded | The inspector would be built as the open tab first; a second place that decides which tab is open |
| Put Agent first in the list | Also changes the order, the indexes in `showTab` and the meaning of ⌘1 and ⌘2 |
| Remember the last tab in `Settings` | The user asked for a fixed default. A user who once left Inspector open would again not see the agent |
| Go to Inspector when a clip is selected | Clicking a clip would hide the conversation, also while the agent works or a proposal waits for review |
| Agent and Inspector both always visible | Needs a new layout; at the smallest window (960 × 600) there is no room |

## 4. Detailed implementation

One step. `EditorView.qml` and `window_test.cpp` also have uncommitted changes from plan 10. Work on top of them, and leave them alone.

1. **`src/app/qml/EditorView.qml`:** in `StackLayout { id: side`, add below the `id`:

   ```qml
   // Opens on the agent. `showTab` lists the indexes.
   currentIndex: 1
   ```

   `showTab` and the tab buttons assign to `side.currentIndex` later. That is fine: it is a plain value, so there is no binding to break.

2. **`tests/window_test.cpp`**, a new test after `ShowsTheProjects`:

   ```cpp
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
   ```

   `briefButton` is in `AgentPanel.qml` and always visible there. `inspector` is the `objectName` of `InspectorPanel` in `EditorView.qml`; it came with plan 10. If it is missing, add it.

3. **`tests/window_test.cpp`, `EditsWithTheMouseAndKeys`:** it scrolls the inspector and takes pictures of it. Add `QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);` right after `open_example();`. Leave the ⌘2 in `TalksWithTheAgent` and in `tests/demo_run.cpp`: it does no harm and tests the shortcut.

4. **`src/app/AGENTS.md`:** in the line about `qml/`, after "`EditorView` the panels", add "(it opens on the Agent tab; selecting a clip doesn't change the tab)".

5. **`DECISIONS.md`:** one entry with the next free number (D-035 on 2026-12-29): "A project opens on the Agent tab", with A2 to A4 and the alternatives of §3. Accepted downside: one more step to a clip's properties. Revisit if users look for them in vain.

6. **Tracking:** result in one or two lines in `plans/results/19-agent-tab-default.md`; then status `completed`, move this file to `plans/completed/`, and correct its links and its line in [README.md](../README.md).

**Checks**

```
export VCPKG_ROOT=~/vcpkg QT_ROOT=~/Qt/6.10.3/macos
cmake --preset app && cmake --build --preset app
ctest --preset app -R Window
```

- The new test must fail without step 1: run it once before that change.
- All tests of `Window` pass; `DrawsNewPicturesWhilePlaying` is skipped without a display.
- By hand, in `build/app/editor.app`: open a project and see the Agent tab; press Space, and it plays; click a clip, and the tab stays; press ⌘1, and its properties show.

## 5. Decisions

| # | Decision | Status |
|---|---|---|
| A1 | The Agent tab is open when a project opens | decided by the user, 2026-12-29 |
| A2 | Always, not only the first time; the last tab isn't remembered | built as proposed |
| A3 | Selecting a clip doesn't switch to Inspector | accepted by the user, 2026-12-29 |
| A4 | The order of the tabs, ⌘1 and ⌘2 stay | built as proposed |
| A5 | The text field doesn't get the focus | built as proposed |
