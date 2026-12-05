#include "SpawnMap.h"

#include <QHash>
#include <QJsonObject>
#include <QPainter>
#include <QPainterPath>
#include <QRandomGenerator>
#include <algorithm>
#include <cmath>
#include <tuple>

namespace wcx {

QImage renderSpawnMap(const QList<SpawnPoint> &points, const QSize &size, bool /*unused*/, qreal dpr) {
    // a quest scroll: parchment in both themes, like the site's .parchment, with gold corner brackets
    QImage img(size * dpr, QImage::Format_ARGB32_Premultiplied);
    img.setDevicePixelRatio(dpr);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);

    const QRectF r(2.5, 2.5, size.width() - 5.0, size.height() - 5.0);
    p.fillRect(r, QColor("#efe0b9"));
    // grain
    QRandomGenerator rng(7);
    for (int i = 0; i < size.width() * size.height() / 6; ++i) {
        p.setPen(QColor(89, 61, 26, rng.bounded(10, 40)));
        p.drawPoint(QPointF(r.left() + rng.bounded(r.width()), r.top() + rng.bounded(r.height())));
    }
    // vignette
    QRadialGradient v(r.center(), std::max(r.width(), r.height()) * 0.7);
    v.setColorAt(0.55, Qt::transparent);
    v.setColorAt(1.0, QColor(125, 90, 28, 90));
    p.fillRect(r, v);

    // grid every 10%
    p.setPen(QPen(QColor(125, 90, 28, 45), 1));
    for (int i = 1; i < 10; ++i) {
        const qreal gx = r.left() + r.width() * i / 10.0;
        const qreal gy = r.top() + r.height() * i / 10.0;
        p.drawLine(QPointF(gx, r.top()), QPointF(gx, r.bottom()));
        p.drawLine(QPointF(r.left(), gy), QPointF(r.right(), gy));
    }

    int maxCount = 1;
    for (const auto &pt : points)
        maxCount = std::max(maxCount, pt.count);
    const QColor ink("#a3231a"); // crimson-500
    for (const auto &pt : points) {
        const qreal w = std::sqrt(static_cast<qreal>(pt.count) / maxCount);
        const qreal radius = 3.0 + 6.0 * w;
        const QPointF c(r.left() + r.width() * (pt.x + 0.5) / 100.0, r.top() + r.height() * (pt.y + 0.5) / 100.0);
        QRadialGradient g(c, radius * 1.8);
        QColor inner = ink;
        inner.setAlphaF(0.30 + 0.45 * w);
        QColor outer = ink;
        outer.setAlphaF(0);
        g.setColorAt(0, inner);
        g.setColorAt(1, outer);
        p.setPen(Qt::NoPen);
        p.setBrush(g);
        p.drawEllipse(c, radius * 1.8, radius * 1.8);
        p.setBrush(QColor("#5c110d"));
        p.drawEllipse(c, 2.0, 2.0);
    }

    // border and gold corner brackets
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor("#7d5a1c"), 1));
    p.drawRect(r);
    p.setPen(QPen(QColor("#ad7f22"), 2, Qt::SolidLine, Qt::FlatCap));
    const qreal k = 14;
    const qreal x0 = 1;
    const qreal y0 = 1;
    const qreal x1 = size.width() - 1;
    const qreal y1 = size.height() - 1;
    for (auto [x, y, dx, dy] : {std::tuple{x0, y0, 1.0, 1.0}, std::tuple{x1, y0, -1.0, 1.0},
                                std::tuple{x0, y1, 1.0, -1.0}, std::tuple{x1, y1, -1.0, -1.0}}) {
        p.drawLine(QPointF(x, y), QPointF(x + dx * k, y));
        p.drawLine(QPointF(x, y), QPointF(x, y + dy * k));
    }
    return img;
}

QList<QPair<int, QList<SpawnPoint>>> groupSpawns(const QJsonArray &spawns) {
    QHash<int, QList<SpawnPoint>> byMap;
    QHash<int, int> totals;
    for (const auto &v : spawns) {
        const QJsonObject o = v.toObject();
        const int map = o.value("map_id").toInt();
        SpawnPoint pt{o.value("x").toInt(), o.value("y").toInt(), std::max(1, o.value("count").toInt(1))};
        byMap[map].append(pt);
        totals[map] += pt.count;
    }
    QList<QPair<int, QList<SpawnPoint>>> out;
    for (auto it = byMap.begin(); it != byMap.end(); ++it)
        out.append({it.key(), it.value()});
    std::sort(out.begin(), out.end(), [&](const auto &a, const auto &b) { return totals[a.first] > totals[b.first]; });
    return out;
}

} // namespace wcx
