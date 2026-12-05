#pragma once

#include <QColor>
#include <QFont>
#include <QIcon>
#include <QObject>
#include <QPixmap>
#include <QString>

namespace wcx::style {

// The website's look (resources/css/app.css of the WorldCodex site): parchment & ink in light,
// carved stone & gold in dark, gold-trimmed panels, crimson accents, WoW item tooltips.
struct Theme {
    bool dark = false;
    QColor realm;        // window background (with noise)
    QColor carved;       // sidebar, bars
    QColor panel;        // gold-trimmed windows: tables, detail page, group boxes
    QColor input;        // form controls
    QColor text;
    QColor muted;
    QColor heading;      // engraved gold headings
    QColor border;       // soft gold border
    QColor borderStrong; // gold-700
    QColor gold;         // gold-600 / gold-500
    QColor goldBright;   // gold-500 / gold-400
    QColor crimson;      // accent
    QColor accentText;   // text on crimson
    QColor link;
    QColor hover;
    QColor headerBg;     // table header band
    QColor rowAlt;
    QColor grid;
    QColor qualities[8];
    QColor coinGold, coinSilver, coinCopper;
};

// The WoW item tooltip: near-black in both themes, with the game's quality colors.
namespace tooltip {
inline const QColor background{"#0d0d16"};
inline const QColor border{"#5d5d66"};
inline const QColor white{"#ffffff"};
inline const QColor yellow{"#ffd100"};
inline const QColor green{"#1eff00"};
inline const QColor grey{"#9d9d9d"};
QColor quality(int q);
} // namespace tooltip

void loadFonts();
// "system", "light" or "dark"; "system" follows the OS while the app runs.
void applyTheme(const QString &setting);
const Theme &theme();
bool isDark();

QString bodyFamily();    // Alegreya Sans
QString displayFamily(); // Marcellus
QString titleFamily();   // Metamorphous

QColor qualityColor(int quality); // readable on the current theme's panels
QColor accent();
QColor mutedText();
QString detailCss();
QString moneyHtml(qint64 copper, bool onTooltip = false); // "37 ● 69 ●" with coin colors
QPixmap ornament(int width, qreal dpr); // gold rule with diamonds, as under the site's page headers
QPixmap gem(int size, qreal dpr);       // the crimson diamond before section headings

QIcon appIcon();
QIcon icon(const QString &name);

// Emits changed() after the theme was applied (also when the OS switches light/dark).
class Notifier : public QObject {
    Q_OBJECT
public:
    static Notifier &instance();
signals:
    void changed();
};

} // namespace wcx::style
