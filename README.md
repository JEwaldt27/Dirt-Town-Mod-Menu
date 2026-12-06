# Dirt Town Mod Menu

An in-game mod menu for Dirt Town (built against version 0.1.0, build `32f1c090b71d`).
Press **Insert** or **F7** in game to open it.

| Tab | What it does |
|---|---|
| **Money** | Add, remove (optionally stopping at $0) or set your balance. |
| **Player** | Run speed multiplier (0.25× to 10×) for walking, running and sprinting, optionally scaling acceleration too. |
| **Teleport** | Shows your position. Go to X/Z, nudge ±X/±Z, jump to the map centre. Saved spots are kept per map and per game save. |

Use it single-player or as the host: in multiplayer the host owns money and positions.
Movement features work on foot only.

## Install

1. Build it (below), or take a `version.dll` someone built for you.
2. Copy `build/version.dll` next to `dirttown.exe`.
3. Start the game. A `Mod Menu Files` folder appears next to the exe with:
   - `mod-menu.log`: what the mod found at startup and every action it took. Check this first if something doesn't work.
   - `mod-menu-spots.txt`: your saved teleport spots.

To uninstall, delete `version.dll`. Back up `%APPDATA%\Dirt Town\` (your saves) before trying mods.

## Build

Cross-compiled from Linux with MinGW-w64:

```sh
git clone --recurse-submodules <this repo>
# or, in an existing clone: git submodule update --init
sudo apt-get install g++-mingw-w64-x86-64-posix
bash build.sh        # -> build/version.dll
```

## How it works

- **Loading:** the game imports `VERSION.dll`, so Windows loads `version.dll` from the game folder
  first. `src/proxy.cpp` forwards every export to the real System32 DLL, then the mod starts a
  thread that installs its hooks (MinHook).
- **Finding things:** every game address and struct offset is found by **byte signature** and
  read out of the game's own instructions, never hard-coded. After a game update, a feature
  whose signature no longer matches turns itself off and says so in the log; the rest keep working.
- **Game thread:** the per-tick simulation update is hooked (`src/game.cpp`). Money, speed and
  teleport changes are queued from the menu and applied at the start of the next tick, on the
  game's own thread.
- **Overlay:** `src/overlay.cpp` hooks DXGI `Present`/`ResizeBuffers` and D3D12
  `ExecuteCommandLists` and draws Dear ImGui over the game's D3D12 swapchain.

| File | Purpose |
|---|---|
| `src/game.cpp` | Tick hook, money (balance is a `double` in the game state) |
| `src/speed.cpp` | Scales `walk.speed` / `walk.acceleration` from `avatar.toml` in the game state |
| `src/teleport.cpp` | Repeats the game's own "re-stand the walker" steps with a new X/Z |
| `src/spots.cpp` | Saved spots; learns the current site and save from the game's log lines |
| `src/menu.cpp` | The ImGui menu |
| `src/overlay.cpp` | D3D12 overlay and input capture |
| `src/sig.cpp` | Signature scanning |
| `src/proxy.cpp`, `src/version.def` | `version.dll` proxy |

Each source file's header comment lists the game code it relies on (addresses as of 0.1.0).
