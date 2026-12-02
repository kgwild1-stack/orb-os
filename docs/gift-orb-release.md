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

Not yet pushed anywhere: the commits exist only on Kevin's Mac.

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

To be written once the test sitting has passed. One Orb at a time, plugged in by USB:

1. **Flash** the saved release with esptool, checking the files against `SHA256SUMS` first.
2. **Join Kevin's Wi-Fi for loading.** Looks go over Wi-Fi: the cable moves about 17 KB/s, so
   61 MB would take an hour per Orb by USB, and a few minutes by Wi-Fi.
3. **Load all looks** the way `tools/load_looks.py` does, then remove Default.
4. **Set the starting state:** starting look, screens on (Clock, Weather, Flights, News,
   Alarm, Timer; Settings always), Bell tower chime, alarm off.
5. **Clean handover:** factory reset (Settings > Reset's path). That clears Kevin's Wi-Fi,
   town and settings and keeps the looks on the SD card, so the recipient starts at the phone
   setup code. Reset does **not** clear the Orb Studio account link (`orbpull` in NVS), so
   the script also checks the Orb is not linked to Kevin's Studio account. A gift Orb that
   never visits Studio has no link; if one does, it is cleared.
6. **Check and report**, over USB: version is `2.18.01-gift1`, caps 57, 21 looks and no
   Default, the screen list, internal memory healthy, Wi-Fi empty, not linked. One line per
   check, pass or fail, saved to `releases/gift-v1/log/<Orb MAC>.txt`.

What the script needs from the firmware, to be confirmed while writing it: a way to set the
starting look and screens over USB or Wi-Fi without the phone (the phone app's `/api/set`
routes may already do it), and a factory reset that can be triggered from the script.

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
