#include "ResultsModel.h"

namespace wcx {

ResultsModel::ResultsModel(QObject *parent) : QAbstractTableModel(parent) { setType(EntityType::Item); }

void ResultsModel::setType(EntityType type) {
    beginResetModel();
    m_type = type;
    m_columns = schema::columns(type);
    m_records.clear();
    endResetModel();
}

void ResultsModel::setRecords(QList<QJsonObject> records) {
    beginResetModel();
    m_records = std::move(records);
    endResetModel();
}

void ResultsModel::appendRecords(const QList<QJsonObject> &records) {
    if (records.isEmpty())
        return;
    beginInsertRows({}, static_cast<int>(m_records.size()), static_cast<int>(m_records.size() + records.size() - 1));
    m_records.append(records);
    endInsertRows();
}

void ResultsModel::clear() { setRecords({}); }

int ResultsModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : static_cast<int>(m_records.size());
}

int ResultsModel::columnCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : static_cast<int>(m_columns.size());
}

QVariant ResultsModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() >= m_records.size() || index.column() >= m_columns.size())
        return {};
    const QJsonObject &rec = m_records[index.row()];
    const ColumnDef &col = m_columns[index.column()];
    switch (role) {
    case Qt::DisplayRole:
        return col.display(rec);
    case Qt::ToolTipRole: {
        const QVariant v = col.display(rec);
        return v.toString().size() > 40 ? v : QVariant();
    }
    case Qt::ForegroundRole:
        if (col.color) {
            const QColor c = col.color(rec);
            if (c.isValid())
                return c;
        }
        return {};
    case Qt::TextAlignmentRole:
        return QVariant::fromValue(col.alignment);
    case SortRole: {
        QVariant v = col.sortKey ? col.sortKey(rec) : col.display(rec);
        // empty numbers sort below everything
        if (!v.isValid() && col.alignment.testFlag(Qt::AlignRight))
            return {static_cast<qlonglong>(-1)};
        return v;
    }
    case RecordRole:
        return rec;
    default:
        return {};
    }
}

QVariant ResultsModel::headerData(int section, Qt::Orientation orientation, int role) const {
    if (orientation == Qt::Horizontal && role == Qt::DisplayRole && section < m_columns.size())
        return m_columns[section].label;
    return {};
}

} // namespace wcx
