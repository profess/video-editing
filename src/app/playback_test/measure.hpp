// The measurements of the playback test (plan 13 §4.1).
#pragma once

#include <QObject>
#include <QString>

#include "app/playback_test/player_controller.hpp"

namespace editor {

/// Plays, seeks and scrubs the file through the window's own controls, prints the numbers as JSON
/// and quits. Runs from the event loop, so the window keeps working meanwhile.
void measure(PlayerController* controller, const QString& file);

}  // namespace editor
