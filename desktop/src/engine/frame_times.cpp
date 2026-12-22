#include "engine/frame_times.hpp"

#include <algorithm>

namespace editor {
namespace {

constexpr std::int64_t kSecond = 1'000'000;

/// a / b for a >= 0 and b > 0; halves go up.
std::int64_t divide(std::int64_t a, std::int64_t b) { return (2 * a + b) / (2 * b); }

}  // namespace

std::int64_t frame_at(std::int64_t us, Rate rate) {
  return divide(std::max<std::int64_t>(us, 0) * rate.num, kSecond * rate.den);
}

std::int64_t frame_time_us(std::int64_t frame, Rate rate) {
  return divide(frame * kSecond * rate.den, rate.num);
}

std::int64_t nominal_time_us(std::int64_t us, Rate rate) {
  return frame_time_us(frame_at(us, rate), rate);
}

}  // namespace editor
