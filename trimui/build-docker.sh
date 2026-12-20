#!/bin/sh
# Builds ROLL for the stock TrimUI system (ARM64), on older Debian so it runs on the system's libraries.
set -e
cd "$(dirname "$0")/.."
docker run --rm --platform linux/arm64 -v "$PWD":/src -w /src debian:bullseye sh -c '
  rm -f /etc/apt/sources.list.d/*
  try() {
    printf "%s\n" "$@" > /etc/apt/sources.list
    apt-get -o Acquire::Check-Valid-Until=false update -qq &&
    apt-get install -y -qq gcc make libsdl2-dev >/dev/null
  }
  try "deb http://deb.debian.org/debian bullseye main" "deb http://archive.debian.org/debian-security bullseye-security main" ||
  try "deb http://archive.debian.org/debian bullseye main" "deb http://archive.debian.org/debian-security bullseye-security main" ||
  { echo "no working package source for bullseye"; exit 1; }
  make clean && make trimui'
