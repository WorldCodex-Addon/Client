#pragma once

#include "core/SearchSchema.h"

#include <QAbstractTableModel>
#include <QJsonObject>

namespace wcx {

// Search results of one entity type; columns come from the search schema.
class ResultsModel : public QAbstractTableModel {
    Q_OBJECT
public:
    static constexpr int RecordRole = Qt::UserRole + 1;
    static constexpr int SortRole = Qt::UserRole + 2;

    explicit ResultsModel(QObject *parent = nullptr);

    void setType(EntityType type);
    EntityType type() const { return m_type; }
    void setRecords(QList<QJsonObject> records);
    void appendRecords(const QList<QJsonObject> &records);
    void clear();
    QJsonObject record(int row) const { return m_records.value(row); }

    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;

private:
    EntityType m_type = EntityType::Item;
    QList<ColumnDef> m_columns;
    QList<QJsonObject> m_records;
};

} // namespace wcx
