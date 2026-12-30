#include "engine/drawing/gpu_values.hpp"

#include <QFile>
#include <algorithm>
#include <stdexcept>

namespace editor {

QShader load_shader(const QString& name) {
  QFile file(QStringLiteral(":/engine/shaders/") + name);
  if (!file.open(QIODevice::ReadOnly)) throw std::runtime_error("a shader is missing");
  return QShader::fromSerialized(file.readAll());
}

std::array<float, 16> values(const QMatrix4x4& matrix) {
  std::array<float, 16> result{};
  std::copy_n(matrix.constData(), result.size(), result.begin());
  return result;
}

std::array<float, 4> floats(double a, double b, double c, double d) {
  return {static_cast<float>(a), static_cast<float>(b), static_cast<float>(c),
          static_cast<float>(d)};
}

}  // namespace editor
