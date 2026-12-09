#!/usr/bin/env bash
# Cross-compiles version.dll (the mod) and its installer with MinGW-w64.
# Output: build/version.dll, build/DirtTownModInstaller.exe
set -euo pipefail
cd "$(dirname "$0")"
CXX=${CXX:-x86_64-w64-mingw32-g++-posix}
CC=${CC:-x86_64-w64-mingw32-gcc-posix}
IMGUI=third_party/imgui
MH=third_party/minhook
mkdir -p build/obj build/gen

# The mod's version: the VERSION file, shown in the menu's title bar and written into mod.toml.
VERSION=$(tr -d ' \r\n' < VERSION)
printf '#pragma once\n#define MOD_VERSION "%s"\n' "$VERSION" > build/gen/mod_version.h
sed "s/^version = \".*\"/version = \"$VERSION\"/" loader/mod.toml > build/gen/mod.toml

# The live map page, built into the DLL as a string.
{ printf 'static const char kLiveMapHtml[] = R"HTML('; cat src/livemap.html; printf ')HTML";\n'; } > build/gen/livemap_html.h

CFLAGS="-O2 -Ibuild/gen -I$IMGUI -I$IMGUI/backends -I$MH/include -DWIN32_LEAN_AND_MEAN -DNOMINMAX -D_WIN32_WINNT=0x0A00"

objs=()
for f in $MH/src/buffer.c $MH/src/hook.c $MH/src/trampoline.c $MH/src/hde/hde64.c; do
  o=build/obj/$(basename "$f").o; $CC $CFLAGS -c "$f" -o "$o"; objs+=("$o")
done
for f in $IMGUI/imgui.cpp $IMGUI/imgui_draw.cpp $IMGUI/imgui_tables.cpp $IMGUI/imgui_widgets.cpp \
         $IMGUI/backends/imgui_impl_win32.cpp $IMGUI/backends/imgui_impl_dx12.cpp src/*.cpp; do
  o=build/obj/$(basename "$f").o; $CXX -std=c++17 $CFLAGS -c "$f" -o "$o"; objs+=("$o")
done

$CXX -shared -o build/version.dll "${objs[@]}" src/version.def \
  -static -static-libgcc -static-libstdc++ -s \
  -ld3d12 -ld3dcompiler_47 -ldxgi -ldxguid -luuid -ldwmapi -limm32 -lgdi32 -lws2_32 -lshell32 -lwinhttp
echo "built build/version.dll ($VERSION)"

# The same DLL as a Mod Loader code mod: unzip into the game folder, or drop mods\mod_menu into its mods folder.
rm -rf build/loader-mod && mkdir -p build/loader-mod/mods/mod_menu
cp build/version.dll build/loader-mod/mods/mod_menu/DirtTownModMenu.dll
cp build/gen/mod.toml build/loader-mod/mods/mod_menu/mod.toml
echo "built build/loader-mod/mods/mod_menu"

# The installer: it writes loader/mod.toml itself when it installs under the Mod Loader.
{ printf 'static const char kModToml[] = R"TOML('; cat build/gen/mod.toml; printf ')TOML";\n'; } > build/gen/mod_toml.h
# The installer: a small GUI that copies version.dll (kept next to it) into the game folder.
x86_64-w64-mingw32-windres installer/installer.rc -O coff -o build/obj/installer_res.o
$CXX -std=c++17 -O2 -Ibuild/gen -municode -mwindows -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -DNOMINMAX \
  installer/installer.cpp build/obj/installer_res.o -o build/DirtTownModInstaller.exe \
  -static -s -lcomctl32 -lole32 -luuid -lshell32
echo "built build/DirtTownModInstaller.exe"
