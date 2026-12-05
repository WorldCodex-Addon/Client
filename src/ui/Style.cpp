#include "Style.h"
#include "core/GameData.h"

#include <QApplication>
#include <QFontDatabase>
#include <QHash>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QRandomGenerator>
#include <QStyle>
#include <QStyleFactory>
#include <QStyleHints>
#include <cstdlib>

namespace wcx::style {

namespace {

QString s_setting = QStringLiteral("system");
Theme s_theme;
bool s_hooked = false;

QColor mix(const QColor &a, const QColor &b, qreal t) { // t = share of b
    return QColor::fromRgbF(a.redF() * (1 - t) + b.redF() * t, a.greenF() * (1 - t) + b.greenF() * t,
                            a.blueF() * (1 - t) + b.blueF() * t);
}

Theme lightTheme() {
    Theme t;
    t.dark = false;
    t.realm = QColor("#ecdfbf");  // zinc-100
    t.carved = QColor("#f6ecd2"); // zinc-50
    t.panel = QColor("#f8efd8");  // white/80 on the realm
    t.input = QColor("#fbf4e2");
    t.text = QColor("#221910");   // zinc-800
    t.muted = QColor("#6b573a");  // zinc-500
    t.heading = QColor("#573d14"); // gold-800
    t.borderStrong = QColor("#7d5a1c"); // gold-700
    t.border = mix(t.panel, t.borderStrong, 0.5);
    t.gold = QColor("#ad7f22");   // gold-600
    t.goldBright = QColor("#d8a526"); // gold-500
    t.crimson = QColor("#821a13"); // crimson-600
    t.accentText = QColor("#ffe9a3"); // gold-200
    t.link = QColor("#7a1b10");
    t.hover = mix(t.panel, t.goldBright, 0.15);
    t.headerBg = mix(t.panel, t.gold, 0.15);
    t.rowAlt = mix(t.panel, t.borderStrong, 0.05);
    t.grid = mix(t.panel, t.borderStrong, 0.2);
    const char *q[] = {"#75695a", "#2b1d10", "#17700f", "#0059ad", "#8420c4", "#a84b00", "#7d6212", "#006f8a"};
    for (int i = 0; i < 8; ++i)
        t.qualities[i] = QColor(q[i]);
    t.coinGold = QColor("#a87a00");
    t.coinSilver = QColor("#6b7280");
    t.coinCopper = QColor("#a3542a");
    return t;
}

Theme darkTheme() {
    Theme t;
    t.dark = true;
    t.realm = QColor("#0d0a07");  // zinc-950
    t.carved = QColor("#17110b"); // zinc-900
    t.panel = QColor("#161009");  // zinc-900/85 on the realm
    t.input = QColor("#0a0705");  // black/45
    t.text = QColor("#ecdfbf");
    t.muted = QColor("#94805f");
    t.heading = QColor("#ffd100"); // gold-400
    t.borderStrong = QColor("#7d5a1c");
    t.border = mix(t.panel, t.borderStrong, 0.7);
    t.gold = QColor("#d8a526");
    t.goldBright = QColor("#ffd100");
    t.crimson = QColor("#821a13");
    t.accentText = QColor("#ffdd5c"); // gold-300
    t.link = QColor("#ffdd5c");
    t.hover = mix(t.panel, t.goldBright, 0.10);
    t.headerBg = mix(t.panel, t.borderStrong, 0.2);
    t.rowAlt = mix(t.panel, t.goldBright, 0.03);
    t.grid = mix(t.panel, t.borderStrong, 0.25);
    const char *q[] = {"#9d9d9d", "#ffffff", "#1eff00", "#0070dd", "#a335ee", "#ff8000", "#e6cc80", "#00ccff"};
    for (int i = 0; i < 8; ++i)
        t.qualities[i] = QColor(q[i]);
    t.coinGold = QColor("#ffd100");
    t.coinSilver = QColor("#c7c7cf");
    t.coinCopper = QColor("#e08a4f");
    return t;
}

// The site's noise texture: brown grain over the base color, plus a soft glow from the top.
QPixmap realmTexture(const Theme &t) {
    const int size = 220;
    QImage img(size, size, QImage::Format_RGB32);
    img.fill(t.realm);
    QRandomGenerator rng(42);
    const QColor grain(89, 61, 26); // .35 .24 .1
    for (int y = 0; y < size; ++y) {
        auto *line = reinterpret_cast<QRgb *>(img.scanLine(y));
        for (int x = 0; x < size; ++x) {
            const qreal a = rng.bounded(1.0) * (t.dark ? 0.10 : 0.16);
            const QColor c = mix(QColor::fromRgb(line[x]), grain, a);
            line[x] = c.rgb();
        }
    }
    return QPixmap::fromImage(img);
}

QString css(QString s, const Theme &t) {
    const auto rgba = [](QColor c, qreal a) {
        return QStringLiteral("rgba(%1,%2,%3,%4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(a);
    };
    const QHash<QString, QString> v{
        {"realm", t.realm.name()},
        {"carved", t.carved.name()},
        {"panel", t.panel.name()},
        {"input", t.input.name()},
        {"text", t.text.name()},
        {"muted", t.muted.name()},
        {"heading", t.heading.name()},
        {"border", t.border.name()},
        {"borderStrong", t.borderStrong.name()},
        {"gold", t.gold.name()},
        {"goldBright", t.goldBright.name()},
        {"crimson", t.crimson.name()},
        {"crimsonLight", t.crimson.lighter(135).name()},
        {"crimsonDark", t.crimson.darker(130).name()},
        {"accentText", t.accentText.name()},
        {"hover", t.hover.name()},
        {"headerBg", t.headerBg.name()},
        {"rowAlt", t.rowAlt.name()},
        {"grid", t.grid.name()},
        {"btnTop", (t.dark ? mix(t.panel, QColor("#ffffff"), 0.08) : mix(t.panel, QColor("#ffffff"), 0.45)).name()},
        {"btnBottom", (t.dark ? mix(t.panel, QColor("#000000"), 0.25) : mix(t.panel, t.borderStrong, 0.12)).name()},
        {"scroll", rgba(t.gold, 0.45)},
        {"scrollHover", rgba(t.gold, 0.75)},
        {"body", bodyFamily()},
        {"display", displayFamily()},
        {"title", titleFamily()},
        {"inputDisabled", mix(t.input, t.realm, 0.5).name()},
    };
    for (auto it = v.begin(); it != v.end(); ++it)
        s.replace("{" + it.key() + "}", it.value());
    return s;
}

const char *kStyleSheet = R"QSS(
QWidget { color: {text}; }
QToolTip { background: #0d0d16; color: #ffffff; border: 1px solid #5d5d66; border-radius: 3px; padding: 4px 6px; }

/* ---------- header bar */
#HeaderBar { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 {btnTop}, stop:1 {carved}); border-bottom: 1px solid {border}; }
#HeaderBrand { font-family: "{title}"; font-size: 17pt; color: {heading}; }
QToolButton#NavItem { font-family: "{display}"; font-size: 12pt; padding: 5px 14px; border: 1px solid {border}; border-radius: 2px; background: {panel}; }
QToolButton#NavItem:hover { border-color: {goldBright}; background: {hover}; }
QToolButton#NavItem:checked { color: {accentText}; border: 1px solid {gold};
    background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 {crimsonLight}, stop:0.5 {crimson}, stop:1 {crimsonDark}); }

/* ---------- page headers */
#PageTitle { font-family: "{display}"; font-size: 21pt; color: {heading}; }
#PageSubtitle { color: {muted}; }
#SectionTitle { font-family: "{display}"; font-size: 13pt; color: {heading}; }

/* ---------- panels */
QGroupBox { background: {panel}; border: 1px solid {border}; border-radius: 2px; margin-top: 16px; padding: 14px 8px 8px 8px; }
QGroupBox::title { subcontrol-origin: margin; subcontrol-position: top left; left: 10px; padding: 0 5px; font-family: "{display}"; font-size: 12pt; color: {heading}; }
#Panel { background: {panel}; border: 1px solid {border}; border-radius: 2px; }
QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; }
QScrollArea { border: none; }
QSplitter::handle { background: transparent; }

/* ---------- buttons */
QPushButton { font-family: "{display}"; font-size: 10.5pt; padding: 5px 14px; min-height: 18px; border: 1px solid {borderStrong}; border-radius: 2px;
    background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 {btnTop}, stop:1 {btnBottom}); }
QPushButton:hover { border-color: {goldBright}; }
QPushButton:pressed { padding-top: 6px; padding-bottom: 4px; background: {btnBottom}; }
QPushButton:disabled { color: {muted}; border-color: {border}; }
QPushButton:default, QPushButton[primary="true"] { color: {accentText}; border: 1px solid {gold};
    background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 {crimsonLight}, stop:0.5 {crimson}, stop:1 {crimsonDark}); }
QPushButton:default:hover, QPushButton[primary="true"]:hover { border-color: {goldBright}; }
QToolButton { border: 1px solid transparent; border-radius: 2px; padding: 3px; }
QToolButton:hover { background: {hover}; border-color: {border}; }
QToolButton#Disclosure { font-family: "{display}"; font-size: 11pt; color: {heading}; padding: 4px 2px; }
QToolButton#Disclosure:hover { background: transparent; border-color: transparent; color: {goldBright}; }

/* ---------- inputs */
QLineEdit, QPlainTextEdit, QTextEdit, QComboBox, QAbstractSpinBox {
    background: {input}; border: 1px solid {border}; border-radius: 2px; padding: 4px 6px;
    selection-background-color: {crimson}; selection-color: {accentText}; }
QLineEdit:focus, QPlainTextEdit:focus, QTextEdit:focus, QComboBox:focus, QComboBox:on { border: 1px solid {goldBright}; }
QLineEdit:disabled, QComboBox:disabled { color: {muted}; background: {inputDisabled}; border-color: {grid}; }
QComboBox { padding-right: 22px; }
QComboBox::drop-down { border: none; width: 20px; subcontrol-origin: padding; subcontrol-position: center right; }
QComboBox::down-arrow { image: url(:/icons/chevron-down.svg); width: 11px; height: 11px; }
QComboBox QAbstractItemView { background: {panel}; border: 1px solid {borderStrong}; outline: none;
    selection-background-color: {crimson}; selection-color: {accentText}; }
QCheckBox { spacing: 7px; }
QCheckBox::indicator { width: 14px; height: 14px; border: 1px solid {borderStrong}; border-radius: 2px; background: {input}; }
QCheckBox::indicator:hover { border-color: {goldBright}; }
QCheckBox::indicator:checked { background: {crimson}; border-color: {gold}; image: url(:/icons/check.svg); }
QCheckBox::indicator:disabled { background: {inputDisabled}; border-color: {grid}; }

/* ---------- tables and lists */
QTableView, QTreeView, QListView, QTextBrowser { background: {panel}; border: 1px solid {border}; border-radius: 2px;
    alternate-background-color: {rowAlt}; gridline-color: {grid};
    selection-background-color: {crimson}; selection-color: {accentText}; outline: none; }
QTableView::item, QTreeView::item { padding: 2px 4px; }
QTableView::item:hover, QTreeView::item:hover { background: {hover}; }
QTableView::item:selected, QTreeView::item:selected, QListView::item:selected { background: {crimson}; color: {accentText}; }
QHeaderView { background: transparent; }
QHeaderView::section { background: {headerBg}; color: {heading}; font-family: "{display}"; font-size: 10.5pt; padding: 5px 6px;
    border: none; border-bottom: 1px solid {borderStrong}; border-right: 1px solid {grid}; }
QHeaderView::down-arrow, QHeaderView::up-arrow { width: 9px; height: 9px; }
QTableCornerButton::section { background: {headerBg}; border: none; }

/* ---------- tabs (entity types): like the site's segmented control */
QTabBar { qproperty-drawBase: 0; }
QTabBar::tab { font-family: "{display}"; font-size: 11pt; padding: 5px 13px; margin: 0 3px 4px 0; border: 1px solid {border}; border-radius: 2px; background: {panel}; }
QTabBar::tab:hover { border-color: {goldBright}; background: {hover}; }
QTabBar::tab:selected { color: {accentText}; border: 1px solid {gold};
    background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 {crimsonLight}, stop:0.5 {crimson}, stop:1 {crimsonDark}); }
QTabWidget::pane { border: 1px solid {border}; background: {panel}; border-radius: 2px; top: -1px; }

/* ---------- bars and menus */
QMenuBar { background: {carved}; border-bottom: 1px solid {border}; }
QMenuBar::item { padding: 4px 10px; background: transparent; }
QMenuBar::item:selected { background: {hover}; }
QMenu { background: {panel}; border: 1px solid {borderStrong}; padding: 4px; }
QMenu::item { padding: 5px 22px 5px 14px; border-radius: 2px; }
QMenu::item:selected { background: {crimson}; color: {accentText}; }
QMenu::separator { height: 1px; background: {border}; margin: 4px 6px; }
QStatusBar { background: {carved}; border-top: 1px solid {border}; color: {muted}; }
QStatusBar::item { border: none; }
QDialog { background: {realm}; }
QDialogButtonBox QPushButton { min-width: 70px; }

/* ---------- scroll bars and progress */
QScrollBar:vertical { background: transparent; width: 11px; margin: 0; }
QScrollBar:horizontal { background: transparent; height: 11px; margin: 0; }
QScrollBar::handle:vertical { background: {scroll}; border-radius: 3px; min-height: 28px; margin: 2px; }
QScrollBar::handle:horizontal { background: {scroll}; border-radius: 3px; min-width: 28px; margin: 2px; }
QScrollBar::handle:hover { background: {scrollHover}; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
QScrollBar::add-page, QScrollBar::sub-page { background: none; }
QProgressBar { border: 1px solid {border}; border-radius: 2px; background: {input}; text-align: center; min-height: 16px; }
QProgressBar::chunk { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 {goldBright}, stop:1 {gold}); }
)QSS";

} // namespace

QColor tooltip::quality(int q) {
    static const char *c[] = {"#9d9d9d", "#ffffff", "#1eff00", "#0070dd", "#a335ee", "#ff8000", "#e6cc80", "#00ccff"};
    return {q >= 0 && q < 8 ? c[q] : c[1]};
}

Notifier &Notifier::instance() {
    static Notifier n;
    return n;
}

void loadFonts() {
    for (const char *f : {"AlegreyaSans-Regular", "AlegreyaSans-Medium", "AlegreyaSans-Bold", "AlegreyaSans-Italic",
                          "Marcellus-Regular", "Metamorphous-Regular"})
        QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/%1.ttf").arg(f));
}

QString bodyFamily() { return QStringLiteral("Alegreya Sans"); }
QString displayFamily() { return QStringLiteral("Marcellus"); }
QString titleFamily() { return QStringLiteral("Metamorphous"); }

static bool systemIsDark() {
    const Qt::ColorScheme s = QGuiApplication::styleHints()->colorScheme();
    if (s != Qt::ColorScheme::Unknown)
        return s == Qt::ColorScheme::Dark;
    return QApplication::style()->standardPalette().color(QPalette::Window).lightness() < 128;
}

void applyTheme(const QString &setting) {
    s_setting = setting;
    if (QStyle *st = QStyleFactory::create("Fusion")) // the stylesheet needs a predictable base style
        QApplication::setStyle(st);
    const bool dark = setting == "dark" || (setting != "light" && systemIsDark());
    s_theme = dark ? darkTheme() : lightTheme();
    const Theme &t = s_theme;

    QList<QColor> q;
    for (const auto &c : t.qualities)
        q << c;
    game::setQualityPalette(q);

    QPalette p;
    p.setBrush(QPalette::Window, QBrush(realmTexture(t)));
    p.setColor(QPalette::WindowText, t.text);
    p.setColor(QPalette::Base, t.panel);
    p.setColor(QPalette::AlternateBase, t.rowAlt);
    p.setColor(QPalette::Text, t.text);
    p.setColor(QPalette::Button, t.panel);
    p.setColor(QPalette::ButtonText, t.text);
    p.setColor(QPalette::BrightText, t.accentText);
    p.setColor(QPalette::Highlight, t.crimson);
    p.setColor(QPalette::HighlightedText, t.accentText);
    p.setColor(QPalette::ToolTipBase, tooltip::background);
    p.setColor(QPalette::ToolTipText, tooltip::white);
    p.setColor(QPalette::PlaceholderText, t.muted);
    p.setColor(QPalette::Link, t.link);
    p.setColor(QPalette::LinkVisited, t.link);
    p.setColor(QPalette::Mid, t.border);
    p.setColor(QPalette::Dark, t.borderStrong);
    p.setColor(QPalette::Light, t.input);
    p.setColor(QPalette::Accent, t.crimson);
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        p.setColor(QPalette::Disabled, role, t.muted);
    QApplication::setPalette(p);

    QFont f(bodyFamily());
    f.setPointSizeF(11.5); // Alegreya Sans runs small; the site scales it to 106%
    f.setStyleStrategy(QFont::PreferAntialias);
    QApplication::setFont(f);

    qApp->setStyleSheet(css(QString::fromUtf8(kStyleSheet), t));

    if (!s_hooked) {
        s_hooked = true;
        QObject::connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, qApp, [] {
            if (s_setting == "system")
                applyTheme(s_setting);
        });
    }
    emit Notifier::instance().changed();
}

const Theme &theme() { return s_theme; }
bool isDark() { return s_theme.dark; }

QColor qualityColor(int q) { return q >= 0 && q < 8 ? s_theme.qualities[q] : QColor(); }
QColor accent() { return s_theme.gold; }
QColor mutedText() { return s_theme.muted; }

QString moneyHtml(qint64 copper, bool onTooltip) {
    const QColor gold = onTooltip ? QColor("#ffd100") : s_theme.coinGold;
    const QColor silver = onTooltip ? QColor("#c7c7cf") : s_theme.coinSilver;
    const QColor copperC = onTooltip ? QColor("#e08a4f") : s_theme.coinCopper;
    const bool neg = copper < 0;
    copper = std::llabs(copper);
    const qint64 g = copper / 10000;
    const qint64 s = (copper / 100) % 100;
    const qint64 c = copper % 100;
    auto coin = [](qint64 n, const QColor &col) {
        return QStringLiteral("<span style='color:%1'>%2&nbsp;<span style='font-size:8pt'>●</span></span>")
            .arg(col.name())
            .arg(n);
    };
    QStringList parts;
    if (g)
        parts << coin(g, gold);
    if (s)
        parts << coin(s, silver);
    if (c || parts.isEmpty())
        parts << coin(c, copperC);
    return (neg ? QStringLiteral("-") : QString()) + parts.join("&nbsp; ");
}

QPixmap ornament(int width, qreal dpr) {
    const int h = 14;
    QPixmap pm(QSize(width, h) * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    const Theme &t = s_theme;
    const qreal cy = h / 2.0;
    const qreal cx = width / 2.0;
    QColor clear = t.gold;
    clear.setAlpha(0);
    QLinearGradient left(0, 0, cx - 22, 0);
    left.setColorAt(0, clear);
    left.setColorAt(1, t.gold);
    p.fillRect(QRectF(0, cy - 0.5, cx - 22, 1), left);
    QLinearGradient right(cx + 22, 0, width, 0);
    right.setColorAt(0, t.gold);
    right.setColorAt(1, clear);
    p.fillRect(QRectF(cx + 22, cy - 0.5, width - cx - 22, 1), right);
    auto diamond = [&](qreal x, qreal r, const QColor &fill, const QColor &stroke) {
        QPainterPath d;
        d.moveTo(x, cy - r);
        d.lineTo(x + r, cy);
        d.lineTo(x, cy + r);
        d.lineTo(x - r, cy);
        d.closeSubpath();
        p.setPen(stroke.isValid() ? QPen(stroke, 1) : Qt::NoPen);
        p.setBrush(fill);
        p.drawPath(d);
    };
    diamond(cx - 13, 3.2, t.gold, {});
    diamond(cx, 5.5, t.crimson, t.goldBright);
    diamond(cx + 13, 3.2, t.gold, {});
    return pm;
}

QPixmap gem(int size, qreal dpr) {
    QPixmap pm(QSize(size, size) * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    const qreal c = size / 2.0;
    const qreal r = size / 2.0 - 1;
    QPainterPath d;
    d.moveTo(c, c - r);
    d.lineTo(c + r, c);
    d.lineTo(c, c + r);
    d.lineTo(c - r, c);
    d.closeSubpath();
    p.setPen(QPen(s_theme.goldBright, 1));
    p.setBrush(s_theme.crimson);
    p.drawPath(d);
    return pm;
}

QString detailCss() {
    const Theme &t = s_theme;
    return QStringLiteral(R"(
        body { color: %1; font-family: '%9'; font-size: 11.5pt; }
        h1 { font-family: '%10'; font-size: 21pt; font-weight: normal; color: %6; margin: 0 0 2px 0; }
        h2 { font-family: '%10'; font-size: 14pt; font-weight: normal; color: %6; margin: 20px 0 6px 0; }
        a { color: %5; text-decoration: none; }
        .muted { color: %2; }
        .sub { color: %2; font-size: 10.5pt; }
        .gem { color: %7; font-size: 10pt; }
        table.grid { border-collapse: collapse; margin-top: 2px; }
        table.grid th { background-color: %4; color: %6; font-family: '%10'; font-weight: normal; text-align: left; padding: 5px 10px; border-bottom: 1px solid %8; }
        table.grid td { padding: 4px 10px; border-bottom: 1px solid %3; }
        table.facts td { padding: 2px 14px 2px 0; }
        td.num { text-align: right; }
        .good { color: %11; }
        .warn { color: %12; }
    )")
        .arg(t.text.name(), t.muted.name(), t.grid.name(), t.headerBg.name(), t.link.name(), t.heading.name(),
             t.crimson.name(), t.borderStrong.name(), bodyFamily())
        .arg(displayFamily(), t.dark ? QStringLiteral("#1eff00") : QStringLiteral("#17700f"),
             t.dark ? QStringLiteral("#ff9a3c") : QStringLiteral("#a84b00"));
}

QIcon appIcon() { return QIcon(":/icons/worldcodex.svg"); }

QIcon icon(const QString &name) {
    // the gold glyphs of the app, not the desktop theme's icons: they fit both themes
    return QIcon(QStringLiteral(":/icons/%1.svg").arg(name));
}

} // namespace wcx::style
