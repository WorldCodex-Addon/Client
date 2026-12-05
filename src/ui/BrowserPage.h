#pragma once

#include "core/SearchSchema.h"

#include <QUrl>
#include <QWidget>

class QLabel;
class QPushButton;
class QSortFilterProxyModel;
class QSplitter;
class QTabBar;
class QTableView;

namespace wcx {

class DetailView;
class ResultsModel;
class SearchForm;

// The database browser: type tabs, dynamic search form, results and the detail page.
class BrowserPage : public QWidget {
    Q_OBJECT
public:
    explicit BrowserPage(QWidget *parent = nullptr);
    ~BrowserPage() override;

    void focusSearch();
    void openLink(const QString &target) const;

signals:
    void openCatalogSettings();

private:
    void setType(EntityType type);
    void runSearch();
    void searchOnline(const SearchCriteria &c);
    void loadMore();
    void onCatalogChanged(const QString &endpoint);
    void rebuildForm();

    EntityType m_type = EntityType::Item;
    QTabBar *m_tabs;
    SearchForm *m_form;
    QLabel *m_mode;
    QTableView *m_table;
    ResultsModel *m_model;
    QSortFilterProxyModel *m_proxy;
    QLabel *m_count;
    QPushButton *m_more;
    DetailView *m_detail;
    QSplitter *m_split;
    QUrl m_next; // next page of an online search
    int m_total = 0;
    int m_serial = 0;
};

} // namespace wcx
