#include "app/background/made_storage.hpp"

#include <QLocale>
#include <QSettings>
#include <QStandardPaths>
#include <cstdint>

namespace editor {
namespace {

const QString kLimit = QStringLiteral("madeFilesLimitGb");
constexpr int kUsualLimit = 20;
constexpr std::uintmax_t kGigabyte = 1'000'000'000;

std::filesystem::path folder() {
  return std::filesystem::path(
             QStandardPaths::writableLocation(QStandardPaths::CacheLocation).toStdString()) /
         "made";
}

}  // namespace

MadeStorage::MadeStorage(QObject* parent) : QObject(parent), cache_(folder()) { trim(); }

int MadeStorage::limit() const {
  const int saved = QSettings().value(kLimit, kUsualLimit).toInt();
  return limits().contains(saved) ? saved : kUsualLimit;
}

void MadeStorage::set_limit(int gigabytes) {
  if (gigabytes == limit() || !limits().contains(gigabytes)) return;
  QSettings().setValue(kLimit, gigabytes);
  trim();
}

QString MadeStorage::used() const {
  return QLocale().formattedDataSize(static_cast<qint64>(cache_.size()), 1,
                                     QLocale::DataSizeSIFormat);
}

bool MadeStorage::emptyNow() {
  const std::set<std::filesystem::path> keep = in_use();
  cache_.trim(0, keep);
  emit changed();
  return !keep.empty();
}

void MadeStorage::trim() {
  cache_.trim(static_cast<std::uintmax_t>(limit()) * kGigabyte, in_use());
  emit changed();
}

void MadeStorage::set_in_use(std::function<std::set<std::filesystem::path>()> in_use) {
  in_use_ = std::move(in_use);
}

std::set<std::filesystem::path> MadeStorage::in_use() const {
  return in_use_ ? in_use_() : std::set<std::filesystem::path>();
}

}  // namespace editor
