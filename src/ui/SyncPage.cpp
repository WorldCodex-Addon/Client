#include "SyncPage.h"
#include "Style.h"
#include "core/TokenStore.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QLocale>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSplitter>
#include <QTime>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace wcx {

namespace {
enum Col { Account, Folder, Revision, Contents, LastUpload, Status, ColCount };

QString statusIcon(SyncManager::Status s) {
    switch (s) {
    case SyncManager::Status::Uploaded:
    case SyncManager::Status::UpToDate:
        return QStringLiteral("✔ ");
    case SyncManager::Status::Error:
        return QStringLiteral("⚠ ");
    case SyncManager::Status::Preparing:
    case SyncManager::Status::Uploading:
    case SyncManager::Status::Waiting:
        return QStringLiteral("⏳ ");
    default:
        return {};
    }
}
// `list` plus `more`, without duplicates
QStringList withAdded(QStringList list, const QStringList &more) {
    list << more;
    list.removeDuplicates();
    return list;
}
} // namespace

SyncPage::SyncPage(QWidget *parent) : QWidget(parent), m_token(new QLabel(this)) {
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);

    // --- automatic upload + account
    auto *top = new QHBoxLayout;
    m_auto = new QCheckBox(tr("Upload automatically when WoW saves the addon data (logout, /reload)"), this);
    m_auto->setChecked(Settings::instance().autoUpload());

    m_token->setTextFormat(Qt::RichText);
    auto *tokenBtn = new QPushButton(tr("API token…"), this);
    top->addWidget(m_auto, 1);
    top->addWidget(m_token);
    top->addWidget(tokenBtn);
    root->addLayout(top);

    auto *split = new QSplitter(Qt::Vertical, this);
    root->addWidget(split, 1);

    // --- folders
    auto *folderBox = new QGroupBox(tr("World of Warcraft folders"), split);
    auto *fl = new QHBoxLayout(folderBox);
    m_folders = new QListWidget(folderBox);
    m_folders->setMaximumHeight(90);
    fl->addWidget(m_folders, 1);
    auto *fb = new QVBoxLayout;
    auto *add = new QPushButton(tr("Add folder…"), folderBox);
    auto *detect = new QPushButton(tr("Detect"), folderBox);
    auto *addFile = new QPushButton(tr("Add file…"), folderBox);
    auto *remove = new QPushButton(tr("Remove"), folderBox);
    add->setToolTip(tr("The World of Warcraft folder, or a game folder inside it such as _classic_era_"));
    addFile->setToolTip(tr("A single WorldCodex.lua SavedVariables file"));
    for (auto *b : {add, detect, addFile, remove})
        fb->addWidget(b);
    fb->addStretch();
    fl->addLayout(fb);

    // --- files
    auto *filesBox = new QGroupBox(tr("Addon data (SavedVariables/WorldCodex.lua)"), split);
    auto *vl = new QVBoxLayout(filesBox);
    m_files = new QTreeWidget(filesBox);
    m_files->setRootIsDecorated(false);
    m_files->setUniformRowHeights(true);
    m_files->setHeaderLabels(
        {tr("Account"), tr("Game"), tr("Revision"), tr("Contents"), tr("Last upload"), tr("Status")});
    m_files->header()->setStretchLastSection(true);
    for (int c = 0; c < ColCount - 1; ++c)
        m_files->header()->setSectionResizeMode(c, QHeaderView::ResizeToContents);
    vl->addWidget(m_files, 1);
    vl->addLayout(createFileButtons(filesBox));

    // --- manual share string + log side by side
    auto *bottom = new QSplitter(Qt::Horizontal, split);
    auto *shareBox = new QGroupBox(tr("Upload a share string"), bottom);
    auto *sl = new QVBoxLayout(shareBox);
    auto *hint = new QLabel(tr("Paste the text from <b>/worldcodex export</b> in game (WCX1:…)."), shareBox);
    hint->setWordWrap(true);
    m_share = new QPlainTextEdit(shareBox);
    m_share->setPlaceholderText("WCX1:Z:…");
    auto *sendShare = new QPushButton(tr("Upload"), shareBox);
    sl->addWidget(hint);
    sl->addWidget(m_share, 1);
    sl->addWidget(sendShare, 0, Qt::AlignRight);

    auto *logBox = new QGroupBox(tr("Activity"), bottom);
    auto *ll = new QVBoxLayout(logBox);
    m_log = new QPlainTextEdit(logBox);
    m_log->setReadOnly(true);
    m_log->setMaximumBlockCount(1000);
    ll->addWidget(m_log);
    bottom->setStretchFactor(0, 2);
    bottom->setStretchFactor(1, 3);

    split->setStretchFactor(0, 0);
    split->setStretchFactor(1, 2);
    split->setStretchFactor(2, 1);

    // --- wiring
    auto const &sync = SyncManager::instance();
    connect(m_auto, &QCheckBox::toggled, this, [](bool on) {
        Settings::instance().setAutoUpload(on);
        if (on)
            SyncManager::instance().uploadAll(false);
    });
    connect(tokenBtn, &QPushButton::clicked, this, &SyncPage::tokenSettingsRequested);
    connect(&TokenStore::instance(), &TokenStore::changed, this, &SyncPage::updateTokenLabel);

    connect(add, &QPushButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(this, tr("World of Warcraft folder"));
        if (dir.isEmpty())
            return;
        if (SyncManager::findFiles(dir).isEmpty())
            QMessageBox::information(this, tr("No addon data found"),
                                     tr("No WTF/Account/*/SavedVariables/WorldCodex.lua was found in this folder yet. "
                                        "It appears after you log out once with the addon enabled; the folder is "
                                        "watched from now on."));
        Settings::instance().setWowFolders(withAdded(Settings::instance().wowFolders(), {QDir::cleanPath(dir)}));
        sourcesChanged();
    });
    connect(detect, &QPushButton::clicked, this, [this] {
        const QStringList found = SyncManager::defaultWowFolders();
        if (found.isEmpty()) {
            QMessageBox::information(
                this, tr("Nothing found"),
                tr("No World of Warcraft installation was found in the usual places. Use “Add folder…”."));
            return;
        }
        Settings::instance().setWowFolders(withAdded(Settings::instance().wowFolders(), found));
        sourcesChanged();
    });
    connect(addFile, &QPushButton::clicked, this, [this] {
        const QString file = QFileDialog::getOpenFileName(this, tr("WorldCodex SavedVariables"), {},
                                                          tr("WorldCodex.lua (WorldCodex.lua);;Lua files (*.lua)"));
        if (file.isEmpty())
            return;
        Settings::instance().setExtraFiles(withAdded(Settings::instance().extraFiles(), {QDir::cleanPath(file)}));
        sourcesChanged();
    });
    connect(remove, &QPushButton::clicked, this, [this] {
        auto const *item = m_folders->currentItem();
        if (!item)
            return;
        const QString path = item->data(Qt::UserRole).toString();
        QStringList folders = Settings::instance().wowFolders();
        QStringList files = Settings::instance().extraFiles();
        folders.removeAll(path);
        files.removeAll(path);
        Settings::instance().setWowFolders(folders);
        Settings::instance().setExtraFiles(files);
        sourcesChanged();
    });

    connect(sendShare, &QPushButton::clicked, this, [this, sendShare] {
        const QString text = m_share->toPlainText().trimmed();
        if (text.isEmpty())
            return;
        sendShare->setEnabled(false);
        SyncManager::instance().uploadShareString(text, [this, sendShare](bool ok, const QString &msg) {
            sendShare->setEnabled(true);
            if (ok)
                m_share->clear();
            else
                QMessageBox::warning(this, tr("Upload failed"), msg);
        });
    });
    connect(m_files, &QTreeWidget::itemSelectionChanged, this, [this] {
        const bool any = !selectedFile().isEmpty();
        m_uploadSelected->setEnabled(any);
        m_uploadFull->setEnabled(any);
        m_copy->setEnabled(any);
    });

    connect(&sync, &SyncManager::filesChanged, this, &SyncPage::reloadFiles);
    connect(&sync, &SyncManager::fileUpdated, this, &SyncPage::updateFile);
    connect(&sync, &SyncManager::log, this, &SyncPage::appendLog);

    reloadFolders();
    reloadFiles();
    updateTokenLabel();
    m_uploadSelected->setEnabled(false);
    m_uploadFull->setEnabled(false);
    m_copy->setEnabled(false);
}

// The buttons below the file list: upload (changes or everything), copy the share string, open the folder.
QLayout *SyncPage::createFileButtons(QWidget *parent) {
    auto *bl = new QHBoxLayout;
    m_uploadSelected = new QPushButton(style::icon("go-up"), tr("Upload now"), parent);
    m_uploadSelected->setToolTip(tr("Uploads the selected file even if this revision was uploaded before. Only what "
                                    "changed since the last upload is sent."));
    m_uploadFull = new QPushButton(tr("Full upload"), parent);
    m_uploadFull->setToolTip(tr("Uploads all data of the selected file, not only what changed. Use it when the "
                                "website lost earlier uploads or after you pruned records in game."));
    auto *uploadAll = new QPushButton(tr("Upload all"), parent);
    m_copy = new QPushButton(tr("Copy share string"), parent);
    m_copy->setToolTip(tr("Copies the share string with all data, e.g. to paste it on the website"));
    auto *openDir = new QPushButton(tr("Show in folder"), parent);
    bl->addWidget(m_uploadSelected);
    bl->addWidget(m_uploadFull);
    bl->addWidget(uploadAll);
    bl->addStretch();
    bl->addWidget(m_copy);
    bl->addWidget(openDir);

    connect(m_uploadSelected, &QPushButton::clicked, this, [this] {
        const QString f = selectedFile();
        if (!f.isEmpty())
            SyncManager::instance().uploadNow(f);
    });
    connect(m_uploadFull, &QPushButton::clicked, this, [this] {
        const QString f = selectedFile();
        if (!f.isEmpty())
            SyncManager::instance().uploadNow(f, true);
    });
    connect(uploadAll, &QPushButton::clicked, this, [] { SyncManager::instance().uploadAll(true); });
    connect(m_copy, &QPushButton::clicked, this, [this] {
        const QString f = selectedFile();
        if (f.isEmpty())
            return;
        m_copy->setEnabled(false);
        SyncManager::instance().buildShareString(f, [this](bool ok, const QString &text) {
            m_copy->setEnabled(true);
            if (ok) {
                QApplication::clipboard()->setText(text);
                appendLog(SyncManager::LogLevel::Info, tr("Share string copied (%1 characters).").arg(text.size()));
            } else {
                appendLog(SyncManager::LogLevel::Error, text);
            }
        });
    });
    connect(openDir, &QPushButton::clicked, this, [this] {
        const QString f = selectedFile();
        if (!f.isEmpty())
            QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(f).absolutePath()));
    });
    return bl;
}

void SyncPage::sourcesChanged() {
    reloadFolders();
    SyncManager::instance().rescan();
}

void SyncPage::reloadFolders() {
    m_folders->clear();
    for (const auto range = Settings::instance().wowFolders(); const QString &f : range) {
        auto *item = new QListWidgetItem(style::icon("folder"), QDir::toNativeSeparators(f), m_folders);
        item->setData(Qt::UserRole, f);
    }
    for (const auto range = Settings::instance().extraFiles(); const QString &f : range) {
        auto *item = new QListWidgetItem(style::icon("text-x-generic"), QDir::toNativeSeparators(f), m_folders);
        item->setData(Qt::UserRole, f);
    }
    if (m_folders->count() == 0) {
        auto *item = new QListWidgetItem(tr("No folder yet: click “Detect” or “Add folder…”."), m_folders);
        item->setFlags(Qt::NoItemFlags);
    }
}

void SyncPage::reloadFiles() {
    const QString selected = selectedFile();
    m_files->clear();
    for (const auto range = SyncManager::instance().files(); const auto &f : range) {
        auto *item = new QTreeWidgetItem(m_files);
        item->setData(0, Qt::UserRole, f.path);
        item->setToolTip(Account, QDir::toNativeSeparators(f.path));
        updateFile(f.path);
        if (f.path == selected)
            item->setSelected(true);
    }
    if (m_files->topLevelItemCount() == 0) {
        auto *item = new QTreeWidgetItem(m_files);
        item->setText(Account, tr("No WorldCodex.lua found yet"));
        item->setFlags(Qt::NoItemFlags);
    }
}

void SyncPage::updateFile(const QString &path) {
    const auto f = SyncManager::instance().file(path);
    if (!f)
        return;
    for (int i = 0; i < m_files->topLevelItemCount(); ++i) {
        auto *item = m_files->topLevelItem(i);
        if (item->data(0, Qt::UserRole).toString() != path)
            continue;
        item->setText(Account, f->account);
        item->setText(Folder, f->flavor.isEmpty() ? QStringLiteral("–") : f->flavor);
        const qint64 rev = f->info ? f->info->rev : f->last.rev;
        item->setText(Revision, rev >= 0 ? QString::number(rev) : QString());
        if (f->info) {
            const QString counts = tr("%1 sources, %2 items, %3 vendors, %4 prices")
                                       .arg(f->info->sources)
                                       .arg(f->info->items)
                                       .arg(f->info->vendors)
                                       .arg(f->info->prices);
            item->setText(Contents,
                          f->info->base ? tr("Changed since revision %1: %2").arg(*f->info->base).arg(counts) : counts);
        }
        item->setText(LastUpload,
                      f->last.at.isValid() ? QLocale().toString(f->last.at, QLocale::ShortFormat) : tr("never"));
        item->setText(Status, statusIcon(f->status) + f->statusText);
        item->setToolTip(Status, f->statusText);
        const bool err = f->status == SyncManager::Status::Error;
        item->setForeground(Status, err ? QBrush(QColor("#d9534f")) : QBrush());
    }
}

void SyncPage::updateTokenLabel() {
    m_token->setText(TokenStore::instance().hasToken() ? tr("Uploading as <b>your account</b>")
                                                       : tr("Uploading <b>anonymously</b>"));
}

void SyncPage::appendLog(SyncManager::LogLevel level, const QString &message) {
    QString prefix;
    switch (level) {
    case SyncManager::LogLevel::Success:
        prefix = "✔ ";
        break;
    case SyncManager::LogLevel::Warning:
        prefix = "! ";
        break;
    case SyncManager::LogLevel::Error:
        prefix = "⚠ ";
        break;
    default:
        break;
    }
    m_log->appendPlainText(QStringLiteral("%1  %2%3").arg(QTime::currentTime().toString("HH:mm:ss"), prefix, message));
}

QString SyncPage::selectedFile() const {
    const auto items = m_files->selectedItems();
    return items.isEmpty() ? QString() : items.first()->data(0, Qt::UserRole).toString();
}

} // namespace wcx
