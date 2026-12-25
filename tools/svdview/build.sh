#!/bin/bash
# Builds svdview_<version>.jar next to this script. Needs a JDK (17 or newer) and an Eclipse with CDT to compile against.
#
#   ./build.sh <eclipse folder>/plugins
set -e -o pipefail

[ -d "$1" ] || { echo "usage: $0 <eclipse folder>/plugins" >&2; exit 1; }
plugins=$(cd "$1" && pwd)
cd "$(dirname "$0")"
jar=svdview_$(sed -n 's/^Bundle-Version: *\([0-9.]*\).*/\1/p' META-INF/MANIFEST.MF).jar

rm -rf build
mkdir build
javac --release 17 -d build -cp "$plugins/*" src/svdview/*.java
jar cfm "$jar" META-INF/MANIFEST.MF plugin.xml -C build . src
echo "$jar"
