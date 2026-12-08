# Gift Orbs, version two: what Kevin decided (2026-12-07)

The work after gift-v1, on the `gift-v2` branch. gift-v1 (tag `gift-v1`) stays the fallback: if
gift-v2 is not solid on Kevin's Orb in time, the gifts go out on gift-v1. Same rules as before
(OUR-NOTES.md): nothing of Zion's publish or deploy tooling, nothing pushed to `upstream`.

## Sound

- **Real recordings only.** No synthesised bells, chimes or ticks (Kevin: "I do not want the bell
  sounds to sound computer generated"). Sources and licenses go in `tools/audio/sources/CREDITS.md`
  and CC BY-SA credits go on the printed insert.
- **Hour bell: "Bell 6".** The Westminster tune the Orb already had, then the real hour strike of
  St. Georgen, St. Gallen. DONE (commit "Strike the hour with a real bell"). Open question: where
  `Westminster_Three_OClock_Preview.mp3` (the tune) came from, and whether it may be given away.
- **Hour gong switch**, on the Orb and in the phone app, on by default: the strikes after
  WHICHEVER chime rings, one per hour. DONE in firmware, to test.
- **Quiet hours**, on by default, 10 PM to 7 AM, hours set in the phone app, switch on the Orb.
  No chime and no gong in that stretch; the alarm still rings. DONE in firmware, to test.
- **Chime choice "Match the look"**: the worn look's chime when it has one, else the Bell tower.
  DONE in firmware, to test.
- **Ticking switch**, on the Orb and in the app, OFF by default. On: the look's own tick, or a
  built-in real tick (public-domain recording) when the look has none. DONE in firmware, to test.
- **Winding switch**, on the Orb and in the app, OFF by default, for every look (overrides the
  look's own windOn). Switched on, the clock starts fully wound. DONE in firmware, to test.
- **Winding length**, on the Orb and in the app: one wind lasts **1, 7 or 14 days**, always
  **three full turns** of the knob, for every look (overrides the look's own windSecs and
  windTurns). Default 1 day. DONE in firmware, to test.
- **New sounds for all 32 looks**, from real recordings: a chime, a tick set and a winding click
  for each, distinct per look, matching its character. Offered as OPTIONS: a look's designer
  sound stays its default where it has one. Sample round first on four looks (Aviator, Steam
  Punk, Star Trek, Sunken Treasure), then the other 28. Kept outside /themes on the card
  (Studio clears /themes), which needs a firmware command for the loader. NOT STARTED.
  Note: Aviator, Steam Punk and Iron Sphere ship the same tick recordings.
  Lesson from the built-in tick (2026-12-07): a tick much shorter than a second was nearly
  silent, because the speaker amp switched off after each click and missed the next one waking
  up. Fixed in firmware (amp held on while ticking), so new tick sets may be short.

- **Winding screen and its click.** Switching winding on makes the Orb ask to be wound at
  once; "Wind it now" in the phone app opens the winding screen any time. DONE in firmware
  (test6), NOT YET TESTED on the Orb. Still to do: the click for the 29 looks without a
  wind.pcm is a generated beep (AUDIO_WIND); replace it with a real ratchet / watch-winding
  recording as the default (as the default tick was done), and give each look its own.

## Looks

- **Every screen of a look matches its clock face**, the way Aviator's do: splash, clock,
  flights, news, menu, Settings, alarm, timer, weather. **No new artwork**: built only from what
  the look already has (face material, bezel, colours, logo, fonts). Kevin is fine with new
  versions of other designers' looks for the gifts. Pilot on Steampunk Knight plus one plain
  look, Kevin judges on his Orb, then the rest. NOT STARTED.
- **The winding screen is one of those screens** (Kevin, 2026-12-07: do it all together). Only
  Steam Punk and Steam Punk Animated ship winding art (wind_bg, wind_crank). For every other
  look, build it from the look itself: its clock face (dimmed) as the background and its own
  MINUTE HAND as the crank, sweeping once per turn of the knob ("cranking the hands"). Best done
  as a firmware fallback in wind_notice when the look has no wind_bg / wind_crank, so all 30
  looks get it at once.

## Where things are

- Firmware builds need PlatformIO on the Mac; the cloud session cannot download it. Kevin
  double-clicks `Put Test Build On My Orb.command` in the Orb Workshop folder (not in git), which
  fetches `gift-v2` and flashes over USB.
- Inventory of the 32 looks' own sounds (2026-12-07): chime 12, tick 6, winding click 3,
  winding switched on by the designer 3.

## Status at the end of the 2026-12-07 session (gift-v2 at 556c7eb)

Tested and liked on Kevin's Orb: Bell 6 (test), the hour gong / quiet hours / ticking /
winding settings (test2), the built-in tick after the amp fix (test3: Clock 1 and Blueprint
both audible). Built but not yet confirmed: winding length 1/7/14 days in three turns (test4),
the winding explanation in the app (test5), ask-to-wind on switch-on and Wind it now (test6).

Next, in order: (1) Kevin checks test6; (2) look matching on every screen including the
winding screen, pilot on Steampunk Knight + one plain look; (3) real default winding click;
(4) the per-look chime / tick / winding sounds from real recordings (sample round on four
looks first), stored outside /themes, with the per-look choice between designer's and ours;
(5) device test and freeze gift-v2.

Practical notes:
- Wikimedia Commons is the source of real recordings so far. Its direct file host rate-limits
  the cloud session (429); the transcoded MP3 path works:
  upload.wikimedia.org/wikipedia/commons/transcoded/<h0>/<h0h1>/<File_name>/<File_name>.mp3
  where h = md5 of the file name with underscores. Check each file's license on its page.
- Theme sounds are 16 kHz, 16-bit, STEREO interleaved. Zion's tick recordings peak about
  -4.5 dBFS with the click about 37 ms in.
- In the Orb Workshop folder (not in git): `Put Test Build On My Orb.command` (fetch gift-v2,
  build, flash over USB) and `Record Orb Log.command` (60 s of the serial log into orb-log.txt).
- Each test build bumps FW_VERSION (2.18.01-gift2-testN) so Kevin can see it took.
