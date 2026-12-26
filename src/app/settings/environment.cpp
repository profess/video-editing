#include "app/settings/environment.hpp"

#include <QFile>
#include <QHash>

namespace editor {
namespace {

#ifdef EDITOR_ENV_FILE
QHash<QString, QString> read_env_file() {
  QHash<QString, QString> values;
  QFile file(QStringLiteral(EDITOR_ENV_FILE));
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return values;
  while (!file.atEnd()) {
    const QString line = QString::fromUtf8(file.readLine()).trimmed();
    const qsizetype equals = line.indexOf(u'=');
    if (line.startsWith(u'#') || equals <= 0) continue;
    QString value = line.mid(equals + 1).trimmed();
    if (value.size() >= 2 && (value[0] == u'"' || value[0] == u'\'') && value.back() == value[0]) {
      value = value.mid(1, value.size() - 2);
    }
    values[line.left(equals).trimmed()] = value;
  }
  return values;
}
#endif

}  // namespace

QString environment(const char* name) {
  if (qEnvironmentVariableIsSet(name)) return qEnvironmentVariable(name);
#ifdef EDITOR_ENV_FILE
  static const QHash<QString, QString> values = read_env_file();
  return values.value(QString::fromLatin1(name));
#else
  return {};
#endif
}

}  // namespace editor
