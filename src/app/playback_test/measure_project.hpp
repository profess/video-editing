// The measurements of a project with many cuts (plan 15 §4.8).
#pragma once

#include <QQuickWindow>
#include <QStringList>

#include "app/app_controller.hpp"

namespace editor {

struct ProjectMeasurement {
  /// One video, or the pictures of a slideshow.
  QStringList files;
  bool stills = false;
  int clips = 500;
  /// Measures while the video is being indexed. Otherwise waits until that is done.
  bool while_indexing = false;
  /// Only exports it and says how long that took.
  bool only_export = false;
  /// Of every clip.
  int speed_percent = 100;
  /// Half a second on every cut.
  std::string transition;
  /// Blur, glow and film grain on every clip.
  bool effects = false;
  /// Captions that show the word being said, two words a second.
  bool captions = false;
  /// Only the persons of every clip (plan 31). Waits for their outlines.
  bool persons = false;
  int fps = 30;
  int play_seconds = 120;
};

/// Cuts the video into pieces of 0.5 to 8 s, or puts the pictures one after another for 3 s each,
/// in a new project, opens that in the app's window,
/// plays, scrolls and drags, prints the numbers as JSON and quits. Runs from the event loop.
void measure_project(AppController* app, QQuickWindow* window, const ProjectMeasurement& what);

/// Remembers no key, so that nothing is sent to a model.
std::unique_ptr<KeyStore> no_keys();

}  // namespace editor
