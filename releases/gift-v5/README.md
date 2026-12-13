# Gift Orb release gift-v5: 2.18.01-gift5

Every gift Orb is loaded from these four files, never from a fresh build, so later code
changes cannot creep into the gifts (docs/gift-orb-release.md). Part of this fork.

| | |
|---|---|
| Version | `2.18.01-gift5` |
| Source | branch `ota-v1`, commit `7c9dda6` |
| Saved | 2026-12-12, by tools/save_gift_release.py |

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

The firmware slot is 6,553,600 bytes and this firmware is 4,377,536, so 2125 KB to spare.
