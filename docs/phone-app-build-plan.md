# Phone app: the Christmas build (simple version)

Agreed with Kevin on 2026-12-02. Keep it plain: people get on, pick a few looks, set the alarm.
Anything more, they plug the Orb into a computer and use Orb Studio (looks only; see Warnings).
Mockups: https://claude.ai/artifact/C3wADvPaqci7paCnC39LQh (the canvas has more than this plan;
this file wins where they differ).

## Already done (committed or flashed)

- Connection fix: QR codes and Home Screen icon use the Orb's IP, not theorb.local; the app
  remembers the Orb and searches the LAN if it moves; mDNS re-announces after a WiFi reconnect;
  the Orb joins the strongest access point and announces itself (gratuitous ARP + a hello to
  recent phones) so mesh routers find it fast; the app keeps knocking every 2 s while it waits.
  Measured: restart or look change 12-13 s on a Deco mesh (was 45-120 s). After a power cut a
  mesh can still take ~90 s; the app says "up to 2 minutes". Single routers are fine.
- Phone app basics (web/phone/index.html, src/phone_page.cpp), alarm, Phone QR screen.

## Build (in this order, each its own commit)

1. **App restructure** (web/phone/index.html only): four tabs Home, Looks, Alarm, Settings.
   - Home: what the Orb is wearing; big buttons to show Clock / Flights / News / Alarm on the
     Orb (instant, /api/screen); brightness slider; next alarm card.
   - Looks: only the looks already on the Orb (pictures via /api/thumb). Tap one: a card
     "Put X on your Orb?" Put it on / Cancel, then one progress screen. Text: "Your Orb holds
     8 looks. For more, use Orb Studio on a computer."
   - Alarm: Just once / Every day / Weekdays / Pick days; sound list (bell + each theme chime)
     with a play button. Needs firmware: orb_alarm repeat modes + sound index (alarm.cpp).
   - Settings: Screens on/off + start screen, sound and chimes, screen dimming, town and °F/°C,
     flight tracker, Wi-Fi name, software version.
   - Welcome: the step-by-step Home Screen guide (Safari menu is three lines on Kevin's iPhone).
2. **Fix the chime preview** (/api/chime-preview played nothing on the Orb; untested why).
3. **After a reset, show the phone setup QR first** (settings_view first-boot page).
4. **Phone QR screen moves into Settings** instead of the knob rotation.

## Not in the Christmas build (scrapped or later)

Look catalog on GitHub, Orb Studio buttons in the app, Stocks, night dimming schedule,
12/24-hour clock, automatic updates, radio, webcams, AI.

Added back later on 2026-12-02 and built: the kitchen Timer, the Weather forecast screen,
the Bell tower hourly chime, and every look in `theme-backups/` on each Orb (up to 32; the
"holds 8 looks" text above is out of date). Finishing and loading the gift Orbs:
docs/gift-orb-release.md.
The Weather/Ticker/Studio-buttons experiment is in `git stash` ("experiment 2026-12-01").

## Warnings

- **Orb Studio flashes Zion's firmware.** A recipient who updates firmware there loses the
  phone app, alarm and connection fixes. Tell recipients: Studio for looks, never for updates.
- Never run Zion's publish/deploy tools (OUR-NOTES.md).
- Build the page with `bash tools/build_phone_page.sh`, then `pio run -e esp32-s3-amoled-175
  -t upload`. Test on the real Orb and an iPhone before committing.

## Test checklist (Kevin's iPhone + Orb, one sitting)

- [ ] Scan the Orb's QR, add to Home Screen, icon opens the app.
- [ ] Change look 3 times from the app; each finishes in ~15 s.
- [ ] App open, unplug Orb 15 s, plug in: app comes back by itself (up to 2 min on a mesh).
- [ ] Show each screen from Home; set an alarm "Just once" and hear the test ring.
- [ ] Settings > Reset: Orb shows the setup QR first; phone setup works end to end.
