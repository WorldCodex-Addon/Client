#include "BrowserPage.h"
#include "DetailView.h"
#include "ResultsModel.h"
#include "SearchForm.h"
#include "Style.h"
#include "core/ApiClient.h"
#include "core/Catalog.h"
#include "core/Settings.h"

#include <QHeaderView>
#include <QJsonArray>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QScrollArea>
#include <QSortFilterProxyModel>
#include <QSplitter>
#include <QTabBar>
#include <QTableView>
#include <QVBoxLayout>

namespace wcx {

namespace {
constexpr int kLocalLimit = 5000; // rows shown from a local search
constexpr int kOnlinePage = 50;
} // namespace

BrowserPage::BrowserPage(QWidget *parent)
    : QWidget(parent),
      m_tabs(new QTabBar(this)),
      m_model(new ResultsModel(this)),
      m_proxy(new QSortFilterProxyModel(this)),
      m_split(new QSplitter(Qt::Horizontal, this)) {
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);

    m_tabs->setDocumentMode(true);
    m_tabs->setExpanding(false);
    m_tabs->setDrawBase(true);
    for (const auto &e : schema::entities())
        m_tabs->addTab(e.label);
    root->addWidget(m_tabs);

    root->addWidget(m_split, 1);

    // left: form above results
    auto *left = new QSplitter(Qt::Vertical, m_split);
    auto *scroll = new QScrollArea(left);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *formBox = new QWidget;
    auto *fv = new QVBoxLayout(formBox);
    fv->setContentsMargins(0, 4, 8, 4);
    m_form = new SearchForm(formBox);
    fv->addWidget(m_form);
    fv->addStretch();
    scroll->setWidget(formBox);

    auto *resultsBox = new QWidget(left);
    auto *rv = new QVBoxLayout(resultsBox);
    rv->setContentsMargins(0, 0, 0, 0);
    m_mode = new QLabel(resultsBox);
    m_mode->setWordWrap(true);
    m_mode->setTextFormat(Qt::RichText);
    rv->addWidget(m_mode);

    m_proxy->setSourceModel(m_model);
    m_proxy->setSortRole(ResultsModel::SortRole);
    m_proxy->setSortCaseSensitivity(Qt::CaseInsensitive);
    m_table = new QTableView(resultsBox);
    m_table->setModel(m_proxy);
    m_table->setSortingEnabled(true);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->setWordWrap(false);
    m_table->verticalHeader()->hide();
    m_table->verticalHeader()->setDefaultSectionSize(m_table->fontMetrics().height() + 8);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->horizontalHeader()->setSectionsMovable(true);
    m_table->sortByColumn(-1, Qt::AscendingOrder); // server order until the user sorts
    rv->addWidget(m_table, 1);
    auto *foot = new QHBoxLayout;
    m_count = new QLabel(resultsBox);
    m_more = new QPushButton(tr("Load more"), resultsBox);
    m_more->hide();
    foot->addWidget(m_count, 1);
    foot->addWidget(m_more);
    rv->addLayout(foot);
    left->setStretchFactor(0, 0);
    left->setStretchFactor(1, 1);
    left->setSizes({330, 510});

    m_detail = new DetailView(m_split);
    m_detail->showWelcome();
    m_split->setStretchFactor(0, 5);
    m_split->setStretchFactor(1, 6);
    const QByteArray state = Settings::instance().splitterState("browser");
    if (!state.isEmpty())
        m_split->restoreState(state);
    else
        m_split->setSizes({620, 720});

    connect(m_tabs, &QTabBar::currentChanged, this, [this](int i) { setType(schema::entities().at(i).type); });
    connect(m_form, &SearchForm::searchRequested, this, &BrowserPage::runSearch);
    connect(m_form, &SearchForm::downloadCatalogRequested, this,
            [this] { Catalog::instance().download(schema::entity(m_type).endpoint); });
    connect(m_more, &QPushButton::clicked, this, &BrowserPage::loadMore);
    connect(m_table->selectionModel(), &QItemSelectionModel::currentRowChanged, this, [this](const QModelIndex &cur) {
        if (!cur.isValid())
            return;
        const QJsonObject rec = m_proxy->data(cur, ResultsModel::RecordRole).toJsonObject();
        m_detail->open(schema::detailLink(m_type, rec).mid(4)); // strip "wcx:"
    });
    connect(&Catalog::instance(), &Catalog::changed, this, &BrowserPage::onCatalogChanged);
    connect(&Catalog::instance(), &Catalog::progress, this, [this](const QString &endpoint, int page, int last) {
        if (endpoint == schema::entity(m_type).endpoint)
            m_mode->setText(tr("<small>Downloading the %1 catalog… page %2 of %3</small>")
                                .arg(Catalog::endpointLabel(endpoint).toLower())
                                .arg(page)
                                .arg(last > 0 ? QString::number(last) : "?"));
    });

    // quality colors follow the theme
    connect(&style::Notifier::instance(), &style::Notifier::changed, m_table->viewport(),
            qOverload<>(&QWidget::update));

    setType(EntityType::Item);
}

BrowserPage::~BrowserPage() { Settings::instance().setSplitterState("browser", m_split->saveState()); }

void BrowserPage::focusSearch() { m_form->focusSearch(); }

void BrowserPage::openLink(const QString &target) const { m_detail->open(target); }

void BrowserPage::rebuildForm() {
    const QString endpoint = schema::entity(m_type).endpoint;
    const bool local = Catalog::instance().isAvailable(endpoint);
    m_form->setType(m_type, local,
                    m_type == EntityType::Item && local ? Catalog::instance().statKeys() : QStringList());
}

void BrowserPage::setType(EntityType type) {
    m_type = type;
    m_model->setType(type);
    m_table->sortByColumn(-1, Qt::AscendingOrder);
    m_next.clear();
    m_more->hide();
    m_count->clear();
    rebuildForm();
    // a first page of everything, so the list is never empty
    runSearch();
    m_form->focusSearch();
}

void BrowserPage::onCatalogChanged(const QString &endpoint) {
    if (endpoint != schema::entity(m_type).endpoint)
        return;
    const auto st = Catalog::instance().state(endpoint);
    if (st.running)
        return;
    rebuildForm();
    runSearch();
}

void BrowserPage::runSearch() {
    const SearchCriteria c = m_form->criteria();
    const QString endpoint = schema::entity(m_type).endpoint;
    m_next.clear();
    m_more->hide();
    ++m_serial;

    if (Catalog::instance().isAvailable(endpoint)) {
        int total = 0;
        QList<QJsonObject> rows = Catalog::instance().search(m_type, c, kLocalLimit, &total);
        m_model->setRecords(std::move(rows));
        const auto st = Catalog::instance().state(endpoint);
        m_mode->setText(tr("<small>Local catalog · downloaded %1 · <a href='refresh'>update</a></small>")
                            .arg(QLocale().toString(st.syncedAt.toLocalTime(), QLocale::ShortFormat)));
        disconnect(m_mode, &QLabel::linkActivated, nullptr, nullptr);
        connect(m_mode, &QLabel::linkActivated, this, [endpoint] { Catalog::instance().download(endpoint); });
        m_count->setText(total > kLocalLimit
                             ? tr("%1 matches (first %2 shown)").arg(QLocale().toString(total)).arg(kLocalLimit)
                             : tr("%1 matches").arg(QLocale().toString(total)));
        m_table->resizeColumnsToContents();
        return;
    }
    searchOnline(c);
}

void BrowserPage::searchOnline(const SearchCriteria &c) {
    QUrlQuery q = schema::serverQuery(m_type, c);
    q.addQueryItem("per_page", QString::number(kOnlinePage));
    m_model->clear();
    m_mode->setText(tr("<small>Online search · name, id and the server filters. "
                       "<a href='catalog'>Download the catalog</a> for all filters.</small>"));
    disconnect(m_mode, &QLabel::linkActivated, nullptr, nullptr);
    connect(m_mode, &QLabel::linkActivated, this,
            [this] { Catalog::instance().download(schema::entity(m_type).endpoint); });
    m_count->setText(tr("Searching…"));
    m_next = ApiClient::instance().endpoint("/" + schema::entity(m_type).endpoint, q);
    loadMore();
}

void BrowserPage::loadMore() {
    if (m_next.isEmpty())
        return;
    const int serial = m_serial;
    const QUrl url = m_next;
    m_more->setEnabled(false);
    ApiClient::instance().getUrl(url, this, [this, serial](const ApiResponse &r) {
        if (serial != m_serial)
            return;
        m_more->setEnabled(true);
        if (!r.ok()) {
            m_count->setText(tr("Search failed: %1").arg(r.errorText()));
            m_more->hide();
            return;
        }
        const QJsonObject o = r.object();
        QList<QJsonObject> rows;
        for (const auto range = o.value("data").toArray(); const auto &v : range)
            rows.append(v.toObject());
        const bool first = m_model->rowCount() == 0;
        m_model->appendRecords(rows);
        const QJsonValue next = o.value("links").toObject().value("next");
        m_next = next.isString() ? QUrl(next.toString()) : QUrl();
        m_total = o.value("meta").toObject().value("total").toInt(m_model->rowCount());
        m_count->setText(tr("%1 of %2 results").arg(m_model->rowCount()).arg(QLocale().toString(m_total)));
        m_more->setVisible(!m_next.isEmpty());
        if (first)
            m_table->resizeColumnsToContents();
    });
}

} // namespace wcx
