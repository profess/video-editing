// The picture and sound of a project at the playhead: the exact frame while paused, and playback
// that follows the sound (plan 13 §2.4).
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "engine/sound/sound_output.hpp"
#include "engine/video/picture.hpp"
#include "engine/video/source_pool.hpp"
#include "engine/video/still_store.hpp"
#include "media/made_file.hpp"
#include "playback/scene.hpp"

namespace editor {

/// A media file that is there. Missing ones have no entry.
using MediaFiles = std::map<std::string, std::filesystem::path>;

struct LayerPicture {
  Placement place;
  /// How the file's pictures must be turned to be upright, in degrees.
  int rotation = 0;
  Picture picture;
  Look look = {};
  std::optional<MaskNow> mask = {};
  std::vector<LayerEffect> effects = {};
  double source_ms = 0;
  /// The outline of the persons at the same moment, if a mask needs it.
  std::optional<Picture> person = {};
};

/// Both pictures of a transition that a shader mixes. One that is absent counts as transparent.
struct TransitionPicture {
  std::optional<LayerPicture> before, after;
  int code = 0;
  double progress = 0;
  double angle = 0;
};

/// What to draw, bottom to top.
struct PreviewFrame {
  int width = 0;
  int height = 0;
  std::vector<std::variant<LayerPicture, TransitionPicture, SolidLayer, ShapeLayer, TextLayer>>
      layers;
  /// Every picture is the right one, not only a near one.
  bool exact = false;
  /// Nothing is still being opened. Until then the frame before should stay on the screen.
  bool complete = false;
};

/// Calls come from the UI thread, except `current`, which the drawing thread calls while the UI
/// thread waits.
class Preview {
 public:
  /// `on_change` is called on other threads when `current` may have changed.
  explicit Preview(std::function<void()> on_change);

  /// What to show. While playing it goes on from the same time. Throws std::runtime_error.
  /// `made` has files that take the place of a clip's original. One that can't be read is left out
  /// until the next call. Without its outline, a clip whose mask is a person isn't shown, and an
  /// effect that is limited to one does nothing.
  void set_project(ProjectDocument document, const std::vector<AssetInfo>& assets, MediaFiles files,
                   MadeByClip made = {});

  /// Goes to a time, and keeps playing if it was. The newest call counts.
  void show(Ms at);
  /// Throws std::runtime_error if there is no sound output.
  void play();
  void pause();
  bool playing() const { return playing_; }
  /// While playing, the time that is heard now.
  Ms position() const;

  PreviewFrame current();
  /// For measuring: gets the number of each frame that `current` returns, and whether it is exact.
  void watch(std::function<void(std::int64_t frame, bool exact)> on_frame) {
    on_frame_ = std::move(on_frame);
  }

  /// Playing, but the pictures have not kept up for a moment.
  bool falling_behind() const;
  /// Asset id to why it can't be shown, among the clips drawn last.
  const std::map<std::string, std::string>& errors() const { return errors_; }
  /// Clip id to why the outline of its persons can't be read.
  const std::map<std::string, std::string>& outline_errors() const { return outline_errors_; }

 private:
  std::int64_t position_us() const;
  /// The made file that takes the place of this clip's original, or null.
  const MadeFile* made_for(const std::string& clip_id) const;
  /// The outline that belongs to the picture that is shown of the clip, or null.
  const MadeFile* outline_for(const std::string& clip_id) const;
  /// The outline at the time of `shown`, a picture of the clip whose file is asked for `us`.
  VideoSource::Shown outline_at(const VideoLayer& layer, const MadeFile& outline, std::int64_t us,
                                const VideoSource::Shown& shown, const SourceFacts& facts);
  /// The picture of a clip at hand, and whether it covers everything below it. Asks for what comes
  /// next, and marks the frame if it isn't ready.
  std::optional<LayerPicture> picture_of(VideoLayer video, PreviewFrame& frame,
                                         std::set<std::string>& in_use);
  /// Gets the pictures of a clip ready that it shows from `frame` on.
  void prepare(const Clip& clip, std::int64_t frame, const std::filesystem::path& file,
               const SourceFacts& facts, std::set<std::string>& in_use);
  void prepare_upcoming(std::int64_t now, std::set<std::string>& in_use);

  ProjectDocument document_;
  Facts facts_;
  MediaFiles files_;
  MadeByClip made_;
  std::set<std::filesystem::path> unreadable_;  // of the made ones
  std::set<std::string> smooth_;                // clips with more pictures than their original
  Ms duration_ = 0;
  Ms at_ = 0;
  bool playing_ = false;
  double exact_at_ = 0;  // when the last exact frame was handed out
  std::map<std::string, std::string> errors_;
  std::map<std::string, std::string> outline_errors_;
  std::unique_ptr<SoundOutput> sound_;
  std::function<void(std::int64_t, bool)> on_frame_;
  SourcePool pool_;
  StillStore stills_;
};

}  // namespace editor
