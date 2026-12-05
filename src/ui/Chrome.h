#pragma once

#include <QWidget>

class QHBoxLayout;
class QLabel;

namespace wcx {

// A gold rule with a crimson diamond in its middle (the site's <x-ornament>).
class Ornament : public QWidget {
    Q_OBJECT
public:
    explicit Ornament(QWidget *parent = nullptr);
    QSize sizeHint() const override { return {200, 14}; }

protected:
    void paintEvent(QPaintEvent * /*event*/) override;
};

// The logo in a beveled, gold-framed slot (the site's .item-slot).
class BrandMark : public QWidget {
    Q_OBJECT
public:
    explicit BrandMark(int size, QWidget *parent = nullptr);
    QSize sizeHint() const override { return {m_size, m_size}; }

protected:
    void paintEvent(QPaintEvent * /*event*/) override;

private:
    int m_size;
};

// Title, subtitle and an ornament below (the site's <x-page-header>).
class PageHeader : public QWidget {
    Q_OBJECT
public:
    PageHeader(const QString &title, const QString &subtitle, QWidget *parent = nullptr);
    void addAction(QWidget *w); // placed at the right of the title
private:
    // cppcheck-suppress unsafeClassCanLeak ; owned by the widget's layout, as all Qt child objects
    QHBoxLayout *m_actions;
};

} // namespace wcx
