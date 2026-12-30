// What the code around the shaders shares: loading them, and values for their blocks.
#pragma once

#include <rhi/qshader.h>

#include <QMatrix4x4>
#include <array>

namespace editor {

/// One of `shaders/`, by its file name with `.qsb`. Throws std::runtime_error.
QShader load_shader(const QString& name);

std::array<float, 16> values(const QMatrix4x4& matrix);
std::array<float, 4> floats(double a, double b, double c, double d);

}  // namespace editor
