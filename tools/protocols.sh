#!/bin/sh
# Write the Wayland protocol code in native/protocol: sh tools/protocols.sh
set -e
cd "$(dirname "$0")/../native/protocol"
from=${WAYLAND_PROTOCOLS:-$(pkg-config --variable=pkgdatadir wayland-protocols)}
make() {
  wayland-scanner --strict client-header "$from/$1" "$2.h"
  wayland-scanner --strict private-code "$from/$1" "$2.c"
}
make stable/xdg-shell/xdg-shell.xml xdg-shell
make stable/viewporter/viewporter.xml viewporter
make stable/tablet/tablet-v2.xml tablet
make staging/fractional-scale/fractional-scale-v1.xml fractional-scale
make staging/cursor-shape/cursor-shape-v1.xml cursor-shape
make staging/xdg-activation/xdg-activation-v1.xml xdg-activation
make unstable/xdg-decoration/xdg-decoration-unstable-v1.xml xdg-decoration
make unstable/primary-selection/primary-selection-unstable-v1.xml primary-selection
make unstable/text-input/text-input-unstable-v3.xml text-input
