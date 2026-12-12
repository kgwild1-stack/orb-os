#include "coastline.h"
#include "coastline_index.h"   // ota-v1: the index only; the points are on the card
#include "geo.h"
#include <vector>
#include <math.h>
#ifdef ARDUINO
#include <Arduino.h>
#include <SD.h>
#include "esp_heap_caps.h"
#include "theme_sd.h"
#else
#include <cstdio>
// The simulator has no Arduino clock and does not need a watchdog either; the pacing below
// is written once and compiles to a comparison that never fires here.
#include <chrono>
static uint32_t millis() {
    using namespace std::chrono;
    return (uint32_t)duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}
#endif

// Cached screen-space polylines for the current scope. Rebuilt only when the
// home position or range changes (a handful of times per session), so the per-
// frame render cost is zero — the chrome layer just repaints what's here.
static std::vector<std::vector<lv_point_t>> s_lines;

// ota-v1 (2026-12-12): the coastline's 293,828 points live on the card as
// /orb-data/coastline.bin (card-files/orb-data/), not in flash: that 1.1 MB is part of what
// makes room for two firmware slots. They are read start to end, 1,024 points at a time, in
// exactly the order the old flash array held them, so every projection below sees the same
// numbers it always did. No card file, or the wrong size: no coastline is drawn (logged once),
// which is what the scope looks like over open water anyway. Never a crash.
#define COAST_FILE "/orb-data/coastline.bin"
namespace {
struct CoastFile {
#ifdef ARDUINO
    File f;
#else
    FILE *f = nullptr;
#endif
    int16_t *buf = nullptr;
    int pos = 0, len = 0;
    bool ok = false, locked = false;
};
constexpr int COAST_BUF_SAMPLES = 2048;      // 1,024 points, 4 KB
int16_t *s_coastBuf = nullptr;
bool s_coastWarned = false;
bool s_coastBusy = false;      // the last open found the card busy (try again soon)

bool coast_open(CoastFile &c) {
    const size_t want = COAST_FILE_HEADER + (size_t)COAST_NUM_PTS * 4;
#ifdef ARDUINO
    if (!s_coastBuf) s_coastBuf = (int16_t *)heap_caps_malloc(COAST_BUF_SAMPLES * 2, MALLOC_CAP_SPIRAM);
    if (!s_coastBuf) return false;
    // Waits at most 0.4 s for the card: the Bell tower holds it for its whole 17 s tune, and the
    // radar projects on the UI thread. A miss returns false and the radar asks again next poll.
    if (!theme_sd::try_lock(400)) { s_coastBusy = true; return false; }
    c.locked = true;
    c.f = SD.open(COAST_FILE, FILE_READ);
    c.ok = c.f && c.f.size() == want && c.f.seek(COAST_FILE_HEADER);
#else
    if (!s_coastBuf) s_coastBuf = new int16_t[COAST_BUF_SAMPLES];
    c.f = fopen("card-files" COAST_FILE, "rb");
    if (c.f) { fseek(c.f, 0, SEEK_END); c.ok = (size_t)ftell(c.f) == want && fseek(c.f, COAST_FILE_HEADER, SEEK_SET) == 0; }
#endif
    c.buf = s_coastBuf; c.pos = c.len = 0;
    if (!c.ok && !s_coastWarned) {
        s_coastWarned = true;
#ifdef ARDUINO
        Serial.printf("[coast] %s missing or the wrong size: no coastline drawn\n", COAST_FILE);
#endif
    }
    return c.ok;
}
void coast_close(CoastFile &c) {
#ifdef ARDUINO
    if (c.f) c.f.close();
    if (c.locked) theme_sd::unlock();
#else
    if (c.f) fclose(c.f);
    c.f = nullptr;
#endif
    c.locked = false;
}
// The next point, in file order. A short read (card pulled mid-projection) yields zeros,
// which the projections reject as out of range like any far-off point.
inline void coast_pt(CoastFile &c, int16_t &lat, int16_t &lon) {
    if (c.pos + 1 >= c.len) {
        int got = 0;
        if (c.ok) {
#ifdef ARDUINO
            got = c.f.read((uint8_t *)c.buf, COAST_BUF_SAMPLES * 2);
#else
            got = (int)fread(c.buf, 1, COAST_BUF_SAMPLES * 2, c.f);
#endif
        }
        c.len = got > 0 ? got / 2 : 0; c.pos = 0;
        if (c.len < 2) { c.ok = false; lat = lon = 0; return; }
    }
    lat = c.buf[c.pos++]; lon = c.buf[c.pos++];
}
// Point sources for the shared projection: the card file, or an array in flash (roads).
struct FileSrc { CoastFile *c; inline void pt(int16_t &a, int16_t &b) { coast_pt(*c, a, b); } };
struct MemSrc  { const int16_t *p; inline void pt(int16_t &a, int16_t &b) { a = p[0]; b = p[1]; p += 2; } };
}  // namespace

// Shared by coastline_project() (writes the Radar scope's cache below) and
// coastline_project_into() (lets another translation unit, e.g. spycam_view.cpp's
// SWITCHBOARD map, reproject this same dataset into its own buffer — without
// #include-ing coastline_data.h itself, which would duplicate the ~600KB dataset
// into flash per translation unit, since its arrays are file-scope `static const`).
static void project_coastline(double centerLat, double centerLon, double rangeKm,
                              float cx, float cy, float rOuterPx,
                              std::vector<std::vector<lv_point_t>> &out) {
    out.clear();
    if (rangeKm <= 0) return;

    const double EDGE = 1.08;                       // include a touch past the rim, then clip
    const double rangeDeg  = rangeKm / 111.0;
    const double latMargin = rangeDeg * 1.20;
    const double cosLat    = cos(centerLat * M_PI / 180.0);
    const double lonMargin = latMargin / (cosLat < 0.15 ? 0.15 : cosLat);

    CoastFile cf;
    if (!coast_open(cf)) { coast_close(cf); return; }
    for (int poly = 0; poly < COAST_NUM_POLYS; ++poly) {
        const int n = COAST_POLY_LEN[poly];
        std::vector<lv_point_t> run;
        for (int i = 0; i < n; ++i) {
            int16_t rawLat, rawLon;
            coast_pt(cf, rawLat, rawLon);
            const double lat = rawLat / (double)COAST_SCALE;
            const double lon = rawLon / (double)COAST_SCALE;
            const double dlon = lon - centerLon;
            // cheap bounding-box reject (no trig) discards ~99% of the planet instantly;
            // the second dlon test wraps the antimeridian so e.g. home near 179E still works.
            const bool out_ = (fabs(lat - centerLat) > latMargin) ||
                              (fabs(dlon) > lonMargin && fabs(fabs(dlon) - 360.0) > lonMargin);
            if (!out_) {
                const double dist = geo::haversineKm(centerLat, centerLon, lat, lon);
                if (dist <= rangeKm * EDGE) {
                    const double brg = geo::bearingDeg(centerLat, centerLon, lat, lon);
                    const double rPx = (dist / rangeKm) * rOuterPx;
                    const double a   = brg * M_PI / 180.0;
                    lv_point_t sp;
                    sp.x = (lv_coord_t)lroundf((float)(cx + rPx * sin(a)));
                    sp.y = (lv_coord_t)lroundf((float)(cy - rPx * cos(a)));
                    run.push_back(sp);
                    continue;
                }
            }
            if (run.size() >= 2) out.push_back(std::move(run));   // flush the in-range run
            run.clear();
        }
        if (run.size() >= 2) out.push_back(std::move(run));
    }
    coast_close(cf);
}

bool coastline_project(double homeLat, double homeLon, double rangeKm,
                       float cx, float cy, float rOuterPx) {
    s_coastBusy = false;
    project_coastline(homeLat, homeLon, rangeKm, cx, cy, rOuterPx, s_lines);
    return !s_coastBusy;   // ota-v1: false only when the card was busy; the caller retries
}

void coastline_project_into(double centerLat, double centerLon, double rangeKm,
                            float cx, float cy, float rOuterPx,
                            std::vector<std::vector<lv_point_t>> &out) {
    project_coastline(centerLat, centerLon, rangeKm, cx, cy, rOuterPx, out);
}

// Heap-safe, and dataset-agnostic: writes points directly into caller-owned buffers
// (allocate them in PSRAM) instead of via std::vector, whose default allocator comes
// from the ~300KB internal heap — fine at the Radar scope's small ranges (a few hundred
// points) but a continent-wide view like the SWITCHBOARD map projects tens of thousands
// of points, ~115KB, which starved the whole device's internal heap for its entire
// session. Single-pass: each accepted point is written straight to outPts[ptCount++]; a
// run that turns out to be only 1 point (never reaches the >=2 threshold) gets rolled
// back by resetting ptCount to where that run started, so it's never actually a
// wasted/dangling write. Takes the source dataset as parameters (rather than hardcoding
// COAST_PTS etc.) so a second dataset — roads.cpp's local highway extract — can reuse
// this exact math instead of a copy-pasted second implementation.
// Clips the segment (x0,y0)-(x1,y1) against a circle of radius r centered at the origin
// (both points already relative to center). Standard quadratic line-circle intersection,
// solved for the line and then clamped to the segment's parameter range [0,1] — that
// clamp is what makes this handle all three cases in one formula: both endpoints inside
// (roots land outside [0,1] on either side, clamping reproduces the original endpoints),
// one endpoint inside/one outside (one root lands in (0,1): the true crossing; clamping
// the other pins it back to the inside endpoint), and both outside with the segment
// passing through as a chord (both roots land inside (0,1)). Returns 2 (two points
// written to out) if any part of the segment is within the circle, 0 otherwise.
static int clip_segment_circle(double x0, double y0, double x1, double y1, double r,
                               double out[2][2]) {
    const double dx = x1 - x0, dy = y1 - y0;
    const double a = dx * dx + dy * dy;
    if (a < 1e-9) return 0;
    const double b = 2.0 * (x0 * dx + y0 * dy);
    const double c = x0 * x0 + y0 * y0 - r * r;
    const double disc = b * b - 4.0 * a * c;
    if (disc < 0.0) return 0;
    const double sq = sqrt(disc);
    double t0 = (-b - sq) / (2.0 * a);
    double t1 = (-b + sq) / (2.0 * a);
    if (t0 > t1) { const double tmp = t0; t0 = t1; t1 = tmp; }
    if (t1 < 0.0 || t0 > 1.0) return 0;
    if (t0 < 0.0) t0 = 0.0;
    if (t1 > 1.0) t1 = 1.0;
    out[0][0] = x0 + t0 * dx; out[0][1] = y0 + t0 * dy;
    out[1][0] = x0 + t1 * dx; out[1][1] = y0 + t1 * dy;
    return 2;
}

// A polyline vertex only survives the OLD version of this function (kept-vertex
// filtering, no clipping) if it happened to fall within range itself — fine at wide
// ranges where any real dataset has plenty of vertices inside, but at a tight zoom (the
// Weather map's 10mi tier) a nearly-straight, Douglas-Peucker-simplified highway can have
// both its surviving vertices outside the circle even though the road passes right
// through the middle of it, silently dropping it (0 polylines at 10mi around a Phoenix
// home location was how this got caught). This version clips every segment against the
// display circle properly (see clip_segment_circle()) instead of filtering vertices, so a
// road is drawn wherever it actually crosses the visible area regardless of how far apart
// its simplified vertices are.
// ota-v1: the body is unchanged except that points come from `src` (the card file or an
// array in flash) in the same order the array was walked.
template <class Src>
static size_t project_flat_impl(Src &src, int srcNumPolys, const uint16_t *srcPolyLen, int srcScale,
                                double centerLat, double centerLon, double rangeKm,
                                float cx, float cy, float rOuterPx,
                                lv_point_t *outPts, size_t maxPts,
                                uint16_t *outPolyLen, size_t maxPolys) {
    size_t polyCount = 0, ptCount = 0;
    if (rangeKm <= 0) return 0;
    const double R = rOuterPx, R2 = R * R;

    // Cheap bounding-box reject (no trig) before the real haversine/bearing/clip work
    // below — the world coastline dataset (coastline_data.h, used both for the Radar
    // scope and the Surveillance/SWITCHBOARD map) is tens of thousands of points; without
    // this, computing haversine+bearing for the whole planet on every call turned
    // spycamview::init()'s one-time world projection into a many-second stall at boot
    // (found live: boot hung between "[knob] ready" and "[shell] app 1/6" after this
    // filter was first dropped during the segment-clipping rewrite). Local datasets like
    // the road tiles are already small enough that this reject rarely fires, so it's free there.
    const double rangeDeg  = rangeKm / 111.0;
    const double latMargin = rangeDeg * 1.20;
    const double cosLat    = cos(centerLat * M_PI / 180.0);
    const double lonMargin = latMargin / (cosLat < 0.15 ? 0.15 : cosLat);

    // Setup for the local projection below. Done once per call rather than per point, which
    // is the entire trick: the trig that used to run twenty thousand times now runs twice.
    constexpr double DEG2RAD = M_PI / 180.0;
    constexpr double KM_PER_DEG_LAT = 111.32;
    const bool  localFlat = rangeKm <= 400.0;
    const float sinLat0   = (float)sin(centerLat * DEG2RAD);
    const float cosLat0   = (float)cosLat;
    const float pxPerDeg  = (float)((KM_PER_DEG_LAT / rangeKm) * R);
    // Reciprocal once, so unpacking a stored point is a multiply rather than a division.
    // Two software double divisions per point does not sound like anything until it is the
    // first thing that happens to all 293,828 points of the world coastline, almost all of
    // which are about to be thrown away by the box test below: that alone was most of a
    // second of the freeze, spent decoding coordinates only to discard them.
    const float invScale  = 1.0f / (float)srcScale;
    const float fLatMargin = (float)latMargin, fLonMargin = (float)lonMargin;
    const float fCenterLat = (float)centerLat, fCenterLon = (float)centerLon;

    auto emit = [&](double x, double y) {
        if (ptCount >= maxPts) return;
        outPts[ptCount].x = (lv_coord_t)lroundf((float)(cx + x));
        outPts[ptCount].y = (lv_coord_t)lroundf((float)(cy + y));
        ptCount++;
    };
    auto closeRun = [&](size_t runStart) {
        if (ptCount - runStart >= 2 && polyCount < maxPolys) {
            outPolyLen[polyCount++] = (uint16_t)(ptCount - runStart);
        } else {
            ptCount = runStart;
        }
    };

    // Yield periodically so a big dataset (the narrow roads extract is ~43k points now
    // that primary roads are included, and a wide-radius tier lets most of them past the
    // bbox reject above) can't starve the core-0 idle task long enough to trip the
    // ESP-IDF task watchdog — found live as a reboot loop entering Weather Radar at the
    // 50mi tier right after primary roads were added. This function runs on adsb_task
    // (background, not the display), so a few 1-tick yields spread across tens of
    // thousands of points cost nothing visible.
    //
    // YIELD_EVERY counts every point EXAMINED, but the expensive part (haversine+bearing+
    // projection, ~17 software double-precision trig ops each) only runs for points that
    // survive the bbox reject. In a dense metro area a long run of consecutive survivors
    // can pack thousands of full-trig points between yields — at the old value of 2000 that
    // worst-case run measured close enough to the 5s watchdog limit that it started tripping
    // and rebooting (backtrace: adsb_task -> wx_radar_fetch_frame -> the road projection ->
    // sin). 256 keeps the gap between yields comfortably sub-second even in the densest
    // region, at the cost of only a fraction of a second more on the one-time projection.
    //
    // ...and that is exactly what went wrong when the weather map's projection moved onto
    // the UI thread. A yield is vTaskDelay(1), which SLEEPS. Counting examined points meant
    // the world coastline -- 293,828 points, almost all of them thrown out by the bbox
    // reject above for a few microseconds each -- bought about 1,150 sleeps to do a few tens
    // of milliseconds of arithmetic. Opening the Weather app froze the whole display for
    // 5,945 ms, and roughly five seconds of that was the device deliberately doing nothing.
    //
    // So the yield is paced by ELAPSED TIME now. The watchdog cares how long we go without
    // letting the idle task run, which is a question about milliseconds, and counting points
    // was only ever a guess at it: too eager for a sparse dataset, and the comment above
    // records it being too slack for a dense one on the same constant. Checking the clock
    // every 128 points costs one comparison and answers the actual question. A projection
    // that finishes inside the window now yields zero times.
    size_t yieldCounter = 0;
    constexpr size_t YIELD_CHECK_EVERY = 128;   // points between clock reads
    constexpr uint32_t YIELD_AFTER_MS  = 100;   // work between yields, well under the 5s limit
    uint32_t lastYieldMs = millis();

    for (int poly = 0; poly < srcNumPolys; ++poly) {
        const int n = srcPolyLen[poly];
        size_t runStart = ptCount;
        bool haveRun = false, havePrev = false, prevInside = false;
        double prevX = 0, prevY = 0;

        for (int i = 0; i < n; ++i) {
            if (++yieldCounter >= YIELD_CHECK_EVERY) {
                yieldCounter = 0;
                const uint32_t nowMs = millis();
                if (nowMs - lastYieldMs >= YIELD_AFTER_MS) {
                    lastYieldMs = nowMs;
#ifdef ARDUINO
                    vTaskDelay(1);
#endif
                }
            }
            // Unpacked in float and tested in float: this runs for every point in the
            // dataset, and for a worldwide one almost every point fails the test.
            int16_t rawLat, rawLon;
            src.pt(rawLat, rawLon);
            const float fLat  = rawLat * invScale;
            const float fLon  = rawLon * invScale;
            const float fDlon = fLon - fCenterLon;
            const bool farOut = (fabsf(fLat - fCenterLat) > fLatMargin) ||
                                (fabsf(fDlon) > fLonMargin && fabsf(fabsf(fDlon) - 360.0f) > fLonMargin);
            if (farOut) {
                // No precise coords computed for this point, so it can't anchor a clip on
                // either side — same as the old vertex-filtering code, it just breaks
                // whatever run was open. Real datasets don't have a chord that both enters
                // and exits the local circle within a single farMargin-sized gap, so this
                // doesn't reintroduce the vertex-drop bug the rewrite above fixed.
                if (haveRun) closeRun(runStart);
                haveRun = false; havePrev = false;
                continue;
            }

            // WHERE THE POINT LANDS, in pixels from the centre.
            //
            // This was haversine + bearing + sin + cos, in DOUBLE, for every point that got
            // past the box reject above. The S3 has a single-precision FPU and no double
            // one, so each of those is a software routine, and about twenty thousand road
            // points cost 3,443 ms of the 4,918 ms freeze that opening the Weather app had
            // become. Reading those same points off the SD card took 284 ms of it. The card
            // was never the slow part; the arithmetic was.
            //
            // Locally the sphere is a plane, and a plane is all anything downstream needs:
            // x, y, and whether the point is inside the circle. Longitude is scaled by the
            // cosine of the latitude, expanded to first order about the centre so the scale
            // is right AT the point instead of only in the middle of the view. That second
            // term is worth keeping: without it the edge of an 80 km map sits about a pixel
            // off. With it, two multiplies and a subtract replace the lot.
            //
            // The exact form stays for wide views, where a flat earth stops being a fair
            // description of the world: the Surveillance map projects whole continents
            // through this same function.
            double x, y;
            if (localFlat) {
                double dl = (double)fDlon;              // unwrap the antimeridian
                if (dl >  180.0) dl -= 360.0;
                else if (dl < -180.0) dl += 360.0;
                const float dLat    = fLat - fCenterLat;
                const float cosHere = cosLat0 - sinLat0 * (dLat * (float)DEG2RAD);
                x =  (double)((float)dl * cosHere * pxPerDeg);
                y = -(double)(dLat * pxPerDeg);
            } else {
                const double lat = (double)fLat, lon = (double)fLon;
                const double dist = geo::haversineKm(centerLat, centerLon, lat, lon);
                const double brg  = geo::bearingDeg(centerLat, centerLon, lat, lon);
                const double rPx  = (dist / rangeKm) * R;
                const double a    = brg * M_PI / 180.0;
                x = rPx * sin(a); y = -rPx * cos(a);
            }
            const bool inside = (x * x + y * y) <= R2;
            double clip[2][2];

            if (!havePrev) {
                if (inside) { runStart = ptCount; emit(x, y); haveRun = true; }
            } else if (prevInside && inside) {
                emit(x, y);
            } else if (prevInside && !inside) {
                if (clip_segment_circle(prevX, prevY, x, y, R, clip) == 2) emit(clip[1][0], clip[1][1]);
                closeRun(runStart); haveRun = false;
            } else if (!prevInside && inside) {
                runStart = ptCount;
                if (clip_segment_circle(prevX, prevY, x, y, R, clip) == 2) emit(clip[0][0], clip[0][1]);
                emit(x, y);
                haveRun = true;
            } else if (clip_segment_circle(prevX, prevY, x, y, R, clip) == 2) {   // both outside, chord passes through
                runStart = ptCount;
                emit(clip[0][0], clip[0][1]);
                emit(clip[1][0], clip[1][1]);
                closeRun(runStart);
                haveRun = false;
            }
            prevX = x; prevY = y; prevInside = inside; havePrev = true;
        }
        if (haveRun) closeRun(runStart);
    }
    return polyCount;
}

size_t geo_project_polylines_flat(const int16_t *srcPts, int srcNumPolys, const uint16_t *srcPolyLen, int srcScale,
                                  double centerLat, double centerLon, double rangeKm,
                                  float cx, float cy, float rOuterPx,
                                  lv_point_t *outPts, size_t maxPts,
                                  uint16_t *outPolyLen, size_t maxPolys) {
    MemSrc src{srcPts};
    return project_flat_impl(src, srcNumPolys, srcPolyLen, srcScale, centerLat, centerLon, rangeKm,
                             cx, cy, rOuterPx, outPts, maxPts, outPolyLen, maxPolys);
}

size_t coastline_project_flat(double centerLat, double centerLon, double rangeKm,
                              float cx, float cy, float rOuterPx,
                              lv_point_t *outPts, size_t maxPts,
                              uint16_t *outPolyLen, size_t maxPolys) {
    CoastFile cf;
    if (!coast_open(cf)) { coast_close(cf); return 0; }
    FileSrc src{&cf};
    const size_t n = project_flat_impl(src, COAST_NUM_POLYS, COAST_POLY_LEN, COAST_SCALE,
                                       centerLat, centerLon, rangeKm, cx, cy, rOuterPx,
                                       outPts, maxPts, outPolyLen, maxPolys);
    coast_close(cf);
    return n;
}

void coastline_draw(lv_draw_ctx_t *ctx, lv_color_t color, lv_opa_t opa, lv_coord_t width) {
    if (s_lines.empty()) return;
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.color = color;
    d.width = width;
    d.opa   = opa;
    d.round_start = d.round_end = 1;   // smooth the joints on the thicker line
    for (const auto &line : s_lines) {
        for (size_t i = 1; i < line.size(); ++i) {
            lv_point_t a = line[i - 1];
            lv_point_t b = line[i];
            lv_draw_line(ctx, &d, &a, &b);
        }
    }
}
