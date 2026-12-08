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
  look, Kevin judges on his Orb, then the rest. PILOT BUILT (2026-12-07), to judge on the Orb.
  How: `tools/match_look.py` writes a new version of a look (same slug, name and credit),
  built only from the look itself: every screen's background is its clock face with the
  markings softened away inside a sharp bezel (a light dial keeps its tone; a dark or busy
  one, like the Knight's painting, is frosted and dimmed); words in the face's own ink; the
  Settings / Alarm / Timer band in the rim's colour (the Knight's purple) or a light wash of
  the ink when the rim is the dial's own tone (Clock 1); the face's own typeface (the font
  its date is set in, Germania One for the Knight) for the menu word, the selected row, the
  Weather screen's main lines and the winding title; the splash is the softened face with
  "The Orb" set in that typeface, as Studio bakes a splash. Looks with designer-drawn
  screens (Aviator, both Steam Punks) are skipped. Needs Node's lv_font_conv and fetches
  the typeface from Google Fonts' own repository (OFL). Pilot files: Steampunk Knight
  and Clock 1, in the Orb Workshop folder's `theme-pilot/`, loaded with
  `Put Pilot Looks On My Orb.command`; `Refresh My Orb.command` puts the originals back.
- **The winding screen is one of those screens** (Kevin, 2026-12-07: do it all together). Only
  Steam Punk and Steam Punk Animated ship winding art (wind_bg, wind_crank). For every other
  look, build it from the look itself: its clock face (dimmed) as the background and its own
  MINUTE HAND as the crank, sweeping once per turn of the knob ("cranking the hands"). Best done
  as a firmware fallback in wind_notice when the look has no wind_bg / wind_crank, so all 30
  looks get it at once. DONE in firmware (test7, `src/wind_look.*`), NOT YET TESTED on the Orb.
  The face is the clock plate with its glass, dimmed to 55%; the crank is the minute hand
  with its shadow, resting at twelve, one sweep per turn. Hands the clock multiplies (Clock
  1, End Days, Silly Walks) or screens (Le Roi Soleil) are converted to plain sprites for
  it. The words get a soft dark copy under them, and a line too dark to read over a face
  (the "turns" line in most looks) takes the look's "ask" colour. Checked in the simulator
  on all 32 looks; Pip-Orb 2000 has no minute hand art, so it shows the face and words only.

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

## Status, 2026-12-08 afternoon: frozen as 2.18.01-gift2; the Mac tidied

Kevin: "the Orb software is finished. Everything works perfect." Every gift Orb is loaded
over USB (a blank board cannot load firmware from the SD card; only looks could go that
way, and Kevin chose USB for all of it).

- FW_VERSION is `2.18.01-gift2`. tools/save_gift_release.py saves releases/gift-v2 once, on
  the Mac (it refuses a test version, a stale or oversized build, or replacing a saved one);
  tools/make_gift_orb.py loads from it.
- Everything Orb now lives in ONE folder, **Desktop › orb** (Kevin's request): "Make Gift
  Orb.command" (builds and saves the release the first time, asks for the loading Wi-Fi
  once, then loads Orb after Orb), "Owners Manual.pdf" (print Letter, both sides, 100%),
  the Project Brief, 3D Print Files (All_Parts, name plates, knobs, Orb Builds v01-v08),
  Steampunk Knight artwork, Sounds (the Westminster tune's source mp3), "Old files - to
  review" (early synthesized sound tries and the orb-manager installer, for Kevin to
  decide), and **Orb Software**: this repository, moved from Documents/Orb Workshop (the
  build cache .pio/build was left behind; the next build remakes it). Obsolete copies in
  Downloads and the repo's leftovers were deleted with Kevin's OK.
- Owner's manual: the phone app section has the five tabs; version gift2; front still at 100%.
- The Steampunk Knight look was named "Steampunk Kight" (a typo, Kevin's). Fixed in the look
  itself (theme.json and studio.json `name`, both in theme-backups and theme-backups-original
  on the Mac, now `Steampunk Knight.orb`); its slug `untitled-theme-2kqw` is unchanged, so
  nothing on an Orb keys off the old name. The app and the Orb read the name from the look.
- DONE 2026-12-08: Make Gift Orb ran on Kevin's own Orb: READY TO BOX, every check PASS
  (2.18.01-gift2, caps 57, Aviator worn, 32 current looks, no Wi-Fi, no Studio link, all
  seven screens), then set up from the sheet and the app connected. releases/gift-v2
  (built from 9c42b37) committed; the install page and its workflow now publish gift-v2
  (bootloader, partitions and boot_app0 are byte-identical to gift-v1, so the page's
  four-file write still keeps an Orb's settings); merged to main; tagged gift-v2.
  gift-v1 stays in releases/ and under its tag as the fallback.

## Status, 2026-12-08 (gift-v2 test10): screens that feel part of the look

Kevin: words on the app screens should stand off the background ("a drop shadow... a more 3D
look") under a glass bubble, and Zion's Steam Punk and Aviator are the gold standard: not
that every look should look like them, but that the screens feel part of the theme, with
type big enough to read. What those two do, and what every matched look now does:

- **One typeface of the look's own, throughout, large.** match_look.py takes the typeface
  the look's designer chose (the clock's date, else Settings, menu, splash, news; never
  Studio's stock Inter/Space Mono) for every row of Settings, Alarm, Timer and Weather, at
  30 px rows / 34 px bold selected (Studio's default was 27). Decorative faces keep the menu
  and splash; rows take the plain sibling (Cinzel Decorative -> Cinzel). Five looks whose
  designer picked nothing get a face chosen to suit the dial (LOOK_FIXES "typeface": Clock 1
  Cormorant, Magical and Skeleton Cinzel, Star Trek Antonio, Top Gun Bebas Neue). The menu's
  own face is kept where the designer chose one.
- **The selection bar is part of the dial,** as Aviator's brass bar is: baked into the
  Settings background rim to rim, in the look's accent, with the dial's grain, lit from
  above, a shadow below (bake_plaque); the firmware draws none (hlShow false). On a pale dial
  with no colour of its own it is a raised strip of the dial itself. Menu, Flights and News
  keep the plain dial.
- **Drop shadows under the words** (firmware, src/text_lift.*): every label on Weather,
  Alarm, Timer, Settings, the phone screen and the winding screen, and Settings' own glyph
  renderer, gets a soft shadow from the same light as the clock's hand shadows; fainter under
  dark ink, divided back by a label's zoom. Glow is switched off in matched looks.
- **A glass dome over every screen**: the look's own glass, or Orb Studio's stock dome
  (tools/assets/glass_dome.png) where its screens had none or only a smoked tint (the tint
  goes into the background instead; an attempt to split it from its highlights left a milky
  haze). Aviator and the Steam Punks are left as drawn.
- Ink pushed further from the dial (light dials to near black, dark dials to near cream).

## Status, 2026-12-07 late night (gift-v2 test9)

- **Thumbnails.** Kevin: The Watcher's thumbnail in the app was a red patch, the Knight's was
  not the clock. The app showed clock_plate.png, which is not the clock when the face is
  partly a hand (The Watcher's eye is its second hand) or a photo with corners the round
  screen never shows. Now every look carries thumb.png, the clock as worn (face, hands at
  10:10, shadows, glass, in a circle), made by match_look.py (also added to Aviator and the
  two Steam Punks); the Orb serves it first, and the app's thumbnail cache key moved to
  orb.thumb4 so phones fetch the new pictures.
- **Regression in test8, fixed in test9:** the "dial-sized hand is part of the face" rule
  went by size alone, and Aviator's minute hand ships on a 432 px canvas, so Aviator's
  winding screen would have shown its minute hand frozen at twelve under the crank. The rule
  now also needs the sprite to be mostly ink (The Watcher's eye is; a hand is not), in the
  firmware and the tool.
- **Phone app layout** (Kevin: "certain things aren't grouped together"). Five tabs:
  Home (look, show on the Orb, brightness AND volume, alarm and timer, wind it now when
  winding is on) · Looks · Clock (new: on the hour [chime, which chime, gong, chime loudness],
  ticking, quiet at night, winding with a "How winding works" fold-out) · Alarm (unchanged) ·
  Settings (screens and start-on, display, weather, flight tracker split into "which planes"
  and "how they show", about). Every control kept its id and wiring; only places changed.
  tools/build_phone_page.sh now also runs off a Mac (Node checks the script).

## Status, 2026-12-07 night (gift-v2 test8, all looks matched)

Kevin approved the pilot on his Orb ("exactly what I was looking for") and asked for the rest
plus imaginative fixes for the four problems the first pass showed. Done:

- All 29 looks without designer-drawn screens matched (Aviator and both Steam Punks are left
  as their designers drew them). The matched set REPLACES the gift set in the Orb Workshop's
  `theme-backups/`; the originals are kept in `theme-backups-original/`. Load with
  `Refresh My Orb.command`.
- Fixes in `tools/match_look.py` (LOOK_FIXES and general rules):
  - Light dials (Clock 1, Rolex1, Trench, Silly Walks) and plain dark dials (the green
    Rolexes, TAG, Bridge Watch, Orb Master) have their print LIFTED OFF and the surface
    filled back in (inpainting), instead of blurred: no ghost numerals, no date-window blob.
    Pictures (the Knight, Top Gun, Leonardorb, skeleton movements) are still frosted.
  - Highlight bar: the rim's colour, else the face's own characteristic hue (Rolex green,
    Star Trek blue, Rolex1 sapphire), deepened until the words read on it.
  - Silly Walks: the walking man kept as a faint watermark behind the words (his legs are
    the hands, so the winding crank is a leg).
  - Rolex1 and RLX DAY-DATE Cyclopped: the date magnifier cut out of the screens' glass.
  - Rusty: its Settings glass had SETTINGS cracked into it, which also showed on Weather,
    Alarm and Timer; those screens now use its menu glass (same crystal, no word).
  - Glass with a dark tint over its middle (Bridge Watch, Rebel Alliance, RLX DAY-DATE,
    Trench, Clock 1): the tint moved into the background, under the words.
  - Selected row in each look's own Settings family at regular weight (several looks'
    Studio exports were hairline, too faint for the Weather screen's big numbers); variable
    fonts are pinned to a weight first, since lv_font_conv draws their thinnest instance.
  - The Watcher: its eyeball is its SECOND HAND (on a plain red plate), so a hand the size
    of the whole dial now counts as part of the face, in the tool and in the firmware's
    winding screen (test8). The winding screen is the eye with a vein for a crank.

## Status, 2026-12-07 late (gift-v2 test7)

Built: the look-made winding screen (firmware, test7) and the look-matching pilot on
Steampunk Knight and Clock 1 (tools/match_look.py, new look files). Both checked in the
desktop simulator, which now builds in the cloud session too (Linux; the patch that lets
it show a look's own fonts is kept outside the repo). Not yet on the Orb.

Next: Kevin flashes test7 and loads the pilot looks, judges the Knight and Clock 1 on every
screen and the winding screen on a few looks; then match_look.py on the other 27 (a first
pass already runs cleanly on all of them), with per-look fixes where the automatic rim or
ink pick is wrong. Then the real winding click, the per-look sounds, and freeze.

Earlier next steps, in order: (1) Kevin checks test6; (2) look matching on every screen including the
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
- Simulator in the cloud session: apt install libsdl2-dev libcurl4-openssl-dev, LVGL 8.4.0,
  PNGdec and ArduinoJson from GitHub, compile [env:native]'s file list with -D__LINUX__.
  `program --themeshot <prefix>` shoots every screen; `--windshot` the winding screen.
