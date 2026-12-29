// The most intense moments of a file, by loudness and motion (plan 10 §4.2, DECISIONS 051).
#pragma once

#include <string>
#include <vector>

#include "document/timeline.hpp"
#include "footage/footage.hpp"

namespace editor {

struct Highlight {
  std::string asset_id;
  Ms at_ms = 0;
  /// 1.5 s on each side, as far as the file goes.
  Ms source_in_ms = 0;
  Ms source_out_ms = 0;
  /// 1 is about as loud and moving as the top hundredth of the file; at most 2.
  double score = 0;
};

/// Best first, at least `min_gap_ms` apart. Compares a file only with itself. Without loudness or
/// motion the other one counts half.
std::vector<Highlight> find_highlights(const AssetInfo& asset, const FootageLayers& layers,
                                       Ms min_gap_ms, std::size_t limit);

}  // namespace editor
