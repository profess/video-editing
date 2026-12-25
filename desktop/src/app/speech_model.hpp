// The files of the speech recognizer: too large to ship with the app, so the user downloads them
// once (plan 13 §4.3).
#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QCryptographicHash>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QSaveFile>
#include <QUrl>
#include <filesystem>
#include <memory>
#include <vector>

namespace editor {

class SpeechModel : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("made by AppController")
  Q_PROPERTY(bool ready READ ready NOTIFY changed)
  Q_PROPERTY(bool downloading READ downloading NOTIFY changed)
  Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
  /// Why the download failed, or empty.
  Q_PROPERTY(QString error READ error NOTIFY changed)

 public:
  struct File {
    QString name;
    QUrl url;
    QByteArray sha256;  // in hex
    qint64 size = 0;
  };
  /// The recognizer, then the voice detector.
  static std::vector<File> files();

  explicit SpeechModel(QObject* parent = nullptr) : SpeechModel(files(), parent) {}
  explicit SpeechModel(std::vector<File> files, QObject* parent = nullptr);

  Q_INVOKABLE void download();
  Q_INVOKABLE void cancel();

  bool ready() const { return ready_; }
  bool downloading() const { return reply_ != nullptr; }
  double progress() const;
  QString error() const { return error_; }

  /// `WHISPER_CPP_MODEL` and `WHISPER_CPP_VAD_MODEL`, or where the download puts them.
  std::filesystem::path model() const { return path(0); }
  std::filesystem::path vad_model() const { return path(1); }

 signals:
  void changed();
  void progressChanged();

 private:
  std::filesystem::path path(std::size_t file) const;
  void next();
  void receive();
  void finish();
  void fail(const QString& error);

  std::vector<File> files_;
  QNetworkAccessManager network_;
  QPointer<QNetworkReply> reply_;
  std::unique_ptr<QSaveFile> output_;
  QCryptographicHash hash_{QCryptographicHash::Sha256};
  std::size_t current_ = 0;
  qint64 received_ = 0;  // of all files
  bool ready_ = false;
  QString error_;
};

}  // namespace editor
