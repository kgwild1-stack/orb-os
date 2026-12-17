# Gift Orb release gift-v6: 2.18.01-gift6

Every gift Orb is loaded from these four files, never from a fresh build, so later code
changes cannot creep into the gifts (docs/gift-orb-release.md). Part of this fork.

| | |
|---|---|
| Version | `2.18.01-gift6` |
| Source | branch `ota-v1`, commit `38c24fc` |
| Saved | 2026-12-16, by tools/save_gift_release.py |

Built from `38c24fc` plus uncommitted changes (not yet committed when saved): the Home Screen
guide on the Orb's Phone screen and in the phone app (phone_qr.cpp, phone_page.cpp, web/phone,
src/home_guide_pics.h), FW_VERSION gift6 / FW_UPDATE_SEQ 8. Commit them before relying on the hash above.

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

The firmware slot is 6,553,600 bytes and this firmware is 4,873,264, so 1640 KB to spare.
