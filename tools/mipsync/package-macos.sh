#!/bin/bash
# Mipsync: package this fork as the editor's bundled PS1 runtime.
#
#   tools/mipsync/package-macos.sh <out> [<psn00bsdk>]
#
# <out>/emulator/PCSX-Redux.app   the emulator with its dylibs
# <out>/emulator/MIPSYNC_BRIDGE   marks support for -mipsync-shm
# <out>/bios/openbios.bin         OpenBIOS, built from src/mips/openbios
# <out>/LICENSE-*.txt, BUILD.txt  licenses and the source revision
#
# OpenBIOS needs a mipsel-none-elf GCC: pass the PSn00bSDK root, or have one
# on PATH. Requires Homebrew packages: see the Makefile's PACKAGES, plus
# dylibbundler.
set -euo pipefail
here="$(cd "$(dirname "$0")/../.." && pwd)"
out="$(mkdir -p "$1" && cd "$1" && pwd)"
[ $# -ge 2 ] && export PATH="$2/bin:$PATH"
export PKG_CONFIG_PATH="/opt/homebrew/opt/curl/lib/pkgconfig:${PKG_CONFIG_PATH:-}"
cd "$here"

# The C shell: the default psyqo shell needs a MIPS C++ compiler.
# The shell first: openbios links its binary, and parallel make can race it.
make -C src/mips/shell shell_data.o >/dev/null
make -C src/mips/openbios -j"$(sysctl -n hw.ncpu)" OPENBIOS_SHELL=shell >/dev/null
make -j"$(sysctl -n hw.ncpu)" pcsx-redux >/dev/null

stage="$out.staging"
rm -rf "$stage"
mkdir -p "$stage/emulator" "$stage/bios"
app="$stage/emulator/PCSX-Redux.app"
# What `make install` puts in share/, without its Linux desktop icon.
share="$app/Contents/Resources/share/pcsx-redux"
mkdir -p "$app/Contents/MacOS" "$share/fonts" "$share/i18n" "$share/resources"
cp pcsx-redux "$app/Contents/MacOS/PCSX-Redux"
# -x keeps the global symbols: libluv looks up Lua in the executable.
strip -x "$app/Contents/MacOS/PCSX-Redux"
cp third_party/noto/* "$share/fonts/"
cp i18n/*.po "$share/i18n/"
cp resources/*.ico resources/*.lua "$share/resources/"
cp src/mips/openbios/openbios.bin "$app/Contents/Resources/share/pcsx-redux/resources/"
plist=/usr/libexec/PlistBuddy
for entry in "CFBundleDisplayName string PCSX-Redux" "CFBundleExecutable string PCSX-Redux" \
             "CFBundleIdentifier string com.mipsync.pcsx-redux" "CFBundleName string PCSX-Redux" \
             "CFBundlePackageType string APPL" "CFBundleInfoDictionaryVersion string 6.0" \
             "NSHighResolutionCapable bool true" "LSMinimumSystemVersion string 11.0"; do
    $plist "$app/Contents/Info.plist" -c "add $entry" >/dev/null
done
dylibbundler -od -b -x "$app/Contents/MacOS/PCSX-Redux" -d "$app/Contents/Frameworks/" -p @rpath >/dev/null
install_name_tool -add_rpath @loader_path/../Frameworks "$app/Contents/MacOS/PCSX-Redux"
codesign --force --deep --sign - "$app" >/dev/null 2>&1

cp src/mips/openbios/openbios.bin "$stage/bios/"
cp LICENSE "$stage/LICENSE-PCSX-Redux.txt"
cp LICENSES.md "$stage/LICENSES-PCSX-Redux-dependencies.md"
cat > "$stage/LICENSE-OpenBIOS.txt" <<'LIC'
OpenBIOS is part of PCSX-Redux's nugget tree (src/mips/openbios) and is
distributed under the MIT License:

LIC
sed -n '/^MIT License/,/^SOFTWARE\./p' src/mips/openbios/main/main.c >> "$stage/LICENSE-OpenBIOS.txt"
touch "$stage/emulator/MIPSYNC_BRIDGE"
{
    echo "PCSX-Redux (Mipsync fork) for macOS $(uname -m)"
    echo "Source: $(git config --get remote.mipsync.url 2>/dev/null || echo pcsx-redux-mipsync) branch mipsync"
    echo "Commit: $(git rev-parse HEAD)$(git diff --quiet || echo ' (with local changes)')"
    echo "Upstream: https://github.com/grumpycoders/pcsx-redux"
} > "$stage/BUILD.txt"
rm -rf "$out"
mv "$stage" "$out"
echo "PS1 runtime ready: $out"
