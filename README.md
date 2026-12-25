<p align="center">
  <img src="desktop/packaging/icon.svg" width="112" alt="App icon">
</p>

<h1 align="center">Video Editor</h1>

<p align="center">
  A native Mac video editor with an agent built in.<br>
  Edit by hand, or say what you want and review it before it's applied.
</p>

<p align="center">
  <img src="desktop/docs/images/hero.png" alt="The editor with an agent's proposal open: media on the left, preview in the middle, the list of changes on the right, timeline below">
</p>

- **A real timeline.** Video, audio and text tracks with snapping, ripple edits and full undo history.
- **An agent that knows your footage.** It can search speech, silences and shots, and it makes the same edits you can.
- **You stay in charge.** Every agent request is a single undo step. Your original files are never changed by editing.

## How it works

<table>
  <tr>
    <td width="50%" valign="top">
      <h3>1. Add your media</h3>
      <img src="desktop/docs/images/step-1-import.png" alt="The media library with indexed files">
      <p>Create a project, then drop in video and audio. Drag files onto the timeline.</p>
    </td>
    <td width="50%" valign="top">
      <h3>2. Edit</h3>
      <img src="desktop/docs/images/step-2-edit.png" alt="The timeline with a clip split in two">
      <p>Split with <kbd>S</kbd>, add text with <kbd>T</kbd>. Hold <kbd>⇧</kbd> while trimming to close the gap.</p>
    </td>
  </tr>
  <tr>
    <td width="50%" valign="top">
      <h3>3. Ask the agent</h3>
      <img src="desktop/docs/images/step-3-agent.png" alt="An agent proposal with Apply, Revise and Discard">
      <p><em>“Open on the desert shot and add a title.”</em> <b>Plan</b> lets you review first; <b>Normal</b> edits right away.</p>
    </td>
    <td width="50%" valign="top">
      <h3>4. Export</h3>
      <img src="desktop/docs/images/step-4-export.png" alt="The export dialog after saving an MP4">
      <p>Click <b>Export</b> for an H.264 MP4 that matches the preview.</p>
    </td>
  </tr>
</table>

Press <kbd>Space</kbd> to play, <kbd>⌘Z</kbd> to undo, and <kbd>?</kbd> for every shortcut.

## Get started

You need a Mac with Apple Silicon and macOS 13 or later. There is no download yet, so build it from source with CMake 3.25+, Ninja, [vcpkg](https://vcpkg.io) and Qt 6.10.3 ([full setup](desktop/AGENTS.md#build-and-test)):

```sh
cd desktop
export VCPKG_ROOT=~/vcpkg QT_ROOT=~/Qt/6.10.3/macos
cmake --preset app-release            # slow the first time: it builds FFmpeg and Whisper
cmake --build --preset app-release
open build/app-release/editor.app
```

**To use the agent,** open Settings (<kbd>⌘,</kbd>) and enter the address and API key of an OpenAI-compatible model server. The key is kept in your Keychain. To make speech searchable, click **Download** in the media library (490 MB, once).

**Privacy:** speech recognition runs on your Mac. With a key set, sampled frames are sent to your model server to describe shots, and agent requests include your timeline and transcript. Without a key, nothing is sent and all manual editing still works.

## Learn more

[Architecture and development](desktop/AGENTS.md) · [Plans](desktop/plans/README.md) · [Decisions](DECISIONS.md)

Built with C++20, Qt 6, Metal, FFmpeg and whisper.cpp. The repo also holds the earlier web version, which this app replaces.

<sub>Footage in the screenshots: <a href="https://durian.blender.org">Sintel</a>, © Blender Foundation, <a href="https://creativecommons.org/licenses/by/3.0/">CC BY 3.0</a>, cropped and re-edited.</sub>
