#pragma once

#include "DetailRenderer.h"

#include <QJsonObject>
#include <QStringList>
#include <QWidget>

class QLabel;
class QTabBar;
class QTextBrowser;
class QToolButton;

namespace wcx {

// Shows one record (item, source, NPC, ...) loaded from the API, with back/forward history.
// Pages are kept in the local catalog database, so pages seen before also open offline.
class DetailView : public QWidget {
    Q_OBJECT
public:
    explicit DetailView(QWidget *parent = nullptr);

    // target: "item/123", "mob/5", "npckey/240", ... (the part after "wcx:")
    void open(const QString &target);
    void showWelcome();
    void refresh();

signals:
    void titleChanged(const QString &title);

private:
    void navigate(const QString &target, bool addToHistory);
    void load(const QString &target);
    void resolveKey(const QString &target);
    void show(const DetailPage &page);
    void updateButtons();
    void showTab(int index);

    QTabBar *m_tabs;
    QTextBrowser *m_browser;
    QToolButton *m_back;
    QToolButton *m_forward;
    QToolButton *m_reload;
    QLabel *m_status;
    QStringList m_history;
    int m_pos = -1;
    QString m_current;
    QList<DetailTab> m_pageTabs;
    QString m_tabKey; // the tab the user picked last; kept while moving between records
    int m_requestSerial = 0;
};

} // namespace wcx
