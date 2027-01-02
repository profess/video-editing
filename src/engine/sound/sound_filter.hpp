// Where sound comes from, for everything that changes it on its way to the mix.
#pragma once

#include <cstdint>
#include <functional>

namespace editor {

/// Sound, 48 kHz stereo float, from any sample on. Silence outside.
using SoundSource = std::function<void(std::int64_t from, float* out, std::int64_t frames)>;

}  // namespace editor
