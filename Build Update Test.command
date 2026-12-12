#!/bin/bash
# Builds the update-work firmware (branch ota-v1) on this Mac. Builds only: never touches an Orb.
# Writes everything to build-log.txt and the last line to build-status.txt (BUILD OK / BUILD FAILED),
# so Claude can read the result. Part of this fork, not Zion's tooling.
cd "$(dirname "$0")" || exit 1
PIO="$(command -v pio || true)"
[ -z "$PIO" ] && [ -x "$HOME/.platformio/penv/bin/pio" ] && PIO="$HOME/.platformio/penv/bin/pio"
echo "BUILDING $(date)" > build-status.txt
# What the prebuilt framework was configured with (rollback, OTA), for Claude to read.
{ for f in "$HOME"/.platformio/packages/framework-arduinoespressif32-libs/esp32s3/sdkconfig \
           "$HOME"/.platformio/packages/framework-arduinoespressif32-libs/esp32s3/include/sdkconfig.h; do
    [ -f "$f" ] && { echo "== $f"; grep -E "ROLLBACK|APP_ANTI|OTA|SECURE_SIGNED|BOOTLOADER_LOG|PARTITION_TABLE" "$f"; }; done
  ls "$HOME"/.platformio/packages/ | grep -i -E "framework|esptool"; } > build-info.txt 2>&1
if [ -z "$PIO" ]; then echo "BUILD FAILED: PlatformIO (pio) not found" > build-status.txt; exit 1; fi
if "$PIO" run -e esp32-s3-amoled-175 > build-log.txt 2>&1; then
  SZ=$(stat -f%z .pio/build/esp32-s3-amoled-175/firmware.bin)
  echo "BUILD OK $(date) firmware.bin $SZ bytes, commit $(git rev-parse --short HEAD)" > build-status.txt
else
  echo "BUILD FAILED $(date) (see build-log.txt)" > build-status.txt
fi
cat build-status.txt
exit 0
