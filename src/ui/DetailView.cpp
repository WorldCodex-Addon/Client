#include "DetailView.h"
#include "Style.h"
#include "core/ApiClient.h"
#include "core/Catalog.h"

#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QScrollBar>
#include <QTabBar>
#include <QTextBrowser>
#include <QToolButton>
#include <QVBoxLayout>

namespace wcx {

namespace {

// "item/123" -> API path "/items/123"
QString apiPath(const QString &kind, const QString &id) {
    static const QHash<QString, QString> paths{
        {"item", "items"},           {"mob", "mobs"},     {"quest", "quests"},   {"profession", "professions"},
        {"container", "containers"}, {"npc", "npcs"},     {"vendor", "vendors"}, {"trainer", "trainers"},
        {"recipe", "recipes"},       {"spell", "spells"},
    };
    const QString p = paths.value(kind);
    return p.isEmpty() ? QString() : QStringLiteral("/%1/%2").arg(p, id);
}

DetailPage renderFor(const QString &kind, const QJsonObject &o) {
    if (kind == "item")
        return render::item(o);
    if (kind == "mob" || kind == "quest" || kind == "profession" || kind == "container")
        return render::lootSource(kind, o);
    if (kind == "npc")
        return render::npc(o);
    if (kind == "vendor")
        return render::vendor(o);
    if (kind == "trainer")
        return render::trainer(o);
    if (kind == "recipe")
        return render::recipe(o);
    return render::spell(o);
}

// Serves the generated spawn maps of the current page.
class PageBrowser : public QTextBrowser {
    Q_OBJECT
public:
    using QTextBrowser::QTextBrowser;
    QHash<QUrl, QImage> images;
    QVariant loadResource(int type, const QUrl &name) override {
        if (type == QTextDocument::ImageResource) {
            if (name.toString() == QLatin1String("wcxres:ornament"))
                return style::ornament(560, devicePixelRatioF());
            if (name.toString() == QLatin1String("wcxres:gem"))
                return style::gem(12, devicePixelRatioF());
            auto it = images.constFind(name);
            if (it != images.constEnd())
                return it.value();
        }
        return QTextBrowser::loadResource(type, name);
    }
};

} // namespace

DetailView::DetailView(QWidget *parent)
    : QWidget(parent), m_tabs(new QTabBar(this)), m_browser(new PageBrowser(this)), m_status(new QLabel(this)) {
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(4);
    auto *bar = new QHBoxLayout;
    auto tool = [this](const QString &icon, const QString &fallback, const QString &tip) {
        auto *b = new QToolButton(this);
        b->setIcon(style::icon(icon));
        if (b->icon().isNull())
            b->setText(fallback);
        b->setToolTip(tip);
        b->setAutoRaise(true);
        return b;
    };
    m_back = tool("go-previous", "◀", tr("Back (Alt+Left)"));
    m_forward = tool("go-next", "▶", tr("Forward (Alt+Right)"));
    m_reload = tool("view-refresh", "⟳", tr("Reload from server"));
    m_back->setShortcut(QKeySequence::Back);
    m_forward->setShortcut(QKeySequence::Forward);

    m_status->setObjectName("PageSubtitle");
    bar->addWidget(m_back);
    bar->addWidget(m_forward);
    bar->addWidget(m_reload);
    bar->addWidget(m_status, 1);
    v->addLayout(bar);

    m_tabs->setDocumentMode(true);
    m_tabs->setExpanding(false);
    m_tabs->setUsesScrollButtons(true);
    m_tabs->setElideMode(Qt::ElideNone);
    m_tabs->hide();
    v->addWidget(m_tabs);

    m_browser->setOpenLinks(false);
    m_browser->setFrameShape(QFrame::NoFrame);
    m_browser->document()->setDocumentMargin(12);
    v->addWidget(m_browser, 1);

    connect(m_browser, &QTextBrowser::anchorClicked, this, [this](const QUrl &url) {
        if (url.scheme() == "wcx")
            open(url.path());
        else if (url.scheme() == "http" || url.scheme() == "https")
            QDesktopServices::openUrl(url);
    });
    connect(m_back, &QToolButton::clicked, this, [this] {
        if (m_pos > 0)
            navigate(m_history[--m_pos], false);
    });
    connect(m_forward, &QToolButton::clicked, this, [this] {
        if (m_pos + 1 < m_history.size())
            navigate(m_history[++m_pos], false);
    });
    connect(m_reload, &QToolButton::clicked, this, &DetailView::refresh);
    connect(m_tabs, &QTabBar::currentChanged, this, [this](int i) {
        if (i < 0 || i >= m_pageTabs.size())
            return;
        m_tabKey = m_pageTabs[i].key;
        showTab(i);
    });
    m_browser->setObjectName("Detail");
    // colors are baked into the page: render it again in the new theme (from the cache)
    connect(&style::Notifier::instance(), &style::Notifier::changed, this, [this] {
        if (m_current.isEmpty())
            showWelcome();
        else
            load(m_current);
    });
    updateButtons();
}

void DetailView::showWelcome() {
    m_current.clear();
    show(render::welcome());
}

void DetailView::open(const QString &target) {
    if (target == m_current)
        return;
    // drop the forward history
    while (m_history.size() > m_pos + 1)
        m_history.removeLast();
    m_history.append(target);
    m_pos = static_cast<int>(m_history.size()) - 1;
    navigate(target, true);
}

void DetailView::refresh() {
    if (m_current.isEmpty())
        return;
    ApiClient::instance().clearCache();
    load(m_current);
}

void DetailView::navigate(const QString &target, bool /*unused*/) {
    m_current = target;
    updateButtons();
    if (target.startsWith("npckey/") || target.startsWith("mobkey/"))
        resolveKey(target);
    else
        load(target);
}

void DetailView::load(const QString &target) {
    const QString kind = target.section('/', 0, 0);
    const QString id = target.section('/', 1);
    const QString path = apiPath(kind, id);
    if (path.isEmpty()) {
        show(render::message(tr("Unknown link"), target.toHtmlEscaped()));
        return;
    }
    const int serial = ++m_requestSerial;
    m_status->setText(tr("Loading…"));
    const QString cacheKey = ApiClient::instance().endpoint(path).toString();
    ApiClient::instance().get(path, {}, this, [this, serial, kind, cacheKey](const ApiResponse &r) {
        if (serial != m_requestSerial)
            return; // the user went on meanwhile
        if (r.ok()) {
            const QJsonObject data = r.data().toObject();
            if (!r.fromCache)
                Catalog::instance().storeDetail(cacheKey, r.json);
            m_status->clear();
            show(renderFor(kind, data));
            return;
        }
        if (r.status == 404) {
            m_status->clear();
            show(render::message(tr("Not found"), tr("The database has no such record (yet).")));
            return;
        }
        // offline: the copy from the last visit
        if (auto cached = Catalog::instance().cachedDetail(cacheKey)) {
            m_status->setText(tr("Offline copy — %1").arg(r.errorText()));
            show(renderFor(kind, cached->object().value("data").toObject()));
            return;
        }
        m_status->clear();
        show(render::message(tr("Could not load"), r.errorText().toHtmlEscaped()));
    });
}

// NPCs and mobs are addressed by internal ids; links from the game data carry the game key
// ("240", "go:99"). Find the record with exactly that key first.
void DetailView::resolveKey(const QString &target) {
    const bool npc = target.startsWith("npckey/");
    const QString key = target.section('/', 1);
    const int serial = ++m_requestSerial;
    m_status->setText(tr("Looking up %1…").arg(key));
    QUrlQuery q;
    q.addQueryItem("search", key);
    ApiClient::instance().get(npc ? "/npcs" : "/mobs", q, this, [this, serial, npc, key](const ApiResponse &r) {
        if (serial != m_requestSerial)
            return;
        if (r.ok()) {
            for (const auto range = r.data().toArray(); const auto &v : range) {
                const QJsonObject o = v.toObject();
                if (o.value("key").toString() == key) {
                    const QString resolved = QStringLiteral("%1/%2")
                                                 .arg(npc ? "npc" : "mob")
                                                 .arg(static_cast<qint64>(o.value("id").toDouble()));
                    m_history[m_pos] = resolved; // back goes to the real page
                    m_current = resolved;
                    load(resolved);
                    return;
                }
            }
            m_status->clear();
            show(render::message(npc ? tr("NPC not found") : tr("No loot recorded"),
                                 npc ? tr("Nobody has uploaded NPC %1 yet.").arg(key.toHtmlEscaped())
                                     : tr("No drops are recorded for %1 yet.").arg(key.toHtmlEscaped())));
            return;
        }
        m_status->clear();
        show(render::message(tr("Could not load"), r.errorText().toHtmlEscaped()));
    });
}

void DetailView::show(const DetailPage &page) {
    static_cast<PageBrowser *>(m_browser)->images = page.images;
    m_pageTabs = page.tabs;
    {
        const QSignalBlocker block(m_tabs);
        while (m_tabs->count() > 0)
            m_tabs->removeTab(0);
        for (const auto &t : std::as_const(m_pageTabs))
            m_tabs->addTab(t.label);
    }
    m_tabs->setVisible(m_pageTabs.size() > 1);
    if (m_pageTabs.isEmpty()) {
        m_browser->setHtml(page.html);
    } else {
        int index = 0;
        for (int i = 0; i < m_pageTabs.size(); ++i)
            if (m_pageTabs[i].key == m_tabKey)
                index = i;
        {
            const QSignalBlocker block(m_tabs);
            m_tabs->setCurrentIndex(index);
        }
        showTab(index);
    }
    emit titleChanged(page.title);
}

void DetailView::showTab(int index) {
    m_browser->setHtml(m_pageTabs[index].html);
    m_browser->verticalScrollBar()->setValue(0);
}

void DetailView::updateButtons() {
    m_back->setEnabled(m_pos > 0);
    m_forward->setEnabled(m_pos + 1 < m_history.size());
    m_reload->setEnabled(!m_current.isEmpty());
}

} // namespace wcx

#include "DetailView.moc"
