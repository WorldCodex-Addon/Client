#pragma once

#include "LuaValue.h"

#include <QByteArray>
#include <QHash>
#include <QString>
#include <optional>
#include <string>

namespace wcx {

// Share strings ("WCX1:Z:<base64 of raw DEFLATE>" / "WCX1:R:<base64>") as the addon's Codec.lua and
// tools/merge.py write and read them. The payload is the addon's safe serializer:
//   n<number>;  s<len>:<bytes>  T  F  { key value key value ... }

// Builds the compact snapshot the addon shares from the WorldCodexDB table of a SavedVariables
// file. Port of merge.py's snapshot_from_saved (a full upload, v = 1).
// With `since`, a delta (v = 2, base = since; interface.md §3.6, Store.Snapshot opts.since): only the
// records changed after that revision (rv > since, records without rv count as changed) and their price
// days from the day `since` was sealed on (at most 14). Only meaningful on top of the upload with that rev.
LuaValue snapshotFromSaved(const LuaValue &db, std::optional<qint64> since = std::nullopt);

// The revision a later delta of this file can build on once it is uploaded: meta.rev when the addon tracks
// record changes (meta.rvInit) and the revision is sealed (meta.sealed, set at logout); else none.
std::optional<qint64> deltaBaseOf(const LuaValue &db);

// What the server already holds of an installation: the upload a delta can build on.
struct DeltaBase {
    QString uid;
    qint64 rev = 0;
};

std::string serialize(const LuaValue &value);
// Throws std::runtime_error on malformed input.
LuaValue deserialize(std::string_view data);

QString encodeShareString(const LuaValue &snapshot, bool compress = true);
// Throws std::runtime_error when the text is no valid share string.
LuaValue decodeShareString(const QString &input);

// What a snapshot holds, for the UI.
struct SnapshotInfo {
    QString uid;
    qint64 rev = 0;
    std::optional<qint64> base; // delta strings only
    QString locale, realm, faction;
    int sources = 0, vendors = 0, recipes = 0, trainers = 0, spells = 0, npcs = 0, items = 0, prices = 0;
};
SnapshotInfo describeSnapshot(const LuaValue &snapshot);

// One SavedVariables file turned into an upload.
struct PreparedUpload {
    QString shareString;
    SnapshotInfo info;
    QHash<int, QString> mapNames; // the addon's `maps` table: names of the map ids it recorded
    std::optional<qint64> nextBase; // deltaBaseOf() of the file: a base for the next delta once uploaded
};

// Reads WorldCodex.lua and builds its share string. Throws std::runtime_error with a readable message.
// With a base of the same installation that is older than the file's revision, and an addon that
// tracks record changes, the string is a delta on top of it; otherwise a full upload.
PreparedUpload prepareUploadFromFile(const QString &path, const std::optional<DeltaBase> &base = std::nullopt);
PreparedUpload prepareUploadFromText(std::string_view savedVariablesText,
                                     const std::optional<DeltaBase> &base = std::nullopt);

} // namespace wcx
