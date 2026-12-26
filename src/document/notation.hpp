// Readable timeline notation, the same text the web app shows the agent and the shared
// operation cases expect:
//
//     video: [c1 0s-10s a1@0s] [gap 10s-15s] [c2 15s-35s a2@0s]
//     text: [t1 0s-3s "Intro" bottom]
#pragma once

#include <string>

#include "document/document.hpp"

namespace editor {

/// A video or audio track with its gaps, or an overlay track's items.
std::string format_track(const Track& track);

/// One line per track in stacking order: `<track id>: <items>`.
std::string format_timeline(const ProjectDocument& document);

}  // namespace editor
