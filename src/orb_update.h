#pragma once
// Wi-Fi updates for the gift Orbs (this fork, ota-v1, 2026-12-12). Part of this fork, not Zion's.
//
// The Orb PULLS its updates; nothing can push one to it. Once a night (and when asked from
// theorb.local/ota) it reads a small signed manifest from the update site. If the manifest
// names a newer build for this Orb, or a card file it is missing, the Orb restarts into a
// lean "update mode" before any screen or look is loaded, downloads everything, checks every
// byte against the manifest, writes the firmware into the OTHER slot and restarts into it.
//
// Safety, in the order it applies:
//   - The manifest must carry a valid ECDSA P-256 signature from the key in "Orb Update Key"
//     on Kevin's Mac. Anything else is ignored, whoever serves it.
//   - Every file's size and SHA-256 must match the signed manifest before it is used.
//   - The running firmware is never touched: the new one goes into the spare slot.
//   - A new firmware is only kept after it has run for a while (see confirm rules in the .cpp).
//     If it crashes or restarts before that, the chip's own bootloader goes back to the old
//     one by itself. A build that fails three times is not tried again.
//   - Settings, Wi-Fi and the alarm live in NVS, which an update never writes.
//   - No install while an alarm or the kitchen timer is due, ringing or running.
class WebServer;

namespace orb_update {

// Early in setup(), after the card is mounted and before any screen is built. Records how
// the last update went, and if an update was asked for, runs update mode (which always ends
// in a restart). Returns only when there is nothing to do.
void boot_hook();

// From loop(). Cheap: compares the clock unless a check is due. A check is one small HTTPS
// fetch; installing restarts the Orb.
void tick();

// theorb.local/ota: status, "Check now", "Install now". /ota/status is JSON for tools.
void register_web(WebServer &web);

// One line for logs and the settings page.
const char *status_line();

}  // namespace orb_update
