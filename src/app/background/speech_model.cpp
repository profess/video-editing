#include "app/background/speech_model.hpp"

#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <array>
#include <utility>

#include "app/settings/environment.hpp"

namespace editor {
namespace {

/// Of the download, in the same order as `files()`.
constexpr std::array kVariables = {"WHISPER_CPP_MODEL", "WHISPER_CPP_VAD_MODEL"};

QString folder() {
  return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) +
         QStringLiteral("/models");
}

}  // namespace

std::vector<SpeechModel::File> SpeechModel::files() {
  const QString host = QStringLiteral("https://huggingface.co/");
  return {{QStringLiteral("ggml-small.bin"),
           QUrl(host + QStringLiteral("ggerganov/whisper.cpp/resolve/main/ggml-small.bin")),
           "1be3a9b2063867b937e64e2ec7483364a79917e157fa98c5d94b5c1fffea987b", 487'601'967},
          {QStringLiteral("ggml-silero-v5.1.2.bin"),
           QUrl(host + QStringLiteral("ggml-org/whisper-vad/resolve/main/ggml-silero-v5.1.2.bin")),
           "29940d98d42b91fbd05ce489f3ecf7c72f0a42f027e4875919a28fb4c04ea2cf", 885'098}};
}

SpeechModel::SpeechModel(std::vector<File> files, QObject* parent)
    : QObject(parent), files_(std::move(files)) {
  ready_ = std::filesystem::exists(model()) && std::filesystem::exists(vad_model());
}

std::filesystem::path SpeechModel::path(std::size_t file) const {
  const QString given = environment(kVariables.at(file));
  return (given.isEmpty() ? folder() + u'/' + files_.at(file).name : given).toStdString();
}

double SpeechModel::progress() const {
  qint64 total = 0;
  for (const File& file : files_) total += file.size;
  return total == 0 ? 0 : static_cast<double>(received_) / static_cast<double>(total);
}

void SpeechModel::download() {
  if (downloading() || ready_) return;
  error_.clear();
  current_ = 0;
  if (!QDir().mkpath(folder())) return fail(tr("The folder for it can't be made."));
  next();
  emit changed();
}

void SpeechModel::next() {
  while (current_ < files_.size() && QFileInfo::exists(folder() + u'/' + files_[current_].name)) {
    ++current_;
  }
  received_ = 0;
  for (std::size_t i = 0; i < current_; ++i) received_ += files_[i].size;
  if (current_ == files_.size()) {
    ready_ = true;
    emit changed();
    return;
  }
  const File& file = files_[current_];
  output_ = std::make_unique<QSaveFile>(folder() + u'/' + file.name);
  if (!output_->open(QIODevice::WriteOnly)) return fail(output_->errorString());
  hash_.reset();
  QNetworkRequest request(file.url);
  request.setTransferTimeout(std::chrono::seconds(30));
  reply_ = network_.get(request);
  connect(reply_, &QNetworkReply::readyRead, this, &SpeechModel::receive);
  connect(reply_, &QNetworkReply::finished, this, &SpeechModel::finish);
}

void SpeechModel::receive() {
  if (!reply_ || !output_) return;
  const QByteArray data = reply_->readAll();
  hash_.addData(data);
  received_ += data.size();
  if (output_->write(data) != data.size()) return fail(output_->errorString());
  emit progressChanged();
}

void SpeechModel::finish() {
  if (!reply_) return;
  if (reply_->error() != QNetworkReply::NoError) return fail(reply_->errorString());
  receive();
  if (!output_) return;  // the disk is full
  if (hash_.result().toHex() != files_[current_].sha256) {
    return fail(tr("The downloaded file is damaged. Try again."));
  }
  if (!output_->commit()) return fail(output_->errorString());
  output_.reset();
  reply_->deleteLater();
  reply_ = nullptr;
  next();
}

void SpeechModel::fail(const QString& error) {
  error_ = error;
  output_.reset();  // removes what there is of the file
  if (QNetworkReply* reply = std::exchange(reply_, nullptr)) {
    reply->disconnect(this);
    reply->abort();
    reply->deleteLater();
  }
  emit changed();
}

void SpeechModel::cancel() {
  if (downloading()) fail({});
}

}  // namespace editor
