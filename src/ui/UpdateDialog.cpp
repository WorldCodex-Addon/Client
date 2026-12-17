#include "UpdateDialog.h"
#include "core/Settings.h"
#include "core/Updater.h"

#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QLabel>
#include <QLocale>
#include <QProgressBar>
#include <QPushButton>
#include <QTextBrowser>
#include <QVBoxLayout>

namespace wcx {

UpdateDialog::UpdateDialog(const update::Release &release, QWidget *parent)
    : QDialog(parent),
      m_release(release),
      m_status(new QLabel(this)),
      m_progress(new QProgressBar(this)),
      m_primary(new QPushButton(this)),
      m_skip(new QPushButton(tr("Skip this version"), this)),
      m_later(new QPushButton(tr("Later"), this)) {
    setWindowTitle(tr("Update available"));
    resize(620, 480);
    auto *v = new QVBoxLayout(this);

    auto *heading = new QLabel(tr("<h3>WorldCodex %1 is available</h3>You have version %2.")
                                   .arg(release.version.toHtmlEscaped(), update::currentVersion().toHtmlEscaped()),
                               this);
    heading->setTextFormat(Qt::RichText);
    v->addWidget(heading);

    auto *notes = new QTextBrowser(this);
    notes->setOpenExternalLinks(true);
    notes->setMarkdown(release.notes.isEmpty() ? tr("*No release notes.*") : release.notes);
    v->addWidget(notes, 1);

    m_status->setWordWrap(true);
    v->addWidget(m_status);
    m_progress->setVisible(false);
    v->addWidget(m_progress);

    auto *buttons = new QDialogButtonBox(this);
    buttons->addButton(m_skip, QDialogButtonBox::DestructiveRole);
    buttons->addButton(m_later, QDialogButtonBox::RejectRole);
    buttons->addButton(m_primary, QDialogButtonBox::AcceptRole);
    v->addWidget(buttons);
    m_primary->setDefault(true);

    const QString blocker = Updater::instance().installBlocker(release);
    if (blocker.isEmpty()) {
        m_primary->setText(tr("Install and restart"));
        m_status->setText(tr("The download is checked against the signed checksums of the release before it is "
                             "installed. Your settings and catalog stay as they are."));
    } else {
        m_primary->setText(tr("Open download page"));
        m_status->setText(blocker);
    }

    connect(m_skip, &QPushButton::clicked, this, [this] {
        Settings::instance().setSkippedVersion(m_release.version);
        QDialog::reject();
    });
    connect(m_later, &QPushButton::clicked, this, &UpdateDialog::reject);
    connect(m_primary, &QPushButton::clicked, this, [this] {
        if (m_installed) {
            emit restartRequested();
            accept();
        } else if (Updater::instance().installBlocker(m_release).isEmpty()) {
            startInstall();
        } else {
            QDesktopServices::openUrl(m_release.page);
            accept();
        }
    });

    const auto &updater = Updater::instance();
    connect(&updater, &Updater::downloadProgress, this, [this](qint64 received, qint64 total) {
        if (total > 0) {
            m_progress->setRange(0, 1000);
            m_progress->setValue(static_cast<int>(received * 1000 / total));
        }
        m_status->setText(tr("Downloading… %1 of %2")
                              .arg(QLocale().formattedDataSize(received),
                                   total > 0 ? QLocale().formattedDataSize(total) : tr("unknown size")));
    });
    connect(&updater, &Updater::installed, this, [this](const QString &version) {
        m_installed = true;
        setBusy(false);
        m_progress->setVisible(false);
        m_skip->setVisible(false);
        m_primary->setText(tr("Restart now"));
        m_status->setText(tr("WorldCodex %1 is installed. It starts with the next restart.").arg(version));
    });
    connect(&updater, &Updater::installFailed, this, [this](const QString &error) {
        setBusy(false);
        m_progress->setVisible(false);
        m_status->setText(tr("<span style='color:#d9534f'>Update failed:</span> %1").arg(error.toHtmlEscaped()));
        m_primary->setText(tr("Open download page"));
        disconnect(m_primary, &QPushButton::clicked, nullptr, nullptr);
        connect(m_primary, &QPushButton::clicked, this, [this] {
            QDesktopServices::openUrl(m_release.page);
            accept();
        });
    });
}

void UpdateDialog::startInstall() {
    setBusy(true);
    m_progress->setVisible(true);
    m_progress->setRange(0, 0);
    m_status->setText(tr("Checking the release signature…"));
    Updater::instance().install(m_release);
}

void UpdateDialog::setBusy(bool busy) {
    m_primary->setEnabled(!busy);
    m_skip->setEnabled(!busy);
    if (busy)
        m_later->setText(tr("Cancel"));
    else
        m_later->setText(m_installed ? tr("Close") : tr("Later"));
}

void UpdateDialog::reject() {
    if (Updater::instance().isInstalling())
        Updater::instance().cancelInstall();
    QDialog::reject();
}

} // namespace wcx
