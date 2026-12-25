#!/bin/zsh
set -eu
cd "$(dirname "$0")"
mkdir -p Build/Checks
/usr/bin/xcrun --sdk macosx swiftc -swift-version 5 -parse-as-library RotatingBlack/Core/Catalog.swift Tests/TransferChecks.swift -o Build/Checks/TransferChecks
./Build/Checks/TransferChecks
