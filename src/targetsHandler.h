#ifndef TARGETS_HANDLER_H
#define TARGETS_HANDLER_H

#include <exec/types.h>
#include <graphics/rastport.h>

#define T050_W 47
#define T050_H 23

#define T100_W 27
#define T100_H 13

#define T150_W 9
#define T150_H 19

#define T200_W 7
#define T200_H 15

#define T250_W 7
#define T250_H 13

#define T300_W 5
#define T300_H 10

typedef enum TargetDistance {
    TARGET_DISTANCE_050 = 50,
    TARGET_DISTANCE_100 = 100,
    TARGET_DISTANCE_150 = 150,
    TARGET_DISTANCE_200 = 200,
    TARGET_DISTANCE_250 = 250,
    TARGET_DISTANCE_300 = 300
} TargetDistance;

typedef struct TargetInfo {
    BOOL loaded;
    BOOL visible;
    BOOL hit;
    UWORD distance;
    UWORD slotIndex;
    UWORD slotCount;
    WORD x;
    WORD y;
    WORD width;
    WORD height;
    UWORD hitDelayTicks;
} TargetInfo;

BOOL TargetsHandler_Init(void);
void TargetsHandler_Shutdown(void);
void TargetsHandler_Reset(void);
void TargetsHandler_ToggleSlot(UWORD slot);
void TargetsHandler_Tick(void);
void TargetsHandler_Draw(struct RastPort *rp);
void TargetsHandler_DrawFeedbackHit(struct RastPort *rp);
void TargetsHandler_ClearFeedbackHit(void);
void TargetsHandler_SetPaused(BOOL paused);
/* Returns the matching target's audio delay (ticks), including for misses. */
UWORD TargetsHandler_GetShotImpact(WORD x, WORD y, WORD sightOffsetX,
                                   WORD sightOffsetY, WORD *outX, WORD *outY);
BOOL TargetsHandler_CheckHit(WORD x, WORD y, WORD sightOffsetX, WORD sightOffsetY,
                             UWORD *hitDelayTicks, UBYTE *hitScore, UBYTE *hitVolume);
BOOL TargetsHandler_IsComplete(void);
BOOL TargetsHandler_IsUnqualified(void);
void TargetsHandler_RecordShot(BOOL hit);
UWORD TargetsHandler_GetPresentedCount(void);
BOOL TargetsHandler_RefirePromptReady(void);
void TargetsHandler_AcknowledgeRefire(void);
/* L1-L4: index of the current distance group (0..5, 6 when completed). */
UWORD TargetsHandler_GetDistanceGroupIndex(void);
/* L1-L4: drop the presentations of the current (failed or unfinished) distance
 * group attempt from the presented-target count used for Summary scaling. */
void TargetsHandler_DiscardDistanceGroupAttempt(void);
UWORD TargetsHandler_GetSlotCount(TargetDistance distance);
BOOL TargetsHandler_SelectSlot(TargetDistance distance, UWORD slotIndex);
BOOL TargetsHandler_GetTargetInfo(TargetDistance distance, TargetInfo *outInfo);
WORD TargetsHandler_GetWindDriftOffset(UWORD distance);

/* Practice Record Fire I: independent 20-target phases and tactical priority. */
void TargetsHandler_RecordStartPhase(UWORD phase);
void TargetsHandler_RecordStartPhaseDelayed(UWORD phase, ULONG delayTicks);
UWORD TargetsHandler_RecordGetPhase(void);
void TargetsHandler_RecordExhaustAmmo(void);
BOOL TargetsHandler_RecordPhaseComplete(void);
BOOL TargetsHandler_RecordPhaseResolved(void);
UWORD TargetsHandler_RecordTakePenalty(void);

/* Consume presentations which expired without a shot (timed levels L3-L5). */
UWORD TargetsHandler_ConsumeExpiredPresentations(void);

#endif
