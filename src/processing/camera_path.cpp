#include "processing/camera_path.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include "media/media_file.hpp"

namespace editor {
namespace {

/// A shift this large in one step is the camera being swung, not shaken.
constexpr double kWhip = 0.15;
constexpr std::array kFields = {&Movement::x, &Movement::y, &Movement::angle, &Movement::log_size};

Movement times(const Movement& movement, double factor) {
  Movement result;
  for (const auto field : kFields) result.*field = movement.*field * factor;
  return result;
}

/// Pictures first to last, smoothed on their own.
struct Part {
  std::ptrdiff_t first = 0;
  std::ptrdiff_t last = 0;
};

std::vector<Part> parts_of(const std::vector<Motion>& motions) {
  std::vector<Part> parts;
  for (std::size_t i = 0; i < motions.size(); ++i) {
    const auto at = static_cast<std::ptrdiff_t>(i);
    const Motion& motion = motions[i];
    const bool whip = !motion.failed && std::hypot(motion.movement.x, motion.movement.y) > kWhip;
    if (i == 0 || motion.cut || whip) parts.push_back({at, at});
    parts.back().last = at;
  }
  return parts;
}

/// The path beyond its ends goes on as if turned round them, so that a steady pan stays one.
double value_at(const std::vector<double>& path, std::ptrdiff_t i) {
  const auto last = static_cast<std::ptrdiff_t>(path.size()) - 1;
  if (last == 0) return path[0];
  double offset = 0;
  double sign = 1;
  while (i < 0 || i > last) {
    const std::ptrdiff_t end = i < 0 ? 0 : last;
    offset += sign * 2 * path[static_cast<std::size_t>(end)];
    sign = -sign;
    i = 2 * end - i;
  }
  return offset + sign * path[static_cast<std::size_t>(i)];
}

/// Calm minus real path.
std::vector<double> corrections_of(const std::vector<double>& path, double sigma) {
  const auto reach = static_cast<std::ptrdiff_t>(std::ceil(3 * sigma));
  std::vector<double> weights(static_cast<std::size_t>(reach) + 1);
  double total = 0;
  for (std::size_t i = 0; i < weights.size(); ++i) {
    weights[i] = std::exp(-0.5 * std::pow(static_cast<double>(i) / sigma, 2));
    total += i == 0 ? weights[i] : 2 * weights[i];
  }
  std::vector<double> result(path.size());
  for (std::size_t i = 0; i < path.size(); ++i) {
    const auto at = static_cast<std::ptrdiff_t>(i);
    double sum = weights[0] * path[i];
    for (std::ptrdiff_t step = 1; step <= reach; ++step) {
      sum += weights[static_cast<std::size_t>(step)] *
             (value_at(path, at - step) + value_at(path, at + step));
    }
    result[i] = sum / total - path[i];
  }
  return result;
}

/// Whether the picture still covers the frame after the correction and the enlargement.
bool covers(const Movement& correction, double height, double zoom) {
  const double size = std::exp(correction.log_size) * zoom;
  const double cosine = std::cos(correction.angle);
  const double sine = std::sin(correction.angle);
  constexpr double kRounding = 1e-9;
  for (const double x : {-0.5, 0.5}) {
    for (const double y : {-height / 2, height / 2}) {
      // Where in the original this corner of the frame comes from.
      const double dx = x - correction.x * zoom;
      const double dy = y - correction.y * zoom;
      if (std::abs(cosine * dx + sine * dy) / size > 0.5 + kRounding ||
          std::abs(cosine * dy - sine * dx) / size > height / 2 + kRounding) {
        return false;
      }
    }
  }
  return true;
}

double largest_factor(const Movement& correction, double height, double zoom) {
  if (covers(correction, height, zoom)) return 1;
  double fits = 0;
  double too_much = 1;
  for (int i = 0; i < 20; ++i) {
    const double middle = (fits + too_much) / 2;
    (covers(times(correction, middle), height, zoom) ? fits : too_much) = middle;
  }
  return fits;
}

/// For each value what `combine` makes of its neighbours up to `reach` away.
std::vector<double> over_windows(const std::vector<double>& values, std::ptrdiff_t reach,
                                 const auto& combine) {
  std::vector<double> result(values.size());
  const auto size = static_cast<std::ptrdiff_t>(values.size());
  for (std::ptrdiff_t i = 0; i < size; ++i) {
    result[static_cast<std::size_t>(i)] =
        combine(values.begin() + std::max<std::ptrdiff_t>(0, i - reach),
                values.begin() + std::min(size, i + reach + 1));
  }
  return result;
}

}  // namespace

CameraPath calm_path(const std::vector<Motion>& motions, double height, double pictures_per_second,
                     int percent) {
  const auto failed = std::ranges::count_if(motions, &Motion::failed);
  if (failed * 5 > static_cast<std::ptrdiff_t>(motions.size()) - 1 && failed > 0) {
    throw MediaError("the movement of the camera can't be followed, so it can't be stabilised");
  }
  const double strength = percent / 100.0;
  const double sigma = (0.2 + 1.8 * strength) * pictures_per_second;
  const auto half_second = static_cast<std::ptrdiff_t>(std::lround(pictures_per_second / 2));

  CameraPath result{.zoom = 1 + 0.25 * strength, .corrections = {}};
  result.corrections.resize(motions.size());
  for (const Part& part : parts_of(motions)) {
    const auto first = static_cast<std::size_t>(part.first);
    const auto count = static_cast<std::size_t>(part.last - part.first + 1);
    for (const auto field : kFields) {
      std::vector<double> path(count, 0);
      for (std::size_t i = 1; i < count; ++i) {
        const Motion& motion = motions[first + i];
        path[i] = path[i - 1] + (motion.failed ? 0 : motion.movement.*field);
      }
      const std::vector<double> corrections = corrections_of(path, sigma);
      for (std::size_t i = 0; i < count; ++i) {
        result.corrections[first + i].*field = corrections[i];
      }
    }

    std::vector<double> factors(count);
    for (std::size_t i = 0; i < count; ++i) {
      factors[i] = largest_factor(result.corrections[first + i], height, result.zoom);
    }
    // First the least, then the mean: so none gets larger than what fits.
    factors = over_windows(factors, half_second,
                           [](auto from, auto to) { return *std::min_element(from, to); });
    factors = over_windows(factors, half_second, [](auto from, auto to) {
      double sum = 0;
      for (auto it = from; it != to; ++it) sum += *it;
      return sum / static_cast<double>(to - from);
    });
    for (std::size_t i = 0; i < count; ++i) {
      Movement& correction = result.corrections[first + i];
      correction = times(correction, factors[i]);
    }
  }
  return result;
}

}  // namespace editor
