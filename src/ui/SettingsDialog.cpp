#include "SettingsDialog.h"
#include "Style.h"
#include "core/ApiClient.h"
#include "core/Catalog.h"
#include "core/GameData.h"
#include "core/Settings.h"
#include "core/TokenStore.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace wcx {

SettingsDialog::SettingsDialog(QWidget *parent) : QDialog(parent), m_tabs(new QTabWidget(this)) {
    setWindowTitle(tr("Settings"));
    resize(720, 520);
    auto *v = new QVBoxLayout(this);

    m_tabs->addTab(buildGeneral(), tr("General"));
    m_tabs->addTab(buildAccount(), tr("Account"));
    m_tabs->addTab(buildCatalog(), tr("Catalog"));
    v->addWidget(m_tabs);
    auto *buttons =
        new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::Apply, this);
    v->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, [this] {
        apply();
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked, this, &SettingsDialog::apply);
}

void SettingsDialog::showPage(Page page) { m_tabs->setCurrentIndex(page); }

QString SettingsDialog::websiteBase() const {
    QString base = m_apiBase->text().trimmed();
    static const QRegularExpression apiSuffix(QStringLiteral("/api/v\\d+/?$"));
    base.remove(apiSuffix);
    return base;
}

QWidget *SettingsDialog::buildGeneral() {
    auto *w = new QWidget;
    auto *f = new QFormLayout(w);
    const Settings &s = Settings::instance();

    auto *apiRow = new QHBoxLayout;
    m_apiBase = new QLineEdit(s.apiBase());
    m_apiBase->setPlaceholderText(Settings::defaultApiBase());
    auto *test = new QPushButton(tr("Test"));
    auto *reset = new QPushButton(tr("Default"));
    apiRow->addWidget(m_apiBase, 1);
    apiRow->addWidget(test);
    apiRow->addWidget(reset);
    f->addRow(tr("API address"), apiRow);
    m_apiTest = new QLabel;
    m_apiTest->setWordWrap(true);
    f->addRow(QString(), m_apiTest);
    connect(reset, &QPushButton::clicked, this, [this] { m_apiBase->setText(Settings::defaultApiBase()); });
    connect(test, &QPushButton::clicked, this, [this] {
        ApiClient::instance().setBaseUrl(m_apiBase->text());
        ApiClient::instance().clearCache();
        m_apiTest->setText(tr("Connecting…"));
        QUrlQuery q;
        q.addQueryItem("per_page", "1");
        ApiClient::instance().get("/items", q, this, [this](const ApiResponse &r) {
            if (r.ok()) {
                const int total = r.object().value("meta").toObject().value("total").toInt();
                m_apiTest->setText(tr("<span style='color:#2e9d4f'>Connected.</span> %1 items in the database.")
                                       .arg(QLocale().toString(total)));
            } else {
                m_apiTest->setText(
                    tr("<span style='color:#d9534f'>Failed:</span> %1").arg(r.errorText().toHtmlEscaped()));
            }
        });
    });

    m_locale = new QComboBox;
    for (const auto range = game::locales(); const auto &[code, label] : range)
        m_locale->addItem(label, code);
    m_locale->setCurrentIndex(std::max(0, m_locale->findData(s.locale())));
    f->addRow(tr("Names in"), m_locale);

    m_theme = new QComboBox;
    m_theme->addItem(tr("Follow system"), "system");
    m_theme->addItem(tr("Light"), "light");
    m_theme->addItem(tr("Dark"), "dark");
    m_theme->setCurrentIndex(std::max(0, m_theme->findData(s.theme())));
    f->addRow(tr("Theme"), m_theme);

    m_tray = new QCheckBox(tr("Keep running in the system tray when the window is closed"));
    m_tray->setChecked(s.closeToTray());
    m_startMin = new QCheckBox(tr("Start minimized to the tray"));
    m_startMin->setChecked(s.startMinimized());
    m_notify = new QCheckBox(tr("Show a notification after uploads"));
    m_notify->setChecked(s.notifications());
    f->addRow(QString(), m_tray);
    f->addRow(QString(), m_startMin);
    f->addRow(QString(), m_notify);

    m_updateCheck = new QCheckBox(tr("Check for new versions once a day"));
    m_updateCheck->setChecked(s.updateAutoCheck());
    m_prereleases = new QCheckBox(tr("Include pre-releases (beta versions)"));
    m_prereleases->setChecked(s.updatePrereleases());
    f->addRow(tr("Updates"), m_updateCheck);
    f->addRow(QString(), m_prereleases);
    return w;
}

QWidget *SettingsDialog::buildAccount() {
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    auto *intro = new QLabel(
        tr("Uploads work without an account. With an API token, uploads belong to your WorldCodex account and you can "
           "keep updating installations your account uploaded before.<br><br>Create a token on the website under "
           "<b>Settings → API tokens</b>. It is stored in your system's credential store (Keychain, Credential Manager "
           "or Secret Service), never in a plain file."));
    intro->setWordWrap(true);
    intro->setTextFormat(Qt::RichText);
    v->addWidget(intro);

    auto *open = new QPushButton(tr("Open the token page on the website"));
    connect(open, &QPushButton::clicked, this,
            [this] { QDesktopServices::openUrl(QUrl(websiteBase() + "/settings/api-tokens")); });
    v->addWidget(open, 0, Qt::AlignLeft);

    auto *f = new QFormLayout;
    m_token = new QLineEdit;
    m_token->setEchoMode(QLineEdit::Password);
    m_token->setPlaceholderText(tr("Paste the token, e.g. 3|kJ…"));
    m_token->setClearButtonEnabled(true);
    f->addRow(tr("API token"), m_token);
    m_tokenState = new QLabel;
    f->addRow(QString(), m_tokenState);
    v->addLayout(f);

    auto *row = new QHBoxLayout;
    auto *save = new QPushButton(tr("Save token"));
    auto *remove = new QPushButton(tr("Remove token"));
    row->addWidget(save);
    row->addWidget(remove);
    row->addStretch();
    v->addLayout(row);
    v->addStretch();

    connect(save, &QPushButton::clicked, this, [this] {
        const QString t = m_token->text().trimmed();
        if (t.isEmpty())
            return;
        TokenStore::instance().setToken(t, [this](bool ok, const QString &err) {
            if (!ok)
                QMessageBox::warning(this, tr("Could not save"),
                                     tr("The system keychain refused the token: %1").arg(err));
            m_token->clear();
            updateTokenState();
        });
    });
    connect(remove, &QPushButton::clicked, this, [this] {
        TokenStore::instance().clear([this](bool ok, const QString &err) {
            if (!ok)
                QMessageBox::warning(this, tr("Could not remove"), err);
            updateTokenState();
        });
    });
    updateTokenState();
    return w;
}

void SettingsDialog::updateTokenState() {
    m_tokenState->setText(TokenStore::instance().hasToken()
                              ? tr("<span style='color:#2e9d4f'>A token is saved.</span> Uploads go to your account.")
                              : tr("No token saved. Uploads are anonymous."));
}

QWidget *SettingsDialog::buildCatalog() {
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    auto *intro = new QLabel(
        tr("The catalog is a local copy of the database lists. With it, every search filter works (stats, levels, "
           "slots, …) and searching works offline. Downloads respect the server's rate limit, so large lists take a "
           "few minutes; they continue where they stopped."));
    intro->setWordWrap(true);
    v->addWidget(intro);

    m_catalog = new QTableWidget(0, 5);
    m_catalog->setHorizontalHeaderLabels({tr("List"), tr("Records"), tr("Downloaded"), tr("Progress"), QString()});
    m_catalog->verticalHeader()->hide();
    m_catalog->setSelectionMode(QAbstractItemView::NoSelection);
    m_catalog->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_catalog->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    v->addWidget(m_catalog, 1);

    auto *row = new QHBoxLayout;
    auto *all = new QPushButton(tr("Download / update all"));
    row->addStretch();
    row->addWidget(all);
    v->addLayout(row);
    connect(all, &QPushButton::clicked, this, [] {
        for (const auto range = Catalog::endpoints(); const auto &e : range)
            Catalog::instance().download(e);
    });

    const QStringList eps = Catalog::endpoints();
    m_catalog->setRowCount(static_cast<int>(eps.size()));
    for (int r = 0; r < eps.size(); ++r) {
        const QString ep = eps[r];
        m_catalog->setItem(r, 0, new QTableWidgetItem(Catalog::endpointLabel(ep)));
        auto *bar = new QProgressBar;
        bar->setTextVisible(true);
        m_progress.insert(ep, bar);
        m_catalog->setCellWidget(r, 3, bar);
        auto *buttons = new QWidget;
        auto *h = new QHBoxLayout(buttons);
        h->setContentsMargins(2, 0, 2, 0);
        auto *dl = new QPushButton(tr("Download"));
        auto *stop = new QPushButton(tr("Stop"));
        auto *clear = new QPushButton(tr("Delete"));
        h->addWidget(dl);
        h->addWidget(stop);
        h->addWidget(clear);
        m_catalog->setCellWidget(r, 4, buttons);
        connect(dl, &QPushButton::clicked, this, [ep] { Catalog::instance().download(ep); });
        connect(stop, &QPushButton::clicked, this, [ep] { Catalog::instance().cancel(ep); });
        connect(clear, &QPushButton::clicked, this, [ep] { Catalog::instance().clear(ep); });
    }
    m_catalog->resizeColumnsToContents();
    m_catalog->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);

    connect(&Catalog::instance(), &Catalog::changed, this, &SettingsDialog::refreshCatalog);
    connect(&Catalog::instance(), &Catalog::progress, this, [this](const QString &ep, int page, int last) {
        if (auto *bar = m_progress.value(ep)) {
            bar->setRange(0, std::max(1, last));
            bar->setValue(page);
            bar->setFormat(last > 0 ? tr("page %1 / %2").arg(page).arg(last) : tr("starting…"));
        }
    });
    connect(&Catalog::instance(), &Catalog::finished, this, [this](const QString &ep, bool ok, const QString &err) {
        if (!ok)
            if (auto *bar = m_progress.value(ep))
                bar->setFormat(err);
        refreshCatalog();
    });
    refreshCatalog();
    return w;
}

void SettingsDialog::refreshCatalog() {
    const QStringList eps = Catalog::endpoints();
    for (int r = 0; r < eps.size(); ++r) {
        const auto st = Catalog::instance().state(eps[r]);
        m_catalog->setItem(r, 1, new QTableWidgetItem(st.count ? QLocale().toString(st.count) : QStringLiteral("–")));
        m_catalog->setItem(r, 2,
                           new QTableWidgetItem(st.syncedAt.isValid() ? QLocale().toString(st.syncedAt.toLocalTime(),
                                                                                           QLocale::ShortFormat)
                                                                      : tr("never")));
        auto *bar = m_progress.value(eps[r]);
        if (bar && !st.running) {
            if (st.complete) {
                bar->setRange(0, 1);
                bar->setValue(1);
                bar->setFormat(tr("complete"));
            } else if (st.nextPage > 1) {
                bar->setRange(0, std::max(1, st.lastPage));
                bar->setValue(st.nextPage - 1);
                bar->setFormat(tr("paused at page %1").arg(st.nextPage - 1));
            } else {
                bar->setRange(0, 1);
                bar->setValue(0);
                bar->setFormat(tr("not downloaded"));
            }
        }
    }
}

void SettingsDialog::apply() {
    Settings &s = Settings::instance();
    const QString oldBase = s.apiBase();
    s.setApiBase(m_apiBase->text().isEmpty() ? Settings::defaultApiBase() : m_apiBase->text());
    ApiClient::instance().setBaseUrl(s.apiBase());
    if (oldBase != s.apiBase())
        ApiClient::instance().clearCache();
    s.setLocale(m_locale->currentData().toString());
    const QString theme = m_theme->currentData().toString();
    if (theme != s.theme()) {
        s.setTheme(theme);
        style::applyTheme(theme);
    }
    s.setCloseToTray(m_tray->isChecked());
    s.setStartMinimized(m_startMin->isChecked());
    s.setNotifications(m_notify->isChecked());
    s.setUpdateAutoCheck(m_updateCheck->isChecked());
    s.setUpdatePrereleases(m_prereleases->isChecked());
    // a token typed but not saved with the button
    if (!m_token->text().trimmed().isEmpty()) {
        TokenStore::instance().setToken(m_token->text());
        m_token->clear();
    }
}

} // namespace wcx
