#include "app/background/indexer.hpp"

#include <pthread.h>

#include <QCoreApplication>
#include <algorithm>
#include <chrono>
#include <map>
#include <memory>
#include <optional>
#include <utility>

namespace editor {
namespace {

QString describe(LayerName layer) {
  switch (layer) {
    case LayerName::silences:
      return Indexer::tr("Silences");
    case LayerName::transcript:
      return Indexer::tr("Speech");
    case LayerName::loudness:
      return Indexer::tr("Loudness");
    case LayerName::beats:
      return Indexer::tr("Beats");
    case LayerName::motion:
      return Indexer::tr("Motion");
    case LayerName::faces:
      return Indexer::tr("Finding faces");
    case LayerName::shots:
      return Indexer::tr("Shots");
    case LayerName::captions:
      return Indexer::tr("Descriptions");
  }
  return {};
}

/// The steps under way as one text: "Speech 40 % · Shots 75 %".
class Steps {
 public:
  /// Returns the text if it is time to show it: when a step begins or ends, else twice a second.
  std::optional<QString> update(LayerName layer, double share) {
    if (share >= 1) {
      active_.erase(layer);
    } else if (!active_.insert_or_assign(layer, share).second &&
               Clock::now() - shown_ < std::chrono::milliseconds(500)) {
      return std::nullopt;
    }
    shown_ = Clock::now();
    QStringList parts;
    for (const auto& [step, done] : active_) {
      parts << QStringLiteral("%1 %2 %").arg(describe(step)).arg(static_cast<int>(done * 100));
    }
    return parts.empty() ? Indexer::tr("Indexing…") : parts.join(QStringLiteral(" · "));
  }

 private:
  using Clock = std::chrono::steady_clock;
  std::map<LayerName, double> active_;
  Clock::time_point shown_;
};

/// Lets the window and playback go first. Threads that FFmpeg and whisper.cpp start don't take
/// this over.
void yield_to_the_user() { pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0); }

MediaFacts facts_of(const AssetInfo& info) {
  return {.duration_ms = info.duration_ms,
          .has_audio = info.has_audio,
          .has_video = info.has_video,
          .is_still = info.is_still};
}

}  // namespace

Indexer::Indexer(EditorSession* session, const ModelSettings* settings, const SpeechModel* speech)
    : session_(session), settings_(settings), speech_(speech) {
  pool_.setMaxThreadCount(1);
  const auto look_again = [this] {
    given_up_.clear();
    next();
  };
  connect(session_->library(), &MediaLibrary::mediaAdded, this, look_again);
  connect(settings_, &ModelSettings::changed, this, look_again);
  connect(speech_, &SpeechModel::changed, this, look_again);
  next();
}

Indexer::~Indexer() {
  stop_ = true;
  pool_.waitForDone();
  // What the thread sent last would be thrown away with this object.
  QCoreApplication::sendPostedEvents(this, QEvent::MetaCall);
}

void Indexer::retry(const QString& asset_id) {
  retry_.insert(asset_id.toStdString());
  next();
}

bool Indexer::wants(const MediaEntry& entry) const {
  const std::string& id = entry.info.id;
  if (entry.missing) return false;
  if (retry_.contains(id)) return true;
  return !given_up_.contains(id) && has_work(session_->project().footage(id), speech_->ready(),
                                             settings_->has_key(), settings_->find_faces());
}

bool Indexer::wants(const std::string& asset_id) const {
  const auto& media = session_->project().media();
  const auto entry =
      std::ranges::find(media, asset_id, [](const MediaEntry& one) { return one.info.id; });
  return asset_id == current_ || (entry != media.end() && wants(*entry));
}

void Indexer::next() {
  if (busy() || stop_) return;
  const auto& media = session_->project().media();
  const auto wanted =
      std::ranges::find_if(media, [&](const MediaEntry& entry) { return wants(entry); });
  if (wanted != media.end()) start(*wanted);
}

void Indexer::start(const MediaEntry& entry) {
  current_ = entry.info.id;
  retry_.erase(current_);
  with_faces_ = settings_->find_faces();
  session_->library()->show_indexing(current_, tr("Indexing…"));
  if (speech_->ready() && !transcriber_) {
    transcriber_ = std::make_unique<Transcriber>(speech_->model(), speech_->vad_model());
  }
  pool_.start([this, path = entry.path, facts = facts_of(entry.info),
               known = session_->project().footage(current_),
               vision = std::shared_ptr<LlmClient>(settings_->vision_client(&stop_)),
               with_faces = with_faces_]() mutable {
    // The destructor waits for this thread, so `this` outlives every call here.
    const auto in_window = [this](auto call) {
      QMetaObject::invokeMethod(this, std::move(call), Qt::QueuedConnection);
    };
    Steps steps;
    const auto on_change = [&](const FootageLayers& so_far) {
      in_window([this, so_far] { session_->library()->put_footage(current_, so_far); });
    };
    const auto on_progress = [&](LayerName layer, double share) {
      if (layer == LayerName::transcript && share >= 1) {
        in_window([this] { session_->library()->show_heard({}); });
      }
      if (const auto text = steps.update(layer, share)) {
        in_window([this, text] { session_->library()->show_indexing(current_, *text); });
      }
    };
    const auto on_heard = [&](const std::string& text) {
      in_window([this, text] {
        session_->library()->show_heard(QString::fromStdString(text).simplified());
      });
    };
    yield_to_the_user();
    try {
      FootageLayers layers = analyze(path, facts,
                                     {.transcriber = transcriber_.get(),
                                      .vision = vision.get(),
                                      .faces = with_faces,
                                      .stop = &stop_,
                                      .on_thread = yield_to_the_user,
                                      .on_change = on_change,
                                      .on_progress = on_progress,
                                      .on_heard = on_heard},
                                     std::move(known));
      in_window([this, layers = std::move(layers)] { finish(layers); });
    } catch (const Stopped&) {
      return;  // the project is being closed
    }
  });
}

void Indexer::finish(const FootageLayers& layers) {
  const std::string id = std::exchange(current_, {});
  session_->library()->put_footage(id, layers);
  session_->library()->show_heard({});
  session_->library()->show_indexing({}, {});
  // Faces may have been switched on meanwhile: then it is their turn now.
  if (has_work(layers, speech_->ready(), settings_->has_key(), with_faces_)) given_up_.insert(id);
  next();
  emit finished(QString::fromStdString(id));
}

}  // namespace editor
