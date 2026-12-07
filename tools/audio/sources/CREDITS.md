# Where the Bell tower's sounds come from

The Orb's built-in "Bell tower" hour chime (`src/chime_bell_tower.h`) is made from these two
files by:

    python3 tools/audio/make_bell_tower.py --tune tools/audio/sources/westminster-tune.wav \
        --strike tools/audio/sources/st-georgen-strike.wav --gap 2.09 --strike-sound recorded

| File | What it is | Source | License |
|---|---|---|---|
| `westminster-tune.wav` | The Westminster tune the Orb has played since gift-v1, taken unchanged from the gift-v1 `chime_bell_tower.h` | Kevin's `Westminster_Three_OClock_Preview.mp3`. **Origin to be confirmed** (a "preview" file may come from a paid sound site) | Unknown |
| `st-georgen-strike.wav` | One real strike of the hour bell of St. Georgen church, St. Gallen, Switzerland: the last strike of the recording, through its ring-out, at 16 kHz, set as loud as the tune's loudest note | "Strike of the hour of St. Georgen church in St. Gallen SG 01" by Martin Thurnherr, Wikimedia Commons: https://commons.wikimedia.org/wiki/File:Strike_of_the_hour_of_St._Georgen_church_in_St._Gallen_SG_01.wav | CC BY-SA 4.0 (credit the author; changed versions under the same license) |

Chosen by Kevin on 2026-12-07 ("Bell 6") over Big Ben 1945, Westminster-and-one-o-clock,
Norwich Cathedral, St Georgen alone, and the tune with a Samariter church bell. It replaces the
synthesised strike of gift-v1, which Kevin heard as computer-made. The strikes are 2.09 s
apart, the church's own spacing.
