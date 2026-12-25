// A list model that is told the new rows and finds out itself what changed.
#pragma once

#include <QAbstractListModel>
#include <QVariant>
#include <algorithm>
#include <utility>
#include <vector>

namespace editor {

/// What QML reads from a row, by name.
template <class Row>
struct Role {
  const char* name;
  QVariant (*read)(const Row&);
};

/// Reads one field: `{"startMs", field<&ItemRow::start_ms>}`.
template <auto Member, class Row>
QVariant field(const Row& row) {
  return QVariant::fromValue(row.*Member);
}

/// `Row` has an `id`, can be compared, and lists its roles in `Row::roles()`. Rows are kept by id,
/// so that QML keeps the items that stay, with their focus and animations.
template <class Row>
class RowModel : public QAbstractListModel {
 public:
  using QAbstractListModel::QAbstractListModel;

  int rowCount(const QModelIndex& parent = {}) const override {
    return parent.isValid() ? 0 : static_cast<int>(rows_.size());
  }

  QVariant data(const QModelIndex& index, int role) const override {
    const auto& roles = Row::roles();
    const int i = role - Qt::UserRole;
    if (!index.isValid() || index.row() >= rowCount()) return {};
    if (i < 0 || i >= static_cast<int>(roles.size())) return {};
    return roles[static_cast<std::size_t>(i)].read(at(index.row()));
  }

  QHash<int, QByteArray> roleNames() const override {
    QHash<int, QByteArray> names;
    for (const auto& role : Row::roles()) {
      names[Qt::UserRole + static_cast<int>(names.size())] = role.name;
    }
    return names;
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

 private:
  const Row& at(int i) const { return rows_[static_cast<std::size_t>(i)]; }
  Row& at(int i) { return rows_[static_cast<std::size_t>(i)]; }

  std::vector<Row> rows_;
};

}  // namespace editor
