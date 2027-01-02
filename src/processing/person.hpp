// Finds the persons in every picture of a video and writes their outline as a small grey video:
// white where somebody is (plan 31 §4.4).
#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>

#include "document/processing.hpp"
#include "media/pixel_buffer.hpp"

namespace editor {

/// What a second of it takes on the disk at most.
inline constexpr double kOutlineBytesPerSecond = 1'000'000;

/// Looks at the pictures of one shot, in order.
class PersonFinder {
 public:
  PersonFinder() = default;
  virtual ~PersonFinder() = default;
  PersonFinder(const PersonFinder&) = delete;
  PersonFinder& operator=(const PersonFinder&) = delete;
  /// One byte for each place of the outline, 255 where a person is, in a size of its own. Null if
  /// the picture can't be looked at.
  virtual PixelBuffer find(const PixelBuffer& picture) = 0;
};
/// With Vision. It remembers earlier pictures, which keeps the outline steady.
std::unique_ptr<PersonFinder> new_person_finder();

struct Outline {
  /// The time in the file of the first picture.
  Ms starts_at_ms = 0;
  bool nobody = false;
};
/// Goes through `video`, or a part of it, and writes the outline to `output`, with the same times
/// from the first picture on. `new_finder` is called for every shot. Nothing if `on_progress`,
/// which gets 0 to 1, said to stop. Throws MediaError.
std::optional<Outline> make_person(
    const std::filesystem::path& video, const std::optional<MadeRange>& range,
    const std::filesystem::path& output, const std::function<bool(double)>& on_progress,
    const std::function<std::unique_ptr<PersonFinder>()>& new_finder = new_person_finder);

}  // namespace editor
