# WorldCodex API v1

The WorldCodex website exposes the merged community dataset (mobs, quests, professions, containers,
items, vendors, NPCs, trainers, recipes, spells) through a public, read-only JSON API. The only write is submitting a share
string from the addon's `/worldcodex export`, which is stored as an upload and merged into the dataset.

- **Base URL:** `https://<worldcodex-host>/api/v1`
- **Format:** JSON (UTF-8) in both directions
- **Account:** not needed. Every read and anonymous uploads work without one. An optional token links
  uploads to a website account (see [Uploads with a token](#uploads-with-a-token)).

## Conventions

### Request headers

| Header | Value | Notes |
|---|---|---|
| `Accept` | `application/json` | Always send it, so errors come back as JSON |
| `Content-Type` | `application/json` | For `POST /uploads` |
| `Authorization` | `Bearer <token>` | Optional, uploads only |

### Units and identifiers

| Thing | Meaning |
|---|---|
| Money (`price`, `sell_price`, `cost`, `money`, `coin_*`, market prices) | Copper. 1 gold = 100 silver = 10,000 copper |
| `map_id` | The game's map id (e.g. `1429` = Elwynn Forest). **Negative** values are instance ids without a map: `-389` = instance 389 |
| `x`, `y` (spawns) | Position on the map in percent, 0–99, on a 1% grid |
| `count` (spawns, zones) | How often the thing was recorded there; use it to weight or rank positions |
| Locale keys (`names`, `ranks`, `descriptions`, `effects`, `texts`, `requirements`) | WoW client locales: `enUS`, `enGB`, `deDE`, `frFR`, … |
| Id maps (`{ "<itemId>": count }` and the like) | Always JSON objects with the ids as string keys, also when an id is `0` or negative |
| `name` | English name when anyone uploaded one, otherwise the most common name |
| `null` | Unknown / not uploaded yet. Clients must handle `null` on every field that is not an id |

**Ids:** quests, items, vendors, trainers and spells use the **game's id** in the URL. Mobs,
professions, containers, NPCs and recipes use an **internal database id**. Their game identity is the `key` field, and you can find
them by key with `?search=<key>` (see each endpoint).

### Pagination

Every list endpoint is paginated:

| Query parameter | Default | Notes |
|---|---|---|
| `page` | `1` | |
| `per_page` | `50` | Clamped to 1–100 |

Response shape:

```json
{
  "data": [ ... ],
  "links": { "first": "…?page=1", "last": "…?page=7", "prev": null, "next": "…?page=2" },
  "meta": { "current_page": 1, "from": 1, "last_page": 7, "path": "…", "per_page": 50, "to": 50, "total": 312, "links": [ … ] }
}
```

Follow `links.next` until it is `null`. Filters are kept in the links. `meta.links` is meant for HTML
pagination; ignore it.

Single records come wrapped in `data` as well: `{ "data": { … } }`.

### Rate limits

| What | Limit | Counted per |
|---|---|---|
| All `GET` endpoints together | 60 requests / minute | IP address |
| `POST /uploads` | 20 / hour (server setting) | Account when a token is sent, otherwise IP address |

Responses carry `X-RateLimit-Limit` and `X-RateLimit-Remaining`. Above the limit the API answers
`429 Too Many Requests` with a `Retry-After` header (seconds). Wait that long before retrying.

### Errors

| Status | Meaning | Body |
|---|---|---|
| `401` | The upload sent a token that is invalid or revoked | `{"message": "Unauthenticated."}` |
| `403` | The token is not allowed to upload | `{"message": "…"}` |
| `404` | Unknown id or path | `{"message": "…"}`. Do not rely on the text |
| `405` | Method not allowed (every create/update/delete of dataset records) | `{"message": "…"}` |
| `409` | Upload conflict (see [Upload outcomes](#upload-outcomes)) | Upload result |
| `422` | Invalid input | Validation errors, or an upload result (see below) |
| `429` | Rate limit hit | `{"message": "Too Many Attempts."}` |
| `5xx` | Server error | Retry later |

Validation errors look like this:

```json
{
  "message": "This is not a WorldCodex share string.",
  "errors": { "share_string": ["This is not a WorldCodex share string."] }
}
```

---

## Endpoints

| Method | Path | Returns |
|---|---|---|
| GET | `/mobs` | Mobs |
| GET | `/mobs/{id}` | One mob with its drops, spawns, zones and localized names |
| GET | `/quests` | Quests |
| GET | `/quests/{questId}` | One quest with its rewards, quest log facts, texts, objective kills, spawns, zones and localized names |
| GET | `/professions` | Loot from professions and skills: herbs, ore, skinning, fishing, pickpocketing, … |
| GET | `/professions/{id}` | One profession source with its drops, spawns, zones and localized names |
| GET | `/containers` | Chests, container items (lockboxes, clams) and sources of unknown kind |
| GET | `/containers/{id}` | One container with its drops, spawns, zones and localized names |
| GET | `/items` | Items |
| GET | `/items/{itemId}` | One item with its set, drops, vendors, recipes and auction prices |
| GET | `/vendors` | Vendors |
| GET | `/vendors/{npcId}` | One vendor with what it sells and where it stands |
| GET | `/npcs` | NPCs and quest objects |
| GET | `/npcs/{id}` | One NPC with spawns, localized names and the quest objectives killing it advanced |
| GET | `/trainers` | Trainers |
| GET | `/trainers/{npcId}` | One trainer with what it teaches and where it stands |
| GET | `/recipes` | Recipes with reagents |
| GET | `/recipes/{id}` | One recipe |
| GET | `/spells` | Spells |
| GET | `/spells/{spellId}` | One spell |
| POST | `/uploads` | Submit a share string |

### Loot sources: mobs, quests, professions and containers

Everything that drops items is one of four kinds of loot source. They share these fields:

| Field | Type | Meaning |
|---|---|---|
| `id` | int | Use in the URL. The quest id for quests, an internal id otherwise |
| `key` | string | Game identity, see each kind below |
| `name` | string\|null | |
| `names` | object\|null | `{ locale: name }` |
| `samples` | int | Sample size: corpses looted (mobs), turn-ins (quests) or attempts (everything else) |
| `money` | int | Coin in copper, summed over all samples (average = `money / samples`) |
| `drops_count` | int | Lists only |
| `drops` | Drop[] | Show only, ordered by drop rate. Each drop has its `item` (or `null` when the item has no facts). For quests these are the rewards |
| `spawns` | Spawn[] | Show only |
| `zones` | Zone[] | Show only. Places recorded without a position (`{map_id, is_instance, count}`) |
| `localized_names` | `{locale, name}[]` | Show only. Names that differ from `name` in other client languages |
| `reputation_changes` | ReputationChange[] | Show only, by faction id. How killing or turning in the source changes the standing with factions |

**ReputationChange:** `{ "faction_id": 72, "changes": 20, "total": -100 }`. `changes` kills or turn-ins
changed the standing, by `total` together (negative = loss); the average per kill is `total / changes`.
`faction_id` is the game's faction id.

Mobs, professions and containers also have the coin statistics:

| Field | Type | Meaning |
|---|---|---|
| `coin_drops`, `coin_attempts` | int\|null | How often coin dropped, out of how many attempts |
| `coin_min`, `coin_max` | int\|null | Smallest and largest coin drop |

Every list is sorted by `samples` (most data first) and accepts `search`.

#### Mobs

`GET /mobs`, `GET /mobs/{id}`

| Parameter | Meaning |
|---|---|
| `search` | Part of the name, or the exact `key` (e.g. `1234`) |

| Field | Type | Meaning |
|---|---|---|
| `key` | string | The npc id (`1234`), or `name:<name>` for mobs without one |
| `level_min`, `level_max` | int\|null | Level range |
| `classification` | string\|null | `elite rare rareelite worldboss` |

#### Quests

`GET /quests`, `GET /quests/{questId}`

| Parameter | Meaning |
|---|---|
| `search` | Part of the name, or the exact quest id |
| `repeats` | `daily`, `weekly` or `scheduled` |
| `turned_in` | `1`: only quests somebody turned in. `0`: only quests known just from quest logs |

A quest comes from two kinds of data: its **turn-ins** (rewards, coin) and the players' **quest logs**
(texts, objectives and the facts the log shows). Quests that are in quest logs but nobody turned in yet
are listed too, with `samples` = 0 and no `drops`. Where both tell the same fact (name, level, repeats,
giver, turn-in, start item, required items), the turn-ins win.

| Field | Type | Meaning |
|---|---|---|
| `key` | string | `quest:<questId>` |
| `level_min`, `level_max` | int\|null | The quest level |
| `repeats` | string\|null | `daily`, `weekly` or `scheduled` |
| `giver`, `turn_in` | string\|null | npc key (`"240"`) or game object (`"go:99"`) |
| `start_item_id` | int\|null | The item that starts the quest |
| `required_items` | object\|null | `{ "<itemId>": count }` |
| `difficulty_level` | int\|null | Level the difficulty color is based on |
| `group_size` | int\|null | Suggested group size |
| `tag_id`, `tag` | int\|null, string\|null | Quest tag (`Enum.QuestTag`) and its English label: `Group`, `PvP`, `Raid`, `Dungeon`, `Legendary`, `Heroic`, `Raid (10)`, `Raid (25)`; `tag` is `null` for ids without a label |
| `is_elite` | bool | Elite quest |
| `quest_type_id` | int\|null | The client's quest type |
| `time_limit` | int\|null | Seconds |
| `required_money` | int\|null | Copper the quest asks for |
| `reward_money` | int\|null | Reward copper as the quest log shows it (can depend on the player's level). `money` is what turn-ins actually paid |
| `xp`, `xp_level` | int\|null | XP reward, and the player level it was seen at (the reward shrinks at higher levels) |
| `listed_rewards` | object\|null | `{ "<itemId>": count }` as the quest log lists them |
| `listed_choices` | object\|null | `{ "<itemId>": count }` choice rewards as the quest log lists them |
| `reward_spells` | int[]\|null | Reward spell ids as the quest log lists them |
| `reward_currencies` | object\|null | `{ "<currencyId>": amount }` |
| `start_spots` | object\|null | `{ "<mapId>": { "<cell>": count } }` where players accepted the quest; `cell = x * 100 + y` in percent |
| `objectives` | object[]\|null | `[{ "t": type, "n": count }]` in the log's order; `t` is the client's objective type (`monster`, `item`, `object`, `event`, …) |
| `texts` | object\|null | `{ locale: { nm, hd, d, o, p, c, ob } }`: title, log header (usually the zone), description, objectives text, progress text, completion text, objective lines. `$N` is the player's name. Each key may be missing |
| `objective_kills` | ObjectiveKill[] | Show only. Which NPCs advanced the objectives when killed, ordered by objective, most kills first |

**ObjectiveKill:** `{ "quest_id": 55, "objective": 1, "npc_id": 1234, "kills": 12 }`. `objective` is
1-based (the position in `objectives`), `npc_id` the game's npc id.

Use `listed_rewards`/`listed_choices` for quests without `drops`; once a quest is turned in, `drops`
with their counts are the better source.

#### Professions

`GET /professions`, `GET /professions/{id}`

| Parameter | Meaning |
|---|---|
| `search` | Part of the name, or the exact `key` (e.g. `go:1617`) |
| `kind` | Only this kind |

| Field | Type | Meaning |
|---|---|---|
| `key` | string | `go:<objectId>` (herb, ore vein), `skin:<npcId>`, `herb:<npcId>`, `mine:<npcId>`, `salvage:<npcId>`, `pickpocket:<npcId>`, `fish:<mapId>`, `kind:<kind>` (pooled, e.g. `kind:disenchant`) |
| `kind` | string | `herb mine skin fish pickpocket lockpick disenchant mill prospect salvage` |

#### Containers

`GET /containers`, `GET /containers/{id}`

| Parameter | Meaning |
|---|---|
| `search` | Part of the name, or the exact `key` (e.g. `item:5523`) |
| `kind` | Only this kind |

| Field | Type | Meaning |
|---|---|---|
| `key` | string | `go:<objectId>` (chest), `item:<containerItemId>` (lockbox, clam), `kind:<kind>` |
| `kind` | string | `object`, `container`, or `other` for sources of unknown kind |

**Drop**

| Field | Type | Meaning |
|---|---|---|
| `source_type` | string | `mob`, `quest`, `profession` or `container` |
| `source_id`, `item_id` | int | `source_id` is the `id` of that mob, quest, … |
| `dropped` | int | Attempts the item dropped in |
| `quantity` | int | Total quantity dropped |
| `samples` | int | Sample size behind the rate: the source's `samples`, or the quest item's own count |
| `stack_sizes` | object\|null | `{ "<stackSize>": count }` |
| `is_choice` | bool | Quest choice reward |
| `is_quest_item` | bool | Quest item: counted only while a quest needed it (`samples = 0` → known to drop, no rate yet) |
| `drop_rate` | object | `{rate, low, high, samples}`. `rate = dropped / samples`; `low`/`high` = 95% Wilson interval, all 0–1 |
| `source` | Mob\|Quest\|Profession\|Container | On item pages only, see `source_type` |
| `item` | Item\|null | On loot source pages only |

Never show a bare percentage without `samples`. With few samples the interval is wide.

**Spawn:** `{ "map_id": 1429, "x": 41, "y": 61, "count": 4 }`

### Items

`GET /items`

| Parameter | Meaning |
|---|---|
| `search` | Part of the English name, or the exact item id |

Sorted by name. Each entry has the item fields below plus `drops_count` and `vendor_offers_count`.

`GET /items/{itemId}` also answers for item ids that only appear in drops, vendor offers or recipes.
Those have `has_facts: false` and `null` facts. Unknown ids return `404`.

| Field | Type | Meaning |
|---|---|---|
| `id` | int | Game item id |
| `has_facts` | bool | Whether item facts were uploaded |
| `name` | string\|null | English name when known |
| `names` | object\|null | `{ locale: name }` |
| `quality` | int\|null | 0 poor, 1 common, 2 uncommon, 3 rare, 4 epic, 5 legendary, … |
| `sell_price` | int\|null | Vendor sell price, copper |
| `item_level`, `required_level` | int\|null | |
| `class_id`, `subclass_id` | int\|null | Game item class / subclass |
| `equip_slot` | string\|null | e.g. `INVTYPE_TRINKET` |
| `icon` | string\|null | Icon file id |
| `stack_size` | int\|null | Max stack |
| `bind_type` | int\|null | Game bind type |
| `inventory_type` | int\|null | |
| `durability` | int\|null | |
| `item_set_id` | int\|null | |
| `max_equipped` | int\|null | Unique-equipped count |
| `use_spell_id` | int\|null | Spell cast on use |
| `stats` | object\|null | `{ statName: value }` read from tooltips |
| `damage_min`, `damage_max` | int\|null | Weapon damage |
| `weapon_speed` | int\|null | Weapon speed in **milliseconds** (1900 = 1.90) |
| `effects` | object\|null | `{ locale: [[trigger, text], …] }`, trigger = `use equip proc learn` |
| `requirements` | object\|null | `{ locale: [line, …] }`: the tooltip's requirement lines, e.g. `Requires Level 10` |
| `suffix_drops` | object\|null | `{ "<suffixId>": drops }`: how often each random suffix ("of the Bear") was looted. Suffix ids can be negative |
| `suffix_names` | object\|null | `{ locale: { "<suffixId>": name } }` |

Extra fields on `GET /items/{itemId}`:

| Field | Type | Meaning |
|---|---|---|
| `use_spell` | Spell\|null | |
| `item_set` | ItemSet\|null | The set the item belongs to |
| `drops` | Drop[] | Where it drops, each with its `source`, best lower interval bound first |
| `vendor_offers` | VendorItem[] | Who sells it, each with its `vendor`, cheapest first |
| `created_by` | Recipe[] | Recipes that create it, with `spell` and `reagents` |
| `reagent_uses` | RecipeReagent[] | Recipes that use it, each with its `recipe` |
| `market_prices` | MarketPrice[] | Newest auction scan per realm and faction |
| `price_history` | MarketPriceDay[] | Daily rollups of the last 30 days, newest first |

**ItemSet:** `{id, name, names, item_level, pieces, bonuses}`. `pieces` are the item ids of the known
pieces; `bonuses` is `[{ "p": piecesNeeded, "s": spellId, "tx": { locale: text } }]` in the tooltip's
order, each key may be missing.

**MarketPrice:** `{realm, faction, scanned_at (ISO 8601), min, median, mean, max, quantity}`. Prices in copper.
**MarketPriceDay:** `{realm, faction, day (YYYY-MM-DD), min, median, mean, max, quantity, scans}`.

### Vendors

`GET /vendors`: `search` = part of the name or the exact npc id. Each entry: `{id, name, items_count}`.

`GET /vendors/{npcId}`:

| Field | Type | Meaning |
|---|---|---|
| `id` | int | Npc id |
| `name` | string\|null | |
| `items` | VendorItem[] | What it sells, each with its `item` (or `null`) |
| `spawns` | Spawn[] | |
| `localized_names` | `{locale, name}[]` | |

**VendorItem**

| Field | Type | Meaning |
|---|---|---|
| `vendor_id`, `item_id` | int | |
| `price` | int | Copper (highest price seen; reputation discounts only lower it) |
| `stack_size` | int | Items per purchase |
| `is_limited` | bool | Limited stock |
| `costs` | object\|null | Item costs such as tokens: `{ "<itemId>": count }` |
| `seen_count` | int | Uploads that saw the offer |

### NPCs

`GET /npcs`: `search` = part of the name or the exact `key`.

`GET /npcs/{id}` adds `spawns`, `localized_names` and `objective_kills` (ObjectiveKill[], see
[Quests](#quests): the quest objectives killing this NPC advanced, by quest; always empty for game objects).

| Field | Type | Meaning |
|---|---|---|
| `id` | int | Internal id (use in the URL) |
| `key` | string | Npc id (`"240"`) or quest object (`"go:99"`) |
| `name` | string\|null | |
| `level_min`, `level_max` | int\|null | |
| `classification` | string\|null | `elite rare rareelite worldboss` |
| `reaction` | string\|null | `hostile neutral friendly` |
| `roles` | string[]\|null | `gossip vendor quest trainer taxi banker` |
| `creature_type_id` | int\|null | The client's creature type (beast, humanoid, …) |
| `creature_family_id` | int\|null | The client's creature family, for beasts |
| `abilities` | object\|null | `{ "<spellId>": casts }` spells seen cast by hostile creatures |
| `last_seen_at` | string\|null | Rare creatures: latest sighting of any upload, ISO 8601 |
| `rare_zones` | object\|null | Rare creatures: `{ "<mapId>": sightings }` |

### Trainers

`GET /trainers`

| Parameter | Meaning |
|---|---|
| `search` | Part of the name or the exact npc id |
| `kind` | `class profession pet general` |
| `profession` | Profession key, e.g. `tailoring`, `mining` |

Each entry has the trainer fields plus `services_count`. `GET /trainers/{npcId}` adds `services`
(in learning order: level, then skill) and `spawns`.

| Field | Type | Meaning |
|---|---|---|
| `id` | int | Npc id |
| `name` | string\|null | |
| `kind` | string | `class`, `profession`, `pet` or `general` (riding, weapons, portals, …) |
| `profession` | string\|null | Profession key |
| `player_class` | string\|null | `WARRIOR MAGE PALADIN …` |
| `costs_training_points` | bool | `true` for pet trainers: costs are training points, not copper |

**TrainerService**

| Field | Type | Meaning |
|---|---|---|
| `key` | string | Spell id, or `n:<name>` when the client gave no spell id |
| `spell_id` | int\|null | |
| `name` | string\|null | Name, only for `n:` keys: the English one when uploaded, else the most common |
| `names` | object\|null | `{locale: name}` in every uploaded language, only for `n:` keys |
| `label` | string | Display name, e.g. `Rend (Rank 1)` |
| `cost` | int\|null | Copper, or training points (see `costs_training_points`) |
| `required_level`, `required_skill` | int\|null | |
| `item_id` | int\|null | Item the recipe creates |
| `spell` | Spell\|null | |
| `item` | Item\|null | |

### Recipes

`GET /recipes`

| Parameter | Meaning |
|---|---|
| `search` | Part of the key or of the created item's name |
| `profession` | `alchemy blacksmithing enchanting engineering leatherworking tailoring cooking firstaid smelting jewelcrafting inscription poisons` |

Every entry, in lists too, includes `item`, `spell` and `reagents` (each reagent with its `item`).

| Field | Type | Meaning |
|---|---|---|
| `id` | int | Internal id (use in the URL) |
| `key` | string | Created item id, or `enchant:<spellId>` for recipes that create no item |
| `profession` | string | |
| `item_id` | int\|null | Created item; `null` for enchants |
| `enchant_spell_id` | int\|null | |
| `spell_id` | int\|null | The recipe's spell |
| `made_min`, `made_max` | int | Items created per craft |
| `reagents` | `{recipe_id, item_id, count, item}[]` | |

### Spells

`GET /spells`: `search` = part of the name or the exact spell id. `GET /spells/{spellId}`:

| Field | Type | Meaning |
|---|---|---|
| `id` | int | Spell id |
| `name` | string\|null | English name when known |
| `names` | object\|null | `{ locale: name }` |
| `rank`, `ranks` | string\|null, object\|null | English rank (e.g. `Rank 1`), and per locale |
| `description`, `descriptions` | string\|null, object\|null | English description, and per locale |
| `icon` | int\|null | Icon file id |

---

## Uploads

`POST /uploads`

```json
{ "share_string": "WCX1:R:e3MxOnZuMTtzM…" }
```

`share_string` is the text from the addon's `/worldcodex export` (`WCX1:R:…` or the compressed
`WCX1:Z:…`). Whitespace and line breaks inside it are ignored. Maximum length is a server setting
(5,000,000 characters by default).

Response:

```json
{
  "data": {
    "outcome": "created",
    "message": "Upload received. It will be merged into the dataset shortly.",
    "snapshot": {
      "uid": "abc123def4567890",
      "rev": 42,
      "base": null,
      "locale": "deDE",
      "realm": "Everlook",
      "faction": "Alliance",
      "taken_at": "2025-11-20T00:53:20+00:00",
      "counts": { "sources": 1, "vendors": 0, "recipes": 0, "trainers": 0, "spells": 0, "npcs": 0, "items": 0, "prices": 0 }
    }
  }
}
```

`snapshot` describes the uploaded string: the addon installation (`uid`), its revision, and for delta
strings the revision it builds on (`base`). `message` is a human-readable English text you can show to
the user.

### Upload outcomes

| Status | `outcome` | Meaning | Client action |
|---|---|---|---|
| 201 | `created` | First upload of this installation | Done |
| 200 | `replaced` | Newer full upload replaced the stored one | Done |
| 200 | `delta_stored` | Delta stored next to the upload it builds on | Done |
| 200 | `unchanged` | This revision was already uploaded | Nothing to do |
| 200 | `outdated` | Newer data from this installation is already stored; ignored | Nothing to do |
| 422 | `missing_base` | Delta string, but the upload it builds on is not stored | Ask the user for a **full** export (untick "only what is new") and upload that |
| 409 | `foreign_installation` | The installation belongs to an account and the request is not from that account | Ask the user to add their API token (see below) |
| 422 | (no `outcome`) | Not a valid share string; see `errors.share_string` | Show the message |

Accepted uploads are merged into the dataset by a background job. They show up in the read endpoints
after the next merge, not right away.

### Uploads with a token

Uploads work without an account. Users who have a WorldCodex account can create a token on the
website under **Settings → API tokens**. With `Authorization: Bearer <token>`:

- the upload belongs to their account, and
- they can update installations their account already uploaded. Anonymous uploads to such an
  installation get `409 foreign_installation`.

When a token is sent it must be valid: an invalid or revoked token gets `401` and is **not** stored as
an anonymous upload. A client should let the user enter the token optionally, store it securely (OS
credential store), and never ship a token in the source code or the binary.

---

## Examples

```sh
# Find a mob by its npc id, then load its drops
curl -H 'Accept: application/json' 'https://<host>/api/v1/mobs?search=1234'
curl -H 'Accept: application/json' 'https://<host>/api/v1/mobs/1'

# A quest and its rewards, by quest id
curl -H 'Accept: application/json' 'https://<host>/api/v1/quests/55'

# Quests in players' logs that nobody turned in yet
curl -H 'Accept: application/json' 'https://<host>/api/v1/quests?turned_in=0'

# Everything about an item
curl -H 'Accept: application/json' 'https://<host>/api/v1/items/2589'

# All tailoring trainers, 100 per page
curl -H 'Accept: application/json' 'https://<host>/api/v1/trainers?kind=profession&profession=tailoring&per_page=100'

# Upload anonymously
curl -X POST -H 'Accept: application/json' -H 'Content-Type: application/json' \
     --data '{"share_string":"WCX1:Z:…"}' 'https://<host>/api/v1/uploads'

# Upload as an account
curl -X POST -H 'Accept: application/json' -H 'Content-Type: application/json' \
     -H 'Authorization: Bearer 3|kJ…' \
     --data '{"share_string":"WCX1:Z:…"}' 'https://<host>/api/v1/uploads'
```

## Client checklist

- Send `Accept: application/json` on every request.
- Treat every non-id field as nullable, and ignore unknown fields: new fields may be added within v1
  without notice. Breaking changes get a new version (`/api/v2`).
- Respect `429` + `Retry-After`; cache responses where you can. The dataset changes only when new
  uploads are merged.
- Branch on the HTTP status and `outcome`, not on `message` texts.
- Money is copper, positions are percent, `weapon_speed` is milliseconds.
