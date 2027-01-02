// Export options as the window has them, and the ones used last.
#pragma once

#include <QVariantMap>

#include "export/export_options.hpp"

namespace editor {

/// `kind`, `codec`, `quality`, `sound` and `captions` with the names of the values of
/// ExportOptions, `short_side`, `range_start_ms`, `range_end_ms`, `caption_track`,
/// `hide_caption_track`. What is absent has its default.
ExportOptions export_options(const QVariantMap& given);

/// Without a range and a caption track, which belong to one project.
QVariantMap last_export_options();
void remember_export_options(const QVariantMap& given);

}  // namespace editor
