#pragma once

#include <QMainWindow>
#include <QPointer>
#include <QSystemTrayIcon>

class QLabel;
class QStackedWidget;
class QToolButton;

namespace wcx {

class BrowserPage;
class SettingsDialog;
class SyncPage;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    void bringToFront();
    bool hasTray() const { return m_tray != nullptr; }

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    QWidget *buildHeader();
    void showPage(int index);
    void buildMenus();
    void buildTray();
    void openSettings(int page);
    void about();

    QStackedWidget *m_pages;
    QList<QToolButton *> m_nav;
    BrowserPage *m_browser;
    SyncPage *m_sync;
    QSystemTrayIcon *m_tray = nullptr;
    QLabel *m_net;
    QPointer<SettingsDialog> m_settings;
    bool m_quitting = false;
    bool m_trayHintShown = false;
};

} // namespace wcx
