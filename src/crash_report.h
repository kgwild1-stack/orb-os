#pragma once
// The last crash this Orb saved, readable over Wi-Fi (this fork, 2026-12-17). Part of this
// fork, not Zion's.
//
// When the firmware crashes, the chip writes a "core dump" into the `coredump` partition
// (partitions_16MB_ota.csv) before it restarts. It stays there until it is read and cleared,
// across restarts, power cuts and Wi-Fi updates. Nothing read it before this file.
//
//   GET  theorb.local/crash        JSON: was a crash saved, in which task, at which addresses
//   POST theorb.local/crash/clear  forget it (after it has been read)
//
// The addresses only mean something next to the build that crashed: its firmware.elf, saved
// for every release in "Orb Hub Data/firmware-maps" and matched by "elf" (the first hex
// characters of that file's SHA-256, which every build carries inside itself). The Orb Hub's
// Crash reports box turns them into function names and source lines.
class WebServer;

namespace crash_report {

// Early in setup(): looks once whether a crash is saved, and says so in the log.
void boot();

// True if a crash was saved when the Orb started (and has not been cleared since).
bool saved();

// theorb.local/crash and /crash/clear.
void register_web(WebServer &web);

}  // namespace crash_report
