#pragma once

#include <QMainWindow>
#include <QPointer>
#include <QSystemTrayIcon>

#include "core/UpdateSupport.h"

class QLabel;
class QStackedWidget;
class QToolButton;

namespace wcx {

class BrowserPage;
class SettingsDialog;
class SyncPage;
class UpdateDialog;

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
    void setupUpdates();
    void checkForUpdatesIfDue();
    void updateChecked(const update::Release &release, bool manual, const QString &error);
    void showUpdateDialog();
    void quitApp();

    QStackedWidget *m_pages;
    QList<QToolButton *> m_nav;
    BrowserPage *m_browser;
    SyncPage *m_sync;
    QSystemTrayIcon *m_tray = nullptr;
    QLabel *m_net;
    QPointer<SettingsDialog> m_settings;
    QPointer<UpdateDialog> m_updateDialog;
    QToolButton *m_updateButton = nullptr; // in the header while an update is waiting
    QAction *m_updateTrayAction = nullptr;
    update::Release m_pendingUpdate;
    bool m_trayMessageIsUpdate = false;
    bool m_quitting = false;
    bool m_trayHintShown = false;
};

} // namespace wcx
