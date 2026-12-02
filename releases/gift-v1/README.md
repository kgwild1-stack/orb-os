# Gift Orb version one: 2.18.01-gift1

Every gift Orb is loaded from these four files, never from a fresh build, so later code
changes cannot creep into the gifts (docs/gift-orb-release.md, step 3). Part of this fork.

| | |
|---|---|
| Version | `2.18.01-gift1`, look-settings level (caps) 57 |
| Source | tag `gift-v1`, commit `0a13c17` on `main` |
| Saved | 2026-12-02 |
| Built with | PlatformIO 6.2.0, env `esp32-s3-amoled-175`, pioarduino espressif32 53.3.13 (Arduino core 3.1.3, IDF 5.3) |
| Checked | `esptool verify_flash` against Kevin's Orb after its test sitting, all four matched |

## Where each file goes

| File | Address |
|---|---|
| `bootloader.bin` | `0x0` |
| `partitions.bin` | `0x8000` |
| `boot_app0.bin` | `0xe000` |
| `firmware.bin` | `0x10000` |

Check the files first with `shasum -a 256 -c SHA256SUMS`, then:

```
esptool.py --chip esp32s3 --baud 921600 write_flash 0x0 bootloader.bin 0x8000 partitions.bin 0xe000 boot_app0.bin 0x10000 firmware.bin
```

On an Orb someone already uses, never `erase_flash` and never a merged single image. The
four writes leave the saved settings (nvs, `0x9000`) and the looks on the memory card
alone; a merged image pads the gaps and would wipe the settings. A NEW gift Orb is loaded
with `tools/make_gift_orb.py` instead, which erases on purpose so nothing from before
survives, and then writes the starting state itself.

## Room left

The firmware slot is 6,553,600 bytes and this firmware is 6,500,000, so 53 KB to spare.
(PlatformIO's "Flash 77.5%" counts against 8 MB and does not see the partition table.)
Anything gift-v2 adds has to fit in that, or something comes out first; the Bell tower's
sound alone is 774 KB.
