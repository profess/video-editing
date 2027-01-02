#include "app/settings/model_settings.hpp"

#include <QSettings>
#include <QUrl>
#include <chrono>
#include <utility>

#include "app/settings/environment.hpp"
#include "model/claude_client.hpp"

namespace editor {
namespace {

const QString kServer = QStringLiteral("model/server");
const QString kAgentModel = QStringLiteral("model/agent");
const QString kVisionModel = QStringLiteral("model/vision");
const QString kSeesImages = QStringLiteral("model/agentSeesImages");
const QString kFindFaces = QStringLiteral("footage/findFaces");

QString from_environment(const char* name, const char* fallback) {
  const QString value = environment(name);
  return value.isEmpty() ? QString::fromLatin1(fallback) : value;
}

QString default_server() {
  return from_environment("NRP_BASE_URL", "https://api.anthropic.com/v1");
}
QString default_agent_model() { return from_environment("LLM_AGENT_MODEL", "claude-sonnet-5-6"); }
QString default_vision_model() { return from_environment("LLM_VISION_MODEL", "claude-haiku-5-5"); }
bool default_sees_images() { return environment("LLM_AGENT_VISION") == QStringLiteral("true"); }

/// Remembers only what differs, so that the defaults can change.
void remember(const QString& name, const QVariant& value, const QVariant& fallback) {
  QSettings settings;
  if (value == fallback || value.toString().isEmpty()) {
    settings.remove(name);
  } else {
    settings.setValue(name, value);
  }
}

QString clean_server(const QString& text) {
  QString server = text.trimmed();
  while (server.endsWith(u'/')) server.chop(1);
  return server;
}

/// What is wrong with the address, or an empty text. The key must not cross a network in the open.
QString server_problem(const QString& server) {
  if (server.isEmpty()) return {};
  const QUrl url(server, QUrl::StrictMode);
  if (!url.isValid() || url.host().isEmpty()) {
    return ModelSettings::tr("The server address must look like https://example.com/v1.");
  }
  const bool local = url.host() == QStringLiteral("localhost") ||
                     url.host() == QStringLiteral("127.0.0.1") ||
                     url.host() == QStringLiteral("::1");
  if (url.scheme() != QStringLiteral("https") &&
      !(url.scheme() == QStringLiteral("http") && local)) {
    return ModelSettings::tr("The server address must start with https://.");
  }
  return {};
}

}  // namespace

ModelSettings::ModelSettings(std::unique_ptr<KeyStore> keys, QObject* parent)
    : QObject(parent), keys_(std::move(keys)) {
  connect_ = [](const QString& server, const QString& model, const std::string& key,
                const StopFlag* stop) {
    return make_client(
        {.base_url = server.toStdString(), .token = key, .model = model.toStdString()}, stop);
  };
  look_for_key();
}

ModelSettings::~ModelSettings() { stop_test(); }

void ModelSettings::look_for_key() {
  key_saved_ = keys_->has_key();
  has_key_ = key_saved_ || !environment("NRP_API_KEY").isEmpty();
}

QString ModelSettings::server() const {
  return clean_server(QSettings().value(kServer, default_server()).toString());
}
QString ModelSettings::agent_model() const {
  return QSettings().value(kAgentModel, default_agent_model()).toString();
}
QString ModelSettings::vision_model() const {
  return QSettings().value(kVisionModel, default_vision_model()).toString();
}
bool ModelSettings::agent_sees_images() const {
  return QSettings().value(kSeesImages, default_sees_images()).toBool();
}

bool ModelSettings::find_faces() const { return QSettings().value(kFindFaces, true).toBool(); }

void ModelSettings::set_find_faces(bool find) {
  if (find == find_faces()) return;
  remember(kFindFaces, find, true);
  emit changed();
}

std::string ModelSettings::key() const {
  if (key_saved_) return keys_->key().value_or("");
  return environment("NRP_API_KEY").toStdString();
}

std::unique_ptr<LlmClient> ModelSettings::agent_client(const StopFlag* stop) const {
  const std::string token = key();
  return token.empty() ? nullptr : connect_(server(), agent_model(), token, stop);
}

std::unique_ptr<LlmClient> ModelSettings::vision_client(const StopFlag* stop) const {
  const std::string token = key();
  return token.empty() ? nullptr : connect_(server(), vision_model(), token, stop);
}

QString ModelSettings::save(const QString& server, const QString& agent_model,
                            const QString& vision_model, bool agent_sees_images,
                            const QString& key) {
  const QString address = clean_server(server);
  if (const QString problem = server_problem(address); !problem.isEmpty()) return problem;
  if (const QString entered = key.trimmed(); !entered.isEmpty()) {
    if (!keys_->set_key(entered.toStdString())) {
      return tr("The key could not be saved in the Keychain.");
    }
  }
  remember(kServer, address, clean_server(default_server()));
  remember(kAgentModel, agent_model.trimmed(), default_agent_model());
  remember(kVisionModel, vision_model.trimmed(), default_vision_model());
  remember(kSeesImages, agent_sees_images, default_sees_images());
  look_for_key();
  emit changed();
  return {};
}

void ModelSettings::removeKey() {
  keys_->set_key({});
  look_for_key();
  emit changed();
}

void ModelSettings::stop_test() {
  stop_ = true;
  if (test_thread_.joinable()) test_thread_.join();
  stop_ = false;
}

void ModelSettings::clearTest() {
  if (test_state_ == QStringLiteral("running")) return;
  test_state_.clear();
  test_error_.clear();
  emit testChanged();
}

void ModelSettings::test(const QString& server, const QString& model, const QString& key) {
  if (test_state_ == QStringLiteral("running")) return;
  stop_test();
  const std::string token = key.trimmed().isEmpty() ? this->key() : key.trimmed().toStdString();
  test_error_ = token.empty() ? tr("Enter a key first.") : server_problem(clean_server(server));
  test_state_ = test_error_.isEmpty() ? QStringLiteral("running") : QStringLiteral("failed");
  emit testChanged();
  if (!test_error_.isEmpty()) return;

  std::shared_ptr<LlmClient> client =
      connect_(clean_server(server), model.trimmed(), token, &stop_);
  test_thread_ = std::thread([this, client = std::move(client)] {
    // The destructor waits for this thread.
    QString error;
    try {
      client->complete({text_message("user", "Answer with the word OK.")}, {},
                       std::chrono::steady_clock::now() + std::chrono::seconds(30), {});
    } catch (const std::exception& problem) {
      error = QString::fromUtf8(problem.what());
    }
    QMetaObject::invokeMethod(
        this,
        [this, error] {
          test_state_ = error.isEmpty() ? QStringLiteral("ok") : QStringLiteral("failed");
          test_error_ = error;
          emit testChanged();
        },
        Qt::QueuedConnection);
  });
}

}  // namespace editor
