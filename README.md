<div align="center">

<img src="web/img/logo.png" width="96" alt="LoL Champion Roulette logo">

# LoL Champion Roulette

**Spin for a random League of Legends champion. Win to keep going, lose and they're blacklisted until you earn them back.**

![Platform](https://img.shields.io/badge/platform-Windows%2010%20%7C%2011-0078D6)
![Language](https://img.shields.io/badge/C%2B%2B-17-00599C)
![UI](https://img.shields.io/badge/UI-WebView2%20%2B%20HTML%2FCSS%2FJS-c89b3c)
![Languages](https://img.shields.io/badge/languages-EN%20%7C%20TR%20%7C%20DE-0ac8b9)
![License](https://img.shields.io/badge/license-MIT-green)

</div>

A native Windows desktop app built in **C++17** with a **Win32 + Microsoft WebView2** host and an **HTML / CSS / JavaScript** interface. All game rules, validation and saving happen in C++; the page only displays state and sends requests. There's no Electron, no Python and no web server.

![Autofill Protection with two rolled champions](docs/screenshot-autofill.png)

<sub>Screenshots come from the automated UI tests, where champion artwork is replaced by placeholders. The real app shows Riot's splash art and icons.</sub>

---

## Contents

- [How it plays](#how-it-plays)
- [Features](#features)
- [Download & run](#download--run)
- [Building from source](#building-from-source)
- [Settings](#settings)
- [Live game tracking](#live-game-tracking)
- [Where your data is stored](#where-your-data-is-stored)
- [Project layout](#project-layout)
- [Architecture & security](#architecture--security)
- [Troubleshooting](#troubleshooting)
- [Legal](#legal)

---

## How it plays

1. **Pick a lane** (Top, Jungle, Mid, ADC, Support) or leave it on **Random**, and press **RANDOM CHAMPION**.
2. A roulette reel spins and reveals your champion, together with a random **6-item build**.
3. Not happy? You get **3 rerolls per match**: reroll the same lane, or move the card to a different lane with the lane strip under the champion.
4. Play your game. Report **I WON / I LOST**, or let **live tracking** detect the result from the League client automatically.
5. **Lose** and that champion goes on the **blacklist**. They can't be rolled again.
6. **Win 3 in a row** to earn a **Resurrection Token**, and spend it to bring a blacklisted champion back.

---

## Features

### Rolling
| Feature | Details |
|---|---|
| **Random champion** | Big RANDOM CHAMPION button with a roulette reel and a splash-art reveal. Only champions valid for the chosen lane are rolled. |
| **All current champions** | The champion list comes live from Riot **Data Dragon**, so it's always the current patch. A curated lane table covers all 173 champions up to patch 16.23 (including Locke, Zaahen and Yunara); champions released later get lanes from their class tags automatically. |
| **Autofill Protection** | Set a main lane and an autofill lane. Each roll gives one champion per lane on two cards. You say which one you played, and only that one can be blacklisted. |
| **Champion rerolls** | Up to **3 per match**, shared between the main and autofill cards. The **lane strip** under each card rolls a champion for a *specific* lane, which is handy when champ select gives you a different role. In autofill matches the two cards can never share a lane. |
| **Smart RNG** | No back-to-back repeats. Recently rolled champions cool down and recover over the next 5, 10 or 20 matches (Light / Normal / Strong), and champions you haven't seen for a while get a boost. With Random Lane, the lane you just had is less likely. Each card shows the chance it had (e.g. "1.7% roll"), and the **Odds** tab lists every champion's current chance. Can be switched to pure random. |
| **Random items** | 6 unique items: tier-2 boots when the champion can buy them (never for Cassiopeia), a support item for Support on Summoner's Rift, and legendary items for the rest. Filtered for Summoner's Rift or ARAM. Reroll one slot (it keeps its category) or the whole build. |

### Matches & progression
| Feature | Details |
|---|---|
| **Match result** | I WON / I LOST with a confirmation dialog. A result is required before the next roll. |
| **Blacklist** | A loss blacklists the champion you played. Blacklisted champions get a darkened red look in their own tab. The whole system can be switched off; your list is kept and applies again when you switch it back on. |
| **Resurrection Tokens** | Every 3 consecutive wins earn 1 token (progress shown as `2/3`). Losing resets the streak but never takes tokens away. Pick a blacklisted champion, click **RESURRECT**, and one token is spent. Nothing is ever resurrected automatically. |
| **Rank & LP widget** | Iron to Challenger, divisions IV–I, no division for Master+. The widget's colour follows your rank. Edit it by hand, or sync it from the League client. |
| **History** | Every roll with artwork, lane, result (green win / red loss / grey pending), date and rerolls used. Click an entry for the full details and item build. |

### App
| Feature | Details |
|---|---|
| **Live game tracking** | Reads the League client running on your PC. Results are registered automatically when a game ends, and rank & LP are synced. [More below](#live-game-tracking). |
| **3 languages** | English, Türkçe and Deutsch. Champion, title and item names are downloaded from Riot in the same language. |
| **Offline** | Champion and item data plus all artwork you've seen are cached, so the app works without internet after the first start. |
| **Window** | DPI-aware, resizable and responsive. **F11** for fullscreen, **Esc** to leave it, **Space** to spin. Window position is remembered and only one instance can run at a time. |
| **Sound & animation** | Synthesised sound effects (no audio files), with volume control. Animations can be turned off. |

![Odds tab showing Smart RNG chances](docs/screenshot-odds.png)

---

## Download & run

`prebuilt\LoLChampionRoulette-win64\` contains a ready-to-run build:

```
LoLChampionRoulette.exe
WebView2Loader.dll
web\
```

Keep the three together and start `LoLChampionRoulette.exe`.

* Needs **Windows 10 or 11 (x64)** and the **Microsoft Edge WebView2 Runtime**, which is built into Windows 11 and up-to-date Windows 10. If it's missing, the app offers the download link.
* The **first start needs internet** to download the champion list. After that it also works offline.
* The exe isn't code-signed, so Windows SmartScreen may warn you the first time: **More info → Run anyway**.

<sub>The prebuilt exe is cross-compiled from the same sources with MinGW-w64 (`tools/build-mingw.sh`), which is why it ships the WebView2 loader as a DLL. A Visual Studio build links it statically instead.</sub>

---

## Building from source

### Requirements
* Windows 10 or 11 (x64)
* **Visual Studio 2022 or newer** with the **"Desktop development with C++"** workload
* Internet access on the first build, so NuGet can download `Microsoft.Web.WebView2`

### Steps
1. Open `LoLChampionRoulette.sln`.
2. Choose **Release | x64** (or Debug | x64).
3. **Build → Build Solution** (`Ctrl+Shift+B`). The WebView2 NuGet package is restored into `packages\` automatically.
   If you see *"This project needs the Microsoft.Web.WebView2 NuGet package"*, right-click the solution → **Restore NuGet Packages** and build again.
4. Press **F5**, or run `bin\Release\LoLChampionRoulette.exe`.

The build copies `web\` next to the executable. The project uses `$(DefaultPlatformToolset)`, so it builds on VS 2022 (v143) and later versions without retargeting.

### Tests
* **CoreTests** (in the solution): a console app that tests the C++ core: lane table, item rules, spin rules, Smart RNG, rerolls and lane rerolls, streaks and tokens, autofill, blacklist toggle, languages, live-tracking parsing and auto-registration, saving and corruption recovery, offline cache and command validation. Set it as startup project and press **Ctrl+F5**. It prints `[PASS]` / `[FAIL]` per area.
* **End-to-end UI tests** (optional, `tests/e2e/`): `HostSim.cpp` runs the real C++ core behind the real web UI in headless Chromium, driven by Playwright (`run-e2e.mjs`). It covers every user flow in all three languages, including simulated League client events.

---

## Settings

| Section | Options |
|---|---|
| **Language** | English, Türkçe, Deutsch |
| **Gameplay** | Game mode (Summoner's Rift / ARAM) · Random items · Blacklist system on/off |
| **Live game tracking** | Register results automatically · Sync rank & LP · Ranked queue (Solo/Duo or Flex) · connection status |
| **Lanes & Autofill Protection** | Preferred main lane · Autofill Protection on/off · Autofilled lane |
| **Randomness** | Smart RNG on/off · Strength (Light / Normal / Strong) |
| **Experience** | Animations · Sound effects · Volume |
| **Data** | Refresh champion data · Open save folder |
| **Reset** | Champion history · Blacklist · Win streak · All application data (each asks for confirmation) |

---

## Live game tracking

When the **League of Legends client** is running on the same PC, the app reads it through the client's local API, the same read-only connection overlay apps like Porofessor or Blitz use. No Riot login or API key is needed, and nothing is sent anywhere.

| Situation | What happens |
|---|---|
| A game ends and you played your rolled champion | The **win or loss is registered automatically**, with the Victory/Defeat screen. In autofill matches, the champion you played decides which card counts. |
| You played a different champion | Nothing is registered. You get a notice and can still report the result by hand. |
| Remake, custom game, practice tool | Ignored (remakes show a notice). |
| The end-of-game screen was skipped, or the app was closed | The app also checks your latest game in match history. Games that ended before you rolled are never applied, and no game is ever counted twice. |
| After every game | **Rank, division and LP** are read from the client (Solo/Duo or Flex) and the widget updates. |

The top bar shows the client status: *Client offline*, *In lobby*, *Champ select*, *In game* or *Game ended*. Both parts can be switched off in Settings.

> **Note:** with rank sync on, changes you make to the rank widget by hand are replaced after the next game. If League runs as administrator, start the roulette app as administrator too, otherwise Windows hides the client from it.

---

## Where your data is stored

`%LOCALAPPDATA%\LoLChampionRoulette\` (Settings → Save folder → **Open**)

| File | Contents |
|---|---|
| `data\save.json` | blacklist, win streak, tokens, history, rank & LP, all settings, window position, processed League game ids |
| `data\save.json.bak` | the previous save (automatic backup) |
| `data\save.corrupt-*.json` | a damaged save that was set aside. It's never deleted, and the backup is loaded instead. |
| `data\lane-overrides.json` | *optional*: your own lane pools (see below) |
| `cache\ddragon\<locale>\` | champion & item data per language (`en_US`, `tr_TR`, `de_DE`) |
| `cache\img\` | cached artwork |
| `WebView2\` | WebView2 browser profile |
| `app.log` | diagnostic log (kept under 1 MB) |

**How data is protected:** every change is written to a temporary file first, the old save is copied to `.bak`, and the new file then atomically replaces the old one, so a crash or power loss can't leave a half-written save. On load every field is validated, and invalid values are repaired or dropped instead of crashing the app.

### Custom lane pools
Create `data\lane-overrides.json` to change which lanes a champion can be rolled for:

```json
{ "Teemo": ["TOP", "SUPPORT"], "Yasuo": ["MID"] }
```

Lane codes: `TOP`, `JUNGLE`, `MID`, `ADC`, `SUPPORT`. Keys are Data Dragon ids (e.g. `MonkeyKing` for Wukong). Applied on the next start or after **Settings → Refresh**.

---

## Project layout

```
LoLChampionRoulette.sln
src/LoLChampionRoulette/
  Core/              portable C++17: all rules & data, no Windows dependencies
    Lanes.*            lane enum + curated champion→lane table
    GameData.*         Data Dragon champion/item parsing and item classification
    AppState.*         persisted state + strict, self-repairing JSON (de)serialization
    GameEngine.*       spins, Smart RNG, rerolls, autofill, items, results, tokens, blacklist, rank, settings
    LiveTracking.*     parses League client data (end-of-game, match history, ranked stats)
    CommandRouter.*    the JSON bridge: validates every request from the page
    SaveStore.*        atomic save with backup and corrupt-file quarantine
    DataDragon.*       versioned, per-language download + offline cache
    AssetPath.*        allow-list validation for artwork requests
  Platform/          Windows host
    main.cpp           entry point, single-instance guard
    AppWindow.*        Win32 window, WebView2 setup, bridge, fullscreen, window placement
    LiveService.*      watches the local League client on a background thread (read-only)
    ImageCache.*       serves artwork from disk, downloads missing files on worker threads
    WinHttpClient.*    HTTPS via WinHTTP (system-proxy aware)
    Com.h              small ComPtr + lambda→COM callback helper
  Resources/         icon, manifest (PerMonitorV2 DPI, Win10/11), version info
web/                 the UI: index.html, css/app.css, js/{app,bridge,i18n,sound}.js, fonts, img
third_party/         nlohmann/json (MIT, single header)
tests/CoreTests/     unit tests (Visual Studio project)
tests/fixtures/      Data Dragon-shaped test data
tests/e2e/           headless end-to-end tests (real UI + real C++ core)
tools/               build-mingw.sh (cross-compile script used for the prebuilt exe)
docs/                screenshots
```

---

## Architecture & security

```
 ┌──────────── WebView2 (https://app.lolroulette) ───────────┐
 │ index.html · app.css · app.js · i18n.js                   │
 │   bridge.call('spin', {lane:'MID'})  ──postMessage(JSON)──┼──┐
 │   ◄── {type:'response'|'event', ...} ─────────────────────┼─┐│
 └───────────────────────────────────────────────────────────┘ ││
 ┌──────────── C++ (AppWindow, UI thread) ───────────────────┐ ││
 │ origin check → CommandRouter (validate) → GameEngine      │◄┘│
 │   → SaveStore (atomic JSON) → PostWebMessageAsJson ───────┼──┘
 │ worker threads: DataDragonService · ImageCache ·          │
 │                 LiveService (League client, read-only)    │
 └───────────────────────────────────────────────────────────┘
```

* **One narrow bridge.** The page talks to C++ only through `chrome.webview.postMessage` with `{id, cmd, args}` JSON. Host objects are disabled. Messages are accepted only from the app's own origin and limited to 64 KB, and every argument is type- and range-checked.
* **Rules live in C++.** The page can't pick a champion, skip a result, exceed the reroll limit or spend a token twice. `GameEngine` enforces every rule, and the page just shows the state it gets back.
* **Locked-down WebView.** The UI is served from disk through a virtual host. Navigation elsewhere is cancelled, popups are blocked and a strict Content-Security-Policy applies. Dev tools are off in Release builds (`LOLROULETTE_DEVTOOLS=1` enables them).
* **Artwork proxy.** Images go through `https://img.lolroulette/<path>`. C++ only accepts known Data Dragon path shapes, serves them from the cache or downloads them in the background, and answers 404 when offline, in which case the UI shows a styled placeholder.
* **League client access is read-only.** `LiveService` only performs `GET` requests to `127.0.0.1`, using the credentials from the client's own lockfile, and never changes anything in the client.

---

## Troubleshooting

| Problem | Fix |
|---|---|
| "WebView2 Runtime required" at startup | Install the Evergreen WebView2 Runtime from the link in that dialog. |
| "No internet connection and no cached champion data yet" | The first start needs internet to download the champion list. Afterwards the app works offline. |
| Artwork shows letters instead of pictures | That artwork hasn't been downloaded yet and you're offline. It loads once you're connected. |
| "The user interface could not be loaded" | The `web\` folder must be next to `LoLChampionRoulette.exe`. |
| Live status stays on *Client offline* | Start the League client. If it runs as administrator, start the roulette app as administrator too. |
| A game wasn't registered automatically | Check that you played one of your rolled champions and that "Register results automatically" is on. You can always report the result by hand. |
| Something else | Check `%LOCALAPPDATA%\LoLChampionRoulette\app.log`. |

---

## Legal

Champion and item data and artwork are loaded from Riot Games' Data Dragon at runtime. No Riot artwork is included in this repository.

LoL Champion Roulette isn't endorsed by Riot Games and doesn't reflect the views or opinions of Riot Games or anyone officially involved in producing or managing Riot Games properties. Riot Games and all associated properties are trademarks or registered trademarks of Riot Games, Inc.

Code: [MIT License](LICENSE). Fonts: Cinzel and Barlow ([SIL Open Font License](web/fonts/OFL-Cinzel.txt)). JSON library: [nlohmann/json](https://github.com/nlohmann/json) (MIT, `third_party/nlohmann/LICENSE.MIT`).
