# Dirt Town Mod Menu

An in-game mod menu for **Dirt Town**. Press **Insert** (or **F7**) in game to open it.

- **Money:** add, remove or set your balance.
- **Player:** run speed multiplier, from 0.25× to 10×.
- **Teleport:** go anywhere on the map on foot, jump straight to any machine, and save spots per
  map and per save.
- **Mini-map:** terrain, you, machines and saved spots in a corner of the screen.
- **Waypoints:** drop a route with **F6** and follow a hologram laid along the ground between the
  points.
- **Live map:** a full-size map of the site in your web browser, kept up to date while you play.
  Put it on a second monitor.
- **Shop:** buy the game's own machines at the forward station (another dozer, a second
  excavator…), at prices you set, or make everything free.
- **World:** the season, the weather (rain, snow, temperature) and the time of day, held at an
  hour or running as a day and night cycle.
- **Drilling and dynamite:** more charges at once, no firing delay or safety distance, faster
  drilling, deeper holes, longer reach, bigger blasts and harder throws.
- **Truck bed:** fill the bed of the truck you're driving with dirt, gravel, sand or any other
  material on the site, up to 20 m³ at a time.
- **Roller:** one pass packs the ground to 100%.

It is a single `version.dll` that you drop next to the game's exe. It doesn't
modify any game files, and you uninstall it by deleting that DLL. The version is on the menu's
title bar, and the menu tells you when a new release is out.

> **Unofficial.** This project is not made, endorsed or supported by the developers of Dirt Town.
> Please don't report bugs you hit while it is installed to them: remove the DLL and check the
> problem still happens first.

---

## Screenshots

<table>
  <tr>
    <td align="center"><a href="docs/screenshots/tab-1-Money.png"><img src="docs/screenshots/tab-1-Money.png" width="260" alt="Money tab with the shop"></a><br><b>Money</b> and the shop</td>
    <td align="center"><a href="docs/screenshots/tab-4-World.png"><img src="docs/screenshots/tab-4-World.png" width="260" alt="World tab"></a><br><b>World:</b> weather, time, dynamite, truck bed, roller</td>
    <td align="center"><a href="docs/screenshots/tab-3-Teleport.png"><img src="docs/screenshots/tab-3-Teleport.png" width="260" alt="Teleport tab"></a><br><b>Teleport</b></td>
  </tr>
  <tr>
    <td align="center"><a href="docs/screenshots/tab-5-Waypoints.png"><img src="docs/screenshots/tab-5-Waypoints.png" width="260" alt="Waypoints tab"></a><br><b>Waypoints</b></td>
    <td align="center"><a href="docs/screenshots/tab-6-Map.png"><img src="docs/screenshots/tab-6-Map.png" width="260" alt="Map tab"></a><br><b>Map</b> and live map</td>
    <td align="center"><a href="docs/screenshots/tab-2-Player.png"><img src="docs/screenshots/tab-2-Player.png" width="260" alt="Player tab"></a><br><b>Player</b></td>
  </tr>
</table>

Click a picture to see it full size. The figures in them are examples.

---

## Contents

- [Screenshots](#screenshots)
- [Features](#features)
- [Compatibility](#compatibility)
- [Installing](#installing)
- [Using the menu](#using-the-menu)
- [Files the mod creates](#files-the-mod-creates)
- [Troubleshooting](#troubleshooting)
- [Building from source](#building-from-source)
- [How it works](#how-it-works)
- [Game internals reference (0.1.0)](#game-internals-reference-010)
- [Updating the mod after a game update](#updating-the-mod-after-a-game-update)
- [Project layout](#project-layout)
- [Contributing](#contributing)
- [Credits and licenses](#credits-and-licenses)

---

## Features

### Money
- **Add money:** +1K, +10K, +100K or +1M buttons, or any custom amount.
- **Remove money:** −1K to −1M buttons or a custom amount. "Don't go below $0" (on by default)
  stops the balance at zero. Untick it to allow a negative balance.
- **Set balance:** to an exact amount.
- Shows your current balance and total earnings live.

### Player
- **Run speed multiplier**, 0.25× to 10×, with 1× / 1.5× / 2× / 3× / 5× presets.
  Walking, running and sprinting scale together, because the game's run and sprint speeds are
  factors on top of walk speed.
- **Scale acceleration too** (on by default): you reach the new top speed quickly instead of
  taking as long as you normally would.
- Shows your walk, run and sprint speeds in m/s, next to the normal values.
- 1× restores the game's exact original values.

### Teleport
- Your live position (X, Y, Z) and the map's playable area.
- **Go to** any X/Z. You land on the ground at that spot.
- **Nudge** ±X / ±Z by a distance you choose (10 m by default).
- **Map centre** sends you to the middle of the playable area.
- **Saved spots:** save where you're standing (optionally with a name) and go back to it later.
  Spots are stored **per map and per game save**, and kept between sessions.
  - In a new game that hasn't saved yet, spots belong to "this map, not saved yet". They move to
    the save automatically the first time the game saves (manual or autosave).
- **Machines:** a list of every machine on the site (dozer, trucks, dirt bike, forward station,
  crusher…), nearest first, with a filter box and a **Go** button next to each.
  - Stations (forward station, crusher) use the game's own search for a clear spot beside them.
  - For drivable machines you land a set distance away, on the side facing you. The
    **Distance from vehicle** slider sets it (1–30 m, 4 m by default); raise it for big machines.

### Map
- **Mini-map** in a corner of the screen, turned on and off in the **Map** tab.
  - **Terrain** round you, shaded by height with hill-shading, so slopes, pits and piles stand out.
    It refreshes continuously, so your digging shows up within a few seconds.
  - **You:** a white arrow pointing the way you're moving (a dot when standing still). It follows
    whatever you control, on foot or driving.
  - **Machines** (yellow), **stations** (orange), **saved spots** (blue) and the **edge of the
    map** (red).
- Settings: size, zoom range (20–1000 m), opacity, corner, and which markers to show. They're
  remembered between launches.
- With the mod menu open: **hover** the map for names and coordinates, **double-click** to teleport
  there (or beside a machine), and use the **mouse wheel** to zoom. With the menu closed the map
  ignores the mouse, so it never gets in the way.

### Live map (second monitor)
- A **full-size map of the site in your web browser**. Tick **Live map in a web browser** in the
  **Map** tab, then click **Open in browser** (or go to `http://127.0.0.1:8765/`). Drag the window
  onto another monitor and leave it open: it waits for the game and reconnects by itself.
- Shows the same terrain as the mini-map, plus you (an arrow, moving smoothly), a trail of where
  you've been, machines and stations with their names, saved spots, the waypoint route with
  numbered points, and the edge of the map. Updated 4 times a second.
- **Top bar:** site, save, money, your position, and the coordinates under the mouse.
- **Moving round:** drag to pan, mouse wheel to zoom, **Follow me** (F) keeps you in the middle,
  **Whole map** (Home) fits the site to the window.
- **Side panel:** turn layers on and off (machines, spots, route, labels, trail, grid), and lists of
  machines (nearest first, with a filter), spots and waypoints. Click a row to find it on the map.
- **Right-click the map:** teleport there, teleport beside a machine, add a waypoint there, or
  remove the last waypoint. Teleporting still needs you on foot.
- The server listens on **this PC only** (`127.0.0.1`): nothing is reachable from your network or
  the internet, and only its own page can ask for a teleport or waypoint. Change the port in the
  Map tab if 8765 is taken. The setting is remembered.

### Waypoints
- **Place them as you go:** **F6** drops a waypoint where you are, on foot or driving;
  **Shift+F6** removes the last one. A short message confirms each. You can also right-click the
  mini-map while the mod menu is open.
- **The hologram** in the world:
  - a see-through ribbon lying on the ground between the waypoints, following the terrain;
  - glowing edges, a shimmer, and arrows flowing along it in the direction of the route;
  - a pulsing beam of light over each waypoint, a ring on the ground, and a label with its number and
    your distance to it.
  - It keeps up with digging: the path is re-sampled against the ground every few seconds.
- **On the mini-map:** the route as numbered points joined by a line.
- **The Waypoints tab:** the list of waypoints, with **Go** (teleport there), **▲ / ▼** to reorder and
  **X** to delete; add at your position, remove the last, clear all (asks first); and **loop back
  to the first**, which closes the route.
- **Hologram look:** colour, ribbon width, beam height, draw distance, and arrows and labels on or off.
- Routes are kept **per map and per game save**, like saved spots, and follow a new game's spots onto
  its save file the first time it saves.

### Shop (Money tab)
- **Sell the game's machines at the station:** puts the machines the game has but never sells on
  the forward station's board: excavator, crawler dozer, large wheel loader, articulated hauler,
  pickup truck, hooklift truck, tipper body, dirt bike, wheeled crusher and track feeder. Buy as
  many as you like; they're delivered and owned like anything else you buy.
- **Prices:** each machine has its own price (a dozer is $160,000 by default). Change them under
  **Prices** and press **Apply prices**; **Defaults** puts them back.
- **Everything is free:** every price on the board is $0 while it's on.
- Turn either off and the shop goes back to normal. What you bought stays yours.
- Only machines that are in the game's files. Machines the developers cut (tractor, snowmobile…)
  have no models in the game, so they aren't offered.
- Changes show the next time the station's board opens. A machine that is already on the list
  isn't added twice.

### World: weather and time of day
- **Now:** the season, air temperature, rain (mm/h), snowfall (m/h) and how wet the ground is.
- **Set season:** summer, fall, winter or spring, through the game's own routine, so you get that
  season's temperature and its rain or snow the way the game would choose them.
- **Set the weather myself:** holds temperature, rain and snowfall at your figures, with presets:
  **Clear**, **Shower**, **Downpour**, **Snow**, **Blizzard**. **Hold ground wetness** also fixes
  how muddy the ground is (0 dry, 1 soaked). Untick it and the season's own weather comes back.
- **Time of day:**
  - **The site's own:** the game decides (by default the sun stands still at the site's hour).
  - **Hold at an hour:** any hour, with **Dawn / Morning / Noon / Evening / Dusk / Night** buttons.
  - **Day and night cycle:** a whole day takes 1 to 240 real minutes. It starts from the hour on
    screen, so the light doesn't jump.

### World: drilling and dynamite
Each is a checkbox with its own slider, and shows the site's figure next to the game's own:

| Setting | Range | Game's own |
|---|---|---|
| More charges at once | 1 – 200 | 3 |
| Firing delay | 0 – 10 s | 1 s |
| Safety distance | 0 – 50 m | 10 m |
| Faster drilling | 1× – 50× (50× = instant) | 20 s a hole |
| Hole depth | 0.5 – 10 m | 1.5 m |
| Drill reach | 1 – 20 m | 2.5 m |
| Bigger blasts (blast radius and crater) | 0.25× – 5× | 1× |
| Harder throws (throw speed and top speed) | 0.25× – 5× | 1× |

Turn a setting off and the site's own figure comes back. All of these, and the shop and weather
settings, are remembered between launches.

### World: truck bed
Get in the dump truck, pick a **Material** (any the site has: dirt, sand, gravel, clay, rock,
topsoil, the ores…) and an **Amount** (0.5 – 20 m³; the dump body holds about 10 m³ level with its
sides), then press **Fill my truck's bed**. The load is a real one, laid by the game's own code:
it settles, tips and dumps like one dug with a loader. A line under the button says how much went
in, or that the vehicle you're in has no bed.

### World: roller
Tick **Pack to 100% in one pass**, then drive the roller: the ground under its drum is packed to
its material's full packing as it goes, so the panel's GROUND line reads **100%** behind you after
one pass. While you're moving it may show 9x% for a moment, as the drum reaches fresh ground the
mod packs a tick later. Only the roller is affected; other machines pack the ground as usual.

### Menu: version, keys and updates
- The version is on the title bar (**Dirt Town Mod Menu v1.7.0**).
- **Keys** (at the bottom of the menu): click a key and press another to rebind it (Esc cancels),
  **X** clears it, **Reset** puts the defaults back.
- **Update check:** when the game starts, the mod asks GitHub for its latest release. If it is
  newer, a notice shows at the top of the
  screen for 20 seconds and the menu shows a **Download** button. Turn it off in **Updates**. It
  only sends an ordinary request to GitHub; nothing about you or your game is sent.

### Status

Every feature was tested in game on Dirt Town 0.1.0, build `9b728dc85f75`. The game has since moved
to **0.2.0**, and the mod runs on its latest build, `25c710534b58` (2026-12-13): every feature is
found there, and the truck bed and the hologram have been tested in game on it.

| Feature | Status |
|---|---|
| Money | ✅ Working |
| Run speed multiplier | ✅ Working |
| Teleport | ✅ Working |
| Saved spots per map/save | ✅ Working |
| Teleport to machine | ✅ Working |
| Mini-map | ✅ Working |
| Waypoints and hologram | ✅ Working |
| Live map in a web browser | ✅ Working |
| Shop: the game's machines, free shop | ✅ Working |
| Weather and season | ✅ Working |
| Time of day | ✅ Working |
| Drilling and dynamite | ✅ Working |
| Truck bed fill | ✅ Working |
| Roller: 100% in one pass | ✅ Working |
| Update check | ✅ Working |

Found a problem? See [Troubleshooting](#troubleshooting) and [Contributing](#contributing).

---

## Compatibility

| | |
|---|---|
| Game version | **Dirt Town 0.2.0**, build `25c710534b58` (Windows, Steam, updated 2026-12-13), and the 0.2.0 builds before it, `3c3449b46d64` and `5c25db8fe242`. For 0.1.0 build `9b728dc85f75`, use release v1.5.0; for `32f1c090b71d`, v1.2.0. |
| OS | Windows 10 / 11 (64-bit) |
| Graphics | Direct3D 12, the game's only renderer |
| Multiplayer | Use **single-player or as the host**. As a client, the host owns money, positions, the shop and the weather, and will override your changes. |
| Other mods | Machine mods now come through the game's own Steam Workshop support and work alongside the menu. The menu no longer runs under the Dirt Town Mod Loader (v1.5.0 was the last that did): both are a `version.dll`, so use one or the other. |

**After a game update:** the mod finds everything by byte pattern rather than fixed addresses, so
small updates often keep working. If an update changes code the mod relies on, **only that feature
turns itself off**: its tab says "not available" and the log says why. The game won't crash and
the other features keep working.

The game's version string doesn't always change with an update (the 2026-12-07 update still says
0.1.0), so check the build ID in the log, or simply whether the tabs say "not available".

---

## Installing

1. **Back up your saves.** They're in `%APPDATA%\Dirt Town\`: press **Win + R**, paste that path
   and press Enter, then copy the folder somewhere safe.
2. Download the zip from this repository's Releases page and extract **both files**
   (`DirtTownModInstaller.exe` and `version.dll`) into the same folder.
3. Run **`DirtTownModInstaller.exe`**. It finds Dirt Town in your Steam libraries by itself; if it
   doesn't, click **Browse...** and choose the game folder (the one with `dirttown.exe` in it).
4. Click **Install**.
5. Start the game, load a site, and press **Insert**.

The installer isn't code-signed, so Windows SmartScreen may say *"Windows protected your PC"* the
first time. Click **More info → Run anyway**. Or install by hand instead (below).

### The installer
- **Finds the game** through Steam: the registry, then every library listed in
  `steamapps\libraryfolders.vdf` (so libraries on other drives work), looking for
  `steamapps\common\Dirt Town\dirttown.exe`, or any game folder there with `dirttown.exe` if
  it was renamed. **Find it** searches again.
- **Manual override:** type or paste any folder, or pick one with **Browse...**. The status line
  says whether `dirttown.exe` is there and whether the mod is already installed.
- **Install** becomes **Update** when the mod is already there. **Uninstall** removes only
  `version.dll`; your spots, waypoints and settings in `Mod Menu Files` stay.
- It checks that the `version.dll` beside it is really this mod, won't copy while the game is
  running, and asks before replacing a `version.dll` that belongs to something else (kept as
  `version.dll.bak` and put back on uninstall).
- If the folder needs administrator rights, it asks once and runs only the copy as admin.
- **Coming from v1.5.0 under the Mod Loader:** the installer warns that the loader's
  `version.dll` will be replaced (kept as `version.dll.bak`), and removes the old
  `mods\mod_menu` copy of the menu.

### Installing by hand
1. Find the game folder: in Steam, right-click **Dirt Town → Manage → Browse local files**.
2. Copy `version.dll` into that folder, next to `dirttown.exe`.

### Uninstalling
Run the installer and click **Uninstall**, or delete `version.dll` from the game folder. You can
also delete the `Mod Menu Files` folder; it holds the mod's log, your saved spots and waypoints,
and its settings.

### Is this safe?
- Dirt Town has no anti-cheat. The mod only changes the game's memory while it runs and never
  touches the game's files or your save files. The shop and blasting settings change the game's
  copies of its data in memory, never `data.pack`.
- Any change the mod makes (like extra money) ends up in your save once the game saves.
  That's the point, but it's also why you should keep a backup.
- `version.dll` is a common way to load mods. Only use a copy you built yourself or got from a
  source you trust: a DLL in the game folder can run any code.

---

## Using the menu

| Key | Action |
|---|---|
| **Insert** or **F7** | Open / close the menu |
| **F6** | Place a waypoint where you are |
| **Shift** + that key | Remove the last waypoint |

All three can be changed in **Keys** at the bottom of the menu.

While the menu is open it takes the mouse and keyboard, so the game doesn't react to your
clicks and typing. Close it to play.

**Tips:**
- If the mouse seems stuck while the menu is open, open the game's own Esc menu first so it
  releases the cursor, then open the mod menu.
- **Teleport and run speed work on foot only.** If you're in a machine, the Teleport tab says
  "Step out of the machine to teleport." You can still browse the Machines list.
- Teleports land you on the **terrain** at that X/Z. A spot saved on a bridge or on top of a pile
  of material puts you on the ground below it.
- Teleporting outside the playable area is refused with a message.
- Teleporting beside a drivable machine doesn't check for obstacles. If you land somewhere
  awkward, raise **Distance from vehicle** and try again.
- The run speed multiplier resets to 1× when you restart the game. Saved spots are kept.
- The waypoint hologram is drawn **on top of everything**: the overlay can't tell what's in front
  of what, so you see the route through hills and machines.
- F6 was chosen because the game binds nothing to it. F7 also opens the game's developer replay
  key (`dev.replay`); use Insert if that gets in the way, or rebind it.
- The shop's changes show the next time you open the station's board; close and reopen it.

---

## Files the mod creates

Everything goes in a `Mod Menu Files` folder next to `dirttown.exe`:

```
Dirt Town\
├── dirttown.exe
├── version.dll              ← the mod
└── Mod Menu Files\
    ├── mod-menu.log         ← rewritten each launch
    ├── mod-menu.prev.log    ← the previous launch's log (kept so a crash's log survives)
    ├── mod-menu-spots.txt   ← your saved teleport spots
    ├── mod-menu-waypoints.txt ← your waypoint routes
    ├── mod-menu-settings.ini ← all the menu's settings
    └── live-map.html        ← opens the live map in your browser
```

### `mod-menu.log`
What the mod found at startup and everything it did: money changes, teleports with from/to
coordinates, speed changes, and the maps and saves it detected. **Check this first when something
doesn't work**, and attach it to bug reports. If the game crashed, the log you want is
`mod-menu.prev.log` (each launch moves the last log there).

A healthy startup looks roughly like this:

```
Dirt Town mod menu loaded
spots: following the game's log through exe+0x...
balance at state+0x111E8, earned at state+0x111F8 (found at exe+0x...)
teleport: re-stand at exe+0x..., ...
speed: walk.speed at state+0x1312C (accel +4, run +8, sprint +12)
tick function at exe+0x...
tick hooked
overlay: D3D12 hooks installed
overlay: captured the game's direct queue ...
overlay: ready (press Insert or F7 in game)
```

### `mod-menu-spots.txt`
Plain text, one spot per line, tab-separated:

```
# Dirt Town mod menu saved spots: site | save <TAB> name <TAB> x <TAB> z
crossroads | <save file name>	Quarry	412.500	-88.250
crossroads | unsaved	Spot 1	10.000	20.000
```

You can edit it by hand while the game is closed.

### `mod-menu-waypoints.txt`
One waypoint per line, tab-separated, in route order:

```
# Dirt Town mod menu waypoints, in route order: site | save <TAB> x <TAB> z
Valley | <save file name>	202.420	121.360
Valley | <save file name>	116.210	158.670
```

### `mod-menu-settings.ini`
The mini-map's settings (`enabled`, `size`, `range`, `corner`, `opacity`, `machines`, `spots`)
under `[minimap]`, and the hologram's (`show`, `loop`, `chevrons`, `labels`, `width`, `beam`,
`distance`, `red`, `green`, `blue`) under `[waypoints]`, the live map's (`enabled`, `port`)
under `[livemap]`, and:

| Section | Keys |
|---|---|
| `[keys]` | `menu`, `menu_alt`, `waypoint` (Windows virtual-key codes) |
| `[updates]` | `check` |
| `[shop]` | `machines`, `free`, `price_<machine>` |
| `[world]` | `hold_weather`, `temperature`, `rain`, `snowfall`, `hold_wetness`, `wetness`, `time_mode` (0 the site's, 1 held, 2 cycle), `hour`, `day_minutes` |
| `[blasting]` | `<setting>_on` and its value: `charges`, `fire_s`, `safe_m`, `drill_speed`, `depth`, `reach`, `blast_size`, `throw` |
| `[truckload]` | `material`, `amount` (m³) |
| `[roller]` | `full_pack` |

Delete it to go back to the defaults.

### `live-map.html`
A small page that sends your browser to the live map's address (`http://127.0.0.1:<port>/`). Open
it or bookmark the address, whichever is easier. Rewritten at each launch.

---

## Troubleshooting

| Symptom | What to check |
|---|---|
| Nothing happens when I press Insert | Is `version.dll` next to `dirttown.exe`? Is there a `Mod Menu Files` folder? If not, the DLL isn't loading. Try **F7** in case your keyboard has no Insert key. |
| The folder and log exist, but no menu appears | Look for `overlay:` lines in the log. Other overlays that hook D3D12 (recording tools, FPS counters, sometimes the Steam overlay) can conflict; try turning them off. |
| A tab says "not available" | The game probably updated and that feature's pattern no longer matches. The log names the pattern that failed. See [Updating the mod after a game update](#updating-the-mod-after-a-game-update). |
| Every tab says "not available" | The game updated. Every feature hangs off the tick hook, so when its pattern breaks they all switch off together. Check for a mod update; the log names what failed. |
| F6 says "can't tell where you are" | Same cause: the tick hook isn't running (see the line above). |
| Waypoints show on the mini-map but not in the world | Look for `camera:` lines in the log. You need `play camera ok`, then `play client at …` once you're in a site. |
| The live map says "Waiting for the game..." | Is a site loaded, and is **Live map in a web browser** ticked in the Map tab? The tab shows whether a page is connected. |
| The Map tab says the port is in use | Another program has port 8765. Type another port (1024–65535) next to the checkbox; the page address changes to match. |
| The live map's terrain is empty or patchy | It's filled in a pass at a time, as on the mini-map; give it a few seconds after loading a site. |
| Money changes but goes back | Are you a client in multiplayer? The host's balance wins. |
| The shop doesn't show the new machines | Close the station's board and open it again. Check the `shop:` lines in the log. |
| The weather goes back to the season's | Is **Set the weather myself** ticked? In multiplayer, the host's weather wins. |
| The update notice keeps coming | Install the new release, or untick the check in **Updates**. |
| Saved spots say "Waiting to see which map and save are loaded" | Load a save or site again. The mod learns the map and save from the game's load messages. |
| Spots show under the wrong map or save | Please open an issue with your log. The `spots:` lines show what was detected. |
| The game crashes with the mod installed | Remove `version.dll` and check whether it still crashes. If not, open an issue with your `mod-menu.prev.log` (the log from the session that crashed) and the game's own crash report (the `crash_….zip` it offers to show you). |

---

## Building from source

The mod is plain C++17. The included `build.sh` cross-compiles it with **MinGW-w64**.

### Linux (or WSL)

```sh
git clone --recurse-submodules <this repository's URL>
cd <repository folder>
# Already cloned without submodules? Run: git submodule update --init

sudo apt-get install g++-mingw-w64-x86-64-posix   # Debian / Ubuntu
bash build.sh             # -> build/version.dll and build/DirtTownModInstaller.exe
```

The output DLL is fully static (no MinGW runtime DLLs to ship). It only depends on DLLs that come
with Windows: `d3dcompiler_47.dll`, `dxgi.dll`, `dwmapi.dll` and the usual system DLLs.

### Windows (MSYS2), untested
In an MSYS2 **MINGW64** shell with `mingw-w64-x86_64-gcc` installed, this should work:

```sh
CXX=g++ CC=gcc bash build.sh
```

This hasn't been tried yet. A report or fix is welcome.

### Dependencies (git submodules)

| Library | Version | Used for |
|---|---|---|
| [Dear ImGui](https://github.com/ocornut/imgui) | `v1.92.1-docking` | The menu UI, with the Win32 and DirectX 12 backends |
| [MinHook](https://github.com/TsudaKageyu/minhook) | `1e2fe86` | Function hooking |

---

## How it works

### 1. Getting loaded: the `version.dll` proxy
`dirttown.exe` imports `VERSION.dll` (a standard Windows DLL). Windows looks in the program's own
folder first, so a `version.dll` placed there is loaded instead of the system one.

`src/proxy.cpp` exports all 17 `version.dll` functions. Each is a one-instruction jump into the
real `System32\version.dll`, so the game works exactly as before. `DllMain` checks the process is
`dirttown.exe` and starts a background thread that installs everything else.

### 2. Finding game code: signatures, not addresses
Nothing in the mod hard-codes a game address. Each feature searches the game's code for a
**byte pattern** (with wildcards where addresses and offsets go), then reads the addresses and
struct offsets **out of the matching instructions**. For example, the balance offset comes from
the instruction the game uses when you sell material:

```asm
vaddsd xmm0, xmm0, [rbx+0x111E8]   ; balance += sale
vmovsd [rbx+0x111E8], xmm0
vmovsd xmm0, [rbx+0x111F8]         ; total earned
```

Every pattern must match **exactly once**, and related patterns are cross-checked against each
other. If anything doesn't line up, that feature is disabled and the reason is logged.

### 3. Changing things safely: the tick hook
The game advances its simulation in a per-tick update function that takes the game state object
as its first argument. The mod hooks that function (`src/game.cpp`). The menu never writes game
memory directly: it **queues** requests ("add $10K", "teleport to X/Z"), and the hook applies them
at the start of the next tick, on the game's own thread, before the game's own update runs. This
avoids races with the simulation and means the mod always has a fresh state pointer.

### 4. Money
The balance is a `double` in the state object. The hook adds to, subtracts from or sets it
directly. The game then treats the new balance like any other: the HUD, the shop's "not enough
money" check and saving all just read it.

### 5. Run speed
The game reads `avatar.toml` into the state. The walker's target speed is:

```
target = stick input × walk.speed × max(1, walk.run or walk.sprint)
```

So the mod scales `walk.speed`, and `walk.acceleration` if you ask it to. Each tick it compares the
field with the value it last wrote. If they differ, the game has reloaded the config (for example
on a site load), and the mod takes the new value as the "original" before applying the
multiplier.

### 6. Teleport
When a networked player has to be put back on the ground, the game runs a "re-stand the walker"
routine. The mod finds that routine and pulls out the helpers it calls, then repeats the same
steps with your target X/Z:

```
walker = FindWalker(state, machines[walker_base + local_player])
y      = GroundHeight(state, x, z)                 // also bounds-checks the map
PlaceWalker(walker, &state->physics, {x, y, z}, walker->height)
BumpMoveCounter(state, walker_index)              // tells interpolation/network it was a jump
```

Moving the walker through the game's own `PlaceWalker` moves the physics body properly, instead
of writing a position the physics would immediately overwrite.

The game's own "is the player on foot?" check deliberately crashes on one inconsistent state. The
game only calls it at safe moments, but the mod checks every tick, so it reads the same two fields
itself, with null checks.

**Teleport to machine.** The machine list combines three of the game's lists: the general
machines list (dozer, trucks; players are filtered out), the drivable-vehicle list the "get in"
code checks, and the station list the game searches when it respawns you beside the forward
station. Entries in these lists are different kinds of object, so the mod reads only what every
kind has: the name (`std::string` at `+0x08`) and the position, through the virtual position
getter the game itself calls on every machine (`vtable+0xB0`).

For stations the mod calls the game's "find a clear spot beside this machine" function, the one
used for respawning. The game only ever calls that function on stations: it reads model data that
drivable machines don't have, so passing one crashes the game. Drivable machines therefore get a
simple spot instead: a set distance from the machine, on the side facing the player. Before each
teleport the target is looked up again, by object and name, so a machine that was removed in the
meantime is reported instead of used.

### 7. Knowing the current map and save
The game logs messages such as `site '<name>' loaded in …`, `save: loaded … from <file>` and
`save: wrote <file> at tick …`. The mod hooks the `vsnprintf`-style function the game's logger
formats with. That function has a fixed signature `(buffer, size, format, va_list)`, which avoids
the trouble of forwarding variadic calls. After the game formats a line, the mod checks the format
string's prefix and, for those three messages, reads the site name or save path from the finished
text. Everything else passes straight through.

### 8. Mini-map
- **Where you are:** the game's "is the player on foot?" check reads `state+0x1506C`, the index in
  `machines` of the machine the local player controls: the walker on foot, or the vehicle while
  driving. The mini-map takes that machine's position from the virtual position getter, so it
  follows you either way. The direction of the arrow comes from your recent movement.
- **Terrain:** a grid over the playable area (cells of at least 2 m, at most 256 per side) is
  filled by calling the game's own ground-height function, 384 cells per tick on the game thread,
  in a loop that never stops. A full pass takes a few seconds, and digging shows up on the next pass.
  Each pass's lowest and highest points set the colour scale. The slope towards a light in the
  north-west adds the shading.
- **Drawing:** a borderless ImGui window, with the terrain drawn as filled rectangles (merged when
  zoomed far out, so it's never more than about 128 × 128 of them) and the markers on top.
  The view is top-down with +X to the right and +Z down the screen.

### 9. Waypoints and the hologram
**Drawing in the world** needs the game's camera. The overlay only draws 2D, so every 3D point is
turned into a screen position by the game's own `WorldToScreen(camera, pos, width, height, out)`,
the same function it uses for labels over the world. The hologram therefore lines up exactly with
the picture.

**Finding the camera.** The play loop keeps its client object on its own stack for as long as you
play, and the camera inside it (`client+0x34A80`). The mod hooks the client's constructor and keeps
the pointer only when the constructor returns into the play loop. The constructor is shared with the
level editor, which keeps a camera of its own: that one (`client+0x1AE80`, its frame function's
11th argument) is used while the editor is drawing. The camera offset is read from the play loop's
own set-up code and checked against the near and far planes (0.3 m and 2000 m) the game stores
at `camera+0x30`.

On 0.2.0 the play client lives on the heap and is replaced when a save loads, so the mod follows
the camera another way: it hooks the game's per-frame scene render, which is handed the camera it
draws with as its fourth argument (the play loop's at `client+0x36E20`, the level editor's its
own). The render is found through its five calls from the play loop, which must all agree on it.
The camera is used only while the game is rendering with it, so nothing is drawn while a site loads.

**The path.** On the game thread, every few seconds and whenever the route changes, each segment is
sampled every metre with the game's ground-height function (fewer samples on very long routes, at
most 20,000). Each frame the overlay projects the left and right edges of the ribbon at each
sample, fills the quads between them, and adds the arrows, beams, rings and labels. Anything
behind the camera or beyond the draw distance is skipped.

### 10. The live map
`src/livemap.cpp` runs a minimal HTTP server on its own thread, bound to `127.0.0.1` only. The page
(`src/livemap.html`) is built into the DLL by `build.sh` as a string, so there is nothing extra to
install. The page polls:

| Request | Returns |
|---|---|
| `GET /` | The page |
| `GET /state` | JSON: site, save, money, you (position, heading, on foot), map bounds, machines, spots, waypoints, and the terrain version |
| `GET /terrain` | The mini-map's height grid as binary: `DTMT`, cols, rows, step, bounds, height range, version, then the heights as floats (NaN where not sampled yet) |
| `POST /teleport?x=&z=`, `/teleport-machine?id=`, `/waypoint?x=&z=`, `/waypoint-remove-last` | Queue the action, the same way the menu does |

The page refetches the terrain only when its version changes (after each full pass), and draws it
as an image with the same colours and hill-shading as the mini-map. While the live map is on, the
terrain keeps being sampled even with the mini-map turned off. Requests are refused unless the
`Host` is `127.0.0.1` or `localhost` on the right port (which blocks DNS rebinding), and actions are
refused unless the `Origin` is the page itself, so other websites can't drive the game.

### 11. The shop
The game reads `data/shop.toml` once, the first time anything asks for a price, into a list of
rows (name, tagline, price) it keeps for good. The station's board walks that list and shows each
row the site's ship list allows (`ship.toml [items]` already lists the dozer, excavator, hauler…),
and ordering a catalog row that has a price there is a purchase.

So to sell more, the mod builds the list again: it reads `shop.toml` through the game's own file
reader, adds a row per machine, parses it with
the game's own parser, and puts the new list in place of the old one on the game thread. "Free"
sets each row's price to 0. Off again, the list is rebuilt from the file alone. The old list is
left allocated (a few KB per change), because the game may hold a pointer into it that frame.

### 12. Weather and time of day
**Weather** lives in the site: temperature, rain, snowfall, ground wetness and the season, set by
the game's season routine (the one that logs `season: %s chosen at tick …`). **Set season** calls
that routine. **Set the weather myself** writes the figures every tick, which is what the game's
own `site_set weather` row does for a site that sets its weather.

**The sun** is placed by a routine that turns an hour into the light's direction. It takes the
renderer's copy of `look.toml` (`[sun] hour`, `day_minutes`, which is 0, so the sun stands still)
and a mode in which it uses a fixed hour instead. The mod hooks it and, while you set the time,
passes a copy of those settings in that mode with your hour, so the game's own settings are never
written. The cycle's hour comes from the real clock.

### 13. Drilling and dynamite
`rock.toml`'s `[belt]` (the drill and the charges) and `[blast]` are read into the site when it
loads, by a reader the site loader calls with the address of each block. The mod finds that call
for the two offsets, then checks every figure it uses inside the reader: each is loaded from its
place in the block just before the reader names it (`lea rdx, [name]`). While a setting is on, its figure is written
every tick; the site's own figure is kept and put back when it goes off, or taken again when a
site loads.

### 14. Truck bed
When a save loads, the game gives each truck its load back with
`Lay(state, machine, material, m3)`, which finds the machine's container (for the hook truck, the
body it carries), lays the material in it as a settled load and returns the m³ laid. The mod finds
it through that call in the site loader and checks it walks the same machines list as the teleport
code, then calls it on the game thread with the vehicle you're driving. Materials are numbered by
their place in the site's list (`site+0x31D8`, rows of 0x170 bytes, each starting with its name);
the mod reads the names itself, because the game's own by-name lookup ends the program on a name
it doesn't have.

### 15. Roller
The roller's panel reads the ground under the drum with the game's own
`READ(out, state, machine)`, which walks the cells the drum covers and looks each up: a plain
column through `COLUMN(grid, cell)`, a stacked one (an overhang) through a block table. Each cell's
32-byte record keeps its packing in the low 16 bits at `+0x08` (0 loose to 65535), and the panel
shows the average over the cap of the material it reports (`pack_max`, material row `+0x12C`). While
the setting is on, the mod calls `READ` for the roller you drive each tick, catches every cell it
looks up (by hooking the lookup, only during its own call), and raises each one to that cap. It only
runs for a vehicle named `compactor` or `roller` that has a spec and a drum list.

### 16. Update check
On a background thread, with WinHTTP, the mod asks the GitHub API for this repository's latest
release. Nothing
blocks the game, and a failed check just says so in the Updates section.

### 17. Drawing the menu: D3D12 overlay
The game renders through SDL3's GPU API on Direct3D 12. `src/overlay.cpp` creates a throwaway
device and swapchain just to read their vtables, then hooks:

| Function | vtable slot | Why |
|---|---|---|
| `ID3D12CommandQueue::ExecuteCommandLists` | 10 | Capture the game's direct queue |
| `IDXGISwapChain::Present` | 8 | Draw the menu each frame |
| `IDXGISwapChain1::Present1` | 22 | Same, for the other present path |
| `IDXGISwapChain::ResizeBuffers` | 13 | Wait for the GPU before the game resizes |
| `IDXGISwapChain3::ResizeBuffers1` | 39 | Same |

On the first present it sets up its own descriptor heaps, command list and fence, and initialises
Dear ImGui's Win32 and DX12 backends. It also subclasses the game window's `WndProc` for the
hotkeys and to block game input while the menu is open. When the menu is closed, ImGui produces
no draw data and the overlay skips all GPU work.

The game has its own copy of Dear ImGui built in. The mod uses a separate copy inside the DLL, so
the two never share state.

---

## Game internals reference (0.1.0, build 9b728dc85f75)

Addresses assume the exe's default image base `0x140000000`. **The mod doesn't use these numbers
directly.** It finds them by pattern each launch. They're listed for anyone reading the code or
porting to a new game version. Many state offsets moved by about `+0x580` in this update; the
previous build's values are in the git history of this file.

### Functions

| Address | What it is |
|---|---|
| `0x14113F520` | Per-tick simulation update: `Tick(State*)`. **Hooked.** |
| `0x140F98300` | "Re-stand the walker" routine. Not called; used to find the helpers below. |
| `0x140C94740` | `OnFoot(State*)`. Not called; it can trap, see above. |
| `0x140C94530` | `FindWalker(State*, Machine*) → Walker*` |
| `0x140C97BB0` | `GroundHeight(State*, float x, float z) → float` (bounds-checked) |
| `0x14044AAE0` | `PlaceWalker(Walker*, Physics*, const double pos[4], float height)` |
| `0x140EBEE50` | `BumpMoveCounter(State*, int64 machineIndex)` (5-bit per-machine counter) |
| `0x141965380` | Info logger, `printf`-style |
| `0x1418C69A0` | Formatter the logger uses: `(char* buf, size_t n, const char* fmt, va_list)`. **Hooked.** |
| `0x140CC7DC0` | `FindSpotBeside(State*, Vehicle*, const float extents[4], float* x, float* z, float* yaw)`, stations only |
| `0x1407EB510` | `WorldToScreen(Camera*, const double pos[4], float w, float h, float out[2]) → bool` |
| `0x140F43EE0` | Client constructor (play loop and editor). **Hooked** to catch the play client. |
| `0x14083EB20` | Level editor frame function. **Hooked** for the editor's camera. |
| `0x1400B8B30` | The shop list: loads `shop.toml` once, returns `std::vector<Row>` (rows of `0x48`: name, tagline, price `float` at `+0x40`) |
| `0x1400B7420` | Parses `shop.toml` text into that vector |
| `0x1413431C0` | The game's data file reader, `(const std::string* path, std::string* out) → bool` |
| `0x141332C80` | The data folder, `→ const std::string*` |
| `0x140CB3EF0` | Season routine, `(State*, uint8 season)`: 0 summer, 1 fall, 2 winter, 3 spring |
| `0x140BE8DD0` | Sun, `(out, Look*, float seconds, float)`. **Hooked.** |

### State object fields

| Offset | Type | Meaning |
|---|---|---|
| `+0x113A8` | `double` | Balance |
| `+0x113B8` | `double` | Total earned |
| `+0x16B28` | `uint8` | Flag the tick and its caller both read first |
| `+0x13360` | struct | `avatar.toml` settings (below) |
| `+0x14EE0` | `std::vector<Machine*>` | Machines (begin/end at `+0x14EE0` / `+0x14EE8`) |
| `+0x14E10` | `int64` | Index of the first player walker in `machines` |
| `+0x153B4` | `int32` | Local player number |
| `+0x152F0` | `int32` | Mode (`2` while playing) |
| `+0x152EC` | `int32` | Index in `machines` of the machine the local player controls |
| `+0x11BD0` | pointer to `std::vector<Vehicle*>` | Drivable vehicles (checked before you get in) |
| `+0x11A90` | pointer to `std::vector<Vehicle*>` | Stations (searched when respawning at the forward station) |
| `+0x12010` | pointer | Players list |
| `+0x48C0` | struct | Physics system |
| `+0x2B18` … `+0x2B24` | `int32` ×4 | Map rectangle in cells: x, z, width, height |
| `+0x38FC` | `float` | Cell size in metres |
| `+0x814` / `+0x868` / `+0x80C` / `+0x86C` | `float` | Air temperature (C), rain (mm/h), snowfall (m/h), ground wetness |
| `+0x88C` | `uint8` | Season |
| `+0x95C` | `uint8` | A shower or snow spell is on |
| `+0x59D8` … `+0x5A4C` | struct | `rock.toml [blast]`: radius `+0x59D8`, throw_speed `+0x59DC`, crater_radius `+0x5A04`, crater_depth `+0x5A08`, launch_max `+0x5A24` |
| `+0x114FC` … `+0x11520` | struct | `rock.toml [belt]`: reach, depth, drill_s, soft_speed, pick_radius, fire_s, safe_m, max_charges (`int32`, `+0x11518`), wet_m, gone_m |
| `+0x16A58` | `uint32` | Tick counter |

### Machine and camera fields

| Where | Type | Meaning |
|---|---|---|
| machine `+0x08` | `std::string` | Name |
| machine vtable `+0xB0` | function | `GetPosition(double out[4], Machine*)`, safe for every machine type |
| vehicle `+0x1160` | `double[3]` | Position, as `FindSpotBeside` reads it |
| play client `+0x34A80` | camera | Position `double[3]`, then yaw, pitch, fov…; near/far at `+0x30` |
| editor client `+0x1AE80` | camera | Same layout |

### `avatar.toml` block (`state + 0x13360`)

| Offset | Key |
|---|---|
| `+0x00` | `capsule.radius` |
| `+0x0C` | `walk.speed` (m/s) |
| `+0x10` | `walk.acceleration` |
| `+0x14` | `walk.run` (factor) |
| `+0x18` | `walk.sprint` (factor) |

### `look.toml` (the renderer's copy)

| Offset | Meaning |
|---|---|
| `+0x00` | `sun.hour` |
| `+0x0C` | `sun.day_minutes` (0: the sun stands still) |
| `+0x71C` | Mode: `1` uses the fixed hour at `+0x720` |
| `+0x72C` | The site's own hour (NaN: none) |

### Walker fields

| Offset | Type | Meaning |
|---|---|---|
| `+0xE80` | `double[3]` | Body position x, y, z |
| `+0xED0` | `float` | Height passed to `PlaceWalker` |
| `+0xF40` | `int32` | Seat; negative = on foot |

### Saves and data
- Saves live in `%APPDATA%\Dirt Town\` and start with the magic `DIGSAVE`.
- Game data is packed in `data.pack` (magic `DIGP`) and is TOML underneath.

---

## Updating the mod after a game update

When an update breaks a feature, the log says which pattern failed, for example:

```
teleport: place signature: 0 match(es), need exactly 1
```

To fix it:

1. Open the new `dirttown.exe` in a disassembler (Ghidra, IDA, Binary Ninja, x64dbg).
2. Find the function again. The **log strings** the game prints nearby are the quickest way in.
   Each source file's header comment says which strings and instructions each pattern came from.
   For example, the code that logs `"credits: %s paid %.2f at tick %d, %.2f in the account"` reads
   the balance field, and the "re-stand the walker" routine contains
   `"net: the walker stood again at (%.2f, %.2f)…"`.
3. Update the pattern (keep wildcards on addresses, offsets and stack sizes) and check it matches
   **exactly once**.
4. Rebuild, run, and check the log reports the feature as found.

Lessons from the 2026-12-07 update, which broke five patterns:
- **A function's own start changes more often than the code that calls it.** The tick's prologue
  lost a saved register, while its caller stayed byte-for-byte the same. The mod now finds the tick
  through the call, then checks the target.
- **Register choices move around.** Patterns now wildcard register bytes where only the offsets
  matter.
- **Keep patterns short around the bytes you need.** The compiler inserted one instruction into the
  middle of the old run-speed pattern.
- **Check you hooked the right thing.** A function that looks right can belong to the level editor.
  Its strings give it away.

---

## Project layout

```
.
├── build.sh              Build script (MinGW-w64): the mod and the installer
├── VERSION               The mod's version (title bar)
├── docs/screenshots/     The menu's tabs, for this README
├── installer/
│   ├── installer.cpp     The installer: find the game, install, update, uninstall
│   ├── installer.rc      Resources (the manifest)
│   └── installer.manifest  Common controls v6, DPI awareness, runs without admin
├── src/
│   ├── main.cpp          DllMain, start-up thread
│   ├── proxy.cpp         version.dll export forwarding
│   ├── version.def       Export table
│   ├── sig.cpp/.h        Signature scanning helpers
│   ├── game.cpp/.h       Tick hook, money
│   ├── speed.cpp/.h      Run speed multiplier
│   ├── teleport.cpp/.h   Teleport, teleport to machine, where the player is
│   ├── spots.cpp/.h      Saved spots, map/save detection via the game's log
│   ├── minimap.cpp/.h    Mini-map: terrain sampling, drawing, settings
│   ├── waypoints.cpp/.h  Waypoint routes, the hologram, the Waypoints tab
│   ├── camera.cpp/.h     The game's camera and world-to-screen, for drawing in 3D
│   ├── livemap.cpp/.h    Live map: local HTTP server, state and terrain for the page
│   ├── livemap.html      The live map page (built into the DLL)
│   ├── overlay.cpp/.h    D3D12 overlay, input capture
│   ├── shop.cpp/.h       The station shop: the game's machines, free shop
│   ├── weather.cpp/.h    Season, weather and the time of day (the World tab)
│   ├── blast.cpp/.h      Drilling and dynamite figures
│   ├── truckload.cpp/.h  Filling the truck's bed
│   ├── compact.cpp/.h    The roller's 100% packing
│   ├── keys.cpp/.h       Rebindable keys
│   ├── updates.cpp/.h    The update check
│   ├── menu.cpp/.h       The ImGui menu
│   └── log.cpp/.h        mod-menu.log and the "Mod Menu Files" folder
└── third_party/
    ├── imgui/            Dear ImGui (submodule)
    └── minhook/          MinHook (submodule)
```

---

## Contributing

Issues and pull requests are welcome, especially:

- **Bug reports**, especially on setups other than a standard Steam install on Windows 10/11.
- **Fixes after game updates** (new patterns).
- Tested build steps for Windows / MSYS2.

When reporting a problem, please include:
- your game version (shown in the game's menus) and Windows version,
- `Mod Menu Files\mod-menu.log`,
- what you did and what happened.

**Ground rules for new features:**
- Find everything by pattern. No hard-coded addresses.
- Change game state only from the tick hook (queue requests from the menu).
- Fail safe: if a pattern doesn't match exactly once, disable the feature and log why.
- Prefer calling the game's own functions over writing memory the game would overwrite.

---

## Credits and licenses

- [Dear ImGui](https://github.com/ocornut/imgui) by Omar Cornut and contributors, MIT License.
- [MinHook](https://github.com/TsudaKageyu/minhook) by Tsuda Kageyu, BSD 2-Clause License.

Their licenses are in their submodule folders.

Thanks to the [Dirt Town Mod Loader](https://github.com/veilednet/DirtTownModLoader) (MIT): its
source showed where the game reads its data files, which is how the shop works. None of its code
is included here.

Dirt Town and its assets belong to their developers. This repository contains no game code
or assets, only the mod's own source.

**License for this project:** [MIT](LICENSE). Copyright (c) 2026 JEwaldt27.
