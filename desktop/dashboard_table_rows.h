#pragma once

#include <QAbstractTableModel>
#include <QStringList>

#include <utility>

class DashboardTableRows : public QAbstractTableModel {
public:
    explicit DashboardTableRows(int identityColumn, QObject *parent = nullptr)
        : QAbstractTableModel(parent), identityColumn_(identityColumn) {}

    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : rows_.size(); }
    int columnCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : headers_.size(); }
    QVariant data(const QModelIndex &index, int role) const override
    {
        if (!index.isValid() || index.row() >= rows_.size() || (role != Qt::DisplayRole && role != Qt::ToolTipRole))
            return {};
        return rows_.at(index.row()).value(index.column());
    }
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override
    {
        return orientation == Qt::Horizontal && role == Qt::DisplayRole ? headers_.value(section) : QVariant{};
    }

    void setHeaders(const QStringList &headers)
    {
        if (headers_ == headers) return;
        if (headers_.size() == headers.size()) {
            headers_ = headers;
            if (!headers_.isEmpty()) emit headerDataChanged(Qt::Horizontal, 0, headers_.size() - 1);
        } else {
            beginResetModel();
            headers_ = headers;
            endResetModel();
        }
    }

    void setRows(QList<QStringList> values)
    {
        if (rows_ == values) return;
        const int oldCount = rows_.size();
        const int newCount = values.size();
        const auto sameId = [&](int oldRow, int newRow) {
            return rows_.at(oldRow).value(identityColumn_) == values.at(newRow).value(identityColumn_);
        };
        int prefix = 0;
        while (prefix < qMin(oldCount, newCount) && sameId(prefix, prefix)) ++prefix;
        int suffix = 0;
        while (suffix < qMin(oldCount, newCount) - prefix && sameId(oldCount - 1 - suffix, newCount - 1 - suffix))
            ++suffix;
        const int removed = oldCount - prefix - suffix;
        const int inserted = newCount - prefix - suffix;
        if (removed && inserted && !prefix && !suffix) {
            beginResetModel();
            rows_ = std::move(values);
            endResetModel();
            return;
        }
        if (removed) {
            beginRemoveRows({}, prefix, prefix + removed - 1);
            rows_.remove(prefix, removed);
            endRemoveRows();
        }
        if (inserted) {
            beginInsertRows({}, prefix, prefix + inserted - 1);
            if (rows_.isEmpty())
                rows_ = values;
            else {
                auto merged = rows_.first(prefix);
                merged.reserve(newCount);
                for (int row = prefix; row < prefix + inserted; ++row)
                    merged.append(values.at(row));
                merged.append(rows_.sliced(prefix));
                rows_ = std::move(merged);
            }
            endInsertRows();
        }
        QList<QPair<int, int>> changes;
        int firstChanged = -1;
        for (int row = 0; row < newCount; ++row) {
            if (rows_.at(row) != values.at(row)) {
                rows_[row] = values.at(row);
                if (firstChanged < 0) firstChanged = row;
            } else if (firstChanged >= 0) {
                changes.append({firstChanged, row - 1});
                firstChanged = -1;
            }
        }
        if (firstChanged >= 0) changes.append({firstChanged, newCount - 1});
        if (changes.size() > 16) {
            notifyRows(changes.constFirst().first, changes.constLast().second);
        } else {
            for (const auto &[first, last] : std::as_const(changes))
                notifyRows(first, last);
        }
    }

    void updateRow(int row, const QStringList &values)
    {
        if (row < 0 || row >= rows_.size() || rows_.at(row) == values) return;
        rows_[row] = values;
        notifyRows(row, row);
    }

private:
    void notifyRows(int first, int last)
    {
        emit dataChanged(index(first, 0), index(last, headers_.size() - 1), {Qt::DisplayRole, Qt::ToolTipRole});
    }

    int identityColumn_;
    QList<QStringList> rows_;
    QStringList headers_;
};
