#include "targetsHandler.h"

#define TARGET_HIT_VOLUME_050 64
#define TARGET_HIT_VOLUME_100 42
#define TARGET_HIT_VOLUME_150 33
#define TARGET_HIT_VOLUME_200 28
#define TARGET_HIT_VOLUME_250 24
#define TARGET_HIT_VOLUME_300 22


#include <dos/dos.h>
#include <exec/types.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>

#include "bob.h"
#include "gfx.h"
#include "rangeHandler.h"
#include "levelManager.h"
#include "targetScoring.h"

#define TARGET050_RAW "gfx/Target050.raw"
#define TARGET050_MASK "gfx/Target050.mask"

#define TARGET100_RAW "gfx/Target100.raw"
#define TARGET100_MASK "gfx/Target100.mask"

#define TARGET150_RAW "gfx/Target150.raw"
#define TARGET150_MASK "gfx/Target150.mask"

#define TARGET200_RAW "gfx/Target200.raw"
#define TARGET200_MASK "gfx/Target200.mask"

#define TARGET250_RAW "gfx/Target250.raw"
#define TARGET250_MASK "gfx/Target250.mask"

#define TARGET300_RAW "gfx/Target300.raw"
#define TARGET300_MASK "gfx/Target300.mask"

#define SCR_W 320
#define SCR_H 256

#define TICKS_PER_SEC 50

#define RISE_TICKS 15
#define HOLD_TICKS (5 * TICKS_PER_SEC)
#define SLOT_TOTAL_TICKS (RISE_TICKS + HOLD_TICKS)

#define SERIES050_DELAY 0
#define SERIES100_DELAY (3 * TICKS_PER_SEC)
#define SERIES150_DELAY (6 * TICKS_PER_SEC)
#define SERIES200_DELAY (9 * TICKS_PER_SEC)
#define SERIES250_DELAY (12 * TICKS_PER_SEC)
#define SERIES300_DELAY (15 * TICKS_PER_SEC)

#define HIT_DELAY_050 10
#define HIT_DELAY_100 20
#define HIT_DELAY_150 30
#define HIT_DELAY_200 40
#define HIT_DELAY_250 50
#define HIT_DELAY_300 60
#define MISS_NO_TARGET_DELAY_TICKS 50

#define DEMO_TARGET_LIMIT 10
#define TARGET_RESPAWN_AFTER_KILLS 4

#define SLOT050_COUNT 5
static const WORD gSlot050X[SLOT050_COUNT] = {17, 77, 136, 195, 255};
static const WORD gSlot050Y[SLOT050_COUNT] = {215, 215, 215, 215, 215};

#define SLOT100_COUNT 9
static const WORD gSlot100X[SLOT100_COUNT] = {0, 36, 73, 110, 147, 184, 221, 258, 295};
static const WORD gSlot100Y[SLOT100_COUNT] = {167, 167, 167, 167, 167, 167, 167, 167, 167};

#define SLOT150_COUNT 9
static const WORD gSlot150X[SLOT150_COUNT] = {49, 75, 101, 128, 155, 181, 208, 234, 260};
static const WORD gSlot150Y[SLOT150_COUNT] = {145, 145, 145, 145, 145, 145, 145, 145, 145};

#define SLOT200_COUNT 9
static const WORD gSlot200X[SLOT200_COUNT] = {71, 92, 113, 134, 155, 176, 197, 218, 239};
static const WORD gSlot200Y[SLOT200_COUNT] = {133, 133, 133, 133, 133, 133, 133, 133, 133};

#define SLOT250_COUNT 9
static const WORD gSlot250X[SLOT250_COUNT] = {87, 104, 121, 138, 155, 173, 190, 207, 224};
static const WORD gSlot250Y[SLOT250_COUNT] = {125, 125, 125, 125, 125, 125, 125, 125, 125};

#define SLOT300_COUNT 9
static const WORD gSlot300X[SLOT300_COUNT] = {99, 114, 128, 142, 156, 171, 185, 199, 214};
static const WORD gSlot300Y[SLOT300_COUNT] = {119, 119, 119, 119, 119, 119, 119, 119, 119};

typedef struct TargetSeries {
    AmacsBob bob;
    BOOL loaded;
    BOOL visible;
    BOOL hit;
    const WORD *slotX;
    const WORD *slotY;
    WORD slotCount;
    WORD width;
    WORD height;
    WORD activeSlot;
    struct DateStamp startStamp;
    ULONG startDelayTicks;
    UWORD hitDelayTicks;
    BOOL respawnAllowed;
} TargetSeries;

static BOOL gInited = FALSE;
static BOOL gReady = FALSE;
/* Retain the struck target bitmap only while the post-shot crosshair is shown.
 * Its live state still changes immediately for scoring and target scheduling. */
static TargetSeries *gFeedbackHitSeries = NULL;
static WORD gFeedbackHitX, gFeedbackHitY, gFeedbackHitW, gFeedbackHitH;
static BOOL gPaused = FALSE;
static struct DateStamp gPauseStamp;
static ULONG gRandomState = 1;
static UWORD gSpawnedTargets = 0;
static UWORD gKilledTargets = 0;
static BOOL gLevel1PendingSpawn = FALSE;
static UWORD gLevel1DistanceIndex = 0;
static UWORD gLevel1ShotsAtDistance = 0;
static UWORD gLevel1HitsAtDistance = 0;
static BOOL gLevel1Failed = FALSE;
static BOOL gLevel1Completed = FALSE;
static BOOL gLevel1RefirePending = FALSE;
/* gSpawnedTargets at the start of the current L1-L4 distance group attempt. */
static UWORD gLevel1GroupStartSpawned = 0;
static UWORD gExpiredPresentations = 0;
/* Record Fire I: fixed 7/7/7/7/6/6 distribution, shuffled for each attempt.
 * A presentation is consumed by a hit or timeout, never by a missed shot. */
static ULONG NextRandom(void);
static UBYTE gRecordOrder[40];
static UWORD gRecordNext = 0;
static BOOL gRecordPending = FALSE;
static UWORD gRecordPhase = 0;
static UWORD gRecordPairFar = 0;
static BOOL gRecordPairActive = FALSE;
static BOOL gRecordPairFirstHit = FALSE;
static UWORD gRecordPenaltyPending = 0;
static BOOL IsRecordFire(void) {
    return LevelManager_GetMode() == LEVEL_MANAGER_MODE_LEVEL5 ||
           LevelManager_GetMode() == LEVEL_MANAGER_MODE_LEVEL6;
}
static void BuildRecordOrder(void) {
    UWORD i, j;
    /* Each attempt has exactly 20 targets; the original 40-target distance
     * distribution is preserved across the two successful phases. */
    for (i = 0; i < 40; ++i) gRecordOrder[i] = (UBYTE)(i < 28 ? i / 7 : 4 + (i - 28) / 6);
    for (i = 39; i > 0; --i) {
        UBYTE tmp;
        j = (UWORD)(NextRandom() % (i + 1));
        tmp = gRecordOrder[i];
        gRecordOrder[i] = gRecordOrder[j];
        gRecordOrder[j] = tmp;
    }
    gRecordNext = 0;
    gRecordPhase = 0;
    gRecordPending = FALSE;
    gRecordPairActive = FALSE;
    gRecordPairFirstHit = FALSE;
    gRecordPenaltyPending = 0;
}


static TargetSeries gSeries050;
static TargetSeries gSeries100;
static TargetSeries gSeries150;
static TargetSeries gSeries200;
static TargetSeries gSeries250;
static TargetSeries gSeries300;


static TargetSeries *GetLevel1Series(UWORD targetIndex) {
    switch (targetIndex) {
        case 0: return &gSeries050;
        case 1: return &gSeries100;
        case 2: return &gSeries150;
        case 3: return &gSeries200;
        case 4: return &gSeries250;
        default: return &gSeries300;
    }
}


static TargetSeries *GetSeriesByDistance(TargetDistance distance) {
    switch (distance) {
        case TARGET_DISTANCE_050:
            return &gSeries050;
        case TARGET_DISTANCE_100:
            return &gSeries100;
        case TARGET_DISTANCE_150:
            return &gSeries150;
        case TARGET_DISTANCE_200:
            return &gSeries200;
        case TARGET_DISTANCE_250:
            return &gSeries250;
        case TARGET_DISTANCE_300:
            return &gSeries300;
        default:
            return NULL;
    }
}

static void AddDateStampDelta(struct DateStamp *stamp, const struct DateStamp *delta) {
    LONG days;
    LONG minutes;
    LONG ticks;

    if (!stamp || !delta) {
        return;
    }

    days = (LONG)stamp->ds_Days + (LONG)delta->ds_Days;
    minutes = (LONG)stamp->ds_Minute + (LONG)delta->ds_Minute;
    ticks = (LONG)stamp->ds_Tick + (LONG)delta->ds_Tick;

    minutes += ticks / 3000;
    ticks %= 3000;

    days += minutes / (24L * 60L);
    minutes %= (24L * 60L);

    stamp->ds_Days = days;
    stamp->ds_Minute = minutes;
    stamp->ds_Tick = ticks;
}

static void ApplyPauseDeltaToSeries(TargetSeries *s, const struct DateStamp *delta) {
    if (!s || !s->loaded) {
        return;
    }

    AddDateStampDelta(&s->startStamp, delta);
}

static ULONG ElapsedTicks(const struct DateStamp *start) {
    struct DateStamp now;
    LONG dd;
    LONG dm;
    LONG dt;
    LONG total;

    if (gPaused) {
        now = gPauseStamp;
    } else {
        DateStamp(&now);
    }

    dd = now.ds_Days - start->ds_Days;
    dm = now.ds_Minute - start->ds_Minute;
    dt = now.ds_Tick - start->ds_Tick;

    total = dd * (24L * 60L * 60L * TICKS_PER_SEC) + dm * (60L * TICKS_PER_SEC) + dt;

    if (total < 0) {
        total = 0;
    }

    return (ULONG)total;
}

static ULONG NextRandom(void) {
    struct DateStamp now;

    DateStamp(&now);
    gRandomState ^= (ULONG)now.ds_Tick;
    gRandomState ^= ((ULONG)now.ds_Minute << 8);
    gRandomState = (gRandomState * 1103515245UL) + 12345UL;
    return gRandomState;
}

static BOOL ConsumeTargetBudget(void) {
    if (!LevelManager_GetConfig()->sequentialDistances &&
        gSpawnedTargets >= LevelManager_GetConfig()->targetCount) {
        return FALSE;
    }

    gSpawnedTargets++;
    return TRUE;
}

static BOOL GetSlotRect(const TargetSeries *s, WORD slot, WORD *outLeft, WORD *outTop,
                        WORD *outRight, WORD *outBottom) {
    WORD left;
    WORD top;

    if (!s || slot < 0 || slot >= s->slotCount) {
        return FALSE;
    }

    left = s->slotX[slot];
    top = (WORD)(s->slotY[slot] - s->height + 1);

    if (outLeft) {
        *outLeft = left;
    }

    if (outTop) {
        *outTop = top;
    }

    if (outRight) {
        *outRight = (WORD)(left + s->width - 1);
    }

    if (outBottom) {
        *outBottom = s->slotY[slot];
    }

    return TRUE;
}

static BOOL RectsOverlap(WORD l1, WORD t1, WORD r1, WORD b1, WORD l2, WORD t2, WORD r2, WORD b2) {
    if (r1 < l2 || r2 < l1) {
        return FALSE;
    }

    if (b1 < t2 || b2 < t1) {
        return FALSE;
    }

    return TRUE;
}

static BOOL IsSlotOccupied(const TargetSeries *self, WORD slot) {
    TargetSeries *series[6] = {&gSeries050, &gSeries100, &gSeries150,
                               &gSeries200, &gSeries250, &gSeries300};
    WORD l1, t1, r1, b1;
    int i;

    if (!GetSlotRect(self, slot, &l1, &t1, &r1, &b1)) {
        return TRUE;
    }

    for (i = 0; i < 6; i++) {
        TargetSeries *other = series[i];
        WORD l2, t2, r2, b2;

        if (other == self || !other->loaded || !other->visible || other->hit) {
            continue;
        }

        if (!GetSlotRect(other, other->activeSlot, &l2, &t2, &r2, &b2)) {
            continue;
        }

        if (RectsOverlap(l1, t1, r1, b1, l2, t2, r2, b2)) {
            return TRUE;
        }
    }

    return FALSE;
}

static WORD PickRandomFreeSlot(TargetSeries *s) {
    WORD candidates[16];
    WORD count = 0;
    WORD i;

    if (!s || s->slotCount <= 0) {
        return 0;
    }

    for (i = 0; i < s->slotCount && i < 16; i++) {
        if (!IsSlotOccupied(s, i)) {
            candidates[count++] = i;
        }
    }

    if (count == 0) {
        return 0;
    }

    return candidates[NextRandom() % count];
}

static BOOL SpawnSeries(TargetSeries *s, ULONG delayTicks) {
    WORD slot;

    if (!s || !s->loaded) {
        return FALSE;
    }

    if (!ConsumeTargetBudget()) {
        s->visible = FALSE;
        s->hit = FALSE;
        s->respawnAllowed = FALSE;
        s->startDelayTicks = 0;
        return FALSE;
    }

    slot = PickRandomFreeSlot(s);
    s->activeSlot = slot;
    s->visible = TRUE;
    s->hit = FALSE;
    s->respawnAllowed = FALSE;
    s->startDelayTicks = delayTicks;
    DateStamp(&s->startStamp);
    return TRUE;
}

static TargetSeries *PickRandomFreeSeries(void) {
    TargetSeries *series[6] = {&gSeries050, &gSeries100, &gSeries150,
                               &gSeries200, &gSeries250, &gSeries300};
    TargetSeries *candidates[6];
    WORD count = 0;
    WORD i;

    for (i = 0; i < 6; i++) {
        TargetSeries *s = series[i];

        if (!s->loaded || s->visible || s->hit) {
            continue;
        }

        candidates[count++] = s;
    }

    if (count == 0) {
        return NULL;
    }

    return candidates[NextRandom() % count];
}

static void SpawnNextRecord(void) {
    UWORD limit = (UWORD)((gRecordPhase + 1) * 20);
    UWORD first, second;
    BOOL pair;
    gRecordPending = FALSE;
    gRecordPairActive = FALSE;
    gRecordPairFirstHit = FALSE;
    if (gRecordNext >= limit) return;
    first = gRecordOrder[gRecordNext];
    pair = (BOOL)(gRecordNext + 1 < limit && (NextRandom() & 1UL));
    if (pair) {
        /* Find a different distance, without crossing the phase boundary. */
        second = gRecordNext + 1;
        while (second < limit && gRecordOrder[second] == first) ++second;
        if (second == limit) pair = FALSE;
        else {
            UBYTE tmp = gRecordOrder[gRecordNext + 1];
            gRecordOrder[gRecordNext + 1] = gRecordOrder[second];
            gRecordOrder[second] = tmp;
        }
    }
    if (!SpawnSeries(GetLevel1Series(first), 0)) return;
    ++gRecordNext;
    if (pair) {
        second = gRecordOrder[gRecordNext];
        if (SpawnSeries(GetLevel1Series(second), 0)) {
            ++gRecordNext;
            gRecordPairActive = TRUE;
            gRecordPairFar = first > second ? first : second;
            /* Identical exposure deadline for both targets. */
            GetLevel1Series(second)->startStamp = GetLevel1Series(first)->startStamp;
        }
    }
    /* Both series were spawned in the same frame. The 50 Hz clock is shared. */
}

UWORD TargetsHandler_RecordGetPhase(void) { return gRecordPhase; }

void TargetsHandler_RecordStartPhaseDelayed(UWORD phase, ULONG delayTicks) {
    TargetSeries *all[6] = {&gSeries050, &gSeries100, &gSeries150,
                            &gSeries200, &gSeries250, &gSeries300};
    UWORD i, j, begin, end;
    if (!gReady || !IsRecordFire() || phase > 1) return;
    gRecordPhase = phase;
    begin = (UWORD)(phase * 20);
    end = (UWORD)(begin + 20);
    gSpawnedTargets = begin;
    gRecordNext = begin;
    gRecordPending = FALSE;
    gRecordPairActive = FALSE;
    gRecordPairFirstHit = FALSE;
    gRecordPenaltyPending = 0;
    gExpiredPresentations = 0;
    for (i = 0; i < 6; ++i) {
        all[i]->visible = FALSE;
        all[i]->hit = FALSE;
        all[i]->respawnAllowed = FALSE;
    }
    /* A refire uses a fresh random order, but never changes the 20/20 split. */
    for (i = end - 1; i > begin; --i) {
        UBYTE tmp;
        j = (UWORD)(begin + NextRandom() % (i - begin + 1));
        tmp = gRecordOrder[i];
        gRecordOrder[i] = gRecordOrder[j];
        gRecordOrder[j] = tmp;
    }
    SpawnNextRecord();
    /* Only after a completed manual Reload, wait two seconds before the
     * first target(s) of the new phase/refire become visible. Both targets
     * in a pair receive the same delay and retain a common exposure timer. */
    if (delayTicks) {
        for (i = 0; i < 6; ++i) {
            if (all[i]->visible) all[i]->startDelayTicks = delayTicks;
        }
    }
}

void TargetsHandler_RecordStartPhase(UWORD phase) {
    TargetsHandler_RecordStartPhaseDelayed(phase, 0);
}

void TargetsHandler_RecordExhaustAmmo(void) {
    UWORD i;
    TargetSeries *all[6] = {&gSeries050, &gSeries100, &gSeries150,
                            &gSeries200, &gSeries250, &gSeries300};
    if (!IsRecordFire()) return;
    for (i = 0; i < 6; ++i) {
        all[i]->visible = FALSE;
        all[i]->hit = FALSE;
        all[i]->respawnAllowed = FALSE;
    }
    gRecordNext = (UWORD)((gRecordPhase + 1) * 20);
    gSpawnedTargets = gRecordNext;
    gRecordPending = FALSE;
    gRecordPairActive = FALSE;
}

/* Read-only check for feedback: a struck target is already resolved,
 * even while its normal hit-delay animation is still pending. */
BOOL TargetsHandler_RecordPhaseResolved(void) {
    UWORD i;
    TargetSeries *all[6] = {&gSeries050, &gSeries100, &gSeries150,
                            &gSeries200, &gSeries250, &gSeries300};
    if (!IsRecordFire() || gRecordNext < (gRecordPhase + 1) * 20) return FALSE;
    for (i = 0; i < 6; ++i) if (all[i]->visible) return FALSE;
    return TRUE;
}

BOOL TargetsHandler_RecordPhaseComplete(void) {
    UWORD i;
    TargetSeries *all[6] = {&gSeries050, &gSeries100, &gSeries150,
                            &gSeries200, &gSeries250, &gSeries300};
    if (!IsRecordFire() || gRecordNext < (gRecordPhase + 1) * 20) return FALSE;
    for (i = 0; i < 6; ++i) if (all[i]->visible || all[i]->hit) return FALSE;
    return TRUE;
}

UWORD TargetsHandler_RecordTakePenalty(void) {
    UWORD result = gRecordPenaltyPending;
    gRecordPenaltyPending = 0;
    return result;
}

static BOOL SpawnRandomFreeSeries(ULONG delayTicks) {
    TargetSeries *s = PickRandomFreeSeries();

    if (!s) {
        return FALSE;
    }

    return SpawnSeries(s, delayTicks);
}

static void StartSlot(TargetSeries *s, WORD slot) {
    if (!s) {
        return;
    }

    if (slot >= s->slotCount) {
        slot = 0;
    }

    s->activeSlot = slot;
    s->visible = TRUE;
    s->hit = FALSE;
    s->respawnAllowed = FALSE;
    s->startDelayTicks = 0;
    DateStamp(&s->startStamp);
}

static void InitSeries(TargetSeries *s, const WORD *x, const WORD *y, WORD count, WORD w, WORD h,
                       ULONG delay, UWORD hitDelayTicks) {
    s->loaded = FALSE;
    s->visible = FALSE;
    s->hit = FALSE;
    s->slotX = x;
    s->slotY = y;
    s->slotCount = count;
    s->width = w;
    s->height = h;
    s->startDelayTicks = delay;
    s->hitDelayTicks = hitDelayTicks;
    s->respawnAllowed = FALSE;
    s->activeSlot = 0;
    DateStamp(&s->startStamp);
}

static void BltMaskClipped(const struct BitMap *bm, PLANEPTR mask, struct RastPort *rp, WORD sx,
                           WORD sy, WORD dx, WORD dy, WORD w, WORD h) {
    if (!bm || !mask || !rp || !rp->BitMap) {
        return;
    }

    if (dx < 0) {
        sx -= dx;
        w += dx;
        dx = 0;
    }

    if (dy < 0) {
        sy -= dy;
        h += dy;
        dy = 0;
    }

    if ((dx + w) > SCR_W) {
        w = SCR_W - dx;
    }

    if ((dy + h) > SCR_H) {
        h = SCR_H - dy;
    }

    if (w <= 0 || h <= 0) {
        return;
    }

    BltMaskBitMapRastPort((struct BitMap *)bm, sx, sy, rp, dx, dy, w, h, 0xE0, mask);
    WaitBlit();
}

static BOOL GetSeriesVisibleRect(TargetSeries *s, WORD *outX, WORD *outY, WORD *outW, WORD *outH) {
    ULONG t;
    WORD left;
    WORD bottom;
    WORD risePx;
    WORD dstY;
    WORD visibleH;

    if (!s->loaded || !s->visible || s->hit) {
        return FALSE;
    }

    t = ElapsedTicks(&s->startStamp);

    if (t < s->startDelayTicks) {
        return FALSE;
    }

    t -= s->startDelayTicks;

    if (t >= SLOT_TOTAL_TICKS) {
        t = SLOT_TOTAL_TICKS - 1;
    }

    left = s->slotX[s->activeSlot];
    bottom = s->slotY[s->activeSlot];
    risePx = (t >= RISE_TICKS) ? s->height : (WORD)((t * s->height) / RISE_TICKS);

    if (risePx <= 0) {
        return FALSE;
    }

    dstY = (bottom + 1) - risePx;
    visibleH = bottom - dstY + 1;

    if (visibleH > s->height) {
        visibleH = s->height;
    }

    *outX = left;
    *outY = dstY;
    *outW = s->width;
    *outH = visibleH;
    return TRUE;
}

static BOOL IsMaskBitSet(PLANEPTR mask, WORD width, WORD x, WORD y) {
    UWORD wordsPerRow;
    UWORD maskWord;
    UWORD bitMask;

    if (!mask || x < 0 || y < 0 || x >= width) {
        return FALSE;
    }

    wordsPerRow = (UWORD)((width + 15) >> 4);
    maskWord = ((UWORD *)mask)[(y * wordsPerRow) + ((UWORD)x >> 4)];
    bitMask = (UWORD)(0x8000 >> (x & 15));

    return (maskWord & bitMask) ? TRUE : FALSE;
}

static UWORD GetDistanceForSeries(const TargetSeries *s) {
    if (s == &gSeries050) {
        return 50;
    }

    if (s == &gSeries100) {
        return 100;
    }

    if (s == &gSeries150) {
        return 150;
    }

    if (s == &gSeries200) {
        return 200;
    }

    if (s == &gSeries250) {
        return 250;
    }

    if (s == &gSeries300) {
        return 300;
    }

    return 0;
}

/* Full-value crosswind drift in screen pixels, derived from FM 3-22.9 C1
 * and converted for the AMACS target sprites.  Columns correspond to
 * 50, 100, 150, 200, 250 and 300 metres. */
static const UBYTE gWindDrift10Mph[6] = {1, 1, 2, 3, 3, 4};
static const UBYTE gWindDrift20Mph[6] = {2, 2, 4, 5, 7, 8};
static const UBYTE gWindDrift30Mph[6] = {2, 4, 6, 8, 10, 11};

WORD TargetsHandler_GetWindDriftOffset(UWORD distance) {
    const UBYTE *table;
    RangeWindDirection direction;
    UWORD speed;
    UWORD index;
    WORD drift;

    speed = Range_GetWindSpeed();
    if (speed == 0) return 0;

    switch (distance) {
        case 50:  index = 0; break;
        case 100: index = 1; break;
        case 150: index = 2; break;
        case 200: index = 3; break;
        case 250: index = 4; break;
        case 300: index = 5; break;
        default: return 0;
    }

    if (speed == 10) table = gWindDrift10Mph;
    else if (speed == 20) table = gWindDrift20Mph;
    else if (speed == 30) table = gWindDrift30Mph;
    else return 0;

    drift = (WORD)table[index];
    direction = Range_GetWindDirection();

    if (direction == RANGE_WIND_HALF_LEFT ||
        direction == RANGE_WIND_HALF_RIGHT) {
        /* Round half-value wind to the nearest whole pixel, .5 upward. */
        drift = (WORD)((drift + 1) / 2);
    }

    /* LEFT/RIGHT names describe where the wind comes from. */
    if (direction == RANGE_WIND_FULL_RIGHT ||
        direction == RANGE_WIND_HALF_RIGHT) {
        drift = (WORD)-drift;
    }

    return drift;
}

static BOOL CheckSeriesHit(TargetSeries *s, WORD x, WORD y, WORD sightOffsetX, WORD sightOffsetY,
                           UBYTE *hitScore) {
    WORD left;
    WORD top;
    WORD width;
    WORD visibleH;
    WORD localX;
    WORD localY;
    UWORD distance;
    BYTE zeroOffsetY;
    WORD parallaxX;
    WORD parallaxY;
    WORD windOffsetX;
    WORD bulletX;
    WORD bulletY;

    if (!GetSeriesVisibleRect(s, &left, &top, &width, &visibleH)) {
        return FALSE;
    }

    distance = (UWORD)GetDistanceForSeries(s);
    zeroOffsetY = TargetScoring_GetZeroOffset(distance);
    parallaxX = TargetScoring_GetParallaxOffset(distance, sightOffsetX);
    parallaxY = TargetScoring_GetParallaxOffset(distance, sightOffsetY);
    windOffsetX = TargetsHandler_GetWindDriftOffset(distance);

    /*
     * Apply sight-derived ballistic adjustments before hit detection,
     * not during scoring. Positive BZO offset means the bullet goes up
     * on screen, so Y decreases. Parallax offsets are applied in both
     * axes and may move the bullet outside the target/mask, producing
     * a clean miss.  Crosswind is applied to the final horizontal impact
     * coordinate: wind from the left moves the bullet right (+X), while
     * wind from the right moves it left (-X).
     */
    bulletX = (WORD)(x + parallaxX + windOffsetX);
    bulletY = (WORD)(y + parallaxY - zeroOffsetY);

    if (bulletX < left || bulletX >= (left + width) || bulletY < top ||
        bulletY >= (top + visibleH)) {
        return FALSE;
    }

    localX = (WORD)(bulletX - left);
    localY = (WORD)(bulletY - top);

    if (!IsMaskBitSet(s->bob.mask, s->width, localX, localY)) {
        return FALSE;
    }

    if (hitScore) {
        *hitScore = TargetScoring_GetScore(distance, localX, localY);
    }

    /* Capture the visible sprite before CheckHit marks it invisible. */
    gFeedbackHitSeries = s;
    gFeedbackHitX = left;
    gFeedbackHitY = top;
    gFeedbackHitW = width;
    gFeedbackHitH = visibleH;
    gKilledTargets++;
    if (IsRecordFire() && gRecordPairActive && !gRecordPairFirstHit) {
        UWORD hitDistance = GetDistanceForSeries(s);
        if (hitDistance == (UWORD)(50 + 50 * gRecordPairFar)) {
            ++gRecordPenaltyPending;
        }
        gRecordPairFirstHit = TRUE;
    }

    s->hit = TRUE;
    s->visible = FALSE;
    s->respawnAllowed = (LevelManager_GetConfig()->sequentialDistances || IsRecordFire()) ? FALSE :
        ((gKilledTargets >= TARGET_RESPAWN_AFTER_KILLS) ? TRUE : FALSE);
    DateStamp(&s->startStamp);
    if (IsRecordFire()) gRecordPending = TRUE;
    return TRUE;
}

static void TickSeries(TargetSeries *s) {
    ULONG t;

    if (!s || !s->loaded) {
        return;
    }

    t = ElapsedTicks(&s->startStamp);

    if (s->hit) {
        if (t >= s->hitDelayTicks) {
            BOOL shouldRespawn = s->respawnAllowed;

            s->hit = FALSE;
            s->visible = FALSE;
            s->respawnAllowed = FALSE;

            if (shouldRespawn) {
                SpawnRandomFreeSeries(0);
            }
        }

        return;
    }

    if (!s->visible) {
        return;
    }

    if (t < s->startDelayTicks) {
        return;
    }

    /* Timed presentations expire without consuming ammunition. */
    if (!LevelManager_GetConfig()->untimedTargets &&
        t >= s->startDelayTicks +
            (8UL * TICKS_PER_SEC)) {
        s->visible = FALSE;
        s->respawnAllowed = FALSE;
        ++gExpiredPresentations;
        if (IsRecordFire()) gRecordPending = TRUE;
        else TargetsHandler_RecordShot(FALSE);
    }
    /* Untimed levels keep the target visible until a shot. */
}

static void DrawSeries(TargetSeries *s, struct RastPort *rp) {
    WORD left;
    WORD dstY;
    WORD visibleW;
    WORD visibleH;

    if (!GetSeriesVisibleRect(s, &left, &dstY, &visibleW, &visibleH)) {
        return;
    }

    BltMaskClipped(&s->bob.bm, s->bob.mask, rp, 0, 0, left, dstY, visibleW, visibleH);
}

BOOL TargetsHandler_Init(void) {
    if (gInited) {
        gPaused = FALSE;
        gPauseStamp.ds_Days = 0;
        gPauseStamp.ds_Minute = 0;
        gPauseStamp.ds_Tick = 0;
        TargetsHandler_Reset();
        return TRUE;
    }

    gInited = TRUE;

    InitSeries(&gSeries050, gSlot050X, gSlot050Y, SLOT050_COUNT, T050_W, T050_H, SERIES050_DELAY,
               HIT_DELAY_050);
    InitSeries(&gSeries100, gSlot100X, gSlot100Y, SLOT100_COUNT, T100_W, T100_H, SERIES100_DELAY,
               HIT_DELAY_100);
    InitSeries(&gSeries150, gSlot150X, gSlot150Y, SLOT150_COUNT, T150_W, T150_H, SERIES150_DELAY,
               HIT_DELAY_150);
    InitSeries(&gSeries200, gSlot200X, gSlot200Y, SLOT200_COUNT, T200_W, T200_H, SERIES200_DELAY,
               HIT_DELAY_200);
    InitSeries(&gSeries250, gSlot250X, gSlot250Y, SLOT250_COUNT, T250_W, T250_H, SERIES250_DELAY,
               HIT_DELAY_250);
    InitSeries(&gSeries300, gSlot300X, gSlot300Y, SLOT300_COUNT, T300_W, T300_H, SERIES300_DELAY,
               HIT_DELAY_300);

    if (Bob_LoadRawAndMask(&gSeries050.bob, TARGET050_RAW, TARGET050_MASK, T050_W, T050_H, 5)) {
        gSeries050.loaded = TRUE;
        StartSlot(&gSeries050, 0);
    }

    if (Bob_LoadRawAndMask(&gSeries100.bob, TARGET100_RAW, TARGET100_MASK, T100_W, T100_H, 5)) {
        gSeries100.loaded = TRUE;
        StartSlot(&gSeries100, 0);
    }

    if (Bob_LoadRawAndMask(&gSeries150.bob, TARGET150_RAW, TARGET150_MASK, T150_W, T150_H, 5)) {
        gSeries150.loaded = TRUE;
        StartSlot(&gSeries150, 0);
    }

    if (Bob_LoadRawAndMask(&gSeries200.bob, TARGET200_RAW, TARGET200_MASK, T200_W, T200_H, 5)) {
        gSeries200.loaded = TRUE;
        StartSlot(&gSeries200, 0);
    }

    if (Bob_LoadRawAndMask(&gSeries250.bob, TARGET250_RAW, TARGET250_MASK, T250_W, T250_H, 5)) {
        gSeries250.loaded = TRUE;
        StartSlot(&gSeries250, 0);
    }

    if (Bob_LoadRawAndMask(&gSeries300.bob, TARGET300_RAW, TARGET300_MASK, T300_W, T300_H, 5)) {
        gSeries300.loaded = TRUE;
        StartSlot(&gSeries300, 0);
    }

    gPaused = FALSE;
    gPauseStamp.ds_Days = 0;
    gPauseStamp.ds_Minute = 0;
    gPauseStamp.ds_Tick = 0;
    gSpawnedTargets = 0;
    gKilledTargets = 0;
    NextRandom();
    gLevel1PendingSpawn = FALSE;
    gLevel1DistanceIndex = 0;
    gLevel1ShotsAtDistance = 0;
    gLevel1HitsAtDistance = 0;
    gLevel1Failed = FALSE;
    gLevel1Completed = FALSE;
    gLevel1GroupStartSpawned = 0;
    gLevel1RefirePending = FALSE;
    gExpiredPresentations = 0;
    if (IsRecordFire()) {
        BuildRecordOrder();
        SpawnNextRecord();
    } else if (LevelManager_GetConfig()->sequentialDistances) {
        SpawnSeries(GetLevel1Series(0), 0);
    } else {
        SpawnSeries(&gSeries050, SERIES050_DELAY);
        SpawnSeries(&gSeries100, SERIES100_DELAY);
        SpawnSeries(&gSeries150, SERIES150_DELAY);
        SpawnSeries(&gSeries200, SERIES200_DELAY);
        SpawnSeries(&gSeries250, SERIES250_DELAY);
        SpawnSeries(&gSeries300, SERIES300_DELAY);
    }
    gReady = TRUE;
    return TRUE;
}

void TargetsHandler_Shutdown(void) {
    if (!gInited) {
        return;
    }

    if (gSeries050.loaded) {
        Bob_Free(&gSeries050.bob);
    }

    if (gSeries100.loaded) {
        Bob_Free(&gSeries100.bob);
    }

    if (gSeries150.loaded) {
        Bob_Free(&gSeries150.bob);
    }

    if (gSeries200.loaded) {
        Bob_Free(&gSeries200.bob);
    }

    if (gSeries250.loaded) {
        Bob_Free(&gSeries250.bob);
    }

    if (gSeries300.loaded) {
        Bob_Free(&gSeries300.bob);
    }

    gInited = FALSE;
    gReady = FALSE;
    gPaused = FALSE;
    gKilledTargets = 0;
}

void TargetsHandler_Reset(void) {
    if (!gInited) {
        return;
    }

    gPaused = FALSE;
    gPauseStamp.ds_Days = 0;
    gPauseStamp.ds_Minute = 0;
    gPauseStamp.ds_Tick = 0;

    gSpawnedTargets = 0;
    gKilledTargets = 0;
    NextRandom();

    /* Clear stale targets when switching between Challenge and Full Course. */
    {
        TargetSeries *all[6] = {&gSeries050, &gSeries100, &gSeries150,
                                &gSeries200, &gSeries250, &gSeries300};
        UWORD i;
        for (i = 0; i < 6; ++i) {
            all[i]->visible = FALSE;
            all[i]->hit = FALSE;
            all[i]->respawnAllowed = FALSE;
        }
    }
    gLevel1PendingSpawn = FALSE;
    gLevel1DistanceIndex = 0;
    gLevel1ShotsAtDistance = 0;
    gLevel1HitsAtDistance = 0;
    gLevel1Failed = FALSE;
    gLevel1Completed = FALSE;
    gLevel1GroupStartSpawned = 0;
    gLevel1RefirePending = FALSE;
    gExpiredPresentations = 0;
    if (IsRecordFire()) {
        BuildRecordOrder();
        SpawnNextRecord();
    } else if (LevelManager_GetConfig()->sequentialDistances) {
        SpawnSeries(GetLevel1Series(0), 0);
    } else {
        SpawnSeries(&gSeries050, SERIES050_DELAY);
        SpawnSeries(&gSeries100, SERIES100_DELAY);
        SpawnSeries(&gSeries150, SERIES150_DELAY);
        SpawnSeries(&gSeries200, SERIES200_DELAY);
        SpawnSeries(&gSeries250, SERIES250_DELAY);
        SpawnSeries(&gSeries300, SERIES300_DELAY);
    }
}

void TargetsHandler_ToggleSlot(UWORD slot) {
    (void)slot;
}

UWORD TargetsHandler_GetSlotCount(TargetDistance distance) {
    TargetSeries *series = GetSeriesByDistance(distance);

    if (!series) {
        return 0;
    }

    return (UWORD)series->slotCount;
}

BOOL TargetsHandler_SelectSlot(TargetDistance distance, UWORD slotIndex) {
    TargetSeries *series = GetSeriesByDistance(distance);

    if (!gReady || !series || !series->loaded) {
        return FALSE;
    }

    StartSlot(series, (WORD)slotIndex);
    series->startDelayTicks = 0;
    return TRUE;
}

BOOL TargetsHandler_GetTargetInfo(TargetDistance distance, TargetInfo *outInfo) {
    TargetSeries *series = GetSeriesByDistance(distance);
    WORD x = 0;
    WORD y = 0;
    WORD w = 0;
    WORD h = 0;

    if (!outInfo) {
        return FALSE;
    }

    outInfo->loaded = FALSE;
    outInfo->visible = FALSE;
    outInfo->hit = FALSE;
    outInfo->distance = (UWORD)distance;
    outInfo->slotIndex = 0;
    outInfo->slotCount = 0;
    outInfo->x = 0;
    outInfo->y = 0;
    outInfo->width = 0;
    outInfo->height = 0;
    outInfo->hitDelayTicks = 0;

    if (!series) {
        return FALSE;
    }

    outInfo->loaded = series->loaded;
    outInfo->visible = series->visible;
    outInfo->hit = series->hit;
    outInfo->slotIndex = (UWORD)series->activeSlot;
    outInfo->slotCount = (UWORD)series->slotCount;
    outInfo->width = series->width;
    outInfo->height = series->height;
    outInfo->hitDelayTicks = series->hitDelayTicks;

    if (GetSeriesVisibleRect(series, &x, &y, &w, &h)) {
        outInfo->x = x;
        outInfo->y = y;
        outInfo->width = w;
        outInfo->height = h;
    }

    return TRUE;
}

void TargetsHandler_Tick(void) {
    if (!gReady || gPaused) {
        return;
    }

    TickSeries(&gSeries050);
    TickSeries(&gSeries100);
    TickSeries(&gSeries150);
    TickSeries(&gSeries200);
    TickSeries(&gSeries250);
    TickSeries(&gSeries300);
    if (IsRecordFire() && gRecordPending) {
        TargetSeries *all[6] = {&gSeries050, &gSeries100, &gSeries150,
                                &gSeries200, &gSeries250, &gSeries300};
        UWORD i;
        BOOL busy = FALSE;
        for (i = 0; i < 6; ++i) if (all[i]->visible || all[i]->hit) busy = TRUE;
        if (!busy) SpawnNextRecord();
    }
    if (LevelManager_GetConfig()->sequentialDistances && gLevel1PendingSpawn &&
        !gLevel1Failed && !gLevel1Completed && !gLevel1RefirePending) {
        TargetSeries *next = GetLevel1Series(gLevel1DistanceIndex);
        TargetSeries *previous = gLevel1DistanceIndex > 0
            ? GetLevel1Series((UWORD)(gLevel1DistanceIndex - 1)) : NULL;
        /* Wait for the previous hit animation, including at distance changes. */
        if (!next->hit && (!previous || !previous->hit)) {
            gLevel1PendingSpawn = FALSE;
            SpawnSeries(next, 0);
        }
    }
}

void TargetsHandler_ClearFeedbackHit(void) {
    gFeedbackHitSeries = NULL;
}

void TargetsHandler_DrawFeedbackHit(struct RastPort *rp) {
    if (rp && gFeedbackHitSeries && gFeedbackHitSeries->loaded)
        BltMaskClipped(&gFeedbackHitSeries->bob.bm, gFeedbackHitSeries->bob.mask,
                       rp, 0, 0, gFeedbackHitX, gFeedbackHitY,
                       gFeedbackHitW, gFeedbackHitH);
}

void TargetsHandler_Draw(struct RastPort *rp) {
    if (!gReady || !rp) {
        return;
    }

    DrawSeries(&gSeries300, rp);
    DrawSeries(&gSeries250, rp);
    DrawSeries(&gSeries200, rp);
    DrawSeries(&gSeries150, rp);
    DrawSeries(&gSeries100, rp);
    DrawSeries(&gSeries050, rp);
}


BOOL TargetsHandler_IsComplete(void) {
    if (IsRecordFire()) {
        TargetSeries *all[6] = {&gSeries050, &gSeries100, &gSeries150,
                                &gSeries200, &gSeries250, &gSeries300};
        UWORD i;
        if (!gReady || gRecordPhase != 1 || gRecordNext < 40) return FALSE;
        for (i = 0; i < 6; ++i) if (all[i]->visible) return FALSE;
        return TRUE;
    }
    if (LevelManager_GetConfig()->sequentialDistances) {
        return (BOOL)(gReady && gLevel1Completed);
    }
    return (BOOL)(gReady && gKilledTargets >= LevelManager_GetConfig()->targetCount);
}

void TargetsHandler_SetPaused(BOOL paused) {
    struct DateStamp now;
    struct DateStamp delta;

    if (!gReady || paused == gPaused) {
        return;
    }

    if (paused) {
        DateStamp(&gPauseStamp);
        gPaused = TRUE;
        return;
    }

    DateStamp(&now);
    delta.ds_Days = now.ds_Days - gPauseStamp.ds_Days;
    delta.ds_Minute = now.ds_Minute - gPauseStamp.ds_Minute;
    delta.ds_Tick = now.ds_Tick - gPauseStamp.ds_Tick;

    while (delta.ds_Tick < 0) {
        delta.ds_Tick += 3000;
        delta.ds_Minute--;
    }

    while (delta.ds_Minute < 0) {
        delta.ds_Minute += 24L * 60L;
        delta.ds_Days--;
    }

    ApplyPauseDeltaToSeries(&gSeries050, &delta);
    ApplyPauseDeltaToSeries(&gSeries100, &delta);
    ApplyPauseDeltaToSeries(&gSeries150, &delta);
    ApplyPauseDeltaToSeries(&gSeries200, &delta);
    ApplyPauseDeltaToSeries(&gSeries250, &delta);
    ApplyPauseDeltaToSeries(&gSeries300, &delta);

    gPaused = FALSE;
}

/* Record Fire shot marker: use the same per-distance ballistic corrections as
 * CheckSeriesHit(). With two targets, choose the active target whose visible
 * rectangle is nearest to the corrected impact (without changing scoring).
 * The coordinates may be off-screen; the renderer clips the marker.
 * Return the selected target's existing audio delay for a MISS as well.
 * With no exposed target, use one second as the fallback speech delay. */
UWORD TargetsHandler_GetShotImpact(WORD x, WORD y, WORD sightOffsetX,
                                   WORD sightOffsetY, WORD *outX, WORD *outY) {
    TargetSeries *series[6] = {&gSeries050, &gSeries100, &gSeries150,
                               &gSeries200, &gSeries250, &gSeries300};
    LONG bestDistance = 0x7FFFFFFFL;
    WORD bestX = x, bestY = y;
    UWORD delayTicks = MISS_NO_TARGET_DELAY_TICKS;
    UWORD i;
    for (i = 0; i < 6; ++i) {
        WORD left, top, width, height, bx, by;
        LONG dx = 0, dy = 0, distance;
        UWORD meters;
        if (!GetSeriesVisibleRect(series[i], &left, &top, &width, &height))
            continue;
        meters = (UWORD)GetDistanceForSeries(series[i]);
        bx = (WORD)(x + TargetScoring_GetParallaxOffset(meters, sightOffsetX)
                    + TargetsHandler_GetWindDriftOffset(meters));
        by = (WORD)(y + TargetScoring_GetParallaxOffset(meters, sightOffsetY)
                    - TargetScoring_GetZeroOffset(meters));
        if (bx < left) dx = (LONG)left - bx;
        else if (bx >= left + width) dx = (LONG)bx - (left + width - 1);
        if (by < top) dy = (LONG)top - by;
        else if (by >= top + height) dy = (LONG)by - (top + height - 1);
        distance = dx * dx + dy * dy;
        if (distance < bestDistance) {
            bestDistance = distance;
            bestX = bx;
            bestY = by;
            delayTicks = series[i]->hitDelayTicks;
        }
    }
    if (outX) *outX = bestX;
    if (outY) *outY = bestY;
    return delayTicks;
}

BOOL TargetsHandler_CheckHit(WORD x, WORD y, WORD sightOffsetX, WORD sightOffsetY,
                             UWORD *hitDelayTicks, UBYTE *hitScore, UBYTE *hitVolume) {
    if (!gReady) {
        return FALSE;
    }

    if (CheckSeriesHit(&gSeries050, x, y, sightOffsetX, sightOffsetY, hitScore)) {
        if (hitDelayTicks) {
            *hitDelayTicks = gSeries050.hitDelayTicks;
        }
        if (hitVolume) {
            *hitVolume = TARGET_HIT_VOLUME_050;
        }

        return TRUE;
    }

    if (CheckSeriesHit(&gSeries100, x, y, sightOffsetX, sightOffsetY, hitScore)) {
        if (hitDelayTicks) {
            *hitDelayTicks = gSeries100.hitDelayTicks;
        }
        if (hitVolume) {
            *hitVolume = TARGET_HIT_VOLUME_100;
        }

        return TRUE;
    }

    if (CheckSeriesHit(&gSeries150, x, y, sightOffsetX, sightOffsetY, hitScore)) {
        if (hitDelayTicks) {
            *hitDelayTicks = gSeries150.hitDelayTicks;
        }
        if (hitVolume) {
            *hitVolume = TARGET_HIT_VOLUME_150;
        }

        return TRUE;
    }

    if (CheckSeriesHit(&gSeries200, x, y, sightOffsetX, sightOffsetY, hitScore)) {
        if (hitDelayTicks) {
            *hitDelayTicks = gSeries200.hitDelayTicks;
        }
        if (hitVolume) {
            *hitVolume = TARGET_HIT_VOLUME_200;
        }

        return TRUE;
    }

    if (CheckSeriesHit(&gSeries250, x, y, sightOffsetX, sightOffsetY, hitScore)) {
        if (hitDelayTicks) {
            *hitDelayTicks = gSeries250.hitDelayTicks;
        }
        if (hitVolume) {
            *hitVolume = TARGET_HIT_VOLUME_250;
        }

        return TRUE;
    }

    if (CheckSeriesHit(&gSeries300, x, y, sightOffsetX, sightOffsetY, hitScore)) {
        if (hitDelayTicks) {
            *hitDelayTicks = gSeries300.hitDelayTicks;
        }
        if (hitVolume) {
            *hitVolume = TARGET_HIT_VOLUME_300;
        }

        return TRUE;
    }

    return FALSE;
}
/* L1-L4: called exactly once for each fired round, including misses, and
 * once for each timed presentation which expired without a shot. */
void TargetsHandler_RecordShot(BOOL hit) {
    TargetSeries *current;
    if (!gReady || !LevelManager_GetConfig()->sequentialDistances ||
        gLevel1Failed || gLevel1Completed) {
        return;
    }
    current = GetLevel1Series(gLevel1DistanceIndex);
    if (!hit) {
        current->visible = FALSE;
        current->hit = FALSE;
        current->respawnAllowed = FALSE;
    }
    gLevel1ShotsAtDistance++;
    if (hit) {
        gLevel1HitsAtDistance++;
    }
    /* Evaluate the entire distance group, including expired presentations. */
    if (gLevel1ShotsAtDistance >=
        (LevelManager_GetMode() == LEVEL_MANAGER_MODE_LEVEL3 ||
         LevelManager_GetMode() == LEVEL_MANAGER_MODE_LEVEL4 ? 4 : 3)) {
        if (gLevel1HitsAtDistance >=
            ((LevelManager_GetMode() == LEVEL_MANAGER_MODE_LEVEL3 ||
              LevelManager_GetMode() == LEVEL_MANAGER_MODE_LEVEL4) &&
             !(LevelManager_GetMode() == LEVEL_MANAGER_MODE_LEVEL4 &&
               gLevel1DistanceIndex >= 4) ? 3 : 2)) {
            gLevel1DistanceIndex++;
            /* The next group attempt starts here; a later refire of that
             * group rewinds the presented count back to this point. */
            gLevel1GroupStartSpawned = gSpawnedTargets;
            if (gLevel1DistanceIndex >= 6) {
                gLevel1Completed = TRUE;
                gLevel1PendingSpawn = FALSE;
                return;
            }
        } else {
            /* Do not spawn the next group until the refire prompt is
             * explicitly acknowledged by a fresh trigger press. */
            gLevel1RefirePending = TRUE;
        }
        gLevel1ShotsAtDistance = 0;
        gLevel1HitsAtDistance = 0;
    }
    gLevel1PendingSpawn = TRUE;
}

BOOL TargetsHandler_IsUnqualified(void) {
    return (BOOL)(gReady && LevelManager_GetConfig()->sequentialDistances && gLevel1Failed);
}

UWORD TargetsHandler_GetPresentedCount(void) {
    return gSpawnedTargets;
}

BOOL TargetsHandler_RefirePromptReady(void) {
    TargetSeries *current;
    if (!gReady || !LevelManager_GetConfig()->sequentialDistances ||
        !gLevel1RefirePending) return FALSE;
    current = GetLevel1Series(gLevel1DistanceIndex);
    return (BOOL)(current && !current->hit);
}

UWORD TargetsHandler_GetDistanceGroupIndex(void) {
    return gLevel1DistanceIndex;
}

void TargetsHandler_DiscardDistanceGroupAttempt(void) {
    if (gReady && LevelManager_GetConfig()->sequentialDistances) {
        gSpawnedTargets = gLevel1GroupStartSpawned;
    }
}

void TargetsHandler_AcknowledgeRefire(void) {
    if (gReady && gLevel1RefirePending) {
        gLevel1RefirePending = FALSE;
        /* Tick() will now spawn the first target of the new group. */
    }
}

UWORD TargetsHandler_ConsumeExpiredPresentations(void) {
    UWORD count = gExpiredPresentations;
    gExpiredPresentations = 0;
    return count;
}
