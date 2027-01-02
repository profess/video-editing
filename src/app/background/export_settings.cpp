#include "app/background/export_settings.hpp"

#include <QSettings>
#include <limits>
#include <rfl.hpp>

namespace editor {
namespace {

const QString kLast = QStringLiteral("exportOptions");

/// Nothing if the name is unknown, such as one from a newer version.
template <class Enum>
void read(const QVariantMap& given, const char* name, Enum& value) {
  const auto found = given.find(QLatin1String(name));
  if (found == given.end()) return;
  if (const auto known = rfl::string_to_enum<Enum>(found->toString().toStdString())) value = *known;
}

}  // namespace

ExportOptions export_options(const QVariantMap& given) {
  ExportOptions options;
  read(given, "kind", options.kind);
  read(given, "codec", options.codec);
  read(given, "quality", options.quality);
  read(given, "sound", options.sound);
  read(given, "captions", options.captions);
  options.short_side = given.value(QStringLiteral("short_side")).toInt();
  const QVariant start = given.value(QStringLiteral("range_start_ms"));
  const QVariant end = given.value(QStringLiteral("range_end_ms"));
  if (start.isValid() || end.isValid()) {
    options.range = {start.toLongLong(),
                     end.isValid() ? end.toLongLong() : std::numeric_limits<std::int32_t>::max()};
  }
  options.caption_track = given.value(QStringLiteral("caption_track")).toString().toStdString();
  options.hide_caption_track = given.value(QStringLiteral("hide_caption_track")).toBool();
  return options;
}

QVariantMap last_export_options() { return QSettings().value(kLast).toMap(); }

void remember_export_options(const QVariantMap& given) {
  QVariantMap kept = given;
  for (const char* name : {"range_start_ms", "range_end_ms", "caption_track"}) {
    kept.remove(QLatin1String(name));
  }
  QSettings().setValue(kLast, kept);
}

}  // namespace editor
