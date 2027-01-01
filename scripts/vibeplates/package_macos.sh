#!/bin/bash
#
# Copyright (C) 2027 Curtin University
#
# This file is part of VibePlates, a fork of GPlates.
#
# VibePlates is free software; you can redistribute it and/or modify it under
# the terms of the GNU General Public License, version 2, as published by
# the Free Software Foundation.
#
# VibePlates is distributed in the hope that it will be useful, but WITHOUT
# ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
# FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License
# for more details.
#
# Makes the downloadable VibePlates for macOS: a disk image with an app that has everything inside.
#
#     scripts/vibeplates/package_macos.sh <work folder>
#
# The app is built in <work folder> with GPlates' conda recipe (env.macOS.yml), not with Homebrew: Homebrew's
# libraries only run on the macOS version they were installed on, conda's run on macOS 11 and later. Running
# the script again continues where it stopped. It needs conda and the Xcode command-line tools.
#
# The app is signed "ad hoc", without an Apple Developer ID, so macOS asks the user to allow it the first time
# (System Settings > Privacy & Security > Open Anyway).
#
set -euo pipefail

[ $# -eq 1 ] || { echo "usage: $0 <work folder>"; exit 2; }
SOURCE=$(cd "$(dirname "$0")/../.." && pwd -P)
mkdir -p "$1"
WORK=$(cd "$1" && pwd -P)
VERSION=$(sed -n 's/^set(VIBEPLATES_VERSION \(.*\))$/\1/p' "$SOURCE/cmake/modules/VersionRelease.cmake")
MACOS=11.0
ENVIRONMENT=$WORK/env
BUILD=$WORK/build
APP=$WORK/image/VibePlates.app
IMAGE=$WORK/VibePlates-$VERSION-macOS-$(uname -m).dmg

eval "$(conda shell.bash hook)"
if [ ! -d "$ENVIRONMENT" ]; then
	echo "== Libraries"
	# conda's Python 3.15 has no shared library to put in the app.
	sed 's/^\( *- python\)$/\1=3.14/' "$SOURCE/env.macOS.yml" > "$WORK/env.yml"
	conda env create -y -q -p "$ENVIRONMENT" -f "$WORK/env.yml"
fi
set +u; conda activate "$ENVIRONMENT"; set -u

echo "== Build"
# The file prefix map keeps the folder names of this computer out of the app.
cmake -S "$SOURCE" -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release \
	-DCMAKE_OSX_DEPLOYMENT_TARGET=$MACOS -DCMAKE_IGNORE_PREFIX_PATH=/opt/homebrew \
	-DCMAKE_CXX_FLAGS="-ffile-prefix-map=$SOURCE/= -ffile-prefix-map=$BUILD/= -ffile-prefix-map=$ENVIRONMENT/=" \
	-DGPLATES_USE_PRECOMPILED_HEADERS=ON > "$WORK/configure.log"
cmake --build "$BUILD" --target gplates

echo "== Put everything in the app"
rm -rf "$WORK/image"
cmake --install "$BUILD" --prefix "$WORK/image" > "$WORK/install.log" 2>&1
# Folder names of this computer in Python's own build settings, which only matter for compiling extensions.
grep -rlI "$WORK" "$APP/Contents/Resources" | while IFS= read -r FILE; do
	sed -i '' "s#$ENVIRONMENT#/usr/local#g; s#$WORK#/usr/local#g" "$FILE"
done
find "$APP" -name "__pycache__" -type d -prune -exec rm -rf {} +

echo "== Licences of the libraries"
python - "$ENVIRONMENT" "$APP" <<'PYTHON'
import json, os, shutil, sys
from pathlib import Path

environment, app = Path(sys.argv[1]), Path(sys.argv[2])
in_app = {name for _, _, names in os.walk(app) for name in names if name.endswith((".dylib", ".so"))}
licences = app / "Contents/Resources/third_party_licences"
lines = []
for record in sorted((environment / "conda-meta").glob("*.json")):
	package = json.loads(record.read_text())
	in_package = {os.path.basename(name) for name in package["files"]}
	# Python's own library files, and the header-only libraries, count too.
	if not (in_package & in_app or package["name"] in ("python", "cgal-cpp", "libboost-headers", "libgdal-core", "proj")):
		continue
	lines.append(f"{package['name']} {package['version']}: {package.get('license', 'see its folder')}")
	texts = Path(package.get("extracted_package_dir", "")) / "info/licenses"
	if texts.is_dir():
		shutil.copytree(texts, licences / package["name"])
	else:
		print("   no licence text for", package["name"])
licences.mkdir(parents=True, exist_ok=True)
(licences / "README.txt").write_text(
	"VibePlates contains these libraries, from https://conda-forge.org. Each folder has the licence of one.\n\n"
	+ "\n".join(lines) + "\n")
print("  ", len(lines), "libraries")
PYTHON

echo "== Check the libraries"
PROBLEMS=0
while IFS= read -r FILE; do
	file -b "$FILE" | grep -q "Mach-O" || continue
	while IFS= read -r FOLDER; do
		install_name_tool -delete_rpath "$FOLDER" "$FILE" 2> /dev/null
	done < <(otool -l "$FILE" | awk '/LC_RPATH/ {getline; getline; print $2}' | grep -E '^/' | sort -u || true)
	if otool -L "$FILE" | tail -n +2 | awk '{print $1}' | grep -E '^/' | grep -v -E '^/(System|usr/lib)/'; then
		echo "   is used by $FILE, but is not in the app"; PROBLEMS=1
	fi
	NEEDS=$(otool -l "$FILE" | awk '/minos/ {print $2; exit}')
	if [ -n "$NEEDS" ] && [ "$(printf '%s\n' "$NEEDS" $MACOS | sort -V | tail -1)" != "$MACOS" ]; then
		echo "$FILE needs macOS $NEEDS"; PROBLEMS=1
	fi
done < <(find "$APP" -type f \( -perm -u+x -o -name "*.dylib" -o -name "*.so" \))
[ $PROBLEMS -eq 0 ] || exit 1

echo "== Sign and make the disk image"
codesign --force --deep --sign - "$APP" 2> /dev/null
codesign --verify --deep --strict "$APP"
ln -s /Applications "$WORK/image/Applications"
cp "$SOURCE/COPYING" "$WORK/image/Licence (GPL version 2).txt"
cat > "$WORK/image/Read me first.txt" <<TEXT
VibePlates $VERSION for macOS $MACOS or later, Apple Silicon

1. Drag VibePlates to the Applications folder and open it.
2. macOS will say that it cannot check the app, because it is not signed with a paid Apple developer account.
   Close the message, go to System Settings > Privacy & Security, scroll down and click Open Anyway.
   This is needed only the first time.

VibePlates is an unofficial fork of GPlates and is free software under the GNU General Public License,
version 2. It comes with no warranty. The licences of the libraries inside it are in
VibePlates.app/Contents/Resources/third_party_licences. The source code of this version is at
https://github.com/yebo-liu/VibePlates/releases/tag/VibePlates-$VERSION
TEXT
hdiutil create -quiet -volname "VibePlates $VERSION" -srcfolder "$WORK/image" -format ULFO -ov "$IMAGE"
echo "$IMAGE"
