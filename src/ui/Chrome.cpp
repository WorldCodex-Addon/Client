#include "Chrome.h"
#include "Style.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QVBoxLayout>

namespace wcx {

Ornament::Ornament(QWidget *parent) : QWidget(parent) {
    setFixedHeight(14);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(&style::Notifier::instance(), &style::Notifier::changed, this, qOverload<>(&QWidget::update));
}

void Ornament::paintEvent(QPaintEvent * /*event*/) {
    QPainter p(this);
    p.drawPixmap(0, 0, style::ornament(width(), devicePixelRatioF()));
}

BrandMark::BrandMark(int size, QWidget *parent) : QWidget(parent), m_size(size) { setFixedSize(size, size); }

void BrandMark::paintEvent(QPaintEvent * /*event*/) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = QRectF(rect()).adjusted(1.5, 1.5, -1.5, -1.5);
    QPainterPath frame;
    frame.addRoundedRect(r, 3, 3);
    // dark slot with a gold glow from above, a dark ring and a gold border
    p.fillPath(frame, QColor("#221910"));
    QRadialGradient glow(r.center().x(), r.top() + r.height() * 0.3, r.width() * 0.75);
    glow.setColorAt(0, QColor(173, 127, 34, 115));
    glow.setColorAt(1, Qt::transparent);
    p.fillPath(frame, glow);
    p.setPen(QPen(QColor("#0d0a07"), 2));
    p.drawRoundedRect(r.adjusted(-0.5, -0.5, 0.5, 0.5), 3, 3);
    p.setPen(QPen(QColor("#ad7f22"), 1));
    p.drawPath(frame);
    const int inset = qRound(m_size * 0.17);
    style::icon("logo").paint(&p, rect().adjusted(inset, inset, -inset, -inset));
}

PageHeader::PageHeader(const QString &title, const QString &subtitle, QWidget *parent) : QWidget(parent) {
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 6);
    v->setSpacing(4);
    auto *row = new QHBoxLayout;
    auto *texts = new QVBoxLayout;
    texts->setSpacing(0);
    auto *t = new QLabel(title, this);
    t->setObjectName("PageTitle");
    texts->addWidget(t);
    if (!subtitle.isEmpty()) {
        auto *s = new QLabel(subtitle, this);
        s->setObjectName("PageSubtitle");
        s->setWordWrap(true);
        texts->addWidget(s);
    }
    row->addLayout(texts, 1);
    m_actions = new QHBoxLayout;
    row->addLayout(m_actions);
    v->addLayout(row);
    v->addWidget(new Ornament(this));
}

void PageHeader::addAction(QWidget *w) { m_actions->addWidget(w, 0, Qt::AlignBottom); }

} // namespace wcx
