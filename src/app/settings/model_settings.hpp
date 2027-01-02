// Which language model the agent and the shot captions use, and with which key. The only place
// that knows (plan 13 §2.7).
#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QObject>
#include <QString>
#include <functional>
#include <memory>
#include <thread>

#include "app/settings/key_store.hpp"
#include "model/llm.hpp"
#include "model/stop.hpp"

namespace editor {

/// What the user has set comes first, then the environment, then the defaults.
class ModelSettings : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("made by AppController")
  Q_PROPERTY(QString server READ server NOTIFY changed)
  Q_PROPERTY(QString agentModel READ agent_model NOTIFY changed)
  Q_PROPERTY(QString visionModel READ vision_model NOTIFY changed)
  /// The agent's model accepts images, so the agent may look at frames.
  Q_PROPERTY(bool agentSeesImages READ agent_sees_images NOTIFY changed)
  Q_PROPERTY(bool hasKey READ has_key NOTIFY changed)
  /// The key is in the Keychain, not from the environment.
  Q_PROPERTY(bool keySaved READ key_saved NOTIFY changed)
  /// Faces are looked for in new videos, on this Mac. Nothing to do with the model, but it is the
  /// other thing the user can decide about what happens to the footage.
  Q_PROPERTY(bool findFaces READ find_faces WRITE set_find_faces NOTIFY changed)
  /// Of the "Test" button: "", "running", "ok" or "failed".
  Q_PROPERTY(QString testState READ test_state NOTIFY testChanged)
  Q_PROPERTY(QString testError READ test_error NOTIFY testChanged)

 public:
  explicit ModelSettings(std::unique_ptr<KeyStore> keys, QObject* parent = nullptr);
  ~ModelSettings() override;

  /// An empty key leaves the saved one as it is. Returns what is wrong, or an empty text.
  Q_INVOKABLE QString save(const QString& server, const QString& agent_model,
                           const QString& vision_model, bool agent_sees_images, const QString& key);
  Q_INVOKABLE void removeKey();
  /// Asks the model for one word, with these settings. Saves nothing.
  Q_INVOKABLE void test(const QString& server, const QString& model, const QString& key);
  Q_INVOKABLE void clearTest();

  QString server() const;
  QString agent_model() const;
  QString vision_model() const;
  bool agent_sees_images() const;
  bool find_faces() const;
  void set_find_faces(bool find);
  bool has_key() const { return has_key_; }
  bool key_saved() const { return key_saved_; }
  QString test_state() const { return test_state_; }
  QString test_error() const { return test_error_; }

  /// For one agent run or one file. Null without a key. `stop` must outlive the client.
  std::unique_ptr<LlmClient> agent_client(const StopFlag* stop) const;
  std::unique_ptr<LlmClient> vision_client(const StopFlag* stop) const;

  /// Makes a client for a model. Tests put their own model here.
  using Connect = std::function<std::unique_ptr<LlmClient>(
      const QString& server, const QString& model, const std::string& key, const StopFlag* stop)>;
  void set_connect(Connect connect) { connect_ = std::move(connect); }

 signals:
  void changed();
  void testChanged();

 private:
  std::string key() const;
  void look_for_key();
  void stop_test();

  std::unique_ptr<KeyStore> keys_;
  Connect connect_;
  bool has_key_ = false;
  bool key_saved_ = false;
  QString test_state_, test_error_;
  StopFlag stop_ = false;
  std::thread test_thread_;
};

}  // namespace editor
