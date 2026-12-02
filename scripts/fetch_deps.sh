#!/usr/bin/env bash
# Fetch pinned third-party sources into third_party/ (git-ignored). TR-04/TR-15: libcurl, nlohmann/json, SQLite.
# Hashes were recorded from the first download (trust-on-first-use); PGP signatures were not verified.
set -euo pipefail
mkdir -p "$(dirname "$0")/../third_party"
cd "$(dirname "$0")/../third_party"
get() { # name url sha256 file
  if [ ! -f "$4" ]; then curl -sSL -o "$4.tmp" "$2"; echo "$3  $4.tmp" | sha256sum -c - >/dev/null || { echo "hash mismatch for $4"; rm -f "$4.tmp"; exit 1; }; mv "$4.tmp" "$4"; fi
}
get json  https://github.com/nlohmann/json/releases/download/v3.11.3/json.hpp  9bea4c8066ef4a1c206b2be5a36302f8926f7fdc6087af5d20b417d0cf103ea6 json.hpp
get sqlite https://www.sqlite.org/2024/sqlite-amalgamation-3460100.zip  77823cb110929c2bcb0f5d48e4833b5c59a8a6e40cdea3936b99e199dbbe5784 sqlite.zip
get curl  https://curl.se/download/curl-8.10.1.tar.xz  73a4b0e99596a09fa5924a4fb7e4b995a85fda0d18a2c02ab9cf134bebce04ee curl.tar.xz
[ -d sqlite ] || { unzip -q sqlite.zip && mv sqlite-amalgamation-3460100 sqlite; }
[ -d curl ] || { tar xf curl.tar.xz && mv curl-8.10.1 curl; }
mkdir -p nlohmann && cp -f json.hpp nlohmann/json.hpp
echo "deps ready"
