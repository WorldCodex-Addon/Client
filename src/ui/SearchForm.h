#pragma once

#include "core/SearchSchema.h"

#include <QHash>
#include <QPointer>
#include <QWidget>

class QComboBox;
class QFormLayout;
class QLineEdit;
class QLabel;
class QPushButton;
class QToolButton;
class QVBoxLayout;

namespace wcx {

// Search form built from the schema of the selected type: different fields for items (stats,
// slot, levels...), quests, NPCs, ... Fields the API cannot filter on need the local catalog;
// without it they are disabled and a hint offers the download.
class SearchForm : public QWidget {
    Q_OBJECT
public:
    explicit SearchForm(QWidget *parent = nullptr);

    void setType(EntityType type, bool catalogAvailable, const QStringList &statKeys);
    EntityType type() const { return m_type; }
    SearchCriteria criteria() const;
    void reset();
    void focusSearch();

signals:
    void searchRequested();
    void downloadCatalogRequested();

private:
    struct StatRow {
        QWidget *row;
        QComboBox *stat;
        QLineEdit *min;
        QLineEdit *max;
    };

    QWidget *buildField(const FieldDef &f);
    QWidget *buildStats();
    void addStatRow();
    void updateAdvancedVisibility();

    EntityType m_type = EntityType::Item;
    bool m_catalog = false;
    QStringList m_statKeys;
    QList<FieldDef> m_fields;
    QHash<QString, QWidget *> m_inputs; // field id (and "<id>.min"/"<id>.max") -> editor

    QVBoxLayout *m_root = nullptr;
    QWidget *m_body = nullptr;
    QFormLayout *m_basic = nullptr;
    QFormLayout *m_advanced = nullptr;
    QWidget *m_advancedBox = nullptr;
    QToolButton *m_advancedToggle = nullptr;
    QLabel *m_catalogHint = nullptr;
    QVBoxLayout *m_statRows = nullptr;
    QComboBox *m_statMode = nullptr;
    QList<StatRow> m_stats;
};

} // namespace wcx
