#pragma once

#include <QImage>
#include <QJsonArray>
#include <QList>

namespace wcx {

struct SpawnPoint {
    int x = 0, y = 0; // percent, 0..99
    int count = 1;
};

// Draws recorded positions on one map as a heat-dot chart (no game map art is shipped).
// x/y are map percentages, like the in-game coordinates.
QImage renderSpawnMap(const QList<SpawnPoint> &points, const QSize &size, bool dark, qreal dpr = 1.0);

// Groups an API spawn list ({map_id, x, y, count}) by map; maps with most records first.
QList<QPair<int, QList<SpawnPoint>>> groupSpawns(const QJsonArray &spawns);

} // namespace wcx
