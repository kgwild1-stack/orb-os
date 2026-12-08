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

## Looks

- **Every screen of a look matches its clock face**, the way Aviator's do: splash, clock,
  flights, news, menu, Settings, alarm, timer, weather. **No new artwork**: built only from what
  the look already has (face material, bezel, colours, logo, fonts). Kevin is fine with new
  versions of other designers' looks for the gifts. Pilot on Steampunk Knight plus one plain
  look, Kevin judges on his Orb, then the rest. NOT STARTED.

## Where things are

- Firmware builds need PlatformIO on the Mac; the cloud session cannot download it. Kevin
  double-clicks `Put Test Build On My Orb.command` in the Orb Workshop folder (not in git), which
  fetches `gift-v2` and flashes over USB.
- Inventory of the 32 looks' own sounds (2026-12-07): chime 12, tick 6, winding click 3,
  winding switched on by the designer 3.
