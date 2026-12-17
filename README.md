# WorldCodex App

Desktop companion for the World of Warcraft addon **WorldCodex** (Linux, Windows, macOS).

- **Automatic upload.** Finds the addon's SavedVariables (`WTF/Account/<account>/SavedVariables/WorldCodex.lua`),
  watches them, and uploads every new revision to the website when WoW writes the file (logout, `/reload`).
  You don't need `/worldcodex export` in game. Runs in the system tray.
- **Database browser.** Search items, mobs, quests, gathering and profession loot (herbs, ore, skinning, fishing,
  pickpocketing, …), containers and chests, NPCs, vendors, trainers, recipes and spells. Detail pages show drop rates with 95% intervals, who sells an item, what it is crafted from and
  used for, auction prices, stats, and where mobs and NPCs stand (spawn maps). All entries link to each other.
- **Dynamic search form.** Each type has its own filters. Items: quality, type, slot, item level, required level,
  weapon speed/damage, sell price, binding, effect text, and any number of **stat conditions** (e.g.
  Agility ≥ 5 *and* Stamina 5–10, or "any of").
- **Local catalog.** The API only filters by name/id, kind and profession. Download the catalog
  (Settings → Catalog) and every filter works, including offline. Downloads stay under the rate limit and
  resume where they stopped.
- **Optional account token.** Paste a token from the website (Settings → API tokens) to link uploads to your
  account. It is stored in the OS credential store (Keychain, Credential Manager, Secret Service/KWallet),
  never in a file.

## Look

The app uses the website's design: "parchment & ink" in light mode and "carved stone & gold" in dark mode
(Settings → Theme, or follow the system). It has gold-trimmed panels, crimson accents, item names in quality
colors, WoW-style item tooltips and parchment spawn maps. The theme lives in `src/ui/Style.cpp`.

Bundled fonts (SIL Open Font License 1.1, see `resources/fonts/OFL-*.txt`):
[Alegreya Sans](https://fonts.google.com/specimen/Alegreya+Sans) (text),
[Marcellus](https://fonts.google.com/specimen/Marcellus) (headings, buttons),
[Metamorphous](https://fonts.google.com/specimen/Metamorphous) (brand).

## Building

Requirements: CMake ≥ 3.21, a C++20 compiler (GCC 11+, Clang 14+, MSVC 2022, Xcode 15+),
**Qt ≥ 6.8** (Core, Gui, Widgets, Network, Sql, Concurrent; Svg recommended). zlib and QtKeychain are used from
the system when installed, otherwise CMake downloads and builds them.

### Linux

```sh
# Fedora
sudo dnf install cmake ninja-build gcc-c++ qt6-qtbase-devel qt6-qtsvg-devel zlib-ng-compat-devel qtkeychain-qt6-devel
# Debian/Ubuntu (Qt ≥ 6.8 needed: Ubuntu 25.04+, or Qt from the online installer)
sudo apt install cmake ninja-build g++ qt6-base-dev qt6-svg-dev zlib1g-dev qtkeychain-qt6-dev libsecret-1-dev

cmake --preset release
cmake --build --preset release
./build/release/worldcodex-app
```

Without the QtKeychain package, CMake fetches and builds it. It then needs `libsecret` development files
for GNOME Keyring/KeePassXC; without libsecret, only KWallet works.

### Windows

Install Qt 6.8+ (MSVC 2022 kit) with the Qt online installer, then in a *x64 Native Tools* prompt:

```bat
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=C:\Qt\6.8.3\msvc2022_64 -DCMAKE_INSTALL_PREFIX=dist
cmake --build build
cmake --install build   :: runs windeployqt: dist\ is a portable folder with WorldCodex.exe
```

### macOS

```sh
brew install qt cmake ninja        # or the Qt online installer
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=dist
cmake --build build
cmake --install build              # runs macdeployqt: dist/WorldCodex.app
```

Add `-DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"` for a universal app.

### Tests

```sh
cmake --preset debug && cmake --build --preset debug && ctest --preset debug
```

The share string tests compare the app's output byte for byte with what the addon's `tools/merge.py` builds
from the same SavedVariables file (`tests/data/`).

### Code quality

Needs `clang-tools-extra`, `cppcheck` and `clazy`, plus `libasan libubsan` for the sanitizer build (Fedora
package names). After `cmake --preset debug`:

```sh
cmake --build --preset format        # clang-format: reformat src/ and tests/ (.clang-format)
cmake --build --preset check         # format check + clang-tidy + clazy + cppcheck, changes nothing
cmake --build --preset tidy-fix      # apply clang-tidy's automatic fixes (modernize-*, ...)
cmake --preset asan && cmake --build --preset asan && ctest --preset asan   # sanitizer build
```

`tidy`, `clazy` and `cppcheck` also run on their own. The `lint` preset runs clang-tidy on every file as it
compiles. `-DWCX_LINT_STRICT=ON` turns analyzer findings into errors. CI runs all checks strictly in the `lint`
job, on Fedora so the tool versions match. Settings live in `.clang-format`, `.clang-tidy` and
`cmake/CodeQuality.cmake`.

## Releases

Pushing a version tag builds and tests on Windows, macOS and Linux, then publishes a GitHub Release with
portable apps (`.github/workflows/release.yml`):

```sh
git tag v1.0.0
git push origin v1.0.0
```

| File | Use |
|---|---|
| `WorldCodex-v1.0.0-Windows-x64.zip` | Unzip anywhere and run `WorldCodex.exe` |
| `WorldCodex-v1.0.0-macOS.dmg` | Universal app (Apple silicon + Intel). Drag it anywhere |
| `WorldCodex-v1.0.0-Linux-x86_64.AppImage` | `chmod +x` and run |

The tag sets the app version (`v1.0.0` → 1.0.0). Tags with a suffix (`v1.1.0-beta.1`) become pre-releases.
Every push and pull request is also built and tested on all three systems (`.github/workflows/build.yml`).

### Updates

The app checks GitHub for a newer release once a day (Settings → General, or *Help → Check for updates…*)
and shows its release notes. Pre-releases are offered only when that is switched on (it is the default in
pre-release builds).

| Build | Update |
|---|---|
| Linux AppImage | Installed in place: the AppImage file is replaced and the app restarts |
| Windows portable folder | Installed in place: files are swapped (the old ones are removed on the next start); `data/` is kept |
| macOS, builds from source, distribution packages | Opens the release page |

An update is only installed when the release's `SHA256SUMS` carries a valid Ed25519 signature
(`SHA256SUMS.sig`) for the public key in `packaging/update-signing-key.pub`, and the download matches it.
Builds without that file only point to the release page. One-time setup:

```sh
openssl genpkey -algorithm ed25519 -out update-signing-key.pem           # keep this private, outside the repo
openssl pkey -in update-signing-key.pem -pubout -outform DER | tail -c 32 | base64 > packaging/update-signing-key.pub
gh secret set UPDATE_SIGNING_KEY < update-signing-key.pem                 # used by release.yml
```

`release.yml` then publishes `SHA256SUMS` and `SHA256SUMS.sig` with every release, and stops if the secret
does not match the committed public key. If the key is lost, apps already installed cannot verify newer releases:
users have to download one update by hand. Signing in CI protects against altered downloads. It does not protect
against someone who can change the workflows of the repository; for that, sign `SHA256SUMS` on your own machine
(`openssl pkeyutl -sign -rawin -inkey update-signing-key.pem -in SHA256SUMS | base64 -w0 > SHA256SUMS.sig`) and
upload it to the release instead.

**Portable mode:** if a file named `portable` sits next to the executable (the Windows zip includes one),
settings and the catalog are stored in a `data` folder beside the app instead of the user profile. The API
token stays in the system credential store.

## Usage

- **Upload tab.** Click *Detect*, or *Add folder…* with your World of Warcraft folder (or a game folder inside it,
  such as `_classic_era_`). Every account's `WorldCodex.lua` is listed with its revision and upload state.
  With *Upload automatically* on, a revision is uploaded once. Uploading the same data again never counts
  twice on the server. *Copy share string* puts the `WCX1:Z:` string on the clipboard. You can also paste
  strings from the in-game export.
- **Database tab.** Pick a type, fill in the form, press Enter. Click a result for details, and follow links
  with back/forward (Alt+←/→). Ctrl+F jumps to the search field.
- **Command line.** `--minimized` starts in the tray. `--api <url>` uses another server for this run, e.g. the
  development site: `worldcodex-app --api http://127.0.0.1:8000/api/v1`.

## How it works

| Part | Where |
|---|---|
| SavedVariables parser (literal Lua tables only, nothing executed) | `src/core/SavedVariables.*` |
| Snapshot + share string (`WCX1:Z:` = addon serializer → raw DEFLATE → base64), port of `merge.py`'s `snapshot_from_saved` | `src/core/ShareString.*` |
| API client: request queue under 60/min, `429 Retry-After`, response cache | `src/core/ApiClient.*` |
| Upload outcomes (`created`, `replaced`, `unchanged`, `outdated`, `foreign_installation`, `missing_base`, …) | `src/sync/SyncManager.*` |
| Search form definitions per type, local filters, result columns | `src/core/SearchSchema.*` |
| Local catalog and offline detail pages (SQLite) | `src/core/Catalog.*` |
| Update check, signature check (Monocypher, Ed25519), in-place install | `src/core/Updater.*`, `src/core/UpdateSupport.*` |
| UI (Qt Widgets) | `src/ui/` |

Uploads from SavedVariables are always full uploads (`v = 1`, the installation's lifetime totals). The server keeps
the highest revision per installation, so uploading again is safe.

Settings live in the platform's usual place (QSettings). The catalog database lives in the app data folder
(`~/.local/share/WorldCodex/WorldCodex App/` on Linux).
