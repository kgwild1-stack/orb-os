# Gift Orb release gift-v7: 2.18.01-gift7

Every gift Orb is loaded from these four files, never from a fresh build, so later code
changes cannot creep into the gifts (docs/gift-orb-release.md). Part of this fork.

| | |
|---|---|
| Version | `2.18.01-gift7` |
| Source | branch `ota-v1`, commit `38c24fc` |
| Saved | 2026-12-16, by tools/save_gift_release.py |

Built from `38c24fc` plus uncommitted changes (not yet committed when saved): everything in
gift-v6 (the Home Screen guide on the Orb's Phone screen and in the phone app), plus the fixes
from Kevin's gift6 test on 2026-12-16: Safari's menu drawn as three lines inside the address bar
at its left (Orb pictures, phone app, box card), and the Orb's guide waits for the knob
("Turn the knob for the next step") instead of moving on every 6 seconds. FW_VERSION gift7 /
FW_UPDATE_SEQ 9. Commit them before relying on the hash above.

## Where each file goes

| File | Address |
|---|---|
| `bootloader.bin` | `0x0` |
| `partitions.bin` | `0x8000` |
| `boot_app0.bin` | `0xe000` |
| `firmware.bin` | `0x10000` |

A NEW gift Orb is loaded with `Make Gift Orb.command` (tools/make_gift_orb.py), which erases
the chip on purpose and writes the starting state itself. On an Orb someone already uses,
write only these four files, never `erase_flash` and never a merged image, so its settings
and looks stay.

## Room left

The firmware slot is 6,553,600 bytes and this firmware is 4,873,584, so 1640 KB to spare.
