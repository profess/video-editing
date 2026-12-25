"""One-time edits of plan 18. Run from the repo root: python3 <this file> <part>

Parts, in this order: `inputs` (step 2), `hoist` (step 5), `docs` (step 6), `finish` (after
the workflow has passed). `check` at any time after `docs`.
Each old text must occur exactly once. If one doesn't, the part writes nothing: the file has changed
since the plan, so look at it, and correct this script.
"""

import os
import pathlib
import re
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
TAG = "web-final"
URL = f"https://github.com/profess/video-editing/blob/{TAG}/"
WEB = r"(?:backend|frontend|compositor|renderer|spikes)/"

# --- step 2: the build and the tests read nothing outside desktop/ ---

INPUTS = {
    "desktop/CMakeLists.txt": [
        ("  # The web app's font, so that texts look the same.\n", "  # Bundled, so that texts look the same on every Mac.\n"),
        ("BASE ../compositor/assets\n    FILES ../compositor/assets/DejaVuSans.ttf)", "BASE src/engine/drawing/fonts\n    FILES src/engine/drawing/fonts/DejaVuSans.ttf)"),
        ("/../cases/operations", "/tests/cases/operations"),
        ("/../cases/timeline", "/tests/cases/timeline"),
        ('COMPOSITOR_CASES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../compositor/cases"', 'PLANNER_CASES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/cases/planner"'),
    ],
    "desktop/tests/planner_test.cpp": [
        ("= COMPOSITOR_CASES_DIR", "= PLANNER_CASES_DIR"),
        ("the web compositor's own cases (compositor/cases/)", "its cases (cases/planner/)"),
    ],
    "desktop/tests/operation_cases_test.cpp": [
        ("// The shared operation cases (cases/operations/*.json), run by the web app's backend too. The\n// format is documented in backend/tests/support/cases.py.\n", "// The operation cases (cases/operations/*.json). Format: cases/AGENTS.md.\n"),
    ],
    "desktop/tests/timeline_test.cpp": [
        ("the cases shared with the web app (cases/timeline/)", "the cases in cases/timeline/"),
    ],
    "desktop/scripts/package_app.sh": [
        ('licenses/lucide.txt"\n', 'licenses/lucide.txt"\ncp src/engine/drawing/fonts/DejaVu-LICENSE "$app/Contents/Resources/licenses/dejavu.txt"\n'),
    ],
    ".github/workflows/desktop-tests.yml": [
        ("      - cases/**\n      - compositor/cases/**\n      - compositor/assets/**\n", ""),
    ],
}

# --- step 5: everything in desktop/ moves to the top. Texts are changed after the move ---

HOIST = {
    "CMakeLists.txt": [
        ("set(SYSTEM_PROMPT_FILE desktop/src/", "set(SYSTEM_PROMPT_FILE src/"),
        ("${CMAKE_CURRENT_SOURCE_DIR}/../${SYSTEM_PROMPT_FILE}", "${CMAKE_CURRENT_SOURCE_DIR}/${SYSTEM_PROMPT_FILE}"),
        ("    cmake_path(GET CMAKE_CURRENT_SOURCE_DIR PARENT_PATH repo)\n", ""),
        ('EDITOR_ENV_FILE="${repo}/.env"', 'EDITOR_ENV_FILE="${CMAKE_CURRENT_SOURCE_DIR}/.env"'),
    ],
    "scripts/package_app.sh": [
        # The old check could never find the path: the app holds it as UTF-16.
        ('if grep -q "$(cd .. && pwd)/.env" "$binary"; then', "if ! grep -q '^EDITOR_DEV_ENV:BOOL=OFF$' $build/CMakeCache.txt; then"),
        ('binary="$app/Contents/MacOS/editor"\n', ""),
        (" ../.env 2>/dev/null", " .env 2>/dev/null"),
    ],
    ".clang-format": [("(../.claude/", "(.claude/")],
    ".clang-tidy": [("(../.claude/", "(.claude/"), ("'/desktop/(src|tests)/'", "'/(src|tests)/'")],
    ".claude/hooks/cpp-lint.sh": [
        ("a C++ file under desktop/,", "a C++ file of the app,"),
        ('/../../desktop"', '/../.."'),
        ("configure a build in desktop/ that", "configure a build that"),
    ],
    # The old build folder still holds the packaged app: never let git add it.
    ".gitignore": [("desktop/build/\n", "/build/\n/desktop/build/\n")],
    ".github/workflows/desktop-tests.yml": [
        ("# The desktop app's tests (desktop/plans/", "# The app's tests (plans/"),
        ('      - desktop/**\n      - "!desktop/plans/**"\n', '      - "**"\n      - "!plans/**"\n      - "!evals/**"\n      - "!.claude/**"\n      - "!*.md"  # only at the top: the agent\'s prompt is a .md file in src/\n'),
        ("    defaults:\n      run:\n        working-directory: desktop\n", ""),
        ("'desktop/vcpkg.json', 'desktop/triplets/*'", "'vcpkg.json', 'triplets/*'"),
    ],
}
# Two files of the same name become one.
MERGED = {
    "desktop/AGENTS.md": "AGENTS.md",
    "desktop/CLAUDE.md": "CLAUDE.md",
    "desktop/plans/AGENTS.md": "plans/AGENTS.md",
    "desktop/plans/CLAUDE.md": "plans/CLAUDE.md",
    "desktop/plans/README.md": "plans/README.md",
}

# --- step 6: texts that describe the repo as it was ---

SINCE = "\n**Since plan 18** the evaluations are in `evals/`, not `backend/scripts/`. They judge only this app: there is no `--desktop` any more. `export_agent_fixtures.py` is gone. How to run them: [evals/AGENTS.md](../evals/AGENTS.md). The web app is gone, so nothing here has to keep it as it is or share a registry with it any more.\n"
DOCS = {
    "AGENTS.md": [
        ("An `AGENTS.md` in the repo root, in `backend/` and `frontend/`, and in every significant source directory beneath them (e.g. `backend/app/operations/`).", "An `AGENTS.md` in the repo root and in every significant directory beneath it (e.g. `src/operations/`)."),
        ("The root and `backend/`/`frontend/` files also hold project-wide rules and decisions (as they do now).", "The root file also holds project-wide rules and decisions."),
        ("master plans with open phases (e.g. `07-foundations.md`), trackers", "master plans with open phases, trackers"),
        (", trackers, and `open-decisions.md` stay in `plans/`", ", and trackers stay in `plans/`"),
        ("Start with [plans/README.md](plans/README.md) or [desktop/plans/README.md](plans/README.md).", "Start with [plans/README.md](plans/README.md)."),
    ],
    ".env.example": [
        ("# Copy to .env and fill in values. docker compose reads this file.\n", "# Copy to .env and fill in values. Development builds of the app and the evaluations read it.\n"),
        ('# Model used by the editing agent (see backend/AGENTS.md "Model")\n', "# Model used by the editing agent\n"),
        ("# Vision model that captions shots in the footage index (plans/completed/03-sprint-3-footage-index.md)\n", "# Vision model that captions shots in the footage index\n"),
        ("# true only if LLM_AGENT_MODEL accepts images (enables view_frames); see plans/completed/06-agent-footage-fixes.md\n", "# true only if LLM_AGENT_MODEL accepts images: lets the agent look at frames\n"),
    ],
    "src/agent/AGENTS.md": [("It began as a port of `backend/app/agent/` and has", "It began as a port of the web app's and has")],
    "src/analysis/AGENTS.md": [(" Port of `backend/app/media/analysis/`.", " Began as a port of the web app's.")],
    "src/cli/AGENTS.md": [("`backend/scripts/desktop_agent.py` runs it for `eval_agent.py --desktop` and `eval_footage.py --desktop`.", "`evals/desktop_agent.py` runs it for the evaluations ([evals/AGENTS.md](../../evals/AGENTS.md)).")],
    "src/document/AGENTS.md": [(" Mirrors `backend/app/domain/document.py`.", " `evals/support/document.py` repeats them in Python."), ("the shared cases expect", "the cases expect")],
    "src/footage/AGENTS.md": [(" Port of `backend/app/domain/footage.py`.", " Began as a port of the web app's.")],
    "src/operations/AGENTS.md": [
        (" (port of `backend/app/domain/operations/`; plan 12, D10 step 3)", " (began as a port of the web app's; plan 12, D10 step 3)"),
        ("add cases to `cases/operations/`", "add cases to `tests/cases/operations/`"),
        ("in the same order as the Python operation; the shared cases check it", "in the order that the cases expect"),
    ],
    "src/planner/AGENTS.md": [
        ("Port of the web app's `compositor/src/`, used", "Began as a port of the web app's, used"),
        ("Tests share `compositor/cases/*.json` with the web app.", "Its cases are in `tests/cases/planner/`."),
        ("- Change a rule in `compositor/` and here together, with its case.\n", "- Change a rule together with its case.\n"),
    ],
    "src/timeline/AGENTS.md": [
        (" Port of `frontend/src/features/timeline/geometry.ts`.", " Began as a port of the web app's."),
        ("Tests share `cases/timeline/geometry.json` with the web app.", "Its cases are in `tests/cases/timeline/geometry.json`."),
    ],
    "src/engine/AGENTS.md": [("with Qt and the web app's font.\n", "with Qt and the bundled font in `fonts/`.\n")],
    "src/app/qml/controls/Theme.qml": [(" (frontend/src/index.css)", "")],
    "src/document/document.hpp": [("// Same JSON as the web app's `backend/app/domain/document.py` (plans/12 D10(b), D11).", "// The JSON began as the web app's (plans/12 D10(b), D11).")],
    "src/footage/footage.hpp": [("// Same data as the web app's `backend/app/domain/footage.py`.", "// The data began as the web app's.")],
    "src/planner/audio_plan.hpp": [(" (port of compositor/src/audio.ts)", "")],
    "src/planner/scene.hpp": [(" (port of compositor/src/scene.ts)", "")],
    "src/planner/text_layout.hpp": [(" (port of compositor/src/text.ts)", "")],
    "tests/agent_test.cpp": [("Fixtures: backend/scripts/export_agent_fixtures.py.", "Fixtures: AGENTS.md.")],
    "tests/AGENTS.md": [
        ("runs every shared case in `cases/operations/`", "runs every case in `cases/operations/`"),
        ("what the shared cases can't express", "what the cases can't express"),
        (" Made by `backend/scripts/export_agent_fixtures.py`.", ""),
        ("The fixtures and the shared cases are the evidence that the C++ and web apps behave the same.", "The fixtures and most of the cases come from the web app, which was the reference until plan 18 removed it. They hold the behaviour that was agreed there. The app is the reference now."),
        ("- Expected values come from Pydantic. Never regenerate them, or the tool, agent and media fixtures, from C++ output.\n", "- **Never regenerate a fixture or a case from the app's output**: that would make every bug the expected value. If behaviour changes on purpose, work out the new value from the plan or decision that asks for it, change only the entries concerned by hand, and name that plan in the commit. What can't be worked out by hand gets a new test, and the old entry is deleted.\n"),
        ("- After a change to the agent on the Python side, from `backend/`: `python -m scripts.export_agent_fixtures tests/fixtures`. With `--random N --seed S` it writes random cases to compare; don't commit those.\n", ""),
    ],
    "plans/10-editing-toolkit.md": [
        ("\n**Builds on:** [07-foundations.md]", "\n**Written for the web app.** Plan 18 removed it. The goals, operations and rules still count; everything about Python, TypeScript, HTTP and the compositor must be designed again for the Mac app before this plan can be ready.\n\n**Builds on:** [07-foundations.md]"),
    ],
    "plans/13-desktop-app.md": [
        ("\nBuilds on [12-desktop-migration.md]", "\n**Since plan 18** the web app is gone (tag `web-final`), and this app is at the top of the repo: `desktop/src/` is `src/`, `compositor/cases/` is `tests/cases/planner/`.\n\nBuilds on [12-desktop-migration.md]"),
        ("- **Two versions of the drawing rules** until the web app is retired. The shared cases guard the planner, not the pixels.", "- **The cases guard the planner, not the pixels.**"),
    ],
    "plans/capability-roadmap.md": [
        ("## Foundations (do these first)\n", "## Foundations (do these first)\n**Written for the web app**, which plan 18 removed. The Mac app has phase A: several tracks with sync-lock ripple, and one planner for preview and export. Phases B to E must be designed for it.\n\n"),
        ("1. **Multi-track document v2** with sync-lock ripple (phase A).\n2. **One TypeScript compositor** for preview and export, in a `renderer/` service on headless Chromium; replaces the FFmpeg filter-graph compiler (phase A).\n", "1. Done: **several tracks** with sync-lock ripple (phase A).\n2. Done: **one set of drawing rules** for preview and export (phase A).\n"),
        ("Add them to 07 §3/§10 before the phase A spec.", "Decide them in the spec of the next phase."),
        ("so it needs a schema addition (decide before phase A, or record it as deliberately out of v2)", "so it needs a schema addition"),
        ("(renderer API has no range/format options)", "(the export has no range or format options)"),
    ],
    "evals/AGENTS.md": [
        ("- They cost real model calls: never in CI.\n", "- They cost real model calls: never in CI.\n- The default model is `qwen3-small`: on 2026-11-11 it and `minimax-m2` passed all cases, and it was twice as fast (reports at the tag `web-final`, `plans/results/agent-eval-2026-11-11-*.md`). Use names of models, not NRP's aliases (`agents`, `general`): those can change to another model without notice.\n"),
    ],
    "tests/cases/operations/make_room.json": [(" The frontend implements the same rows in features/timeline/geometry.test.ts.", "")],
    "plans/15-long-videos.md": [("\n## 1. ", SINCE + "\n## 1. ")],
}
OPEN = ("B2", "B3", "B7", "D7", "D8")
"""Open decisions of the web app that are questions for the Mac app too."""


def git(*args):
    return subprocess.check_output(["git", *args], text=True)


def files():
    return [name for name in git("ls-files", "-z").split("\0") if name and os.path.isfile(name)]


def replace(edits):
    new, problems = {}, []
    for name, pairs in edits.items():
        text = pathlib.Path(name).read_text()
        for old, to in pairs:
            if text.count(old) != 1:
                problems.append(f"{name}: {text.count(old)} times: {old[:80]!r}")
            text = text.replace(old, to)
        new[name] = text
    if problems:
        sys.exit("\n".join(["Nothing written.", *problems]))
    for name, text in new.items():
        pathlib.Path(name).write_text(text)


def targets(name):
    """The relative links of a Markdown file: (as written, path from the repo root, #anchor)."""
    text = re.sub(r"```.*?```|`[^`\n]*`", "", pathlib.Path(name).read_text(), flags=re.S)
    for target in set(re.findall(r"\]\(([^)\s]+)\)", text)):
        path, _, anchor = target.partition("#")
        if path and not re.match(r"[a-z]+:", path):
            full = os.path.normpath(os.path.join(os.path.dirname(name), path))
            yield target, full, "#" + anchor if anchor else ""


def move(moves, drop=(), folders_too=True):
    """Moves files with git and keeps every relative link in Markdown pointing at its file. Links to
    files that are gone lead to the tag. `drop`: files whose links go to `moves[file]` instead."""
    existed = set(git("ls-tree", "-r", "-t", "--name-only", TAG).splitlines())
    folders = {}
    for old, new in moves.items() if folders_too else ():
        while old and new and os.path.basename(old) == os.path.basename(new):
            old, new = os.path.dirname(old), os.path.dirname(new)
            folders.setdefault(old, new)
    rewritten = {}
    for name in files():
        if not name.endswith(".md"):
            continue
        text = pathlib.Path(name).read_text()
        here = os.path.dirname(moves.get(name, name)) or "."
        for target, full, anchor in targets(name):
            if os.path.exists(full):
                goal = moves.get(full) or (folders.get(full, full) if os.path.isdir(full) else full)
                if os.path.normpath(os.path.join(here, target.split("#")[0])) == (goal or "."):
                    continue
                link = os.path.relpath(goal or ".", here) + anchor
            elif full in existed:
                link = URL + full + anchor
            else:
                continue
            text = text.replace(f"]({target})", f"]({link})")
        rewritten[name] = text
    for name, text in rewritten.items():
        pathlib.Path(name).write_text(text)
    for old, new in moves.items():
        if old in drop:
            continue
        os.makedirs(os.path.dirname(new) or ".", exist_ok=True)
        git("mv", old, new)


def hoist():
    moves = {name: MERGED.get(name, name.removeprefix("desktop/")) for name in files() if name.startswith("desktop/")}
    clash = [new for old, new in moves.items() if old not in MERGED and os.path.exists(new)]
    if clash:
        sys.exit(f"Nothing moved. Already at the top: {clash}")
    # Read first: this folder moves too.
    guide = (HERE / "root-agents.txt").read_text()
    plans_guide = (HERE / "plans-agents.txt").read_text()
    move(moves, drop=MERGED)
    app = pathlib.Path("desktop/plans/README.md").read_text()
    web = pathlib.Path("plans/README.md").read_text()
    git("rm", "-q", "-f", *MERGED)

    # The index: the app's plans, then the tracking convention.
    app = app[: app.index("See the [shared tracking convention]")].replace("# Desktop plans index", "# Plans index")
    pathlib.Path("plans/README.md").write_text(app + web[web.index("## Tracking convention") :])
    pathlib.Path("plans/AGENTS.md").write_text(plans_guide)
    rest = pathlib.Path("AGENTS.md").read_text()
    rest = rest[rest.index("## Development workflow") :]
    pathlib.Path("AGENTS.md").write_text(guide.rstrip() + "\n\n" + rest)
    replace(HOIST)

    # Paths in running text. Finished plans, reviews, results and the log keep theirs.
    old = re.compile(r"(?<![\w/.~-])(?:\.\./)*desktop/(?=(?:src|tests|plans|scripts|schemas|packaging|triplets|build|AGENTS|CMake|vcpkg)\b)")
    for name in files():
        if history(name) or name in ("AGENTS.md", "plans/AGENTS.md", "evals/uv.lock"):
            continue
        try:
            text = pathlib.Path(name).read_text()
        except UnicodeDecodeError:
            continue
        if old.search(text):
            pathlib.Path(name).write_text(old.sub("", text))


def history(name):
    return name.startswith(("plans/completed/", "plans/results/", "plans/critiques/", "plans/18-", "tests/fixtures/")) or name == "DECISIONS.md"


def docs():
    log = pathlib.Path("DECISIONS.md").read_text()
    if "## D-022." in log:
        sys.exit("Nothing written. D-022 is taken: give decision.txt the next number.")
    replace(DOCS)
    pathlib.Path("DECISIONS.md").write_text(log.rstrip() + "\n" + (HERE / "decision.txt").read_text())
    move({})  # the log was read before its links were corrected
    pathlib.Path("DEMO.md").write_text((HERE / "demo.txt").read_text())
    example = pathlib.Path(".env.example")
    text = example.read_text()
    media, speech = text.index("# Derived media"), text.index("# Desktop app (")
    caption = text.index("# CAPTION_CONCURRENCY")
    text = text[:media] + "\n" + text[speech:caption]
    example.write_text(re.sub(r"# Desktop app \([^)]*\): speech", "# Speech", text))
    old = git("show", f"{TAG}:plans/open-decisions.md").split("## Decided")[0].split("\n")
    rows = [line for line in old if re.match(rf"\| ({'|'.join(OPEN)}) \|", line)]
    assert len(rows) == len(OPEN)
    rows = [re.sub(r"\]\(completed/", f"]({URL}plans/completed/", row) for row in rows]
    head = ["## Open questions from the web app", "", "Taken over by plan 18. The sources are plans of the web app.", ""]
    head += ["| # | Decision | What the web app did | Alternatives | Source | Revisit when |", "|---|---|---|---|---|---|"]
    roadmap = pathlib.Path("plans/capability-roadmap.md")
    roadmap.write_text(roadmap.read_text().rstrip() + "\n\n" + "\n".join(head + rows) + "\n")


def finish():
    """Moves the plan to completed/ and removes this folder, with every link to them."""
    plan = "plans/completed/18-desktop-only.md"
    move({"plans/18-desktop-only.md": plan}, folders_too=False)
    text = pathlib.Path(plan).read_text()
    pathlib.Path(plan).write_text(re.sub(r"\[([^\]]+)\]\([^)]*18-desktop-only/?\)", r"`\1`", text))
    git("add", "-A")
    git("rm", "-rqf", "plans/18-desktop-only")
    check()


def check():
    """No broken links, and outside the history no path of the web app or of desktop/."""
    bad = [f"{n}: broken link {t}" for n in files() if n.endswith(".md") for t, full, _ in targets(n) if not os.path.exists(full)]
    gone = re.compile(rf"(?<![\w/-])(?:\.\./)*(?:{WEB}|desktop/)|[Dd]ocker|eval_\w+(?:\.py)? --desktop")
    for name in files():
        if history(name) or name in ("evals/uv.lock", "AGENTS.md", "plans/AGENTS.md"):
            continue  # the guides say what the old paths meant
        if name.startswith("plans/") and name != "plans/README.md":
            continue
        try:
            lines = pathlib.Path(name).read_text().split("\n")
        except UnicodeDecodeError:
            continue
        bad += [f"{name}:{i}: {line.strip()[:140]}" for i, line in enumerate(lines, 1) if gone.search(line)]
    print("\n".join(bad) or "nothing left")
    sys.exit(bool(bad))


if __name__ == "__main__":
    {"inputs": lambda: replace(INPUTS), "hoist": hoist, "docs": docs, "finish": finish, "check": check}[sys.argv[1]]()
