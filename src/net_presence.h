#pragma once
// Makes sure the home network knows where the Orb is. Part of this fork, not Zion's
// firmware: see OUR-NOTES.md.
//
// After every restart, the Orb was on WiFi and fetching from the internet within ten seconds,
// yet nothing on the home network could reach it, not even a ping, for 45 to 95 seconds
// (measured on a TP-Link Deco mesh, 2026-12-01). Mesh units learn where a device is from the
// traffic it sends towards them, and an Orb that only talks to the internet does not tell the
// unit the phone is on. The phone app sat waiting through every look change.
//
// Two things, every second for the Orb's first 30 seconds on a network, then every 30 seconds,
// and again from the start after any reconnect or new address:
//   - a gratuitous ARP ("this address is at this device"), one broadcast frame. This fixed the
//     unit the Orb itself is on (restarts went from 45-95 s to 12 s);
//   - a one-byte hello straight to each phone that used the app recently. A mesh often answers
//     broadcasts itself rather than passing them on, so the unit a phone is on never heard the
//     ARP and kept the Orb unreachable from that phone for ~90 s after a power cut. A message
//     addressed to the phone has to travel through that phone's own unit, which learns the
//     Orb's whereabouts from it at once.
//
// main.cpp calls net_presence::tick() from loop(); the phone app's web routes call
// noteClient() with each caller's address (phone_page.cpp).
#include <stdint.h>

namespace net_presence {

void tick();

// A phone (or computer) just used the Orb's app from this IPv4 address (lwIP byte order, as
// IPAddress's uint32_t gives it). Remembered across restarts: the last few, newest first.
void noteClient(uint32_t ip);

}  // namespace net_presence
