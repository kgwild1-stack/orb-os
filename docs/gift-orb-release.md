# Gift Orbs: finishing version one, and loading each Orb the same way

Agreed with Kevin on 2026-12-02. This is the order of work from "everything is built" to
"an Orb is boxed". Part of this fork, not Zion's process: none of it uses his publish or
deploy tools (OUR-NOTES.md), and nothing here is pushed to `upstream`.

Two requirements shape it:

- **A recipient must be able to go back to Zion's firmware** with Orb Studio, whenever they
  like.
- **Every gift Orb is loaded the same way**, from one saved release and one script, so the
  tenth Orb comes out like the first.

## Where things stand

Built and committed on `alarm-v1`, flashed on Kevin's Orb: the phone app (Home, Looks, Alarm,
Settings), alarm, kitchen timer, Weather screen, Bell tower hourly chime, room for 32 looks,
the Phone QR screen inside Settings, and the 2026-12-02 fixes (writing-only glass left off our
screens, cached screens released when memory runs short, Settings reopening without a crash).

Pushed since: `main` and the `gift-v1` tag are on github.com/kgwild1-stack/orb-os (see the status below).

## Status, 2026-12-02 evening

Done: test sitting passed (the Bell tower strike re-made for the speaker); version named
`2.18.01-gift1`; frozen as tag `gift-v1` on `main`, pushed; release files saved in
`releases/gift-v1`; loading script written and run on Kevin's Orb (READY TO BOX, then a
recipient-style phone setup from the code); install page live at
https://kgwild1-stack.github.io/orb-os/ and the full round trip passed (ours -> Zion's from
Orb Studio -> ours from the page in Chrome: same 21 looks, Wi-Fi, town, settings, alarm).

Later the same evening: the box card became a printed insert, `docs/gift-insert/`
(letter size, both sides: Aviator on the front, Steam Punk on the back; print
`the-orb-owners-manual.pdf`). The install page now replaces its steps with a plain "open
this in Chrome or Edge on a computer" panel in Safari, Firefox and on any phone, and says
what it is doing. Decided with Kevin: the gift set grows to **32 looks** (the most gift-v1
shows), picked from Orb Studio's library into `theme-backups/`, and recipients are pointed
away from Orb Studio for looks. Reason: the firmware's Studio sync removes every look on
the card that the linked account does not have (theme_pull.cpp, read not tested), so the
insert keeps Studio for designing your own look or going back to Zion's original.

The 32 are in `theme-backups/` (83 MB; the duplicate `Steam Punk (1).orb` deleted). Three
of them (Blueprint, Iron Sphere, The Watcher, by Drewzy) are marked "All rights reserved";
Kevin chose to keep them, and the back of the insert credits every look's designer.

All 32 tried on Kevin's Orb (sent over Wi-Fi with `tools/load_looks.py`): all good. The
insert is final, with Orb Studio's address (buildtheorb.zionbrock.workers.dev/studio).

Left: print the insert (Letter, both sides, 100%), then load and box each gift Orb with
`tools/make_gift_orb.py`, one insert per box.

## Step 1. One test sitting (Kevin's Orb and iPhone)

All of these on the build that will become version one. Anything that fails is fixed and the
sitting repeated for the part it touched.

Phone app (from docs/phone-app-build-plan.md):

- [ ] Scan the Orb's QR, add to Home Screen, icon opens the app.
- [ ] Change look 3 times from the app; each finishes in ~15 s.
- [ ] App open, unplug Orb 15 s, plug in: app comes back by itself (up to 2 min on a mesh).
- [ ] Show each screen from Home; set an alarm "Just once" and hear the test ring.
- [ ] Settings > Reset: Orb shows the setup QR first; phone setup works end to end.

On the Orb:

- [ ] Turn the knob through every screen: Clock, Flying Machines, The Press, Weather, Alarm,
      Timer, Settings. Weather press flips to the next 3 days and back.
- [ ] Weather, Alarm and Timer in three looks: Aviator (no "SETTINGS" title), one dome look,
      one dark plain look.
- [ ] Timer: start a 1-minute timer; "Time's up" shows and sounds.
- [ ] Bell tower: leave the Clock showing over the top of an hour; it plays the tune and
      strikes the hour.
- [ ] Settings > Phone app, then open the app on the phone while that screen shows.
- [ ] Rolex1: is the thin cyan vertical line on the real screen too, or only in the simulator?

Known and accepted: while Settings itself is open, internal memory is low (~5 KB free).
Picking a look restarts the Orb anyway; a phone change made while Settings is open may fail.

## Step 2. Name the version (this is what keeps the way back open)

Orb Studio decides from two things the Orb reports (function `HM` in Studio's script, read
2026-12-02):

| The Orb reports | Studio says | Install button |
|---|---|---|
| the same version string as Studio's firmware | "Firmware is up to date" | off |
| a different version string | "An update is available" | **on** |
| a higher look-settings level (`caps`) than Studio's | "This would downgrade your Orb" | off |

Zion's published firmware is 2.18.01 with caps 57, and today this build also says 2.18.01.
So a gift Orb would be "up to date" in Studio, with **no way back**. Therefore:

- Set `FW_VERSION` in `src/config.h` to a name of our own: **`2.18.01-gift1`** (Zion's base,
  then ours). Studio will then always offer Zion's firmware, and so will every later Zion
  release.
- **Never raise `THEME_CAPS`** above what Zion's Studio publishes (57 today). Merging his
  updates brings his caps with his firmware, which is fine.
- Recipients will see "An update is available" in Studio. The card in the box says: use
  Studio for looks; press that button only to go back to Zion's original firmware, which
  removes the phone app, alarm, timer and weather screen.

The firmware only shows the version and checks it for an exact match, so a suffix is safe.

## Step 3. Back it up and freeze it

1. Merge `alarm-v1` into `main`; push `main` to `origin` (github.com/kgwild1-stack/orb-os).
2. Tag it `gift-v1`, and push the tag.
3. Save the release: `releases/gift-v1/` with `bootloader.bin`, `partitions.bin`,
   `boot_app0.bin`, `firmware.bin` from that exact build, plus `SHA256SUMS` and a short
   `README.md` (version, date, commit). Every gift Orb is flashed from these files, never
   from a fresh build, so later code changes cannot creep into the gifts.
4. Publish the install page (see "Coming back to our firmware" below) from the same files.
5. Keep the looks with it: the 22 `.orb` files in `theme-backups/` (61 MB) are the gift set.
   `Steam Punk (1).orb` duplicates `Steam Punk.orb` and is skipped by the loader, so 21 go on.

## Step 4. The loading script: `tools/make_gift_orb.py`

Written 2026-12-02. One Orb at a time, plugged in by USB:

```
.venv-gift/bin/python tools/make_gift_orb.py --wifi "Network name" [--look Aviator]
```

(`.venv-gift` holds esptool, pyserial and Espressif's NVS image generator; the script's top
says how to make it.) It asks for the Wi-Fi password and never prints or saves it.

1. **Flash** the saved release, checking the files against `SHA256SUMS` first. The whole
   chip is erased first, so nothing the Orb carried before survives: another firmware's
   settings, a network, an Orb Studio link, an alarm. (Only the loading script erases. The
   install page never does: a recipient keeps their settings.)
2. **Join the loading Wi-Fi** over USB. Looks go over Wi-Fi: the cable moves about 17 KB/s,
   so 61 MB would take an hour per Orb by USB.
3. **Looks:** send the gift set, wear the starting look, delete everything on the card that
   is not in the set (Default included). Of two files that are the same look, the one
   without a "(1)" wins: `Steam Punk (1).orb` sorts first and is the copy.
4. **Starting state:** the settings memory (nvs) is overwritten whole with a prepared image:
   starting look, hourly chime on (Bell tower is the default pick), all six screens on.
   Not Settings > Reset, which was the plan until the code was read: Reset keeps the alarm,
   the Studio link, the home location and a backup copy of the Wi-Fi password, so a reset
   Orb would carry the loading network's password to the recipient. With no network saved,
   the Orb starts at the phone setup code.
5. **Check and report** over USB: version, caps 57, starting look, no Studio link, exactly
   the gift looks, no Wi-Fi saved, the screens, internal memory. One line each, pass or fail,
   saved to `releases/gift-v1/log/<MAC>.txt`, ending READY TO BOX or NOT READY.

Known for gift-v2: a recipient who uses Settings > Reset gets the firmware's own defaults,
which have the hourly chime off. Making the defaults the gift's starting state needs a
firmware change.

## Coming back to our firmware: the install page

Agreed with Kevin on 2026-12-02. Going to Zion's firmware is one button in Orb Studio, so
coming back to ours must be one button too: a recipient who switched, on purpose or not,
gets the Orb they were given, and the phone app works with it again.

- **Where:** a page on GitHub Pages from Kevin's repo (github.com/kgwild1-stack/orb-os is
  public, so Pages is free). One page, one big Install button, plain words.
- **How:** ESP Web Tools, the standard way to flash these chips from a browser over USB, the
  same way Orb Studio installs. Chrome or Edge on a computer; not phones or Safari.
- **What it installs:** exactly the saved release in `releases/gift-v1/`, the four files
  every gift Orb was loaded with. When there is a gift-v2, the page moves to it.
- **What it keeps:** it must NOT erase the Orb. Our partition table is the same as Zion's
  (checked 2026-12-02), so flashing either way leaves the memory card (looks) and the saved
  settings (Wi-Fi, town, alarm) where they are. Their phone app link keeps working because
  the Orb keeps its Wi-Fi and address.
- **What it does not bring back:** looks are on the memory card, not in the firmware. Looks
  they added stay; looks they deleted do not return. Bringing the gift set back would be a
  separate "restore looks" step, over Wi-Fi from the phone app (the cable is too slow), and
  is not part of version one.
- **Test before it goes in the box:** on Kevin's Orb, the full round trip: our firmware ->
  Zion's from Orb Studio -> ours from the install page. After it: same looks, Wi-Fi still
  on, phone app reconnects by itself, alarm time and timer still set.

## Step 5. In the box

A card with: how to set it up (scan the code), the phone app, Studio for looks only, how to
go back to Zion's firmware if they ever want to, and the install page's address to come back
to ours ("plug the Orb into a computer, open this page in Chrome, click Install").
