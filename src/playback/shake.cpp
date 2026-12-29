#include "playback/shake.hpp"

#include <cmath>
#include <cstdint>

namespace editor {
namespace {

constexpr double kJoltsPerSecond = 10;

/// FNV-1a.
std::uint32_t hash(const std::string& text) {
  std::uint32_t value = 0x811C9DC5;
  for (const char c : text) value = (value ^ static_cast<unsigned char>(c)) * 0x01000193;
  return value;
}

/// The end of MurmurHash3: spreads small differences over all bits.
std::uint32_t mix(std::uint32_t value) {
  value ^= value >> 16;
  value *= 0x85EBCA6B;
  value ^= value >> 13;
  value *= 0xC2B2AE35;
  value ^= value >> 16;
  return value;
}

/// A random number from -1 to 1 for jolt `k`.
double random_at(std::uint32_t seed, std::int64_t k, std::uint32_t axis) {
  const std::uint32_t number =
      mix(seed + static_cast<std::uint32_t>(k) * 0x9E3779B1 + axis * 0x632BE5AB);
  return number / 4294967296.0 * 2 - 1;
}

}  // namespace

Jolt shake_at(const std::string& asset_id, double source_ms) {
  const std::uint32_t seed = hash(asset_id);
  const double at = source_ms / 1000 * kJoltsPerSecond;
  const double whole = std::floor(at);
  const auto k = static_cast<std::int64_t>(whole);
  const double part = at - whole;
  const double weight = part * part * (3 - 2 * part);  // starts and ends slowly
  const auto between = [&](std::uint32_t axis) {
    const double from = random_at(seed, k, axis);
    return from + (random_at(seed, k + 1, axis) - from) * weight;
  };
  return {between(0), between(1)};
}

}  // namespace editor
