#include "MainWindow.h"
#include "BrowserPage.h"
#include "Chrome.h"
#include "SettingsDialog.h"
#include "Style.h"
#include "SyncPage.h"
#include "UpdateDialog.h"
#include "core/ApiClient.h"
#include "core/Settings.h"
#include "core/TokenStore.h"
#include "core/Updater.h"
#include "sync/SyncManager.h"

#include <QAction>
#include <QApplication>
#include <QButtonGroup>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QStackedWidget>
#include <QStatusBar>
#include <QSysInfo>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

namespace wcx {

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent) {
    setWindowTitle(QStringLiteral("WorldCodex"));
    setWindowIcon(style::appIcon());
    resize(1400, 860);
    if (const QByteArray g = Settings::instance().windowGeometry(); !g.isEmpty())
        restoreGeometry(g);

    // like the website: a carved bar with the brand and navigation, pages with a header
    auto *central = new QWidget(this);
    auto *h = new QVBoxLayout(central);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(0);
    m_pages = new QStackedWidget(central);
    auto page = [this](const QString &title, const QString &subtitle, QWidget *content) {
        auto *w = new QWidget(m_pages);
        auto *v = new QVBoxLayout(w);
        v->setContentsMargins(22, 16, 22, 12);
        v->setSpacing(8);
        v->addWidget(new PageHeader(title, subtitle, w));
        v->addWidget(content, 1);
        m_pages->addWidget(w);
    };
    m_browser = new BrowserPage;
    m_sync = new SyncPage;
    page(tr("Database"),
         tr("Everything the community has recorded: drops, quests, vendors, trainers, recipes and more."), m_browser);
    page(tr("Upload"), tr("Your addon data goes to the website as soon as World of Warcraft saves it."), m_sync);
    h->addWidget(buildHeader());
    h->addWidget(m_pages, 1);
    setCentralWidget(central);

    m_net = new QLabel(this);
    statusBar()->addPermanentWidget(m_net);
    // which server: easy to miss when testing against a development site
    auto *server = new QLabel(this);
    statusBar()->addPermanentWidget(server);
    auto showServer = [server] {
        const QString base = ApiClient::instance().baseUrl();
        const bool custom = base != Settings::defaultApiBase();
        server->setVisible(custom);
        server->setText(tr("Server: %1").arg(QUrl(base).authority()));
        server->setToolTip(base);
    };
    showServer();
    connect(&ApiClient::instance(), &ApiClient::baseUrlChanged, server, showServer);
    connect(&ApiClient::instance(), &ApiClient::pendingChanged, this,
            [this](int n) { m_net->setText(n > 0 ? tr("%n request(s) pending", nullptr, n) : QString()); });
    connect(&ApiClient::instance(), &ApiClient::rateLimited, this, [this](int s) {
        statusBar()->showMessage(tr("Server rate limit reached, continuing in %1 s").arg(s), s * 1000);
    });
    connect(&TokenStore::instance(), &TokenStore::error, this,
            [this](const QString &msg) { statusBar()->showMessage(msg, 15000); });
    connect(m_sync, &SyncPage::tokenSettingsRequested, this, [this] { openSettings(SettingsDialog::Account); });
    connect(m_browser, &BrowserPage::openCatalogSettings, this, [this] { openSettings(SettingsDialog::CatalogPage); });

    auto const &sync = SyncManager::instance();
    connect(&sync, &SyncManager::log, this,
            [this](SyncManager::LogLevel, const QString &msg) { statusBar()->showMessage(msg, 10000); });
    connect(&sync, &SyncManager::notify, this, [this](const QString &title, const QString &msg) {
        if (m_tray && m_tray->isVisible()) {
            m_trayMessageIsUpdate = false;
            m_tray->showMessage(title, msg, style::appIcon(), 6000);
        }
    });
    connect(&sync, &SyncManager::tokenNeeded, this, [this](const QString &reason) {
        // once per run is enough; the log keeps the details
        static bool asked = false;
        if (asked)
            return;
        asked = true;
        QTimer::singleShot(0, this, [this, reason] {
            if (QMessageBox::question(this, tr("API token needed"),
                                      reason + "\n\n" + tr("Open the account settings now?")) == QMessageBox::Yes)
                openSettings(SettingsDialog::Account);
        });
    });

    buildMenus();
    buildTray();
    setupUpdates();
}

QWidget *MainWindow::buildHeader() {
    auto *bar = new QWidget(this);
    bar->setObjectName("HeaderBar");
    bar->setAttribute(Qt::WA_StyledBackground);
    auto *h = new QHBoxLayout(bar);
    h->setContentsMargins(16, 8, 16, 8);
    h->setSpacing(10);
    h->addWidget(new BrandMark(36, bar));
    auto *name = new QLabel(QStringLiteral("WorldCodex"), bar);
    name->setObjectName("HeaderBrand");
    h->addWidget(name);
    h->addSpacing(24);

    auto *buttons = new QButtonGroup(this);
    auto nav = [&](const QString &icon, const QString &text, int index) {
        auto *b = new QToolButton(bar);
        b->setObjectName("NavItem");
        b->setText(text);
        b->setIcon(style::icon(icon));
        b->setIconSize(QSize(16, 16));
        b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        b->setCheckable(true);
        b->setCursor(Qt::PointingHandCursor);
        buttons->addButton(b, index);
        m_nav << b;
        h->addWidget(b);
    };
    nav("book", tr("Database"), 0);
    nav("go-up", tr("Upload"), 1);
    connect(buttons, &QButtonGroup::idClicked, this, &MainWindow::showPage);
    m_nav.first()->setChecked(true);
    h->addStretch(1);

    m_updateButton = new QToolButton(bar);
    m_updateButton->setObjectName("NavItem");
    m_updateButton->setIcon(style::icon("go-down"));
    m_updateButton->setIconSize(QSize(16, 16));
    m_updateButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_updateButton->setCursor(Qt::PointingHandCursor);
    m_updateButton->setVisible(false);
    connect(m_updateButton, &QToolButton::clicked, this, &MainWindow::showUpdateDialog);
    h->addWidget(m_updateButton);
    return bar;
}

void MainWindow::showPage(int index) {
    m_pages->setCurrentIndex(index);
    if (index < m_nav.size())
        m_nav[index]->setChecked(true);
}

void MainWindow::buildMenus() {
    QMenu *file = menuBar()->addMenu(tr("&File"));
    QAction const *upload = file->addAction(style::icon("go-up"), tr("&Upload all now"));
    connect(upload, &QAction::triggered, this, [] { SyncManager::instance().uploadAll(true); });
    file->addSeparator();
    QAction *settings = file->addAction(style::icon("preferences-system"), tr("&Settings…"));
    settings->setShortcut(QKeySequence::Preferences);
    settings->setMenuRole(QAction::PreferencesRole);
    connect(settings, &QAction::triggered, this, [this] { openSettings(SettingsDialog::General); });
    file->addSeparator();
    QAction *quit = file->addAction(style::icon("application-exit"), tr("&Quit"));
    quit->setShortcut(QKeySequence::Quit);
    quit->setMenuRole(QAction::QuitRole);
    connect(quit, &QAction::triggered, this, &MainWindow::quitApp);

    QMenu *view = menuBar()->addMenu(tr("&View"));
    QAction *find = view->addAction(style::icon("edit-find"), tr("&Search"));
    find->setShortcut(QKeySequence::Find);
    connect(find, &QAction::triggered, this, [this] {
        showPage(0);
        m_browser->focusSearch();
    });
    QAction const *catalog = view->addAction(tr("&Catalog…"));
    connect(catalog, &QAction::triggered, this, [this] { openSettings(SettingsDialog::CatalogPage); });

    QMenu *help = menuBar()->addMenu(tr("&Help"));
    QAction const *site = help->addAction(tr("WorldCodex &website"));
    connect(site, &QAction::triggered, this, [] {
        QString base = Settings::instance().apiBase();
        static const QRegularExpression apiSuffix(QStringLiteral("/api/v\\d+/?$"));
        base.remove(apiSuffix);
        QDesktopServices::openUrl(QUrl(base));
    });
    QAction *checkUpdates = help->addAction(tr("Check for &updates…"));
    checkUpdates->setMenuRole(QAction::ApplicationSpecificRole);
    connect(checkUpdates, &QAction::triggered, this, [this] {
        statusBar()->showMessage(tr("Looking for updates…"), 5000);
        Updater::instance().check(true);
    });
    QAction *aboutAct = help->addAction(tr("&About"));
    aboutAct->setMenuRole(QAction::AboutRole);
    connect(aboutAct, &QAction::triggered, this, &MainWindow::about);
}

void MainWindow::buildTray() {
    if (!QSystemTrayIcon::isSystemTrayAvailable())
        return;
    m_tray = new QSystemTrayIcon(style::appIcon(), this);
    m_tray->setToolTip(QStringLiteral("WorldCodex"));
    auto *menu = new QMenu(this);
    menu->addAction(tr("Open WorldCodex"), this, &MainWindow::bringToFront);
    menu->addAction(tr("Upload now"), this, [] { SyncManager::instance().uploadAll(true); });
    m_updateTrayAction = menu->addAction(QString(), this, &MainWindow::showUpdateDialog);
    m_updateTrayAction->setVisible(false);
    menu->addSeparator();
    menu->addAction(tr("Quit"), this, &MainWindow::quitApp);
    m_tray->setContextMenu(menu);
    connect(m_tray, &QSystemTrayIcon::messageClicked, this, [this] {
        if (m_trayMessageIsUpdate)
            showUpdateDialog();
    });
    connect(m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason r) {
        if (r == QSystemTrayIcon::Trigger || r == QSystemTrayIcon::DoubleClick)
            isVisible() && !isMinimized() ? hide() : bringToFront();
    });
    m_tray->show();
}

void MainWindow::quitApp() {
    m_quitting = true;
    qApp->quit();
}

void MainWindow::setupUpdates() {
    connect(&Updater::instance(), &Updater::checked, this, &MainWindow::updateChecked);
    // soon after the start, then once a day while the app runs in the tray
    QTimer::singleShot(std::chrono::seconds(8), this, &MainWindow::checkForUpdatesIfDue);
    auto *timer = new QTimer(this);
    timer->setInterval(std::chrono::hours(1));
    connect(timer, &QTimer::timeout, this, &MainWindow::checkForUpdatesIfDue);
    timer->start();
}

void MainWindow::checkForUpdatesIfDue() {
    const Settings &s = Settings::instance();
    if (!s.updateAutoCheck() || m_pendingUpdate.isValid())
        return;
    const QDateTime last = s.lastUpdateCheck();
    if (!last.isValid() || last.secsTo(QDateTime::currentDateTimeUtc()) >= static_cast<qint64>(20) * 3600)
        Updater::instance().check(false);
}

void MainWindow::updateChecked(const update::Release &release, bool manual, const QString &error) {
    if (!error.isEmpty()) {
        if (manual)
            QMessageBox::warning(this, tr("Check for updates"), tr("Could not look for updates: %1").arg(error));
        else
            statusBar()->showMessage(tr("Could not look for updates: %1").arg(error), 10000);
        return;
    }
    if (!release.isValid()) {
        if (manual)
            QMessageBox::information(this, tr("Check for updates"),
                                     tr("WorldCodex %1 is the newest version.").arg(update::currentVersion()));
        return;
    }
    if (!manual && release.version == Settings::instance().skippedVersion())
        return;

    m_pendingUpdate = release;
    const QString label = tr("Update to %1").arg(release.version);
    m_updateButton->setText(label);
    m_updateButton->setToolTip(tr("WorldCodex %1 is available").arg(release.version));
    m_updateButton->setVisible(true);
    if (m_updateTrayAction) {
        m_updateTrayAction->setText(label + QStringLiteral("…"));
        m_updateTrayAction->setVisible(true);
    }
    if (manual || isVisible()) {
        showUpdateDialog();
    } else if (m_tray && m_tray->isVisible()) {
        m_trayMessageIsUpdate = true;
        m_tray->showMessage(tr("Update available"),
                            tr("WorldCodex %1 is available. Click to see what is new.").arg(release.version),
                            style::appIcon(), 10000);
    }
}

void MainWindow::showUpdateDialog() {
    if (!m_pendingUpdate.isValid())
        return;
    bringToFront();
    if (!m_updateDialog) {
        m_updateDialog = new UpdateDialog(m_pendingUpdate, this);
        m_updateDialog->setAttribute(Qt::WA_DeleteOnClose);
        connect(m_updateDialog, &UpdateDialog::restartRequested, this, [this] {
            Updater::instance().requestRestart();
            quitApp();
        });
    }
    m_updateDialog->show();
    m_updateDialog->raise();
    m_updateDialog->activateWindow();
}

void MainWindow::bringToFront() {
    show();
    setWindowState((windowState() & ~Qt::WindowMinimized) | Qt::WindowActive);
    raise();
    activateWindow();
}

void MainWindow::closeEvent(QCloseEvent *event) {
    Settings::instance().setWindowGeometry(saveGeometry());
    if (!m_quitting && m_tray && Settings::instance().closeToTray()) {
        hide();
        event->ignore();
        if (!m_trayHintShown) {
            m_trayHintShown = true;
            m_tray->showMessage(QStringLiteral("WorldCodex"),
                                tr("Still running in the tray and uploading new data. Quit from the tray menu."),
                                style::appIcon(), 5000);
        }
        return;
    }
    event->accept();
    qApp->quit();
}

void MainWindow::openSettings(int page) {
    if (!m_settings) {
        m_settings = new SettingsDialog(this);
        m_settings->setAttribute(Qt::WA_DeleteOnClose);
    }
    m_settings->showPage(static_cast<SettingsDialog::Page>(page));
    m_settings->show();
    m_settings->raise();
    m_settings->activateWindow();
}

void MainWindow::about() {
    QMessageBox::about(this, tr("About WorldCodex"),
                       tr("<h3>WorldCodex %1</h3>"
                          "<p>Desktop companion for the WorldCodex addon: uploads your addon data to the community "
                          "database and lets you search it.</p>"
                          "<p>Qt %2 · %3</p>")
                           .arg(update::currentVersion(), qVersion(), QSysInfo::prettyProductName()));
}

} // namespace wcx
