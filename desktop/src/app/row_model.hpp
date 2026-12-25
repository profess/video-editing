// A list model that is told the new rows and finds out itself what changed.
#pragma once

#include <QAbstractListModel>
#include <algorithm>
#include <utility>
#include <vector>

namespace editor {

/// `Row` has an `id` and can be compared. Rows are kept by id, so that QML keeps the items that
/// stay, with their focus and animations.
template <class Row>
class RowModel : public QAbstractListModel {
 public:
  using QAbstractListModel::QAbstractListModel;

  int rowCount(const QModelIndex& parent = {}) const override {
    return parent.isValid() ? 0 : static_cast<int>(rows_.size());
  }

  const std::vector<Row>& rows() const { return rows_; }

  void set_rows(std::vector<Row> next) {
    for (int i = static_cast<int>(rows_.size()) - 1; i >= 0; --i) {
      if (std::ranges::find(next, at(i).id, &Row::id) != next.end()) continue;
      beginRemoveRows({}, i, i);
      rows_.erase(rows_.begin() + i);
      endRemoveRows();
    }
    for (int i = 0; i < static_cast<int>(next.size()); ++i) {
      Row& row = next[static_cast<std::size_t>(i)];
      const auto found = std::ranges::find(rows_.begin() + std::min<int>(i, rowCount()),
                                           rows_.end(), row.id, &Row::id);
      const int from = static_cast<int>(found - rows_.begin());
      if (found == rows_.end()) {
        beginInsertRows({}, i, i);
        rows_.insert(rows_.begin() + i, std::move(row));
        endInsertRows();
        continue;
      }
      if (from != i) {
        beginMoveRows({}, from, from, {}, i);
        std::rotate(rows_.begin() + i, rows_.begin() + from, rows_.begin() + from + 1);
        endMoveRows();
      }
      if (at(i) == row) continue;
      at(i) = std::move(row);
      emit dataChanged(index(i), index(i));
    }
  }

 protected:
  const Row* row_at(const QModelIndex& index) const {
    return index.isValid() && index.row() < rowCount()
               ? &rows_[static_cast<std::size_t>(index.row())]
               : nullptr;
  }

 private:
  Row& at(int i) { return rows_[static_cast<std::size_t>(i)]; }

  std::vector<Row> rows_;
};

}  // namespace editor
