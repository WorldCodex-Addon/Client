#include "core/ApiClient.h"
#include "core/Catalog.h"
#include "core/Settings.h"
#include "core/TokenStore.h"
#include "core/Updater.h"
#include "sync/SyncManager.h"
#include "ui/MainWindow.h"
#include "ui/Style.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QLocalServer>
#include <QLocalSocket>
#include <QMessageBox>
#include <QTimer>

using namespace wcx;

namespace {

QString instanceKey() {
    return QStringLiteral("WorldCodexApp-") + qEnvironmentVariable("USER", qEnvironmentVariable("USERNAME"));
}

// Only one instance may watch and upload. A second start brings the first one to the front.
bool notifyRunningInstance() {
    QLocalSocket socket;
    socket.connectToServer(instanceKey());
    if (!socket.waitForConnected(300))
        return false;
    socket.write("show");
    socket.waitForBytesWritten(300);
    return true;
}

} // namespace

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("WorldCodex"));
    QApplication::setOrganizationDomain(QStringLiteral("worldcodex.net"));
    QApplication::setApplicationName(QStringLiteral("WorldCodex App"));
    QApplication::setApplicationDisplayName(QStringLiteral("WorldCodex"));
    QApplication::setApplicationVersion(update::currentVersion());
    QApplication::setDesktopFileName(QStringLiteral("net.worldcodex.App"));
    QApplication::setWindowIcon(style::appIcon());
    Settings::enablePortableModeIfRequested(); // before anything reads settings

    QCommandLineParser cli;
    cli.setApplicationDescription(QStringLiteral("WorldCodex desktop companion"));
    cli.addHelpOption();
    cli.addVersionOption();
    QCommandLineOption minimized(QStringLiteral("minimized"), QStringLiteral("Start in the system tray."));
    QCommandLineOption api(QStringLiteral("api"),
                           QStringLiteral("API base URL for this run, e.g. http://127.0.0.1:8000/api/v1"),
                           QStringLiteral("url"));
    cli.addOption(minimized);
    cli.addOption(api);
    cli.process(app);

    if (notifyRunningInstance())
        return 0;
    QLocalServer::removeServer(instanceKey()); // a stale socket after a crash
    QLocalServer server;
    server.listen(instanceKey());

    style::loadFonts();
    style::applyTheme(Settings::instance().theme());
    if (cli.isSet(api))
        ApiClient::instance().setBaseUrl(cli.value(api));

    QString error;
    if (!Catalog::instance().open(&error))
        QMessageBox::warning(
            nullptr, QStringLiteral("WorldCodex"),
            QObject::tr("The local catalog database could not be opened: %1\nSearching works online only.").arg(error));

    TokenStore::instance().load();

    // first start: look for WoW in the usual places
    if (Settings::instance().wowFolders().isEmpty() && Settings::instance().extraFiles().isEmpty())
        Settings::instance().setWowFolders(SyncManager::defaultWowFolders());

    MainWindow window;
    QObject::connect(&server, &QLocalServer::newConnection, &window, [&] {
        while (QLocalSocket *s = server.nextPendingConnection()) {
            s->deleteLater();
            window.bringToFront();
        }
    });

    const bool startHidden = (cli.isSet(minimized) || Settings::instance().startMinimized()) && window.hasTray();
    if (!startHidden)
        window.show();

    // scan after the token is known, so the first uploads carry it
    auto startSync = [] { SyncManager::instance().rescan(); };
    if (TokenStore::instance().isLoaded())
        startSync();
    else
        QObject::connect(&TokenStore::instance(), &TokenStore::loaded, &app, startSync, Qt::SingleShotConnection);

    // after an update the previous version may still be quitting: give it a moment
    QTimer::singleShot(std::chrono::seconds(5), &app, &Updater::cleanupAfterUpdate);

    const int rc = QApplication::exec();
    // "Restart now" after an update: free the single-instance name first, or the new version
    // would hand over to this one and exit
    server.close();
    Updater::instance().launchRestartIfRequested();
    return rc;
}
