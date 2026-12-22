#!/usr/bin/env bash
# Claude Code hook: after Claude edits a C++ file under desktop/, format it and lint it.
#
# clang-format rewrites the file in place. clang-tidy findings go back to Claude (exit 2) to fix.
# Any other problem, such as a missing tool, is shown to the user (exit 1) and blocks nothing.
# Adapted from https://cpp-linter.github.io/ai-coding-agents/; the tools are the same PyPI builds
# that cpp-linter installs. Keep the major version equal in any later CI or pre-commit setup.
set -u
FORMAT=clang-format@21.1.8
TIDY=clang-tidy@21.1.6

file=$(jq -r '.tool_input.file_path // empty') || exit 1
root=$(cd "$(dirname "$0")/../../desktop" && pwd -P) || exit 1
[ -f "$file" ] || exit 0
file=$(cd "$(dirname "$file")" && pwd -P)/$(basename "$file")
case "$file" in
  "$root"/src/*.cpp | "$root"/src/*.hpp | "$root"/src/*.mm | "$root"/tests/*.cpp | "$root"/tests/*.hpp) ;;
  *) exit 0 ;;
esac

PATH="$HOME/.local/bin:/opt/homebrew/bin:$PATH"
if ! command -v uvx >/dev/null; then
  echo "cpp-lint hook: uvx not found, so C++ files are not checked (brew install uv)" >&2
  exit 1
fi
if ! out=$(uvx --quiet "$FORMAT" --style=file -i "$file" 2>&1); then
  printf 'cpp-lint hook: clang-format failed:\n%s\n' "$out" >&2
  exit 1
fi

# Headers have no compile command of their own; they are linted through the .cpp files.
case "$file" in *.hpp) exit 0 ;; esac
# The window's files are only part of the builds with Qt.
build=
for preset in debug app app-release; do
  if grep -qsF "\"file\": \"$file\"" "$root/build/$preset/compile_commands.json"; then
    build=$root/build/$preset
    break
  fi
done
if [ -z "$build" ]; then
  echo "cpp-lint hook: clang-tidy skipped; configure a build in desktop/ that has this file" >&2
  exit 1
fi
sdk=$(xcrun --show-sdk-path) || exit 1
if ! out=$(uvx --quiet "$TIDY" -p "$build" --quiet --warnings-as-errors='*' \
  --extra-arg=-isysroot --extra-arg="$sdk" "$file" 2>&1); then
  printf 'clang-tidy findings in %s:\n%s\n' "$file" "$out" >&2
  exit 2
fi
