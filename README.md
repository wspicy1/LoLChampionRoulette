# LoL Champion Roulette

A native Windows desktop app that picks a random League of Legends champion for you, and punishes you for losing with it.

It's written in **C++** with a **Win32 + Microsoft WebView2** host. The interface is plain **HTML5 / CSS3 / JavaScript**. All game rules, validation and saving happen in C++. The page only displays state and sends requests. There's no Electron, no Python and no web server.

![Autofill Protection](docs/screenshot-autofill.png)

<sub>Screenshots are from the automated UI tests, where champion artwork is replaced by placeholders. The real app loads splash art and icons from Riot Data Dragon.</sub>

---

## Features

| Area | What it does |
|---|---|
| Random champion | Big **RANDOM CHAMPION** button with a roulette reel and a splash-art reveal. You can pick a specific lane (Top / Jungle / Mid / ADC / Support) or **Random Lane**. Only champions valid for that lane are rolled, and blacklisted champions never are. |
| Champion database | Champion list comes live from Riot **Data Dragon** (always the current patch). Every champion up to patch 16.23 (173, including Locke, Zaahen and Yunara) has a curated lane table. Champions released later get lanes from their class tags automatically. |
| Autofill Protection | Set your main lane and your autofilled lane. Each roll gives one champion per lane, shown on two cards. You can **reroll the autofill champion on its own**. Before reporting a result you choose which champion you actually played, and only that one can be blacklisted. |
| Smart RNG | On by default (Settings → Randomness, Light / Normal / Strong, or switch off for pure random). The champion from your last match can't be rolled again right away. Recently rolled champions have a lower chance that recovers over the next matches (5 / 10 / 20 depending on strength). Champions you've never rolled, or haven't seen for a long time, get a boost. With Random Lane, the lane you just had is less likely. Every revealed card shows the chance it had (e.g. "1.7% roll"), and the **Odds** tab lists the current chance of every champion. All weighting happens in C++ (`GameEngine::ChampionWeight`). |
| Languages | English, Türkçe and Deutsch (Settings → Language). The whole interface is translated, and champion names, titles and item names are downloaded from Data Dragon in the same language (`en_US`, `tr_TR`, `de_DE`), each with its own offline cache. Translations live in `web/js/i18n.js`. |
| Champion rerolls | While a match is waiting for its result you can reroll the champion up to **3 times per match**. The 3 rerolls are shared between the main and autofill champions. A reroll keeps the lane, follows the blacklist and Smart RNG rules, and generates a new item build. The limit is `kMaxChampionRerolls` in `AppState.h`. |
| Blacklist on/off | Settings → Gameplay → **Blacklist system**. When it's off, losses only reset your win streak, and champions already on the blacklist can be rolled again. Your list is kept and applies again when you switch it back on. |
| Random items | On/off switch. Builds 6 unique items: tier-2 boots when the champion can buy them (never for Cassiopeia), a support-quest item for Support on Summoner's Rift, and legendary items for the rest. Items are filtered by game mode (Summoner's Rift / ARAM). You can reroll a single slot (it keeps its category) or the whole build. |
| Match result | **I WON / I LOST** buttons with a confirmation dialog. You must report a result before you can roll again. |
| Blacklist | Losing permanently blacklists the champion you played. Blacklisted champions are shown with a darkened red tint in their own tab. |
| Resurrection Tokens | Every 3 consecutive wins earn exactly 1 token, with progress shown as `2/3`. A loss resets the streak but never takes tokens away. Pick a blacklisted champion, click **RESURRECT**, confirm, and one token is spent. Nothing is ever resurrected automatically. |
| Rank & LP widget | Compact widget in the top bar. Iron through Challenger, divisions IV to I, and no division for Master, Grandmaster and Challenger. LP is checked (0–100, or up to 9999 for apex tiers). The widget's colour follows your rank. |
| History | Every roll with artwork, champion, lane, result (green win / red loss / grey pending) and date. Click an entry for details, including its item build. |
| Settings | Animations, sound effects plus volume, random items, game mode, preferred main lane, autofill configuration, and separate resets for history, blacklist, win streak or everything. Each reset asks for confirmation. |
| Window | Opens at a sensible size for your screen's DPI. Resizable, with a responsive layout. **F11** or the button toggles fullscreen and **Esc** leaves it. Window position is remembered. Only one instance can run at a time. |
| Offline | Champion and item data, plus every piece of artwork you've seen, are cached on disk. After the first start the app works without internet. |

---

## Building in Visual Studio

### Requirements
* Windows 10 or Windows 11 (x64)
* **Visual Studio 2022 or newer** with the **"Desktop development with C++"** workload, which includes a Windows 10/11 SDK
* Internet access the first time, so NuGet can download `Microsoft.Web.WebView2`
* The **Microsoft Edge WebView2 Runtime**. It's already part of Windows 11 and up-to-date Windows 10. Otherwise download it from https://go.microsoft.com/fwlink/p/?LinkId=2124703

### Steps
1. Open `LoLChampionRoulette.sln`.
2. Choose **Release | x64** (or Debug | x64).
3. **Build → Build Solution** (`Ctrl+Shift+B`). Visual Studio restores the WebView2 NuGet package into `packages\` automatically.
   If you get *"This project needs the Microsoft.Web.WebView2 NuGet package"*, right-click the solution, choose **Restore NuGet Packages**, and build again.
4. Press **F5** (or run `bin\Release\LoLChampionRoulette.exe`).

The build copies the `web\` folder next to the executable. The WebView2 loader is linked statically, so the whole app is `LoLChampionRoulette.exe` plus its `web\` folder.

The project uses `$(DefaultPlatformToolset)`, so it builds with v143 on VS 2022 and with the newer toolset on later Visual Studio versions, with no retargeting needed.

### Running the unit tests
The solution also contains **CoreTests**, a console project that tests the gameplay core: lane table, item rules, spin rules, streaks and tokens, autofill, persistence and corruption recovery, the offline cache, and command validation. Set it as the startup project and press **Ctrl+F5**. It prints `[PASS]`/`[FAIL]` per area and exits with a non-zero code if anything fails.

---

## Pre-built executable

`prebuilt\LoLChampionRoulette-win64\` contains a ready-to-run build: `LoLChampionRoulette.exe`, `WebView2Loader.dll` and `web\`. Keep the three together and start the exe.
This build was cross-compiled from the same sources with MinGW-w64 GCC (`tools/build-mingw.sh`), so it ships the WebView2 loader DLL instead of linking it statically. Because the exe is unsigned, Windows SmartScreen may ask for confirmation the first time (**More info → Run anyway**).

---

## Project layout

```
LoLChampionRoulette.sln
src/LoLChampionRoulette/
  LoLChampionRoulette.vcxproj (+ .filters, packages.config)
  Core/            portable C++17: all rules & data, no Windows dependencies
    Lanes.*          lane enum + curated champion→lane table
    GameData.*       Data Dragon champion.json / item.json parsing and item classification
    AppState.*       persisted state + strict, self-repairing JSON (de)serialization
    GameEngine.*     spin, autofill, items, results, streak/tokens, blacklist, resurrection, rank, settings
    SaveStore.*      atomic save with backup and corrupt-file quarantine
    DataDragon.*     versioned download + offline cache of game data
    AssetPath.*      allow-list validation for artwork requests
    CommandRouter.*  the JSON bridge: validates every request from the page
  Platform/        Windows host
    main.cpp         entry point, single-instance guard
    AppWindow.*      Win32 window, WebView2 setup, bridge wiring, fullscreen, window placement
    ImageCache.*     serves artwork from disk, downloads missing files on worker threads
    WinHttpClient.*  HTTPS via WinHTTP (system proxy aware)
    Com.h            small ComPtr + lambda→COM callback helper (no WRL dependency)
  Resources/       icon, manifest (PerMonitorV2 DPI, Win10/11), version info
web/               the UI: index.html, css/app.css, js/{app,bridge,sound}.js, fonts, img
third_party/       nlohmann/json (MIT, single header)
tests/CoreTests/   unit tests (Visual Studio project)
tests/fixtures/    Data Dragon-shaped test data
tests/e2e/         optional headless-browser tests: real UI + real C++ core (HostSim)
tools/             build-mingw.sh (cross-compile script used for the pre-built exe)
```

---

## Architecture & security

```
 ┌──────────── WebView2 (https://app.lolroulette) ───────────┐
 │ index.html · app.css · app.js                             │
 │   bridge.call('spin', {lane:'MID'})  ──postMessage(JSON)──┼──┐
 │   ◄── {type:'response', id, ok, data:{state}} ────────────┼─┐│
 └───────────────────────────────────────────────────────────┘ ││
 ┌──────────── C++ (AppWindow) ──────────────────────────────┐ ││
 │ origin check → CommandRouter (validate) → GameEngine      │◄┘│
 │   → SaveStore (atomic JSON) → PostWebMessageAsJson ───────┼──┘
 │ DataDragonService (worker thread) · ImageCache (4 workers)│
 └───────────────────────────────────────────────────────────┘
```

* **One narrow bridge.** The page talks to C++ only through `chrome.webview.postMessage` with `{id, cmd, args}` JSON. Host objects are disabled. Messages are accepted only from the app's own origin, are limited to 64 KB, and every argument is type- and range-checked. Unknown commands and settings are rejected.
* **Rules live in C++.** The page can't pick a champion, skip a result, resurrect without a token or spend a token twice. `GameEngine` enforces every rule, and the page just shows the state it gets back.
* **Locked-down WebView.** The UI is served from disk through a virtual host (`https://app.lolroulette/`). Navigation anywhere else is cancelled and popups are blocked. A strict Content-Security-Policy is applied, with no inline scripts. Dev tools, the context menu and browser shortcuts are off in Release builds (set `LOLROULETTE_DEVTOOLS=1` to enable dev tools).
* **Artwork proxy.** Images are requested from `https://img.lolroulette/<path>`. C++ only accepts known Data Dragon path shapes (champion icons, splash and loading art, item icons). It serves them from the cache or downloads them in the background, and answers 404 when offline. The UI then shows a styled placeholder.

---

## Where data is stored

`%LOCALAPPDATA%\LoLChampionRoulette\` (Settings → Save folder → **Open**)

| File | Contents |
|---|---|
| `data\save.json` | blacklist, win streak, tokens, history, rank & LP, main/autofill lanes, all settings, window placement |
| `data\save.json.bak` | the previous save (automatic backup) |
| `data\save.corrupt-*.json` | a damaged save that was set aside. It's never deleted, and the backup is loaded instead. |
| `data\lane-overrides.json` | *optional*: your own lane pools, see below |
| `cache\ddragon\` | cached `champion.json`, `item.json` and `meta.json` (patch version) |
| `cache\img\` | cached artwork |
| `WebView2\` | WebView2 browser profile |
| `app.log` | diagnostic log (kept under 1 MB) |

**How data is protected:** every change is written to a temporary file first, the old save is copied to `.bak`, and then the new file atomically replaces the old one. A crash or power loss can't leave a half-written save. On load, every field is validated. Invalid values are repaired or dropped (for example negative tokens or an unknown rank) instead of crashing.

### Custom lane pools
Create `data\lane-overrides.json` to change which lanes a champion can be rolled for:
```json
{ "Teemo": ["TOP", "SUPPORT"], "Yasuo": ["MID"] }
```
Lane codes: `TOP`, `JUNGLE`, `MID`, `ADC`, `SUPPORT`. Champion keys are Data Dragon ids (e.g. `MonkeyKing` for Wukong). The file is applied on the next start or after **Settings → Refresh**.

---

## Troubleshooting

| Problem | Fix |
|---|---|
| "WebView2 Runtime required" at startup | Install the Evergreen WebView2 Runtime from the link in that dialog. |
| "No internet connection and no cached champion data yet" | The very first start needs internet to download the champion list. Afterwards the app works offline. |
| Artwork shows letters instead of pictures | That artwork hasn't been downloaded yet and you're offline. It will load once you're connected. |
| "The user interface could not be loaded" | The `web\` folder must sit next to `LoLChampionRoulette.exe`. |
| Something odd happened | Check `%LOCALAPPDATA%\LoLChampionRoulette\app.log`. |

---

## Legal

Champion and item data and artwork are loaded from Riot Games' Data Dragon at runtime. No Riot artwork is shipped with this project.
LoL Champion Roulette isn't endorsed by Riot Games and doesn't reflect the views or opinions of Riot Games or anyone officially involved in producing or managing Riot Games properties. Riot Games and all associated properties are trademarks or registered trademarks of Riot Games, Inc.

Fonts: Cinzel and Barlow (SIL Open Font License, see `web/fonts/OFL-*.txt`). JSON library: nlohmann/json (MIT, `third_party/nlohmann/LICENSE.MIT`).
