#include "SearchForm.h"
#include "Style.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCompleter>
#include <QDoubleValidator>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

namespace wcx {

namespace {
bool s_advancedOpen = false; // remembered while the app runs
}

SearchForm::SearchForm(QWidget *parent) : QWidget(parent), m_root(new QVBoxLayout(this)) {

    m_root->setContentsMargins(0, 0, 0, 0);
    setType(EntityType::Item, false, {});
}

void SearchForm::setType(EntityType type, bool catalogAvailable, const QStringList &statKeys) {
    // keep the text the user typed when switching types
    QString previousSearch;
    if (auto const *e = qobject_cast<QLineEdit *>(m_inputs.value("search")))
        previousSearch = e->text();

    m_type = type;
    m_catalog = catalogAvailable;
    m_statKeys = statKeys;
    m_fields = schema::fields(type);
    m_inputs.clear();
    m_stats.clear();
    m_statRows = nullptr;
    m_statMode = nullptr;
    if (m_body)
        m_body->deleteLater();

    m_body = new QWidget(this);
    auto *v = new QVBoxLayout(m_body);
    v->setContentsMargins(0, 0, 0, 0);
    m_basic = new QFormLayout;
    m_basic->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    v->addLayout(m_basic);

    m_advancedToggle = new QToolButton(m_body);
    m_advancedToggle->setText(tr("Advanced filters"));
    m_advancedToggle->setCheckable(true);
    m_advancedToggle->setChecked(s_advancedOpen);
    m_advancedToggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_advancedToggle->setAutoRaise(true);
    m_advancedToggle->setObjectName("Disclosure");
    v->addWidget(m_advancedToggle);

    m_advancedBox = new QWidget(m_body);
    m_advanced = new QFormLayout(m_advancedBox);
    m_advanced->setContentsMargins(0, 0, 0, 0);
    m_advanced->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    v->addWidget(m_advancedBox);

    bool anyLocal = false;
    bool anyAdvanced = false;
    for (const auto &f : std::as_const(m_fields)) {
        QWidget *w = f.kind == FieldDef::Kind::Stats ? buildStats() : buildField(f);
        const bool local = f.serverParam.isEmpty();
        anyLocal = anyLocal || local;
        if (local && !m_catalog) {
            w->setEnabled(false);
            w->setToolTip(tr("Needs the local catalog: the server cannot filter on this."));
        }
        if (f.advanced) {
            anyAdvanced = true;
            if (f.kind == FieldDef::Kind::Stats)
                m_advanced->addRow(w);
            else
                m_advanced->addRow(f.label, w);
        } else {
            m_basic->addRow(f.label, w);
        }
    }
    m_advancedToggle->setVisible(anyAdvanced);
    connect(m_advancedToggle, &QToolButton::toggled, this, [this](bool on) {
        s_advancedOpen = on;
        updateAdvancedVisibility();
    });
    updateAdvancedVisibility();

    m_catalogHint = new QLabel(m_body);
    m_catalogHint->setWordWrap(true);
    m_catalogHint->setTextFormat(Qt::RichText);
    m_catalogHint->setText(tr("<small>Grey filters need the local catalog. <a href='#'>Download it</a> to filter "
                              "by everything and to search offline.</small>"));
    m_catalogHint->setVisible(anyLocal && !m_catalog);
    connect(m_catalogHint, &QLabel::linkActivated, this, &SearchForm::downloadCatalogRequested);
    v->addWidget(m_catalogHint);

    auto *buttons = new QHBoxLayout;
    auto *search = new QPushButton(style::icon("edit-find"), tr("Search"), m_body);
    search->setDefault(true);
    search->setProperty("primary", true);
    auto *clear = new QPushButton(tr("Reset"), m_body);
    buttons->addStretch();
    buttons->addWidget(clear);
    buttons->addWidget(search);
    v->addLayout(buttons);
    connect(search, &QPushButton::clicked, this, &SearchForm::searchRequested);
    connect(clear, &QPushButton::clicked, this, [this] {
        reset();
        emit searchRequested();
    });

    m_root->addWidget(m_body);
    if (auto *e = qobject_cast<QLineEdit *>(m_inputs.value("search")))
        e->setText(previousSearch);
}

void SearchForm::updateAdvancedVisibility() {
    const bool open = m_advancedToggle->isChecked();
    m_advancedBox->setVisible(open);
    m_advancedToggle->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
}

QWidget *SearchForm::buildField(const FieldDef &f) {
    switch (f.kind) {
    case FieldDef::Kind::Text: {
        auto *e = new QLineEdit;
        e->setPlaceholderText(f.placeholder);
        e->setClearButtonEnabled(true);
        connect(e, &QLineEdit::returnPressed, this, &SearchForm::searchRequested);
        m_inputs.insert(f.id, e);
        return e;
    }
    case FieldDef::Kind::Range: {
        auto *w = new QWidget;
        auto *h = new QHBoxLayout(w);
        h->setContentsMargins(0, 0, 0, 0);
        auto make = [&](const QString &placeholder, const QString &key) {
            auto *e = new QLineEdit;
            e->setPlaceholderText(placeholder);
            auto *val = new QDoubleValidator(f.minimum, f.maximum, f.decimals, e);
            val->setNotation(QDoubleValidator::StandardNotation);
            val->setLocale(QLocale::c()); // "1.5" everywhere; a comma is accepted below too
            e->setValidator(val);
            connect(e, &QLineEdit::textEdited, e, [e](const QString &t) {
                if (t.contains(','))
                    e->setText(QString(t).replace(',', '.'));
            });
            connect(e, &QLineEdit::returnPressed, this, &SearchForm::searchRequested);
            m_inputs.insert(key, e);
            return e;
        };
        h->addWidget(make(tr("min"), f.id + ".min"));
        h->addWidget(new QLabel("–"));
        h->addWidget(make(tr("max"), f.id + ".max"));
        if (!f.suffix.isEmpty())
            h->addWidget(new QLabel(f.suffix.trimmed()));
        return w;
    }
    case FieldDef::Kind::Choice: {
        auto *c = new QComboBox;
        c->addItem(tr("Any"), QString());
        for (const auto &[value, label] : f.options)
            c->addItem(label, value);
        connect(c, &QComboBox::activated, this, &SearchForm::searchRequested);
        m_inputs.insert(f.id, c);
        return c;
    }
    case FieldDef::Kind::Flag: {
        auto *c = new QCheckBox;
        m_inputs.insert(f.id, c);
        return c;
    }
    case FieldDef::Kind::Stats:
        break;
    }
    return new QWidget;
}

QWidget *SearchForm::buildStats() {
    auto *box = new QWidget;
    auto *v = new QVBoxLayout(box);
    v->setContentsMargins(0, 0, 0, 0);
    auto *head = new QHBoxLayout;
    auto *label = new QLabel(tr("<b>Stats</b>"));
    m_statMode = new QComboBox;
    m_statMode->addItem(tr("has all of"), true);
    m_statMode->addItem(tr("has any of"), false);
    auto *add = new QPushButton(style::icon("list-add"), tr("Add stat"));
    head->addWidget(label);
    head->addWidget(m_statMode);
    head->addStretch();
    head->addWidget(add);
    v->addLayout(head);
    m_statRows = new QVBoxLayout;
    v->addLayout(m_statRows);
    connect(add, &QPushButton::clicked, this, &SearchForm::addStatRow);
    addStatRow();
    return box;
}

void SearchForm::addStatRow() {
    auto *row = new QWidget;
    auto *h = new QHBoxLayout(row);
    h->setContentsMargins(0, 0, 0, 0);
    auto *stat = new QComboBox;
    stat->setEditable(true); // any stat key can be typed
    stat->setInsertPolicy(QComboBox::NoInsert);
    stat->addItem(tr("Choose a stat…"), QString());
    QStringList known;
    for (const auto range = game::knownStats(); const auto &[key, label] : range) {
        stat->addItem(label, key);
        known << key;
    }
    for (const auto &key : std::as_const(m_statKeys)) // stats seen in the downloaded catalog
        if (!known.contains(key))
            stat->addItem(game::statLabel(key), key);
    stat->completer()->setFilterMode(Qt::MatchContains);
    stat->completer()->setCompletionMode(QCompleter::PopupCompletion);
    stat->setMinimumContentsLength(14);

    auto *min = new QLineEdit;
    min->setPlaceholderText(tr("min"));
    min->setValidator(new QDoubleValidator(min));
    min->setMaximumWidth(70);
    auto *max = new QLineEdit;
    max->setPlaceholderText(tr("max"));
    max->setValidator(new QDoubleValidator(max));
    max->setMaximumWidth(70);
    auto *remove = new QToolButton;
    remove->setIcon(style::icon("list-remove"));
    remove->setToolTip(tr("Remove"));
    remove->setAutoRaise(true);
    h->addWidget(stat, 1);
    h->addWidget(min);
    h->addWidget(max);
    h->addWidget(remove);
    connect(min, &QLineEdit::returnPressed, this, &SearchForm::searchRequested);
    connect(max, &QLineEdit::returnPressed, this, &SearchForm::searchRequested);
    m_statRows->addWidget(row);
    m_stats.append({row, stat, min, max});
    connect(remove, &QToolButton::clicked, this, [this, row] {
        for (int i = 0; i < m_stats.size(); ++i)
            if (m_stats[i].row == row) {
                m_stats.removeAt(i);
                break;
            }
        row->deleteLater();
        if (m_stats.isEmpty())
            addStatRow();
    });
}

SearchCriteria SearchForm::criteria() const {
    SearchCriteria c;
    for (auto it = m_inputs.begin(); it != m_inputs.end(); ++it) {
        QWidget *w = it.value();
        if (!w->isEnabled() || (w->parentWidget() && !w->parentWidget()->isEnabled()))
            continue; // filter needs the catalog
        if (auto const *e = qobject_cast<QLineEdit *>(w))
            c.values.insert(it.key(), e->text().trimmed());
        else if (auto const *cb = qobject_cast<QComboBox *>(w))
            c.values.insert(it.key(), cb->currentData().toString());
        else if (auto const *ch = qobject_cast<QCheckBox *>(w))
            c.values.insert(it.key(), ch->isChecked());
    }
    if (m_statMode && m_statMode->isEnabled() && m_statMode->parentWidget()->isEnabled()) {
        c.statsMatchAll = m_statMode->currentData().toBool();
        for (const auto &r : m_stats) {
            QString key = r.stat->currentData().toString();
            const QString typed = r.stat->currentText().trimmed();
            if (r.stat->currentIndex() <= 0 || r.stat->itemText(r.stat->currentIndex()) != typed)
                key = typed.contains('_') ? typed : QString(); // a raw key typed by hand
            if (key.isEmpty())
                continue;
            StatCondition cond{key, std::nullopt, std::nullopt};
            bool ok = false;
            double v = QString(r.min->text()).replace(',', '.').toDouble(&ok);
            if (ok)
                cond.min = v;
            v = QString(r.max->text()).replace(',', '.').toDouble(&ok);
            if (ok)
                cond.max = v;
            c.stats.append(cond);
        }
    }
    return c;
}

void SearchForm::reset() {
    if (auto *e = qobject_cast<QLineEdit *>(m_inputs.value("search")))
        e->clear();
    setType(m_type, m_catalog, m_statKeys);
}

void SearchForm::focusSearch() {
    if (auto *e = qobject_cast<QLineEdit *>(m_inputs.value("search"))) {
        e->setFocus();
        e->selectAll();
    }
}

} // namespace wcx
