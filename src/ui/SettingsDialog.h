#pragma once

#include <QDialog>
#include <QHash>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QTabWidget;
class QTableWidget;

namespace wcx {

class SettingsDialog : public QDialog {
    Q_OBJECT
public:
    enum Page { General, Account, CatalogPage };
    explicit SettingsDialog(QWidget *parent = nullptr);
    void showPage(Page page);

private:
    QWidget *buildGeneral();
    QWidget *buildAccount();
    QWidget *buildCatalog();
    void apply();
    void refreshCatalog();
    void updateTokenState();
    QString websiteBase() const;

    QTabWidget *m_tabs;
    QLineEdit *m_apiBase{};
    QLabel *m_apiTest{};
    QComboBox *m_locale{};
    QComboBox *m_theme{};
    QCheckBox *m_tray{};
    QCheckBox *m_startMin{};
    QCheckBox *m_notify{};
    QCheckBox *m_updateCheck{};
    QCheckBox *m_prereleases{};
    QLineEdit *m_token{};
    QLabel *m_tokenState{};
    QTableWidget *m_catalog{};
    QHash<QString, QProgressBar *> m_progress;
};

} // namespace wcx
