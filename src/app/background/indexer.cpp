#include "app/background/indexer.hpp"

#include <algorithm>
#include <memory>
#include <utility>

namespace editor {
namespace {

QString describe(LayerName layer) {
  switch (layer) {
    case LayerName::silences:
      return Indexer::tr("Finding silences…");
    case LayerName::transcript:
      return Indexer::tr("Writing down the speech…");
    case LayerName::shots:
      return Indexer::tr("Finding shots…");
    case LayerName::captions:
      return Indexer::tr("Describing the shots…");
  }
  return {};
}

MediaFacts facts_of(const AssetInfo& info) {
  return {
      .duration_ms = info.duration_ms, .has_audio = info.has_audio, .has_video = info.has_video};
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
}

void Indexer::retry(const QString& asset_id) {
  retry_.insert(asset_id.toStdString());
  next();
}

void Indexer::next() {
  if (busy()) return;
  const Project& project = session_->project();
  const auto& media = project.media();
  const auto wanted = std::ranges::find_if(media, [&](const MediaEntry& entry) {
    const std::string& id = entry.info.id;
    if (entry.missing) return false;
    if (retry_.contains(id)) return true;
    return !given_up_.contains(id) &&
           has_work(project.footage(id), speech_->ready(), settings_->has_key());
  });
  if (wanted != media.end()) start(*wanted);
}

void Indexer::start(const MediaEntry& entry) {
  current_ = entry.info.id;
  retry_.erase(current_);
  session_->library()->show_indexing(current_, tr("Indexing…"));
  if (speech_->ready() && !transcriber_) {
    transcriber_ = std::make_unique<Transcriber>(speech_->model(), speech_->vad_model());
  }
  pool_.start([this, path = entry.path, facts = facts_of(entry.info),
               known = session_->project().footage(current_),
               vision = std::shared_ptr<LlmClient>(settings_->vision_client(&stop_))]() mutable {
    // The destructor waits for this thread, so `this` outlives every call here.
    const auto on_layer = [this](LayerName layer, const FootageLayers& so_far) {
      QMetaObject::invokeMethod(
          this,
          [this, layer, so_far] {
            session_->library()->put_footage(current_, so_far);
            session_->library()->show_indexing(current_, describe(layer));
          },
          Qt::QueuedConnection);
    };
    try {
      FootageLayers layers = analyze(path, facts,
                                     {.transcriber = transcriber_.get(),
                                      .vision = vision.get(),
                                      .stop = &stop_,
                                      .on_layer = on_layer},
                                     std::move(known));
      QMetaObject::invokeMethod(
          this, [this, layers = std::move(layers)] { finish(layers); }, Qt::QueuedConnection);
    } catch (const Stopped&) {
      return;  // the project is being closed
    }
  });
}

void Indexer::finish(const FootageLayers& layers) {
  const std::string id = std::exchange(current_, {});
  session_->library()->put_footage(id, layers);
  session_->library()->show_indexing({}, {});
  if (has_work(layers, speech_->ready(), settings_->has_key())) given_up_.insert(id);
  next();
}

}  // namespace editor
