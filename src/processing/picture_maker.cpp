#include "processing/picture_maker.hpp"

#include <algorithm>
#include <charconv>
#include <memory>
#include <vector>

#include "media/media_file.hpp"
#include "media/pixel_buffer.hpp"
#include "processing/made_writer.hpp"
#include "processing/picture_steps.hpp"
#include "processing/smooth_motion.hpp"
#include "processing/stabilise.hpp"

extern "C" {
#include <libavutil/frame.h>
}

namespace editor {
namespace {

struct Recipe {
  bool deinterlace = false;
  int noise = 0;
  int stabilise = 0;
  int smooth = 1;
};

Recipe read_recipe(const std::string& text) {
  Recipe recipe;
  for (std::size_t at = 0; at < text.size();) {
    const std::size_t end = std::min(text.find(';', at), text.size());
    const std::string part = text.substr(at, end - at);
    const std::size_t equals = std::min(part.find('='), part.size());
    const std::string name = part.substr(0, equals);
    int value = 0;
    if (equals < part.size()) {
      std::from_chars(part.data() + equals + 1, part.data() + part.size(), value);
    }
    if (name == "deinterlace") {
      recipe.deinterlace = true;
    } else if (name == "noise") {
      recipe.noise = value;
    } else if (name == "stabilise") {
      recipe.stabilise = value;
    } else if (name == "smooth") {
      recipe.smooth = value;
    } else {
      throw MediaError("the app can't make this kind of file");
    }
    at = end + 1;
  }
  return recipe;
}

/// What FFmpeg does, before all that needs the Mac's own frameworks. Never empty.
std::string filters_of(const Recipe& recipe) {
  std::string filters;
  if (recipe.deinterlace) filters += "bwdif=mode=send_frame:deint=interlaced,";
  if (recipe.noise > 0) {
    // Below 0.008 the filter does nothing at 8 bits.
    const double a = 0.008 + 0.00072 * recipe.noise;
    filters += "atadenoise=";
    for (const char* plane : {"0", "1", "2"}) {
      filters += std::string(plane) + "a=" + std::to_string(a) + ":" + plane +
                 "b=" + std::to_string(2 * a) + ":";
    }
    filters += "s=9,";
  }
  // Nothing is calmed or made in between across a cut.
  if (recipe.stabilise > 0 || recipe.smooth > 1) filters += "scdet=threshold=10,";
  return filters.empty() ? "null" : filters.substr(0, filters.size() - 1);
}

}  // namespace

std::optional<Ms> make_picture(const std::filesystem::path& original, const std::string& recipe,
                               MadeRange range, const std::filesystem::path& output,
                               const std::function<bool(double)>& on_progress) {
  const Recipe wanted = read_recipe(recipe);
  const std::string filters = filters_of(wanted);
  const MediaFacts facts = probe(original);
  const double rate = facts.fps_den > 0 ? static_cast<double>(facts.fps_num) / facts.fps_den : 30;

  const int runs = wanted.stabilise > 0 ? 2 : 1;
  bool stopped = false;
  /// Whether to go on.
  const auto report = [&](int run, std::int64_t us) {
    const double length = std::max<double>(1, static_cast<double>(range.end_ms - range.start_ms));
    const double share =
        (static_cast<double>(us) / 1000 - static_cast<double>(range.start_ms)) / length;
    stopped = !on_progress((run + std::clamp(share, 0.0, 1.0)) / runs);
    return !stopped;
  };
  const ReadRange read{.start_ms = range.start_ms, .end_ms = range.end_ms};

  std::unique_ptr<Stabiliser> stabiliser;
  if (wanted.stabilise > 0) {
    CameraMeter meter;
    run_filters(
        original, MediaKind::video, filters + "," + CameraMeter::kFilters,
        [&](const AVFrame& frame, std::int64_t us) {
          meter.add(frame, us);
          return report(0, us);
        },
        read);
    if (stopped) return std::nullopt;
    stabiliser = std::make_unique<Stabiliser>(meter.path(wanted.stabilise));
  }

  std::unique_ptr<PictureWriter> writer;
  std::unique_ptr<Smoother> smoother;
  PixelCopier copier;
  PictureFormat format;
  std::int64_t first_us = 0;
  std::size_t count = 0;
  const auto write = [&](const MadePicture& picture) {
    writer->add(picture.pixels, picture.us - first_us);
  };
  run_filters(
      original, MediaKind::video, filters,
      [&](const AVFrame& frame, std::int64_t us) {
        if (!writer) {
          format = format_of(frame, rate * wanted.smooth);
          writer = std::make_unique<PictureWriter>(output, format);
          if (wanted.smooth > 1) smoother = std::make_unique<Smoother>(wanted.smooth, write);
          first_us = us;
        } else if (frame.width != format.width || frame.height != format.height) {
          throw MediaError("the size of the picture changes within the file");
        }
        MadePicture picture{.pixels = copier.copy(frame), .us = us, .is_cut = is_cut(frame)};
        tag_colours(picture.pixels, format);
        if (stabiliser) picture.pixels = stabiliser->draw(picture.pixels, count);
        ++count;
        if (smoother) {
          smoother->add(std::move(picture));
        } else {
          write(picture);
        }
        return report(runs - 1, us);
      },
      read);
  if (stopped) return std::nullopt;
  if (!writer) throw MediaError("the file has no pictures there");
  writer->finish();
  return (first_us + 500) / 1000;
}

}  // namespace editor
