#include "rangeHandler.h"

#include <dos/dos.h>
#include <exec/types.h>
#include <graphics/text.h>
#include <intuition/intuition.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <string.h>

#include "bob.h"
#include "gfx.h"
#include "input.h"
#include "levelManager.h"
#include "soundHandler.h"
#include "targetScoring.h"
#include "targetsHandler.h"

extern BOOL Input_Left(void);
extern BOOL Input_Right(void);
extern BOOL Input_Up(void);
extern BOOL Input_Down(void);

#define RAWKEY_J 0x26
#define RAWKEY_K 0x27
#define RAWKEY_M 0x37
#define RAWKEY_L 0x28
#define RAWKEY_G 0x24
#define RAWKEY_C 0x33
#define RAWKEY_PLUS 0x5E  /* Numeric keypad + */
#define RAWKEY_MINUS 0x0B /* Main keyboard - */
#define RAWKEY_KP_MINUS 0x4A
#define RAWKEY_EQUALS 0x0C /* Main keyboard = / shifted + */

/* Persistent for the lifetime of AMACS.  Both Settings and the J/K/M/L/G
 * shortcuts on the firing range operate on this same value. */
static RangeControlMode gPrimaryControl = RANGE_CONTROL_JOYSTICK;
static UWORD gWindSpeed = 0;
static UWORD gMouseSensitivity = 100;
static UWORD gGyroSensitivity = 200; /* GYRO MOUSE gain, see RANGE_GYRO_SENSITIVITY_* */
static RangePositionMode gPositionMode = RANGE_POSITION_AS_TRAINED;
static BOOL gSupportedPosition = FALSE; /* Effective position, not the menu setting. */
static RangeWindDirection gWindDirection = RANGE_WIND_FULL_LEFT;

RangeControlMode Range_GetPrimaryControl(void) {
    return gPrimaryControl;
}

void Range_SetPrimaryControl(RangeControlMode mode) {
    if (mode >= RANGE_CONTROL_JOYSTICK && mode <= RANGE_CONTROL_GYRO) {
        gPrimaryControl = mode;
    }
}

RangePositionMode Range_GetPositionMode(void) {
    return gPositionMode;
}
void Range_SetPositionMode(RangePositionMode mode) {
    if (mode <= RANGE_POSITION_UNSUPPORTED)
        gPositionMode = mode;
}
const char *Range_PositionModeName(RangePositionMode mode) {
    return mode == RANGE_POSITION_SUPPORTED     ? "SUPPORTED"
           : mode == RANGE_POSITION_UNSUPPORTED ? "UNSUPPORTED"
                                                : "AS TRAINED";
}
BOOL Range_GetSupportedPosition(void) {
    return gSupportedPosition;
}
void Range_SetSupportedPosition(BOOL supported) {
    Range_SetPositionMode(supported ? RANGE_POSITION_SUPPORTED : RANGE_POSITION_UNSUPPORTED);
}
/* Manual selection overrides the position prescribed by the course. */
static void UpdateEffectivePosition(void) {
    LevelManagerMode level = LevelManager_GetMode();
    BOOL trainedSupported =
        (level == LEVEL_MANAGER_MODE_LEVEL1 || level == LEVEL_MANAGER_MODE_LEVEL3 ||
         ((level == LEVEL_MANAGER_MODE_LEVEL5 || level == LEVEL_MANAGER_MODE_LEVEL6) &&
          TargetsHandler_GetPresentedCount() <= 20));
    gSupportedPosition = gPositionMode == RANGE_POSITION_SUPPORTED ||
                         (gPositionMode == RANGE_POSITION_AS_TRAINED && trainedSupported);
}

UWORD Range_GetMouseSensitivity(void) {
    return gMouseSensitivity;
}

void Range_SetMouseSensitivity(UWORD percent) {
    if (percent >= 5 && percent <= 100 && (percent % 5) == 0)
        gMouseSensitivity = percent;
}

UWORD Range_GetGyroSensitivity(void) {
    return gGyroSensitivity;
}

void Range_SetGyroSensitivity(UWORD percent) {
    if (percent >= RANGE_GYRO_SENSITIVITY_MIN && percent <= RANGE_GYRO_SENSITIVITY_MAX &&
        (percent % RANGE_GYRO_SENSITIVITY_STEP) == 0)
        gGyroSensitivity = percent;
}

UWORD Range_GetWindSpeed(void) {
    return gWindSpeed;
}

void Range_SetWindSpeed(UWORD mph) {
    if (mph <= 30 && (mph % 10) == 0)
        gWindSpeed = mph;
}

RangeWindDirection Range_GetWindDirection(void) {
    return gWindDirection;
}

void Range_SetWindDirection(RangeWindDirection direction) {
    if (direction >= RANGE_WIND_FULL_LEFT && direction <= RANGE_WIND_HALF_RIGHT)
        gWindDirection = direction;
}

static BOOL RangeControlLeft(void) {
    if (gPrimaryControl == RANGE_CONTROL_JOYSTICK)
        return Input_JoyLeft();
    if (gPrimaryControl == RANGE_CONTROL_KEYBOARD || gPrimaryControl == RANGE_CONTROL_LINKED)
        return Input_KeyboardLeft();
    return FALSE;
}
static BOOL RangeControlRight(void) {
    if (gPrimaryControl == RANGE_CONTROL_JOYSTICK)
        return Input_JoyRight();
    if (gPrimaryControl == RANGE_CONTROL_KEYBOARD || gPrimaryControl == RANGE_CONTROL_LINKED)
        return Input_KeyboardRight();
    return FALSE;
}
static BOOL RangeControlUp(void) {
    if (gPrimaryControl == RANGE_CONTROL_JOYSTICK)
        return Input_JoyUp();
    if (gPrimaryControl == RANGE_CONTROL_KEYBOARD || gPrimaryControl == RANGE_CONTROL_LINKED)
        return Input_KeyboardUp();
    return FALSE;
}
static BOOL RangeControlDown(void) {
    if (gPrimaryControl == RANGE_CONTROL_JOYSTICK)
        return Input_JoyDown();
    if (gPrimaryControl == RANGE_CONTROL_KEYBOARD || gPrimaryControl == RANGE_CONTROL_LINKED)
        return Input_KeyboardDown();
    return FALSE;
}
static BOOL RangeControlFirePressed(void) {
    if (gPrimaryControl == RANGE_CONTROL_JOYSTICK)
        return Input_JoyFirePressed();
    if (gPrimaryControl == RANGE_CONTROL_KEYBOARD)
        return Input_KeyboardFirePressed();
    return Input_MouseFirePressed();
}
static BOOL RangeControlFireDown(void) {
    if (gPrimaryControl == RANGE_CONTROL_JOYSTICK)
        return Input_JoyFireDown();
    if (gPrimaryControl == RANGE_CONTROL_KEYBOARD)
        return Input_KeyboardFireDown();
    return Input_MouseFireDown();
}
static void RangeDiscardInactiveFireEdges(void) {
    if (gPrimaryControl != RANGE_CONTROL_JOYSTICK)
        (void)Input_JoyFirePressed();
    if (gPrimaryControl != RANGE_CONTROL_KEYBOARD)
        (void)Input_KeyboardFirePressed();
    if (gPrimaryControl != RANGE_CONTROL_MOUSE && gPrimaryControl != RANGE_CONTROL_LINKED &&
        gPrimaryControl != RANGE_CONTROL_GYRO)
        (void)Input_MouseFirePressed();
}

#define FRONTSIGHT_RAW "gfx/FrontSight.raw"
#define FRONTSIGHT_MASK "gfx/FrontSight.mask"

#define REARSIGHT_RAW "gfx/RearSight.raw"
#define REARSIGHT_MASK "gfx/RearSight.mask"

#define FRONTSIGHT_W 83
#define FRONTSIGHT_H 79

#define REARSIGHT_W 115
#define REARSIGHT_H 115

#define SCR_W 320
#define SCR_H 256

#define OVERSCAN_X 41
#define OVERSCAN_X_EXTRA 16
#define OVERSCAN_X_TOTAL (OVERSCAN_X + OVERSCAN_X_EXTRA)
#define OVERSCAN_Y 16

#define RING_OFFSET_X (-16)
#define RING_OFFSET_Y (-51)

#define OCCL_REL_X (-6)
#define OCCL_REL_Y (REARSIGHT_H)
#define OCCL_W 124
#define OCCL_H 39

#define LEAD_MAX_PX 34
#define LEAD_MAX_FP (LEAD_MAX_PX * 256)

#define LEAD_FOLLOW_DIV 4
#define LEAD_DECAY_NUM 210
#define LEAD_DECAY_DEN 256
#define LEAD_STOP_FP (2 * 256)

#define DOS_TICKS_PER_SEC 50
#define SHOT_COOLDOWN_TICKS DOS_TICKS_PER_SEC

#define RECOIL_PIXELS 4
#define RECOIL_DOWN_TICKS 3
#define RECOIL_UP_TICKS 1
#define RECOIL_TOTAL_TICKS (RECOIL_UP_TICKS + RECOIL_DOWN_TICKS)
#define RECOIL_REAR_DELAY_TICKS 2

#define BREATH_PHASE_REST 0
#define BREATH_PHASE_UP 1
#define BREATH_PHASE_DOWN 2
#define BREATH_REST_TICKS (3 * DOS_TICKS_PER_SEC)
#define BREATH_MOVE_TICKS (2 * DOS_TICKS_PER_SEC)
#define BREATH_AMPLITUDE_PX 8
#define BREATH_LEAD_FP (2 * 256)

#define HAND_SWAY_PHASE_REST 0
#define HAND_SWAY_PHASE_LEFT 1
#define HAND_SWAY_PHASE_LEFT_RETURN 2
#define HAND_SWAY_PHASE_RIGHT 3
#define HAND_SWAY_PHASE_RIGHT_RETURN 4
#define HAND_SWAY_REST_TICKS (DOS_TICKS_PER_SEC / 2)
#define HAND_SWAY_MOVE_TICKS (DOS_TICKS_PER_SEC / 2)
#define HAND_SWAY_AMPLITUDE_PX 3
#define HAND_SWAY_LEAD_FP (3 * 256)

/* GYRO MOUSE assessment.  The sight position of the last frames before the
 * shot is kept; the spread of the real motion replaces the simulated
 * breathing/hand-sway phases.  Values are in lores pixels and can be tuned. */
#define GYRO_HISTORY_FRAMES 12         /* ~0.25 s at 50 Hz */
#define GYRO_BREATH_MAX_PX 2           /* vertical spread for BREATH CONTROL: OK */
#define GYRO_STEADY_MAX_PX 2           /* horizontal spread, unsupported position */
#define GYRO_STEADY_SUPPORTED_MAX_PX 4 /* horizontal spread, supported position */

static WORD GyroHistorySpan(const WORD *history, UWORD count) {
    WORD lo, hi;
    UWORD i;

    if (!history || count == 0) {
        return 0;
    }
    lo = hi = history[0];
    for (i = 1; i < count; i++) {
        if (history[i] < lo)
            lo = history[i];
        if (history[i] > hi)
            hi = history[i];
    }
    return (WORD)(hi - lo);
}

#define RELOAD_STATE_NONE 0
#define RELOAD_STATE_WAIT_PUSH 1
#define RELOAD_STATE_WAIT_PULL 2
#define RELOAD_STATE_FINISHING 3
#define RELOAD_FINISH_TICKS ((DOS_TICKS_PER_SEC * 5) / 2)
#define RELOAD_SPEECH_INITIAL_DELAY_TICKS (3 * DOS_TICKS_PER_SEC)
#define RELOAD_SPEECH_INTERVAL_TICKS (5 * DOS_TICKS_PER_SEC)
#define BIRD_AMBIENT_MIN_DELAY_TICKS (6 * DOS_TICKS_PER_SEC)
#define BIRD_AMBIENT_MAX_DELAY_TICKS (8 * DOS_TICKS_PER_SEC)

#define FRONT_AIM_X 41
#define FRONT_AIM_Y 10

#define RESULT_FLASH_TICKS 3
#define SCORE_FLASH_EXCELLENT_COLOR 9
#define SCORE_FLASH_GOOD_COLOR 10
#define SCORE_FLASH_AVERAGE_COLOR 30
#define SCORE_FLASH_BELOW_AVG_COLOR 29
#define SCORE_FLASH_POOR_COLOR 28
#define SCORE_FLASH_MISS_COLOR 24
#define RESULT_FLASH_THICKNESS 3

#define HUD_TEXT_X 11
#define HUD_TEXT_Y 11
#define HUD_RESULT_Y 24
#define HUD_QUALITY_Y 37
#define HUD_PAUSED_Y HUD_QUALITY_Y
#define HUD_FINAL_SCORE_Y (HUD_PAUSED_Y + 13)
#define HUD_ACCURACY_Y (HUD_FINAL_SCORE_Y + 13)
#define HUD_MAGAZINE_COUNT 2
#define HUD_AMMO_Y HUD_TEXT_Y
#define HUD_TEXT_PEN 25
#define HUD_SHADOW_PEN 31
#define HUD_QUALITY_SHADOW_PEN 24
#define HUD_FONT_NAME "topaz.font"
#define HUD_FONT_SIZE 8
#define HUD_SHADOW_OFFSET_X 1
#define HUD_SHADOW_OFFSET_Y 1
#define HUD_MARGIN_RIGHT 11
#define ENDROUND_TITLE_Y 61

// TODO: For testing purposes only, set it to the 30rd in the final release
#define HUD_MAGAZINE_SIZE 5

#define HUD_AMMO_MAX (HUD_MAGAZINE_COUNT * HUD_MAGAZINE_SIZE)
#define HUD_AMMO_BLOCK_CHAR ((char)0xDB)
#define HUD_AMMO_BLOCK_COUNT HUD_MAGAZINE_COUNT

// TODO: For testing purposes and demo version only
#define TIME_BONUS_MAX 300
#define TIME_BONUS_ZERO_TIME 90

static const struct TextAttr gHudFontAttr = {HUD_FONT_NAME, HUD_FONT_SIZE, FS_NORMAL, FPF_ROMFONT};

static UWORD gHitCount = 0;

typedef struct RangeSessionState RangeSessionState;

static void ResetHitCounter(void);
static UWORD CalculateAccuracyPercent(UWORD score);
static ULONG ElapsedSecondsSince(const struct DateStamp *start);
static ULONG ElapsedTicksSince(const struct DateStamp *start);
static void AddTicksToDateStamp(struct DateStamp *stamp, ULONG ticks);
static UWORD RandomBirdAmbientDelayTicks(void);
static void ScheduleBirdAmbient(RangeSessionState *state);
static void StopBirdAmbient(RangeSessionState *state);
static void UpdateBirdAmbient(RangeSessionState *state);
static UWORD CalculateTimeBonus(UWORD totalTime, UWORD accuracyPercent);
static UWORD ScaleSummaryScore(UWORD score);

/* Record containing range state flags
 * TODO: Turn it into global pseudo-object gState */
typedef struct RangeSessionState {
    WORD ringX;
    WORD ringY;
    LONG ax;
    LONG ay;
    LONG vx;
    LONG vy;
    LONG leadX;
    LONG leadY;

    int prevDirX;
    int prevDirY;
    UWORD holdX;
    UWORD holdY;

    BOOL shotCooldownActive;
    BOOL shotNeedsRelease;
    BOOL recoilActive;
    UWORD recoilTick;
    struct DateStamp lastShotStamp;

    WORD rearRecoilHistory[RECOIL_REAR_DELAY_TICKS];
    WORD currentFrontRecoilY;
    WORD currentRearRecoilY;

    BOOL paused;
    BOOL shotTaken;
    BOOL lastShotHit;
    UBYTE lastShotScore;

    UWORD resultFlashTicks;
    UWORD resultFlashColor;

    UWORD ammoCount;
    UBYTE reloadState;
    BOOL reloadNeedsNeutral;
    struct DateStamp reloadSpeechStamp;
    BOOL reloadSpeechStampValid;
    BOOL reloadSpeechFirstPromptPending;
    struct DateStamp reloadFinishStamp;
    BOOL reloadFinishStampValid;
    UWORD sessionScore;

    BOOL showFinalScore;
    BOOL sessionComplete;
    BOOL roundEnding;
    BOOL levelCompleted;

    /* Frozen snapshot of the last shot, used by the end-of-round screen. */
    BOOL finalShotValid;
    BOOL finalShotHitSnap;
    UBYTE finalShotScoreSnap;

    struct DateStamp finalScoreStamp;
    BOOL finalScoreStampValid;
    struct DateStamp roundStartStamp;

    UBYTE breathPhase;
    WORD breathOffsetY;
    LONG breathLeadTargetY;
    struct DateStamp breathPhaseStamp;
    BOOL breathPhaseStampValid;

    UBYTE handSwayPhase;
    WORD handSwayOffsetX;
    WORD handSwayRearOffsetX;
    LONG handSwayLeadTargetX;
    struct DateStamp handSwayPhaseStamp;
    BOOL handSwayPhaseStampValid;

    BOOL birdAmbientEnabled;
    struct DateStamp birdAmbientStamp;
    BOOL birdAmbientStampValid;
    UWORD birdAmbientDelayTicks;
} RangeSessionState;

/* Mandatory function to reset and restore range state */
static void InitRangeSessionState(RangeSessionState *state, BOOL isNewGameSession) {
    if (!state) {
        return;
    }

    memset(state, 0, sizeof(*state));

    state->ringX = (SCR_W - REARSIGHT_W) / 2;
    state->ringY = (SCR_H - REARSIGHT_H) / 2;
    state->ammoCount =
        (LevelManager_GetMode() == LEVEL_MANAGER_MODE_LEVEL5 ||
         LevelManager_GetMode() == LEVEL_MANAGER_MODE_LEVEL6)
            ? 20
            : LevelManager_GetConfig()->magazineSize * LevelManager_GetConfig()->magazineCount;
    state->reloadState = RELOAD_STATE_NONE;
    state->reloadNeedsNeutral = FALSE;
    state->reloadSpeechStampValid = FALSE;
    state->reloadSpeechFirstPromptPending = FALSE;
    state->reloadFinishStampValid = FALSE;
    state->sessionScore = 0;
    state->lastShotScore = SCORE_MISS;
    state->resultFlashColor = SCORE_FLASH_MISS_COLOR;
    state->paused = FALSE;
    state->showFinalScore = FALSE;
    state->sessionComplete = FALSE;
    state->roundEnding = FALSE;
    state->levelCompleted = FALSE;
    state->finalShotValid = FALSE;
    state->finalShotHitSnap = FALSE;
    state->finalShotScoreSnap = SCORE_MISS;
    state->breathPhase = BREATH_PHASE_REST;
    state->breathOffsetY = 0;
    state->breathLeadTargetY = 0;
    state->breathPhaseStampValid = FALSE;
    state->handSwayPhase = HAND_SWAY_PHASE_REST;
    state->handSwayOffsetX = 0;
    state->handSwayRearOffsetX = 0;
    state->handSwayLeadTargetX = 0;
    state->handSwayPhaseStampValid = FALSE;
    state->birdAmbientEnabled = FALSE;
    state->birdAmbientStampValid = FALSE;
    state->birdAmbientDelayTicks = 0;

    Input_ResetState();
    TargetsHandler_Reset();

    if (isNewGameSession) {
        ResetHitCounter();
        TargetScoring_Reset();

        state->lastShotHit = FALSE;
        state->lastShotScore = SCORE_MISS;
        state->resultFlashTicks = 0;
        state->resultFlashColor = SCORE_FLASH_MISS_COLOR;
        state->finalShotValid = FALSE;
        state->finalShotHitSnap = FALSE;
        state->finalShotScoreSnap = SCORE_MISS;
    }

    IS_NEW_GAME_SESSION = FALSE;
}

static void ResetHitCounter(void) {
    gHitCount = 0;
}

static ULONG ElapsedSecondsSince(const struct DateStamp *start) {
    struct DateStamp now;
    LONG totalTicks;

    DateStamp(&now);

    totalTicks = (now.ds_Days - start->ds_Days) * 24 * 60 * 60 * DOS_TICKS_PER_SEC;
    totalTicks += (now.ds_Minute - start->ds_Minute) * 60 * DOS_TICKS_PER_SEC;
    totalTicks += (now.ds_Tick - start->ds_Tick);

    if (totalTicks <= 0) {
        return 0;
    }

    return (ULONG)(totalTicks / DOS_TICKS_PER_SEC);
}

static void StartBreathPhase(RangeSessionState *state, UBYTE phase) {
    state->breathPhase = phase;
    state->breathPhaseStampValid = TRUE;
    DateStamp(&state->breathPhaseStamp);

    if (phase == BREATH_PHASE_REST) {
        state->breathOffsetY = 0;
        state->breathLeadTargetY = 0;
    } else if (phase == BREATH_PHASE_UP) {
        state->breathOffsetY = 0;
        state->breathLeadTargetY = -BREATH_LEAD_FP;
    } else {
        state->breathOffsetY = -BREATH_AMPLITUDE_PX;
        state->breathLeadTargetY = BREATH_LEAD_FP;
    }
}

static WORD UpdateBreathing(RangeSessionState *state, BOOL joystickMoving) {
    ULONG elapsed;
    WORD oldOffset;
    WORD newOffset;

    if (!state) {
        return 0;
    }

    if (joystickMoving) {
        state->breathPhase = BREATH_PHASE_REST;
        state->breathOffsetY = 0;
        state->breathLeadTargetY = 0;
        state->breathPhaseStampValid = FALSE;
        return 0;
    }

    if (!state->breathPhaseStampValid) {
        StartBreathPhase(state, BREATH_PHASE_REST);
        return 0;
    }

    oldOffset = state->breathOffsetY;
    newOffset = oldOffset;
    elapsed = ElapsedTicksSince(&state->breathPhaseStamp);

    if (state->breathPhase == BREATH_PHASE_REST) {
        newOffset = 0;
        state->breathLeadTargetY = 0;

        if (elapsed >= BREATH_REST_TICKS) {
            StartBreathPhase(state, BREATH_PHASE_UP);
            return 0;
        }
    } else if (state->breathPhase == BREATH_PHASE_UP) {
        state->breathLeadTargetY = -BREATH_LEAD_FP;

        if (elapsed >= BREATH_MOVE_TICKS) {
            newOffset = -BREATH_AMPLITUDE_PX;
            state->breathOffsetY = newOffset;
            StartBreathPhase(state, BREATH_PHASE_DOWN);
            return (WORD)(newOffset - oldOffset);
        } else {
            newOffset = (WORD) - (((LONG)elapsed * BREATH_AMPLITUDE_PX) / BREATH_MOVE_TICKS);
        }
    } else {
        state->breathLeadTargetY = BREATH_LEAD_FP;

        if (elapsed >= BREATH_MOVE_TICKS) {
            newOffset = 0;
            state->breathOffsetY = newOffset;
            StartBreathPhase(state, BREATH_PHASE_REST);
            return (WORD)(newOffset - oldOffset);
        } else {
            newOffset = (WORD)(-BREATH_AMPLITUDE_PX +
                               (((LONG)elapsed * BREATH_AMPLITUDE_PX) / BREATH_MOVE_TICKS));
        }
    }

    state->breathOffsetY = newOffset;
    return (WORD)(newOffset - oldOffset);
}

static WORD HandSwayRearOffsetFromSightOffset(WORD sightOffsetX) {
    if (sightOffsetX <= -2) {
        return -1;
    }

    if (sightOffsetX >= 2) {
        return 1;
    }

    return 0;
}

static void StartHandSwayPhase(RangeSessionState *state, UBYTE phase) {
    state->handSwayPhase = phase;
    state->handSwayPhaseStampValid = TRUE;
    DateStamp(&state->handSwayPhaseStamp);

    if (phase == HAND_SWAY_PHASE_REST) {
        state->handSwayOffsetX = 0;
        state->handSwayLeadTargetX = 0;
    } else if (phase == HAND_SWAY_PHASE_LEFT) {
        state->handSwayOffsetX = 0;
        state->handSwayLeadTargetX = -HAND_SWAY_LEAD_FP;
    } else if (phase == HAND_SWAY_PHASE_LEFT_RETURN) {
        state->handSwayOffsetX = -HAND_SWAY_AMPLITUDE_PX;
        state->handSwayLeadTargetX = HAND_SWAY_LEAD_FP;
    } else if (phase == HAND_SWAY_PHASE_RIGHT) {
        state->handSwayOffsetX = 0;
        state->handSwayLeadTargetX = HAND_SWAY_LEAD_FP;
    } else {
        state->handSwayOffsetX = HAND_SWAY_AMPLITUDE_PX;
        state->handSwayLeadTargetX = -HAND_SWAY_LEAD_FP;
    }

    state->handSwayRearOffsetX = HandSwayRearOffsetFromSightOffset(state->handSwayOffsetX);
}

static WORD UpdateHandSway(RangeSessionState *state, BOOL joystickMoving) {
    ULONG elapsed;
    WORD oldOffset;
    WORD newOffset;
    WORD oldRearOffset;
    WORD newRearOffset;

    if (!state) {
        return 0;
    }

    if (joystickMoving || gSupportedPosition) {
        state->handSwayPhase = HAND_SWAY_PHASE_REST;
        state->handSwayOffsetX = 0;
        state->handSwayRearOffsetX = 0;
        state->handSwayLeadTargetX = 0;
        state->handSwayPhaseStampValid = FALSE;
        return 0;
    }

    if (!state->handSwayPhaseStampValid) {
        StartHandSwayPhase(state, HAND_SWAY_PHASE_REST);
        return 0;
    }

    oldOffset = state->handSwayOffsetX;
    oldRearOffset = state->handSwayRearOffsetX;
    newOffset = oldOffset;
    elapsed = ElapsedTicksSince(&state->handSwayPhaseStamp);

    if (state->handSwayPhase == HAND_SWAY_PHASE_REST) {
        newOffset = 0;
        state->handSwayLeadTargetX = 0;

        if (elapsed >= HAND_SWAY_REST_TICKS) {
            StartHandSwayPhase(state, HAND_SWAY_PHASE_LEFT);
            return 0;
        }
    } else if (state->handSwayPhase == HAND_SWAY_PHASE_LEFT) {
        state->handSwayLeadTargetX = -HAND_SWAY_LEAD_FP;

        if (elapsed >= HAND_SWAY_MOVE_TICKS) {
            newOffset = -HAND_SWAY_AMPLITUDE_PX;
            state->handSwayOffsetX = newOffset;
            StartHandSwayPhase(state, HAND_SWAY_PHASE_LEFT_RETURN);
            return (WORD)(state->handSwayRearOffsetX - oldRearOffset);
        } else {
            newOffset = (WORD) - (((LONG)elapsed * HAND_SWAY_AMPLITUDE_PX) / HAND_SWAY_MOVE_TICKS);
        }
    } else if (state->handSwayPhase == HAND_SWAY_PHASE_LEFT_RETURN) {
        state->handSwayLeadTargetX = HAND_SWAY_LEAD_FP;

        if (elapsed >= HAND_SWAY_MOVE_TICKS) {
            newOffset = 0;
            state->handSwayOffsetX = newOffset;
            StartHandSwayPhase(state, HAND_SWAY_PHASE_RIGHT);
            return (WORD)(state->handSwayRearOffsetX - oldRearOffset);
        } else {
            newOffset = (WORD)(-HAND_SWAY_AMPLITUDE_PX +
                               (((LONG)elapsed * HAND_SWAY_AMPLITUDE_PX) / HAND_SWAY_MOVE_TICKS));
        }
    } else if (state->handSwayPhase == HAND_SWAY_PHASE_RIGHT) {
        state->handSwayLeadTargetX = HAND_SWAY_LEAD_FP;

        if (elapsed >= HAND_SWAY_MOVE_TICKS) {
            newOffset = HAND_SWAY_AMPLITUDE_PX;
            state->handSwayOffsetX = newOffset;
            StartHandSwayPhase(state, HAND_SWAY_PHASE_RIGHT_RETURN);
            return (WORD)(state->handSwayRearOffsetX - oldRearOffset);
        } else {
            newOffset = (WORD)(((LONG)elapsed * HAND_SWAY_AMPLITUDE_PX) / HAND_SWAY_MOVE_TICKS);
        }
    } else {
        state->handSwayLeadTargetX = -HAND_SWAY_LEAD_FP;

        if (elapsed >= HAND_SWAY_MOVE_TICKS) {
            newOffset = 0;
            state->handSwayOffsetX = newOffset;
            StartHandSwayPhase(state, HAND_SWAY_PHASE_REST);
            return (WORD)(state->handSwayRearOffsetX - oldRearOffset);
        } else {
            newOffset = (WORD)(HAND_SWAY_AMPLITUDE_PX -
                               (((LONG)elapsed * HAND_SWAY_AMPLITUDE_PX) / HAND_SWAY_MOVE_TICKS));
        }
    }

    state->handSwayOffsetX = newOffset;
    newRearOffset = HandSwayRearOffsetFromSightOffset(newOffset);
    state->handSwayRearOffsetX = newRearOffset;
    return (WORD)(newRearOffset - oldRearOffset);
}

static UWORD CalculateTimeBonus(UWORD totalTime, UWORD accuracyPercent) {
    UWORD raw;

    if (accuracyPercent == 0 || totalTime >= TIME_BONUS_ZERO_TIME) {
        return 0;
    }

    raw = (UWORD)(((TIME_BONUS_ZERO_TIME - totalTime) * TIME_BONUS_MAX) / TIME_BONUS_ZERO_TIME);

    return (UWORD)(((ULONG)raw * accuracyPercent) / 100);
}

static UWORD ScaleSummaryScore(UWORD score) {
    UWORD count = TargetsHandler_GetPresentedCount();
    ULONG scaled;

    /* Normalize all courses to the original ten-target scoring scale.
     * Rounding is applied only after scaling to avoid early truncation. */
    if (count == 0) {
        return 0;
    }
    scaled = ((ULONG)score * 20UL * 10UL + count / 2UL) / count;

    if (scaled > 65535UL) {
        return 65535;
    }

    return (UWORD)scaled;
}

static void RegisterHit(void) {
    if (gHitCount < 65535) {
        gHitCount++;
    }
}

static UWORD GetHitCount(void) {
    return gHitCount;
}

/* L1-L4 distance group checkpoint.  Only hits from a passed group attempt
 * count: on refire (or when the level ends mid-attempt) the HUD hit counter,
 * session score, hit maps/per-distance scores and presented-target count are
 * rolled back to the start of the failed attempt.  Ammunition is not. */
typedef struct DistanceGroupCheckpoint {
    UWORD groupIndex;
    UWORD hitCount;
    UWORD sessionScore;
} DistanceGroupCheckpoint;

static void SaveDistanceGroupCheckpoint(DistanceGroupCheckpoint *cp, UWORD sessionScore) {
    TargetScoring_SaveCheckpoint();
    cp->groupIndex = TargetsHandler_GetDistanceGroupIndex();
    cp->hitCount = GetHitCount();
    cp->sessionScore = sessionScore;
}

/* Call after every RecordShot (shot or expired presentation): a new
 * checkpoint is taken as soon as a distance group has been passed. */
static void SyncDistanceGroupCheckpoint(DistanceGroupCheckpoint *cp, UWORD sessionScore) {
    if (LevelManager_GetConfig()->sequentialDistances &&
        TargetsHandler_GetDistanceGroupIndex() != cp->groupIndex) {
        SaveDistanceGroupCheckpoint(cp, sessionScore);
    }
}

static void RestoreDistanceGroupCheckpoint(const DistanceGroupCheckpoint *cp, UWORD *sessionScore) {
    if (!LevelManager_GetConfig()->sequentialDistances)
        return;
    TargetScoring_RestoreCheckpoint();
    TargetsHandler_DiscardDistanceGroupAttempt();
    gHitCount = cp->hitCount;
    *sessionScore = cp->sessionScore;
}

static UWORD BuildHitCounterText(char *buf, UWORD value) {
    char digits[5];
    UWORD digitCount = 0;
    UWORD pos = 0;
    UWORD i;
    UWORD temp = value;

    buf[pos++] = 'H';
    buf[pos++] = 'I';
    buf[pos++] = 'T';
    buf[pos++] = 'S';
    buf[pos++] = ':';
    buf[pos++] = ' ';

    if (temp == 0) {
        buf[pos++] = '0';
        buf[pos] = '\0';
        return pos;
    }

    while (temp > 0 && digitCount < 5) {
        digits[digitCount++] = (char)('0' + (temp % 10));
        temp /= 10;
    }

    for (i = 0; i < digitCount; i++) {
        buf[pos++] = digits[digitCount - 1 - i];
    }

    buf[pos] = '\0';
    return pos;
}

static UWORD BuildAccuracyText(char *buf, UWORD value) {
    static const char prefix[] = "ACCURACY: ";
    char digits[3];
    UWORD digitCount = 0;
    UWORD pos = 0;
    UWORD i;
    UWORD temp = value;

    for (i = 0; i < (sizeof(prefix) - 1); i++) {
        buf[pos++] = prefix[i];
    }

    if (temp == 0) {
        buf[pos++] = '0';
        buf[pos++] = '%';
        buf[pos] = '\0';
        return pos;
    }

    while (temp > 0 && digitCount < 3) {
        digits[digitCount++] = (char)('0' + (temp % 10));
        temp /= 10;
    }

    for (i = 0; i < digitCount; i++) {
        buf[pos++] = digits[digitCount - 1 - i];
    }

    buf[pos++] = '%';
    buf[pos] = '\0';
    return pos;
}

static UWORD CalculateAccuracyPercent(UWORD score) {
    UWORD count = TargetsHandler_GetPresentedCount();
    ULONG maximum;
    ULONG percent;

    if (count == 0) {
        return 0;
    }
    maximum = (ULONG)count * SCORE_EXCELLENT;
    percent = ((ULONG)score * 100UL) / maximum;

    if (percent > 100UL) {
        percent = 100UL;
    }

    return (UWORD)percent;
}

static UWORD TextLen(const char *text) {
    UWORD len = 0;

    if (!text) {
        return 0;
    }

    while (text[len] != '\0') {
        len++;
    }

    return len;
}

static void DebugBeepError(SoundError err) {
    UWORD count = 0;
    UWORD i;

    switch (err) {
        case SOUND_ERR_PORT:
            count = 1;
            break;
        case SOUND_ERR_IOREQ:
            count = 2;
            break;
        case SOUND_ERR_OPENDEVICE:
            count = 3;
            break;
        case SOUND_ERR_OPENFILE:
            count = 4;
            break;
        case SOUND_ERR_FILESIZE:
            count = 5;
            break;
        case SOUND_ERR_ALLOCMEM:
            count = 6;
            break;
        case SOUND_ERR_READFILE:
            count = 7;
            break;
        default:
            count = 1;
            break;
    }

    for (i = 0; i < count; i++) {
        Delay(8);
    }
}

static ULONG ElapsedTicksSince(const struct DateStamp *start) {
    struct DateStamp now;
    LONG dd;
    LONG dm;
    LONG dt;
    LONG total;

    DateStamp(&now);

    dd = (LONG)now.ds_Days - (LONG)start->ds_Days;
    dm = (LONG)now.ds_Minute - (LONG)start->ds_Minute;
    dt = (LONG)now.ds_Tick - (LONG)start->ds_Tick;

    total = dd * (24L * 60L * 60L * DOS_TICKS_PER_SEC) + dm * (60L * DOS_TICKS_PER_SEC) + dt;

    if (total < 0) {
        total = 0;
    }

    return (ULONG)total;
}

static void AddTicksToDateStamp(struct DateStamp *stamp, ULONG ticks) {
    ULONG ticksPerMinute = (ULONG)(60L * DOS_TICKS_PER_SEC);
    ULONG minutesPerDay = (ULONG)(24L * 60L);
    ULONG totalTicks;
    ULONG extraMinutes;
    ULONG totalMinutes;

    if (!stamp || ticks == 0) {
        return;
    }

    totalTicks = (ULONG)stamp->ds_Tick + ticks;
    extraMinutes = totalTicks / ticksPerMinute;
    stamp->ds_Tick = (LONG)(totalTicks % ticksPerMinute);

    totalMinutes = (ULONG)stamp->ds_Minute + extraMinutes;
    stamp->ds_Days += (LONG)(totalMinutes / minutesPerDay);
    stamp->ds_Minute = (LONG)(totalMinutes % minutesPerDay);
}

static UWORD RandomBirdAmbientDelayTicks(void) {
    struct DateStamp now;
    UWORD span;
    ULONG seed;

    DateStamp(&now);
    span = (UWORD)(BIRD_AMBIENT_MAX_DELAY_TICKS - BIRD_AMBIENT_MIN_DELAY_TICKS + 1);
    seed = (ULONG)now.ds_Tick + ((ULONG)now.ds_Minute * 37UL) + ((ULONG)now.ds_Days * 13UL);
    return (UWORD)(BIRD_AMBIENT_MIN_DELAY_TICKS + (seed % span));
}

static void ScheduleBirdAmbient(RangeSessionState *state) {
    if (!state) {
        return;
    }

    state->birdAmbientEnabled = TRUE;
    DateStamp(&state->birdAmbientStamp);
    state->birdAmbientDelayTicks = RandomBirdAmbientDelayTicks();
    state->birdAmbientStampValid = TRUE;
}

static void StopBirdAmbient(RangeSessionState *state) {
    if (state) {
        state->birdAmbientEnabled = FALSE;
        state->birdAmbientStampValid = FALSE;
        state->birdAmbientDelayTicks = 0;
    }

    Sound_StopBirdAmbient(FALSE);
    Sound_SetWindSpeed(0);
}

static void UpdateBirdAmbient(RangeSessionState *state) {
    if (!state || !state->birdAmbientEnabled || Sound_IsWindAmbientEnabled()) {
        return;
    }

    if (!state->birdAmbientStampValid) {
        ScheduleBirdAmbient(state);
        return;
    }

    if (ElapsedTicksSince(&state->birdAmbientStamp) < state->birdAmbientDelayTicks) {
        return;
    }

    Sound_PlayBirdAmbient();
    ScheduleBirdAmbient(state);
}

static void StartReloadPrompt(RangeSessionState *state) {
    if (!state) {
        return;
    }

    state->reloadState = RELOAD_STATE_WAIT_PUSH;
    state->reloadNeedsNeutral = TRUE;
    DateStamp(&state->reloadSpeechStamp);
    state->reloadSpeechStampValid = TRUE;
    state->reloadSpeechFirstPromptPending = TRUE;
}

static void CompleteReloadPrompt(RangeSessionState *state) {
    if (!state) {
        return;
    }

    state->reloadState = RELOAD_STATE_NONE;
    state->reloadNeedsNeutral = TRUE;
    state->reloadSpeechStampValid = FALSE;
    state->reloadSpeechFirstPromptPending = FALSE;
    state->reloadFinishStampValid = FALSE;
    /* Do not stop Speech_Reload here. If the instructor has already started
     * saying "Reload! Reload!", let the sample finish naturally. Any
     * Speech_Hit cue that happens during this short window is intentionally
     * skipped by the speech channel priority logic.
     */
}

static void StartReloadFinishing(RangeSessionState *state) {
    if (!state) {
        return;
    }

    state->reloadState = RELOAD_STATE_FINISHING;
    state->reloadNeedsNeutral = TRUE;
    state->reloadSpeechStampValid = FALSE;
    state->reloadSpeechFirstPromptPending = FALSE;
    DateStamp(&state->reloadFinishStamp);
    state->reloadFinishStampValid = TRUE;
}

static void UpdateReloadFinishing(RangeSessionState *state) {
    if (!state || state->reloadState != RELOAD_STATE_FINISHING) {
        return;
    }

    if (!state->reloadFinishStampValid) {
        DateStamp(&state->reloadFinishStamp);
        state->reloadFinishStampValid = TRUE;
        return;
    }

    if (ElapsedTicksSince(&state->reloadFinishStamp) >= RELOAD_FINISH_TICKS) {
        CompleteReloadPrompt(state);
    }
}

static void UpdateReloadSpeech(RangeSessionState *state) {
    ULONG elapsed;
    ULONG delayTicks;

    if (!state || (state->reloadState != RELOAD_STATE_WAIT_PUSH &&
                   state->reloadState != RELOAD_STATE_WAIT_PULL)) {
        return;
    }

    if (!state->reloadSpeechStampValid) {
        DateStamp(&state->reloadSpeechStamp);
        state->reloadSpeechStampValid = TRUE;
        state->reloadSpeechFirstPromptPending = TRUE;
        return;
    }

    elapsed = ElapsedTicksSince(&state->reloadSpeechStamp);
    delayTicks = state->reloadSpeechFirstPromptPending ? RELOAD_SPEECH_INITIAL_DELAY_TICKS
                                                       : RELOAD_SPEECH_INTERVAL_TICKS;

    if (elapsed >= delayTicks) {
        Sound_PlaySpeechReload();
        DateStamp(&state->reloadSpeechStamp);
        state->reloadSpeechFirstPromptPending = FALSE;
    }
}

static BOOL ShotCooldownReady(BOOL active, const struct DateStamp *lastShotStamp) {
    if (!active) {
        return TRUE;
    }

    return (ElapsedTicksSince(lastShotStamp) >= SHOT_COOLDOWN_TICKS) ? TRUE : FALSE;
}

static void MarkShotFired(BOOL *active, struct DateStamp *lastShotStamp) {
    DateStamp(lastShotStamp);
    *active = TRUE;
}

static BOOL IntersectRect(WORD ax, WORD ay, WORD aw, WORD ah, WORD bx, WORD by, WORD bw, WORD bh,
                          WORD *outX, WORD *outY, WORD *outW, WORD *outH) {
    WORD x1 = (ax > bx) ? ax : bx;
    WORD y1 = (ay > by) ? ay : by;
    WORD x2 = ((ax + aw) < (bx + bw)) ? (ax + aw) : (bx + bw);
    WORD y2 = ((ay + ah) < (by + bh)) ? (ay + ah) : (by + bh);
    WORD w = (WORD)(x2 - x1);
    WORD h = (WORD)(y2 - y1);

    if (w <= 0 || h <= 0) {
        return FALSE;
    }

    *outX = x1;
    *outY = y1;
    *outW = w;
    *outH = h;
    return TRUE;
}

static void DrawMaskedClipped(const struct BitMap *srcBm, PLANEPTR maskPlane,
                              struct RastPort *dstRP, WORD dstX, WORD dstY, WORD srcW, WORD srcH) {
    WORD sx = 0;
    WORD sy = 0;
    WORD w = srcW;
    WORD h = srcH;
    WORD dx = dstX;
    WORD dy = dstY;

    if (!srcBm || !maskPlane || !dstRP || !dstRP->BitMap) {
        return;
    }

    if (dx < 0) {
        sx = (WORD)(-dx);
        w = (WORD)(w - sx);
        dx = 0;
    }

    if (dy < 0) {
        sy = (WORD)(-dy);
        h = (WORD)(h - sy);
        dy = 0;
    }

    if ((dx + w) > SCR_W) {
        w = (WORD)(SCR_W - dx);
    }

    if ((dy + h) > SCR_H) {
        h = (WORD)(SCR_H - dy);
    }

    if (w <= 0 || h <= 0) {
        return;
    }

    BltMaskBitMapRastPort((struct BitMap *)srcBm, sx, sy, dstRP, dx, dy, w, h, 0xE0, maskPlane);
    WaitBlit();
}

static WORD RecoilOffsetY(BOOL *active, UWORD *tick) {
    WORD offset = 0;

    if (!*active) {
        return 0;
    }

    if (*tick < RECOIL_UP_TICKS) {
        offset = (WORD)(*tick + 1);

        if (offset > RECOIL_PIXELS) {
            offset = RECOIL_PIXELS;
        }
    } else if (*tick < RECOIL_TOTAL_TICKS) {
        UWORD downTick = (UWORD)(*tick - RECOIL_UP_TICKS);
        offset = (WORD)(RECOIL_PIXELS - (downTick + 1));

        if (offset < 0) {
            offset = 0;
        }
    }

    (*tick)++;

    if (*tick >= RECOIL_TOTAL_TICKS) {
        *tick = 0;
        *active = FALSE;
    }

    return (WORD)(-offset);
}

static WORD RearRecoilOffsetY(WORD frontRecoilY, WORD *history) {
    WORD delayed = history[0];
    UWORD i;

    for (i = 0; i < (RECOIL_REAR_DELAY_TICKS - 1); i++) {
        history[i] = history[i + 1];
    }

    history[RECOIL_REAR_DELAY_TICKS - 1] = frontRecoilY;
    return delayed;
}

/* 17x17 corner overlay used on the firing range while one of the
 * special palette modes is active.  The shape is intentionally hard-edged:
 * it is drawn last, above sights/HUD, so moving optics can pass underneath it. */
static void DrawSpecialModeVignette(struct RastPort *rp) {
    static const UBYTE cornerWidth[17] = {17, 15, 12, 11, 10, 9, 7, 6, 6, 5, 4, 3, 2, 2, 2, 1, 1};
    UWORD y;

    if (!rp || !(Gfx_IsNightVisionEnabled() || Gfx_IsRedRoomEnabled() || Gfx_IsAmberEnabled())) {
        return;
    }

    SetAPen(rp, HUD_TEXT_PEN);

    for (y = 0; y < 17; y++) {
        UWORD w = cornerWidth[y];
        WORD bottomY = (WORD)(SCR_H - 1 - y);

        /* Top-left / top-right. */
        RectFill(rp, 0, (WORD)y, (WORD)(w - 1), (WORD)y);
        RectFill(rp, (WORD)(SCR_W - w), (WORD)y, SCR_W - 1, (WORD)y);

        /* Bottom-left / bottom-right: vertical mirror of the same corner. */
        RectFill(rp, 0, bottomY, (WORD)(w - 1), bottomY);
        RectFill(rp, (WORD)(SCR_W - w), bottomY, SCR_W - 1, bottomY);
    }
}

static void DrawResultFlash(struct RastPort *rp, UWORD colorIndex) {
    if (!rp) {
        return;
    }

    SetAPen(rp, colorIndex);
    RectFill(rp, 0, 0, SCR_W - 1, RESULT_FLASH_THICKNESS - 1);
    RectFill(rp, 0, SCR_H - RESULT_FLASH_THICKNESS, SCR_W - 1, SCR_H - 1);
    RectFill(rp, 0, 0, RESULT_FLASH_THICKNESS - 1, SCR_H - 1);
    RectFill(rp, SCR_W - RESULT_FLASH_THICKNESS, 0, SCR_W - 1, SCR_H - 1);
}

/* 17x15 shot marker, centered on the corrected impact. One-pixel gaps
 * separate the white center from the black 7px/5px arms. */
static void DrawShotImpactMarker(struct RastPort *rp, WORD x, WORD y) {
    if (!rp)
        return;
    SetAPen(rp, 0);
    if (y >= 0 && y < SCR_H) {
        WORD a = (WORD)(x - 8), b = (WORD)(x - 2);
        if (a < 0)
            a = 0;
        if (b >= SCR_W)
            b = SCR_W - 1;
        if (a <= b)
            RectFill(rp, a, y, b, y);
        a = (WORD)(x + 2);
        b = (WORD)(x + 8);
        if (a < 0)
            a = 0;
        if (b >= SCR_W)
            b = SCR_W - 1;
        if (a <= b)
            RectFill(rp, a, y, b, y);
    }
    if (x >= 0 && x < SCR_W) {
        WORD a = (WORD)(y - 6), b = (WORD)(y - 2);
        if (a < 0)
            a = 0;
        if (b >= SCR_H)
            b = SCR_H - 1;
        if (a <= b)
            RectFill(rp, x, a, x, b);
        a = (WORD)(y + 2);
        b = (WORD)(y + 6);
        if (a < 0)
            a = 0;
        if (b >= SCR_H)
            b = SCR_H - 1;
        if (a <= b)
            RectFill(rp, x, a, x, b);
    }
    if (x >= 0 && x < SCR_W && y >= 0 && y < SCR_H) {
        SetAPen(rp, HUD_SHADOW_PEN);
        WritePixel(rp, x, y);
    }
}

static void DrawTextWithShadowEx(struct RastPort *rp, struct TextFont *font, WORD x, WORD y,
                                 UWORD pen, UWORD shadowColor, const char *text, UWORD len) {
    if (!rp || !text || len == 0) {
        return;
    }

    if (font) {
        SetFont(rp, font);
    }

    SetDrMd(rp, JAM1);

    SetAPen(rp, shadowColor);
    Move(rp, x + HUD_SHADOW_OFFSET_X, y + HUD_SHADOW_OFFSET_Y + rp->TxBaseline);
    Text(rp, (STRPTR)text, len);

    SetAPen(rp, pen);
    Move(rp, x, y + rp->TxBaseline);
    Text(rp, (STRPTR)text, len);
}

static void DrawTextWithShadow(struct RastPort *rp, struct TextFont *font, WORD x, WORD y,
                               UWORD pen, const char *text, UWORD len) {
    DrawTextWithShadowEx(rp, font, x, y, pen, HUD_SHADOW_PEN, text, len);
}

static void DrawHitCounter(struct RastPort *rp, struct TextFont *font) {
    char text[16];
    UWORD len;

    len = BuildHitCounterText(text, GetHitCount());
    DrawTextWithShadow(rp, font, HUD_TEXT_X, HUD_TEXT_Y, HUD_TEXT_PEN, text, len);
}

static void DrawLevelTitle(struct RastPort *rp, struct TextFont *font) {
    const char *gLevelTitle = LevelManager_GetConfig()->title;
    if ((LevelManager_GetMode() == LEVEL_MANAGER_MODE_LEVEL5 ||
         LevelManager_GetMode() == LEVEL_MANAGER_MODE_LEVEL6)) {
        gLevelTitle = LevelManager_GetMode() == LEVEL_MANAGER_MODE_LEVEL6
                          ? (TargetsHandler_RecordGetPhase() == 0 ? "LEVEL 6 - PHASE I"
                                                                  : "LEVEL 6 - PHASE II")
                          : (TargetsHandler_RecordGetPhase() == 0 ? "LEVEL 5 - PHASE I"
                                                                  : "LEVEL 5 - PHASE II");
    }
    UWORD len;
    WORD width;
    WORD x;

    if (!rp) {
        return;
    }

    if (font) {
        SetFont(rp, font);
    }

    len = TextLen(gLevelTitle);
    width = TextLength(rp, (STRPTR)gLevelTitle, len);
    x = (WORD)((SCR_W - width) / 2);

    DrawTextWithShadow(rp, font, x, HUD_TEXT_Y, HUD_TEXT_PEN, gLevelTitle, len);
}

static const char *GetPrimaryControlHudText(void) {
    switch (gPrimaryControl) {
        case RANGE_CONTROL_KEYBOARD:
            return "KBD";
        case RANGE_CONTROL_MOUSE:
            return "MSE";
        case RANGE_CONTROL_LINKED:
            return "K+L";
        case RANGE_CONTROL_GYRO:
            return "GYR";
        case RANGE_CONTROL_JOYSTICK:
        default:
            return "JOY";
    }
}

static void DrawPrimaryControl(struct RastPort *rp, struct TextFont *font) {
    const char *text = GetPrimaryControlHudText();
    UWORD len = TextLen(text);
    WORD blockWidth;
    WORD rightBlockX;
    WORD x;

    if (!rp) {
        return;
    }

    if (font) {
        SetFont(rp, font);
    }

    blockWidth = TextLength(rp, (STRPTR) "[\x7F]", 3);
    rightBlockX = (WORD)(SCR_W - HUD_MARGIN_RIGHT - blockWidth - 15);
    x = (WORD)(rightBlockX - TextLength(rp, (STRPTR)text, len));

    DrawTextWithShadow(rp, font, x, HUD_AMMO_Y, HUD_TEXT_PEN, text, len);
}

static void DrawAmmoBlocks(struct RastPort *rp, struct TextFont *font, UWORD ammoCount) {
    static const char gFullBlock[] = "[\x7F]";
    static const char gEmptyBlock[] = "[ ]";
    UWORD blocksVisible;
    UWORD i;
    UWORD len = 3;
    WORD width;
    WORD x;

    if (!rp) {
        return;
    }

    const LevelConfig *cfg = LevelManager_GetConfig();
    UWORD maxAmmo = (UWORD)(cfg->magazineCount * cfg->magazineSize);
    if (ammoCount > maxAmmo) {
        ammoCount = maxAmmo;
    }

    /* Record Fire uses exactly one physical magazine. Its pictogram must
     * reflect remaining rounds, including while a manual Reload is pending. */
    if ((LevelManager_GetMode() == LEVEL_MANAGER_MODE_LEVEL5 ||
         LevelManager_GetMode() == LEVEL_MANAGER_MODE_LEVEL6)) {
        blocksVisible = ammoCount > 0 ? 1 : 0;
    } else {
        blocksVisible = (UWORD)((ammoCount + cfg->magazineSize - 1) / cfg->magazineSize);
    }

    if (font) {
        SetFont(rp, font);
    }

    width = TextLength(rp, (STRPTR)gFullBlock, len);
    x = (WORD)(SCR_W - HUD_MARGIN_RIGHT - width - 8);

    /* Keep the former right-hand magazine in its original position.  The
     * former left-hand magazine is stacked directly below it. */
    for (i = 0; i < LevelManager_GetConfig()->magazineCount; i++) {
        const char *block = (i < blocksVisible) ? gFullBlock : gEmptyBlock;
        DrawTextWithShadow(rp, font, x, (WORD)(HUD_AMMO_Y + (i * 13)), HUD_TEXT_PEN, block, len);
    }
}

static void DrawWindStatus(struct RastPort *rp, struct TextFont *font) {
    const char *valueText;
    const char *prefixText;
    const char *suffixText;
    char text[24];
    UWORD len;
    WORD width;
    WORD x;

    if (!rp || gWindSpeed == 0) {
        return;
    }

    prefixText =
        (gWindDirection == RANGE_WIND_FULL_RIGHT || gWindDirection == RANGE_WIND_HALF_RIGHT) ? "<- "
                                                                                             : "";
    suffixText = (gWindDirection == RANGE_WIND_FULL_LEFT || gWindDirection == RANGE_WIND_HALF_LEFT)
                     ? " ->"
                     : "";
    valueText = (gWindDirection == RANGE_WIND_FULL_LEFT || gWindDirection == RANGE_WIND_FULL_RIGHT)
                    ? "FULL WIND "
                    : "HALF WIND ";

    text[0] = '\0';
    strcat(text, prefixText);
    strcat(text, valueText);
    if (gWindSpeed == 10) {
        strcat(text, "10 MPH");
    } else if (gWindSpeed == 20) {
        strcat(text, "20 MPH");
    } else {
        strcat(text, "30 MPH");
    }
    strcat(text, suffixText);

    if (font) {
        SetFont(rp, font);
    }

    len = TextLen(text);
    width = TextLength(rp, (STRPTR)text, len);
    x = (WORD)((SCR_W - width) / 2);
    DrawTextWithShadow(rp, font, x, HUD_RESULT_Y, HUD_TEXT_PEN, text, len);
}

static void DrawLastShotResult(struct RastPort *rp, struct TextFont *font, BOOL shotTaken,
                               BOOL lastShotHit) {
    static const char gHitText[] = "HIT";
    static const char gMissText[] = "MISS";
    const char *text;
    UWORD len;

    if (!shotTaken) {
        return;
    }

    text = lastShotHit ? gHitText : gMissText;
    len = lastShotHit ? 3 : 4;
    DrawTextWithShadow(rp, font, HUD_TEXT_X, HUD_RESULT_Y, HUD_TEXT_PEN, text, len);
}

static const char *GetScoreText(UBYTE score) {
    switch (score) {
        case SCORE_EXCELLENT:
            return "EXCELLENT";
        case SCORE_GOOD:
            return "GOOD";
        case SCORE_AVERAGE:
            return "AVERAGE";
        case SCORE_BELOW_AVG:
            return "BELOW AVG";
        case SCORE_POOR:
            return "POOR";
        default:
            return NULL;
    }
}

static UWORD GetScoreTextPen(UBYTE score) {
    switch (score) {
        case SCORE_EXCELLENT:
            return SCORE_FLASH_EXCELLENT_COLOR;
        case SCORE_GOOD:
            return SCORE_FLASH_GOOD_COLOR;
        case SCORE_AVERAGE:
            return SCORE_FLASH_AVERAGE_COLOR;
        case SCORE_BELOW_AVG:
            return SCORE_FLASH_BELOW_AVG_COLOR;
        case SCORE_POOR:
            return SCORE_FLASH_POOR_COLOR;
        default:
            return HUD_TEXT_PEN;
    }
}

static UWORD GetFlashColorForScore(UBYTE score) {
    switch (score) {
        case SCORE_EXCELLENT:
            return SCORE_FLASH_EXCELLENT_COLOR;
        case SCORE_GOOD:
            return SCORE_FLASH_GOOD_COLOR;
        case SCORE_AVERAGE:
            return SCORE_FLASH_AVERAGE_COLOR;
        case SCORE_BELOW_AVG:
            return SCORE_FLASH_BELOW_AVG_COLOR;
        case SCORE_POOR:
            return SCORE_FLASH_POOR_COLOR;
        case SCORE_MISS:
        default:
            return SCORE_FLASH_MISS_COLOR;
    }
}

static void DrawShotQuality(struct RastPort *rp, struct TextFont *font, BOOL shotTaken,
                            BOOL lastShotHit, UBYTE lastShotScore) {
    const char *text;
    UWORD len;

    if (!shotTaken || !lastShotHit) {
        return;
    }

    text = GetScoreText(lastShotScore);
    len = TextLen(text);

    if (len == 0) {
        return;
    }

    DrawTextWithShadowEx(rp, font, HUD_TEXT_X, HUD_QUALITY_Y, GetScoreTextPen(lastShotScore),
                         HUD_QUALITY_SHADOW_PEN, text, len);
}

static void DrawCenterStatusText(struct RastPort *rp, struct TextFont *font, BOOL paused,
                                 BOOL showFinalScore) {
    static const char gPausedText[] = "PAUSED";
    static const char gSummaryText[] = "SUMMARY";
    const char *text;
    UWORD len;
    WORD x;
    WORD width;

    if (!rp || (!paused && !showFinalScore)) {
        return;
    }

    text = showFinalScore ? gSummaryText : gPausedText;

    if (font) {
        SetFont(rp, font);
    }

    len = TextLen(text);
    width = TextLength(rp, (STRPTR)text, len);
    x = (WORD)((SCR_W - width) / 2);
    DrawTextWithShadow(rp, font, x, HUD_PAUSED_Y, HUD_TEXT_PEN, text, len);
}

static void DrawReloadLine(struct RastPort *rp, struct TextFont *font, WORD y, const char *text) {
    UWORD len;
    WORD x;
    WORD width;

    if (!rp || !text) {
        return;
    }

    if (font) {
        SetFont(rp, font);
    }

    len = TextLen(text);
    width = TextLength(rp, (STRPTR)text, len);
    x = (WORD)((SCR_W - width) / 2);
    DrawTextWithShadowEx(rp, font, x, y, SCORE_FLASH_BELOW_AVG_COLOR, HUD_QUALITY_SHADOW_PEN, text,
                         len);
}

static void DrawReloadStatusText(struct RastPort *rp, struct TextFont *font, BOOL reloadRequired,
                                 BOOL paused, BOOL showFinalScore) {
    (void)paused;

    if (!rp || !reloadRequired || showFinalScore) {
        return;
    }

    /* Keep reload messages in fixed lines reserved below PAUSED.
       When the game is not paused, the PAUSED line simply remains empty. */
    DrawReloadLine(rp, font, HUD_PAUSED_Y + 13, "RELOAD!");
    DrawReloadLine(rp, font, HUD_PAUSED_Y + 26, "(PUSH FORWARD AND PULL BACK)");
}

static void DrawAccuracy(struct RastPort *rp, struct TextFont *font, BOOL showFinalScore) {
    char text[24];
    UWORD len;
    WORD x;
    WORD width;
    UWORD accuracy;

    if (!showFinalScore || !rp) {
        return;
    }

    if (font) {
        SetFont(rp, font);
    }

    accuracy = CalculateAccuracyPercent(TargetScoring_GetTotalScore());
    len = BuildAccuracyText(text, accuracy);
    width = TextLength(rp, (STRPTR)text, len);
    x = (WORD)((SCR_W - width) / 2);
    DrawTextWithShadow(rp, font, x, HUD_ACCURACY_Y, HUD_TEXT_PEN, text, len);
}

static LONG ClampLeadFP(LONG v) {
    if (v > LEAD_MAX_FP) {
        return LEAD_MAX_FP;
    }

    if (v < -LEAD_MAX_FP) {
        return -LEAD_MAX_FP;
    }

    return v;
}

static void DrawCenteredTextWithShadow(struct RastPort *rp, struct TextFont *font, WORD y,
                                       UWORD pen, UWORD shadowPenValue, const char *text) {
    WORD width;
    WORD x;
    UWORD len;

    if (!rp || !text) {
        return;
    }

    if (font) {
        SetFont(rp, font);
    }

    len = TextLen(text);
    width = TextLength(rp, (STRPTR)text, len);
    x = (WORD)((SCR_W - width) / 2);
    DrawTextWithShadowEx(rp, font, x, y, pen, shadowPenValue, text, len);
}

/* In-range refire notice (L1-L4 distance refire, L5 phase refire). Drawn
 * over the live range without changing the screen palette, background asset
 * or double-buffer setup. */
static void DrawRangeRefirePrompt(struct RastPort *rp, struct TextFont *font) {
    /* 278x136 panel, centered on the 320x256 range.  Range palette:
     * pen 4 = light grey, pen 31 = near-white, pen 26 = dark grey. */
    if (!rp)
        return;
    SetDrMd(rp, JAM1);
    SetAPen(rp, 0);
    RectFill(rp, 21, 60, 298, 195);

    /* 2-pixel inner outline, inset by 3 pixels. */
    SetAPen(rp, 4);
    RectFill(rp, 24, 63, 295, 64);
    RectFill(rp, 24, 191, 295, 192);
    RectFill(rp, 24, 63, 25, 192);
    RectFill(rp, 294, 63, 295, 192);

    DrawCenteredTextWithShadow(rp, font, 105, 31, 26, "STANDARD NOT MET");
    DrawCenteredTextWithShadow(rp, font, 120, 31, 26, "PREPARE TO REFIRE");
    DrawCenteredTextWithShadow(rp, font, 160, 31, 26, "PULL TRIGGER TO CONTINUE");
}

static void DrawRangePhaseTransitionPrompt(struct RastPort *rp, struct TextFont *font) {
    if (!rp)
        return;
    SetDrMd(rp, JAM1);
    SetAPen(rp, 0);
    RectFill(rp, 21, 60, 298, 195);
    SetAPen(rp, 4);
    RectFill(rp, 24, 63, 295, 64);
    RectFill(rp, 24, 191, 295, 192);
    RectFill(rp, 24, 63, 25, 192);
    RectFill(rp, 294, 63, 295, 192);
    DrawCenteredTextWithShadow(rp, font, 105, 31, 26, "PHASE I COMPLETED");
    DrawCenteredTextWithShadow(rp, font, 120, 31, 26, "PREPARE FOR PHASE II");
    DrawCenteredTextWithShadow(rp, font, 160, 31, 26, "PULL TRIGGER TO CONTINUE");
}

/* Three seconds of actual front-sight tip positions at PAL 50 Hz.
 * Ring storage overwrites the oldest sample without moving memory. */
#define SIGHT_REPLAY_SAMPLES 100
typedef struct SightReplayPoint {
    WORD x, y;
} SightReplayPoint;
typedef struct SightReplay {
    SightReplayPoint points[SIGHT_REPLAY_SAMPLES];
    UWORD next;
    UWORD count;
    UWORD playback;
    UWORD first;
} SightReplay;

static void SightReplay_Add(SightReplay *replay, WORD x, WORD y) {
    replay->points[replay->next].x = x;
    replay->points[replay->next].y = y;
    replay->next = (UWORD)((replay->next + 1) % SIGHT_REPLAY_SAMPLES);
    if (replay->count < SIGHT_REPLAY_SAMPLES)
        replay->count++;
}

static void SightReplay_Freeze(SightReplay *replay) {
    replay->first =
        (UWORD)((replay->next + SIGHT_REPLAY_SAMPLES - replay->count) % SIGHT_REPLAY_SAMPLES);
    replay->playback = 0;
}

static void SightReplay_Advance(SightReplay *replay) {
    if (replay->playback + 1 < replay->count)
        replay->playback++;
}

static const SightReplayPoint *SightReplay_Current(const SightReplay *replay) {
    UWORD index;
    if (!replay->count)
        return NULL;
    index = (UWORD)((replay->first + replay->playback) % SIGHT_REPLAY_SAMPLES);
    return &replay->points[index];
}

/* Static L1-L4 shot snapshot.  Capture BEFORE CheckHit/RecordShot,
 * which can hide the target even on a miss. */
typedef struct ShotSightSnapshot {
    BOOL valid;
    UWORD distance;
    WORD targetX, targetY, targetW, targetH;
    WORD sightX, sightY;     /* front sight tip in original range coordinates */
    WORD correctX, correctY; /* ideal sight tip, captured at shot time */
    BOOL correctValid;
} ShotSightSnapshot;

static const UWORD kShotDistances[6] = {50, 100, 150, 200, 250, 300};
static const char *kShotTargetRaw[6] = {"gfx/Target050.raw", "gfx/Target100.raw",
                                        "gfx/Target150.raw", "gfx/Target200.raw",
                                        "gfx/Target250.raw", "gfx/Target300.raw"};
static const char *kShotTargetMask[6] = {"gfx/Target050.mask", "gfx/Target100.mask",
                                         "gfx/Target150.mask", "gfx/Target200.mask",
                                         "gfx/Target250.mask", "gfx/Target300.mask"};
static const UWORD kShotTargetW[6] = {T050_W, T100_W, T150_W, T200_W, T250_W, T300_W};
static const UWORD kShotTargetH[6] = {T050_H, T100_H, T150_H, T200_H, T250_H, T300_H};

static void CaptureShotSight(ShotSightSnapshot *snap, WORD tipX, WORD tipY) {
    UWORD i;
    TargetInfo info;
    snap->valid = FALSE;
    snap->correctValid = FALSE;
    snap->sightX = tipX;
    snap->sightY = tipY;
    for (i = 0; i < 6; ++i) {
        if (TargetsHandler_GetTargetInfo((TargetDistance)kShotDistances[i], &info) &&
            info.visible && info.loaded && !info.hit && info.width > 0 && info.height > 0) {
            snap->valid = TRUE;
            snap->distance = i;
            snap->targetX = info.x;
            snap->targetY = info.y;
            snap->targetW = info.width;
            snap->targetH = info.height;
            {
                WORD excellentX, excellentY;
                if (TargetScoring_GetExcellentPoint(kShotDistances[i], &excellentX, &excellentY)) {
                    /* Invert the same impact equation used by CheckSeriesHit:
                     * impact = sight + wind (X), sight - BZO (Y).
                     * Ideal placement is the selected 5-point impact pixel. */
                    snap->correctX = (WORD)(info.x + excellentX -
                                            TargetsHandler_GetWindDriftOffset(kShotDistances[i]));
                    snap->correctY = (WORD)(info.y + excellentY +
                                            TargetScoring_GetZeroOffset(kShotDistances[i]));
                    snap->correctValid = TRUE;
                }
            }
            break;
        }
    }
}

/* Draw in an inset below the three ratings.  Both target and sight use
 * the shot-time coordinates, translated by the SAME origin. */
static void DrawShotSightDiagram(struct RastPort *rp, const ShotSightSnapshot *snap,
                                 const AmacsBob *sight, const AmacsBob *targets,
                                 const SightReplayPoint *replayPoint) {
    WORD targetCenterX, targetCenterY, originX, originY;
    WORD sx, sy, tx, ty, cx, cy;
    const AmacsBob *target;
    if (!rp || !snap->valid || !sight || !sight->mask || !targets)
        return;
    target = &targets[snap->distance];
    if (!target->mask)
        return;
    targetCenterX = (WORD)(snap->targetX + snap->targetW / 2);
    targetCenterY = (WORD)(snap->targetY + snap->targetH / 2);
    originX = (WORD)(160 - targetCenterX);
    originY = (WORD)(138 - targetCenterY);
    tx = (WORD)(snap->targetX + originX);
    ty = (WORD)(snap->targetY + originY);
    sx = (WORD)((replayPoint ? replayPoint->x : snap->sightX) + originX - 41);
    sy = (WORD)((replayPoint ? replayPoint->y : snap->sightY) + originY - 10);
    Bob_DrawMaskedToRastPort(target, rp, tx, ty);
    if (snap->correctValid) {
        cx = (WORD)(snap->correctX + originX - 41);
        cy = (WORD)(snap->correctY + originY - 10);
        if (cx >= 26 && cx + 84 <= 294 && cy >= 83 && cy + 57 <= 202) {
            SetDrMd(rp, JAM1);
            SetAPen(rp, SCORE_FLASH_GOOD_COLOR);
            BltTemplate(sight->mask, 0, 12, rp, cx, cy, 84, 57);
            WaitBlit();
        }
    }
    /* Prevent any part of the 84x57 sight from overwriting the text panel
     * or the legend.  Out-of-view sights are intentionally not recentered. */
    if (sx >= 26 && sx + 84 <= 294 && sy >= 83 && sy + 57 <= 202) {
        SetDrMd(rp, JAM1);
        SetAPen(rp, SCORE_FLASH_AVERAGE_COLOR);
        BltTemplate(sight->mask, 0, 12, rp, sx, sy, 84, 57);
        WaitBlit();
    }
}

/* Share the exact end-of-round status with the final shot feedback. */
static const char *GetEndRoundStatusText(BOOL levelCompleted) {
    return levelCompleted ? "LEVEL COMPLETED"
                          : (TargetsHandler_IsUnqualified() ? "UNQUALIFIED" : "OUT OF AMMO");
}

/* Full Course shot-by-shot instruction.  Keep the normal HUD and palette
 * untouched; the notice uses existing range pens and the draw buffer. */
static void DrawBreathFeedback(struct RastPort *rp, struct TextFont *font, BOOL breathOK,
                               BOOL positionStable, UBYTE shotScore,
                               const ShotSightSnapshot *snapshot, const AmacsBob *sight,
                               const AmacsBob *targets, const SightReplayPoint *replayPoint,
                               const char *endRoundStatus) {
    const char *positionLabel = "STEADY POSITION: ";
    const char *positionRating = positionStable ? "GOOD" : "POOR";
    const char *breathLabel = "BREATH CONTROL: ";
    const char *breathRating = breathOK ? "OK" : "CHECK";
    const char *shotLabel = "SHOT LOCATION: ";
    const char *shotRating = GetScoreText(shotScore);
    UWORD shotPen = (shotScore == SCORE_MISS) ? 31 : GetScoreTextPen(shotScore);
    WORD x, labelWidth, ratingWidth, ratingX;

    if (!rp)
        return;
    if (!shotRating) {
        shotRating = "MISS";
        shotPen = 31; /* White text for MISS on the black feedback panel. */
    }
    SetDrMd(rp, JAM1);
    SetAPen(rp, 0);
    RectFill(rp, 21, 8, 298, 245);
    SetAPen(rp, 4);
    RectFill(rp, 24, 11, 295, 12);
    RectFill(rp, 24, 241, 295, 242);
    RectFill(rp, 24, 11, 25, 242);
    RectFill(rp, 294, 11, 295, 242);

    if (font)
        SetFont(rp, font);
    /* Keep SHOT LOCATION in its original centered position.  Align the
     * other two colons and rating starts with that reference line. */
    labelWidth = TextLength(rp, (STRPTR)shotLabel, TextLen(shotLabel));
    ratingWidth = TextLength(rp, (STRPTR)shotRating, TextLen(shotRating));
    x = (WORD)((SCR_W - labelWidth - ratingWidth) / 2);
    ratingX = (WORD)(x + labelWidth);

    labelWidth = TextLength(rp, (STRPTR)positionLabel, TextLen(positionLabel));
    DrawTextWithShadowEx(rp, font, (WORD)(ratingX - labelWidth), 30, 31, 26, positionLabel,
                         TextLen(positionLabel));
    DrawTextWithShadowEx(rp, font, ratingX, 30,
                         positionStable ? SCORE_FLASH_GOOD_COLOR : SCORE_FLASH_POOR_COLOR, 26,
                         positionRating, TextLen(positionRating));

    labelWidth = TextLength(rp, (STRPTR)breathLabel, TextLen(breathLabel));
    DrawTextWithShadowEx(rp, font, (WORD)(ratingX - labelWidth), 46, 31, 26, breathLabel,
                         TextLen(breathLabel));
    DrawTextWithShadowEx(rp, font, ratingX, 46,
                         breathOK ? SCORE_FLASH_GOOD_COLOR : SCORE_FLASH_POOR_COLOR, 26,
                         breathRating, TextLen(breathRating));

    DrawTextWithShadowEx(rp, font, x, 62, 31, 26, shotLabel, TextLen(shotLabel));
    DrawTextWithShadowEx(rp, font, ratingX, 62, shotPen, 26, shotRating, TextLen(shotRating));
    if (endRoundStatus) {
        DrawCenteredTextWithShadow(rp, font, 78, 31, 26, endRoundStatus);
    }
    DrawShotSightDiagram(rp, snapshot, sight, targets, replayPoint);
    /* Legend squares centred vertically on the text line, not above it. */
    SetAPen(rp, SCORE_FLASH_GOOD_COLOR);
    RectFill(rp, 56, 208, 63, 215);
    DrawTextWithShadowEx(rp, font, 69, 209, 31, 26, "= CORRECT", 9);
    SetAPen(rp, SCORE_FLASH_AVERAGE_COLOR);
    RectFill(rp, 164, 208, 171, 215);
    DrawTextWithShadowEx(rp, font, 177, 209, 31, 26, "= YOUR SIGHT", 12);
    /* SNES-style replay caption, right-aligned above YOUR SIGHT. */
    DrawTextWithShadowEx(rp, font, (WORD)(274 - TextLength(rp, (STRPTR) "REPLAY", 6)), 193,
                         SCORE_FLASH_AVERAGE_COLOR, 26, "REPLAY", 6);
    DrawCenteredTextWithShadow(rp, font, 226, 31, 26, "PULL TRIGGER TO CONTINUE");
}

static void DrawEndRoundOverlay(struct RastPort *rp, struct TextFont *font, BOOL levelCompleted,
                                BOOL lastShotHit, UBYTE lastShotScore, UWORD sessionScore) {
    const char *qualityText;

    if (!rp) {
        return;
    }

    DrawCenteredTextWithShadow(rp, font, ENDROUND_TITLE_Y, HUD_TEXT_PEN, HUD_SHADOW_PEN,
                               GetEndRoundStatusText(levelCompleted));

    DrawHitCounter(rp, font);

    if (lastShotHit) {
        DrawLastShotResult(rp, font, TRUE, TRUE);
        qualityText = GetScoreText(lastShotScore);

        if (qualityText) {
            DrawTextWithShadowEx(rp, font, HUD_TEXT_X, HUD_QUALITY_Y,
                                 GetScoreTextPen(lastShotScore), HUD_QUALITY_SHADOW_PEN,
                                 qualityText, (UWORD)strlen(qualityText));
        }
    } else {
        DrawLastShotResult(rp, font, TRUE, FALSE);
    }
}

BOOL RunRangeWithFrontSight(BOOL useDBuf, RangeSummaryData *outSummary) {
    RangeSessionState state;
    BOOL endScreenDrawn = FALSE;
    BOOL sightPresented = FALSE;
    struct DateStamp reloadPauseStamp;
    BOOL reloadPauseStampValid = FALSE;
    /* Record Fire phase accounting; a failed attempt is rolled back atomically. */
    UWORD recordPhase = 0;
    UWORD recordHitsAtStart = 0;
    UWORD recordScoreAtStart = 0;
    UWORD recordPenalties = 0;
    UWORD recordPenaltiesAtStart = 0;
    BOOL recordReloadPending = FALSE;
    BOOL recordRefireNotice = FALSE;
    BOOL recordPhaseNotice = FALSE;
    DistanceGroupCheckpoint groupCheckpoint;
    InitRangeSessionState(&state, IS_NEW_GAME_SESSION);

    AmacsBob frontSight;
    AmacsBob rearSight;
    AmacsBob feedbackSight;
    AmacsBob feedbackTargets[6];
    ShotSightSnapshot shotSnapshot;
    SightReplay sightReplay;
    BOOL replayEndSoundPlayed = FALSE;
    BOOL feedbackGraphicsReady = FALSE;
    UWORD feedbackTargetLoaded = 0;
    UWORD feedbackIndex;
    struct TextFont *hudFont = NULL;

    const LONG V_MAX = 13312;
    const LONG V_MIN = 96;
    const LONG V_STOP = 32;
    const LONG ACCEL_DIV = 12;
    const LONG DECAY_NUM = 2;
    const LONG DECAY_DEN = 256;
    const UWORD START_DELAY = 3;
    struct BitMap bg;
    BOOL haveBg = FALSE;
    PLANEPTR tempMaskPlane = NULL;
    struct BitMap maskSrcBm;
    struct BitMap maskTmpBm;
    struct RastPort maskTmpRP;

#define ringX state.ringX
#define ringY state.ringY
#define ax state.ax
#define ay state.ay
#define vx state.vx
#define vy state.vy
#define prevDirX state.prevDirX
#define prevDirY state.prevDirY
#define holdX state.holdX
#define holdY state.holdY
#define leadX state.leadX
#define leadY state.leadY
#define shotCooldownActive state.shotCooldownActive
#define shotNeedsRelease state.shotNeedsRelease
#define recoilActive state.recoilActive
#define recoilTick state.recoilTick
#define rearRecoilHistory state.rearRecoilHistory
#define resultFlashTicks state.resultFlashTicks
#define resultFlashColor state.resultFlashColor
#define lastShotStamp state.lastShotStamp
#define paused state.paused
#define shotTaken state.shotTaken
#define lastShotHit state.lastShotHit
#define lastShotScore state.lastShotScore
#define currentFrontRecoilY state.currentFrontRecoilY
#define currentRearRecoilY state.currentRearRecoilY
#define ammoCount state.ammoCount
#define reloadState state.reloadState
#define reloadNeedsNeutral state.reloadNeedsNeutral
#define reloadSpeechStamp state.reloadSpeechStamp
#define reloadSpeechStampValid state.reloadSpeechStampValid
#define reloadSpeechFirstPromptPending state.reloadSpeechFirstPromptPending
#define reloadFinishStamp state.reloadFinishStamp
#define reloadFinishStampValid state.reloadFinishStampValid
#define showFinalScore state.showFinalScore
#define sessionComplete state.sessionComplete
#define roundEnding state.roundEnding
#define levelCompleted state.levelCompleted
#define finalScoreStamp state.finalScoreStamp
#define finalScoreStampValid state.finalScoreStampValid

    memset(&feedbackSight, 0, sizeof(feedbackSight));
    memset(&sightReplay, 0, sizeof(sightReplay));
    memset(feedbackTargets, 0, sizeof(feedbackTargets));
    memset(&shotSnapshot, 0, sizeof(shotSnapshot));
    if (LevelManager_GetMode() != LEVEL_MANAGER_MODE_DEMO &&
        (LevelManager_GetMode() != LEVEL_MANAGER_MODE_LEVEL5 &&
         LevelManager_GetMode() != LEVEL_MANAGER_MODE_LEVEL6)) {
        if (Bob_LoadRawAndMask(&feedbackSight, "gfx/FrontSightZero.raw", "gfx/FrontSightZero.mask",
                               84, 57, 5)) {
            for (feedbackIndex = 0; feedbackIndex < 6; ++feedbackIndex) {
                if (!Bob_LoadRawAndMask(&feedbackTargets[feedbackIndex],
                                        kShotTargetRaw[feedbackIndex],
                                        kShotTargetMask[feedbackIndex], kShotTargetW[feedbackIndex],
                                        kShotTargetH[feedbackIndex], 5))
                    break;
                feedbackTargetLoaded++;
            }
            feedbackGraphicsReady = (feedbackTargetLoaded == 6);
        }
    }
    if (!Bob_LoadRawAndMask(&frontSight, FRONTSIGHT_RAW, FRONTSIGHT_MASK, FRONTSIGHT_W,
                            FRONTSIGHT_H, 5)) {
        Bob_Free(&feedbackSight);
        for (feedbackIndex = 0; feedbackIndex < feedbackTargetLoaded; ++feedbackIndex)
            Bob_Free(&feedbackTargets[feedbackIndex]);
        return FALSE;
    }

    if (!Bob_LoadRawAndMask(&rearSight, REARSIGHT_RAW, REARSIGHT_MASK, REARSIGHT_W, REARSIGHT_H,
                            5)) {
        Bob_Free(&feedbackSight);
        for (feedbackIndex = 0; feedbackIndex < feedbackTargetLoaded; ++feedbackIndex)
            Bob_Free(&feedbackTargets[feedbackIndex]);
        Bob_Free(&frontSight);
        return FALSE;
    }

    hudFont = OpenFont((struct TextAttr *)&gHudFontAttr);

    if (!TargetsHandler_Init()) {
        if (hudFont) {
            CloseFont(hudFont);
        }

        Bob_Free(&feedbackSight);
        for (feedbackIndex = 0; feedbackIndex < feedbackTargetLoaded; ++feedbackIndex)
            Bob_Free(&feedbackTargets[feedbackIndex]);
        Bob_Free(&frontSight);
        Bob_Free(&rearSight);
        return FALSE;
    }

    if (!Sound_Init()) {
        DebugBeepError(Sound_GetLastError());
    }
    /* Sound_Shutdown() releases reload samples after every range.
     * Reload them for every level, not only the first Performance screen. */
    Sound_InitReloadSfx();
    /* Normally preloaded on the Performance page; also cover direct entry. */
    Sound_InitSpeechHit();
    Sound_InitSpeechMiss();

    /* Ensure a clean session state even when coming back from a previous run */
    TargetsHandler_Reset();
    /* L1-L4: the first distance group attempt starts with a clean checkpoint. */
    SaveDistanceGroupCheckpoint(&groupCheckpoint, state.sessionScore);
    if ((LevelManager_GetMode() == LEVEL_MANAGER_MODE_LEVEL5 ||
         LevelManager_GetMode() == LEVEL_MANAGER_MODE_LEVEL6)) {
        /* The initial state is always a clean 20-target Supported phase. */
        TargetsHandler_RecordStartPhase(0);
        TargetScoring_SaveCheckpoint();
        recordHitsAtStart = GetHitCount();
        recordScoreAtStart = state.sessionScore;
    }
    /* The first timed exposure must start only after the player sees
     * the first complete sight picture, not during disk I/O. */
    TargetsHandler_SetPaused(!LevelManager_GetConfig()->untimedTargets);
    Sound_SetPaused(FALSE);
    DateStamp(&state.roundStartStamp);
    ScheduleBirdAmbient(&state);
    Sound_SetWindSpeed(Range_GetWindSpeed());
    Sound_UpdateWindAmbient(); /* Start the first wind sample on range entry. */

    tempMaskPlane = (PLANEPTR)AllocRaster(FRONTSIGHT_W, FRONTSIGHT_H);

    if (!tempMaskPlane) {
        Sound_Shutdown();
        TargetsHandler_Shutdown();

        if (hudFont) {
            CloseFont(hudFont);
        }

        Bob_Free(&feedbackSight);
        for (feedbackIndex = 0; feedbackIndex < feedbackTargetLoaded; ++feedbackIndex)
            Bob_Free(&feedbackTargets[feedbackIndex]);
        Bob_Free(&frontSight);
        Bob_Free(&rearSight);
        return FALSE;
    }

    InitBitMap(&maskSrcBm, 1, FRONTSIGHT_W, FRONTSIGHT_H);
    maskSrcBm.Planes[0] = frontSight.mask;

    InitBitMap(&maskTmpBm, 1, FRONTSIGHT_W, FRONTSIGHT_H);
    maskTmpBm.Planes[0] = tempMaskPlane;

    InitRastPort(&maskTmpRP);
    maskTmpRP.BitMap = &maskTmpBm;

    InitBitMap(&bg, 5, SCR_W, SCR_H);

    {
        UWORD p;
        for (p = 0; p < 5; p++) {
            bg.Planes[p] = (PLANEPTR)AllocRaster(SCR_W, SCR_H);

            if (!bg.Planes[p]) {
                UWORD q;

                for (q = 0; q < 5; q++) {
                    if (bg.Planes[q]) {
                        FreeRaster(bg.Planes[q], SCR_W, SCR_H);
                        bg.Planes[q] = NULL;
                    }
                }

                FreeRaster(tempMaskPlane, FRONTSIGHT_W, FRONTSIGHT_H);
                tempMaskPlane = NULL;
                Sound_Shutdown();
                TargetsHandler_Shutdown();

                if (hudFont) {
                    CloseFont(hudFont);
                }

                Bob_Free(&feedbackSight);
                for (feedbackIndex = 0; feedbackIndex < feedbackTargetLoaded; ++feedbackIndex)
                    Bob_Free(&feedbackTargets[feedbackIndex]);
                Bob_Free(&frontSight);
                Bob_Free(&rearSight);
                return FALSE;
            }
        }
    }

    {
        struct Screen *scr = Gfx_GetScreen();

        if (scr && scr->RastPort.BitMap) {
            WaitBlit();
            BltBitMap(scr->RastPort.BitMap, 0, 0, &bg, 0, 0, SCR_W, SCR_H, 0xC0, 0xFF, NULL);
            WaitBlit();
            haveBg = TRUE;
        }
    }

    /* Refire is a modal range overlay, not a firing-range shot. */
    BOOL rangeRefireModal = FALSE;
    BOOL rangeRefireArmed = FALSE;
    BOOL shotMarkerModal = FALSE;
    BOOL shotMarkerArmed = FALSE;
    const char *shotMarkerEndStatus = NULL;
    WORD shotMarkerX = 0, shotMarkerY = 0;
    BOOL breathFeedbackModal = FALSE;
    BOOL breathFeedbackArmed = FALSE;
    BOOL breathFeedbackOK = FALSE;
    BOOL positionFeedbackStable = FALSE;
    WORD gyroHistX[GYRO_HISTORY_FRAMES];
    WORD gyroHistY[GYRO_HISTORY_FRAMES];
    UWORD gyroHistCount = 0;
    UWORD gyroHistPos = 0;
    BOOL gyroRecenterPending = FALSE;

    /* Keep the notice visible for at least ~0.5 s at 50 Hz. */
    for (;;) {
        Input_PollWindow(Gfx_GetWindow());
        UpdateEffectivePosition();

        /* A debug jump exits through normal range cleanup, without Summary.
         * The main loop will initialize the selected level from scratch. */
        if (LevelManager_GetMode() != LEVEL_MANAGER_MODE_DEMO) {
            UBYTE jump = Input_TakeDebugLevelJump();
            if (jump >= 1 && jump <= 6 && !roundEnding) {
                if (outSummary) {
                    memset(outSummary, 0, sizeof(*outSummary));
                    outSummary->debugJumpLevel = jump;
                }
                sessionComplete = TRUE;
                break;
            }
        } else {
            (void)Input_TakeDebugLevelJump();
        }

        /* Range control is exclusive. J/K/M/L/G changes the persistent primary
         * device immediately; menus and all non-Range screens keep their
         * existing parallel joystick/keyboard handling. */
        {
            BOOL forcePassKey = Input_ForceLevelPassPressed();
            if (Input_KeyPressed(RAWKEY_J)) {
                gPrimaryControl = RANGE_CONTROL_JOYSTICK;
            } else if (Input_KeyPressed(RAWKEY_K)) {
                gPrimaryControl = RANGE_CONTROL_KEYBOARD;
            } else if (Input_KeyPressed(RAWKEY_M)) {
                gPrimaryControl = RANGE_CONTROL_MOUSE;
            } else if (Input_KeyPressed(RAWKEY_L) && !forcePassKey) {
                gPrimaryControl = RANGE_CONTROL_LINKED;
            } else if (Input_KeyPressed(RAWKEY_G)) {
                gPrimaryControl = RANGE_CONTROL_GYRO;
            }
            if (forcePassKey && LevelManager_GetMode() != LEVEL_MANAGER_MODE_DEMO && !roundEnding &&
                !breathFeedbackModal && !rangeRefireModal) {
                if (outSummary) {
                    memset(outSummary, 0, sizeof(*outSummary));
                    outSummary->levelQualified = TRUE;
                    outSummary->forceLevelPass = TRUE;
                }
                StopBirdAmbient(&state);
                roundEnding = TRUE;
                levelCompleted = TRUE;
                sessionComplete = TRUE;
                recoilActive = FALSE;
                shotCooldownActive = FALSE;
                DateStamp(&finalScoreStamp);
                finalScoreStampValid = TRUE;
            }
        }
        /* Live mouse sensitivity shortcuts, shared by both game modes and
         * by both mouse-based controls (MOUSE and GYRO MOUSE). */
        if (gPrimaryControl == RANGE_CONTROL_MOUSE) {
            if (Input_KeyPressed(RAWKEY_PLUS) || Input_KeyPressed(RAWKEY_EQUALS)) {
                if (gMouseSensitivity < 100)
                    gMouseSensitivity += 5;
            }
            if (Input_KeyPressed(RAWKEY_MINUS) || Input_KeyPressed(RAWKEY_KP_MINUS)) {
                if (gMouseSensitivity > 5)
                    gMouseSensitivity -= 5;
            }
        }
        /* GYRO MOUSE re-centring: an air mouse is a relative device and
         * drifts away from the replica's own sights.  Aim the replica at the
         * screen centre and press RMB (Return on most air mice) or C to snap
         * the sight back to the centre.  The edges are consumed in every
         * mode so a stale press cannot fire later. */
        {
            BOOL recenter = Input_MouseRightPressed();
            if (Input_KeyPressed(RAWKEY_C))
                recenter = TRUE;
            if (recenter && gPrimaryControl == RANGE_CONTROL_GYRO)
                gyroRecenterPending = TRUE;
        }
        if (gPrimaryControl == RANGE_CONTROL_GYRO) {
            if (Input_KeyPressed(RAWKEY_PLUS) || Input_KeyPressed(RAWKEY_EQUALS)) {
                if (gGyroSensitivity < RANGE_GYRO_SENSITIVITY_MAX)
                    gGyroSensitivity += RANGE_GYRO_SENSITIVITY_STEP;
            }
            if (Input_KeyPressed(RAWKEY_MINUS) || Input_KeyPressed(RAWKEY_KP_MINUS)) {
                if (gGyroSensitivity > RANGE_GYRO_SENSITIVITY_MIN)
                    gGyroSensitivity -= RANGE_GYRO_SENSITIVITY_STEP;
            }
        }
        RangeDiscardInactiveFireEdges();

        /* The shot which opened this modal is never its acknowledgement.
         * One fresh Fire edge after release advances, as on Summary. */
        /* Static impact feedback. No simulation or target timers advance
         * until a fresh trigger press after release. Audio remains live. */
        if (shotMarkerModal) {
            BOOL down, pressed;
            struct RastPort *rp;
            Sound_Update();
            UpdateBirdAmbient(&state);
            Sound_UpdateWindAmbient();
            down = RangeControlFireDown();
            pressed = RangeControlFirePressed();
            if (!shotMarkerArmed && !down)
                shotMarkerArmed = TRUE;
            if (shotMarkerArmed && down && pressed) {
                shotMarkerModal = FALSE;
                shotNeedsRelease = TRUE;
                (void)RangeControlFirePressed();
                TargetsHandler_ClearFeedbackHit();
                TargetsHandler_SetPaused(FALSE);
            } else {
                rp = useDBuf ? Gfx_GetDrawRastPort() : &Gfx_GetScreen()->RastPort;
                if (rp) {
                    if (haveBg) {
                        WaitBlit();
                        BltBitMap(&bg, 0, 0, rp->BitMap, 0, 0, SCR_W, SCR_H, 0xC0, 0xFF, NULL);
                        WaitBlit();
                    }
                    TargetsHandler_Draw(rp);
                    TargetsHandler_DrawFeedbackHit(rp);
                    DrawShotImpactMarker(rp, shotMarkerX, shotMarkerY);
                    DrawCenteredTextWithShadow(rp, hudFont, ENDROUND_TITLE_Y,
                                               HUD_TEXT_PEN, HUD_SHADOW_PEN,
                                               roundEnding ? GetEndRoundStatusText(levelCompleted)
                                                           : shotMarkerEndStatus);
                    if (useDBuf)
                        Gfx_SwapBuffers();
                }
                WaitTOF();
                continue;
            }
        }

        if (breathFeedbackModal) {
            /* Freeze range simulation, not audio: pending target-hit SFX and
             * Speech_Hit need Sound_Update(), and ambient must keep running
             * while the player reads the post-shot assessment. */
            Sound_Update();
            UpdateBirdAmbient(&state);
            Sound_UpdateWindAmbient();
            BOOL down = RangeControlFireDown();
            BOOL pressed = RangeControlFirePressed();
            if (!breathFeedbackArmed && !down) {
                breathFeedbackArmed = TRUE;
            }
            if (breathFeedbackArmed && down && pressed) {
                breathFeedbackModal = FALSE;
                sightReplay.next = 0;
                sightReplay.count = 0;
                shotNeedsRelease = TRUE;
                (void)RangeControlFirePressed();
                TargetsHandler_SetPaused(FALSE);
                Sound_SetPaused(FALSE);
            } else {
                struct RastPort *rp = useDBuf ? Gfx_GetDrawRastPort() : &Gfx_GetScreen()->RastPort;
                if (rp) {
                    if (haveBg) {
                        WaitBlit();
                        BltBitMap(&bg, 0, 0, rp->BitMap, 0, 0, SCR_W, SCR_H, 0xC0, 0xFF, NULL);
                        WaitBlit();
                    }
                    DrawBreathFeedback(rp, hudFont, breathFeedbackOK, positionFeedbackStable,
                                       lastShotScore, &shotSnapshot,
                                       feedbackGraphicsReady ? &feedbackSight : NULL,
                                       feedbackGraphicsReady ? feedbackTargets : NULL,
                                       SightReplay_Current(&sightReplay),
                                       roundEnding ? GetEndRoundStatusText(levelCompleted) : NULL);
                    /* Play Shot.raw once when the final recorded sight
                     * position has actually been drawn. Skipping with Fire
                     * does not trigger the replay sound. */
                    if (!replayEndSoundPlayed && sightReplay.count > 0 &&
                        sightReplay.playback + 1 >= sightReplay.count) {
                        Sound_PlayReplayShot();
                        replayEndSoundPlayed = TRUE;
                    }
                    SightReplay_Advance(&sightReplay);
                    if (useDBuf)
                        Gfx_SwapBuffers();
                }
                WaitTOF();
                continue;
            }
        }

        if (!rangeRefireModal && !roundEnding && ammoCount > 0 &&
            TargetsHandler_RefirePromptReady()) {
            rangeRefireModal = TRUE;
            rangeRefireArmed = FALSE;
            TargetsHandler_SetPaused(TRUE);
            /* L1-L4 distance refire: discard every hit of the failed attempt
             * (HUD HITS, score, Summary hit maps).  Remaining ammo is kept. */
            RestoreDistanceGroupCheckpoint(&groupCheckpoint, &state.sessionScore);
            /* Refire prompt freezes gameplay, not audio (as shot feedback). */
        }
        if (rangeRefireModal) {
            Sound_Update();
            UpdateBirdAmbient(&state);
            Sound_UpdateWindAmbient();
            BOOL down = RangeControlFireDown();
            BOOL pressed = RangeControlFirePressed();
            /* Same release-then-advance handshake as Summary: discard the
             * shot which opened the modal, wait for its release, and accept
             * the first subsequent Fire press without a timed lockout.
             * Acknowledge on press, not release, to avoid a sluggish feel. */
            if (!rangeRefireArmed) {
                if (!down) {
                    rangeRefireArmed = TRUE;
                    (void)pressed; /* discard any stale edge */
                }
            }
            if (rangeRefireArmed && down && pressed) {
                if (recordPhaseNotice) {
                    recordPhaseNotice = FALSE;
                    recordReloadPending = TRUE;
                    StartReloadPrompt(&state);
                } else if (recordRefireNotice) {
                    recordRefireNotice = FALSE;
                    /* The pending manual Reload stays active. */
                } else {
                    TargetsHandler_AcknowledgeRefire();
                    TargetsHandler_SetPaused(FALSE);
                }
                Sound_SetPaused(FALSE);
                rangeRefireModal = FALSE;
                shotNeedsRelease = TRUE;
                (void)RangeControlFirePressed();
            } else {
                /* Render into the normal DRAW buffer, then swap as with
                 * every range frame.  Never write to the visible Screen RP
                 * while double buffering: that caused flicker and invisible
                 * modal prompts after buffer flips. */
                struct RastPort *rp = useDBuf ? Gfx_GetDrawRastPort() : &Gfx_GetScreen()->RastPort;
                if (rp) {
                    if (haveBg) {
                        WaitBlit();
                        BltBitMap(&bg, 0, 0, rp->BitMap, 0, 0, SCR_W, SCR_H, 0xC0, 0xFF, NULL);
                        WaitBlit();
                    }
                    if (recordPhaseNotice)
                        DrawRangePhaseTransitionPrompt(rp, hudFont);
                    else
                        DrawRangeRefirePrompt(rp, hudFont);
                    if (useDBuf)
                        Gfx_SwapBuffers();
                }
                WaitTOF();
                continue;
            }
        }

        if (!paused) {
            Sound_Update();
            if (!roundEnding && !showFinalScore) {
                UpdateBirdAmbient(&state);
                Sound_UpdateWindAmbient();
            }
        }

        if (Input_QuitPressed()) {
            BOOL wasPaused = paused;

            /* Amiga+Q is modal on the firing range.  Pause the simulation
             * without showing the normal PAUSED label; cancelling restores
             * exactly the pause state that was active before the requester.
             */
            if (!wasPaused) {
                paused = TRUE;
                Sound_SetPaused(TRUE);
                TargetsHandler_SetPaused(TRUE);

                if (reloadState != RELOAD_STATE_NONE) {
                    DateStamp(&reloadPauseStamp);
                    reloadPauseStampValid = TRUE;
                }
            }

            if (Gfx_ShowQuitRequester(useDBuf)) {
                break;
            }

            if (!wasPaused) {
                if (reloadPauseStampValid) {
                    if (reloadState != RELOAD_STATE_NONE && reloadSpeechStampValid) {
                        AddTicksToDateStamp(&reloadSpeechStamp,
                                            ElapsedTicksSince(&reloadPauseStamp));
                    }
                    if (reloadState == RELOAD_STATE_FINISHING && reloadFinishStampValid) {
                        AddTicksToDateStamp(&reloadFinishStamp,
                                            ElapsedTicksSince(&reloadPauseStamp));
                    }
                    reloadPauseStampValid = FALSE;
                }

                paused = FALSE;
                Sound_SetPaused(FALSE);
                TargetsHandler_SetPaused(FALSE);
            }
        }

        if (!roundEnding && !showFinalScore && Input_KeyPressed(0x45)) {
            BOOL wasPaused = paused;

            /* Esc aborts only the active firing range.  Use exactly the same
             * modal-pause rules as Amiga+Q, but keep the two requesters
             * independent: Gfx_ShowRangeExitRequester() consumes Amiga+Q
             * while it owns input. */
            if (!wasPaused) {
                paused = TRUE;
                Sound_SetPaused(TRUE);
                TargetsHandler_SetPaused(TRUE);

                if (reloadState != RELOAD_STATE_NONE) {
                    DateStamp(&reloadPauseStamp);
                    reloadPauseStampValid = TRUE;
                }
            }

            if (Gfx_ShowRangeExitRequester(useDBuf)) {
                /* Discard every piece of session data before returning to the
                 * title path.  Local recoil/cooldown/score state disappears
                 * with this RangeSessionState; reset the persistent scoring
                 * and target state explicitly as well. */
                ResetHitCounter();
                TargetScoring_Reset();
                TargetsHandler_Reset();
                if (outSummary) {
                    memset(outSummary, 0, sizeof(*outSummary));
                    outSummary->abortedToTitle = TRUE;
                }
                sessionComplete = TRUE;
                break;
            }

            if (!wasPaused) {
                if (reloadPauseStampValid) {
                    if (reloadState != RELOAD_STATE_NONE && reloadSpeechStampValid) {
                        AddTicksToDateStamp(&reloadSpeechStamp,
                                            ElapsedTicksSince(&reloadPauseStamp));
                    }
                    if (reloadState == RELOAD_STATE_FINISHING && reloadFinishStampValid) {
                        AddTicksToDateStamp(&reloadFinishStamp,
                                            ElapsedTicksSince(&reloadPauseStamp));
                    }
                    reloadPauseStampValid = FALSE;
                }

                paused = FALSE;
                Sound_SetPaused(FALSE);
                TargetsHandler_SetPaused(FALSE);
            }
        }

        if (!roundEnding && !showFinalScore && Input_KeyPressed(0x19)) {
            BOOL wasPaused = paused;
            paused = (BOOL)!paused;
            Sound_SetPaused(paused);
            TargetsHandler_SetPaused(paused);

            /* Do not stop an already playing Speech_Reload sample when the
             * game is paused.  Just prevent new reload reminders from being
             * started while paused, and make the 5s reminder timer count only
             * active gameplay time.
             */
            if (!wasPaused && paused && reloadState != RELOAD_STATE_NONE) {
                DateStamp(&reloadPauseStamp);
                reloadPauseStampValid = TRUE;
            } else if (wasPaused && !paused && reloadPauseStampValid) {
                if (reloadState != RELOAD_STATE_NONE && reloadSpeechStampValid) {
                    AddTicksToDateStamp(&reloadSpeechStamp, ElapsedTicksSince(&reloadPauseStamp));
                }
                if (reloadState == RELOAD_STATE_FINISHING && reloadFinishStampValid) {
                    AddTicksToDateStamp(&reloadFinishStamp, ElapsedTicksSince(&reloadPauseStamp));
                }
                reloadPauseStampValid = FALSE;
            }
        }

        if (paused) {
            /* Fire during PAUSED is never a deferred shot.  Drain the active
             * control's press edge each frame; a held Fire must be released
             * after resuming before another shot can be accepted. */
            (void)RangeControlFirePressed();
            if (RangeControlFireDown())
                shotNeedsRelease = TRUE;
        }

        if (!paused) {
            /* Fire/LMB events may accumulate in Intuition while the sight
             * bitmaps are being loaded from slow media.  Until the first
             * complete sight picture has actually been presented, consume
             * those events and require a release if Fire is still held.
             */
            if (!sightPresented) {
                if (RangeControlFirePressed() || RangeControlFireDown()) {
                    shotNeedsRelease = TRUE;
                }
            } else if (!RangeControlFireDown()) {
                shotNeedsRelease = FALSE;
            }

            if (sightPresented && !roundEnding && !showFinalScore &&
                reloadState == RELOAD_STATE_NONE && RangeControlFirePressed()) {
                if (ammoCount > 0 && !shotNeedsRelease &&
                    ShotCooldownReady(shotCooldownActive, &lastShotStamp)) {
                    WORD aimX;
                    WORD aimY;
                    WORD sightOffsetX;
                    WORD sightOffsetY;
                    UWORD hitDelayTicks;
                    UBYTE hitScore = SCORE_MISS;
                    UBYTE hitVolume = 64;
                    BOOL targetsComplete = FALSE;

                    /* Sample the very same phase used to animate breathing;
                     * no extra timing model or change to the sight motion. */
                    if (LevelManager_GetMode() != LEVEL_MANAGER_MODE_DEMO &&
                        (LevelManager_GetMode() != LEVEL_MANAGER_MODE_LEVEL5 &&
                         LevelManager_GetMode() != LEVEL_MANAGER_MODE_LEVEL6)) {
                        if (gPrimaryControl == RANGE_CONTROL_GYRO) {
                            /* GYRO MOUSE: judge the shooter's real motion just
                             * before the shot instead of the simulated phases.
                             * Vertical drift = breathing, horizontal = steadiness. */
                            WORD spanX = GyroHistorySpan(gyroHistX, gyroHistCount);
                            WORD spanY = GyroHistorySpan(gyroHistY, gyroHistCount);
                            breathFeedbackOK = (spanY <= GYRO_BREATH_MAX_PX);
                            positionFeedbackStable =
                                (spanX <= (gSupportedPosition ? GYRO_STEADY_SUPPORTED_MAX_PX
                                                              : GYRO_STEADY_MAX_PX));
                        } else {
                            breathFeedbackOK = (state.breathPhase == BREATH_PHASE_REST);
                            positionFeedbackStable =
                                (gSupportedPosition || state.handSwayPhase == HAND_SWAY_PHASE_REST);
                        }
                        /* L3/L4 select Replay or the static marker after hit scoring. */
                        if (LevelManager_GetMode() == LEVEL_MANAGER_MODE_LEVEL1 ||
                            LevelManager_GetMode() == LEVEL_MANAGER_MODE_LEVEL2) {
                            breathFeedbackModal = TRUE;
                            breathFeedbackArmed = FALSE;
                            TargetsHandler_SetPaused(TRUE);
                        }
                    }

                    shotMarkerEndStatus = NULL;
                    ammoCount--;
                    Sound_PlayShot();
                    Sound_StopBirdAmbient(FALSE);
                    ScheduleBirdAmbient(&state);
                    MarkShotFired(&shotCooldownActive, &lastShotStamp);
                    shotNeedsRelease = TRUE;
                    recoilActive = TRUE;
                    recoilTick = 0;
                    shotTaken = TRUE;

                    aimX = (WORD)(ringX - RING_OFFSET_X + FRONT_AIM_X);
                    aimY = (WORD)(ringY - RING_OFFSET_Y + FRONT_AIM_Y);
                    sightOffsetX = (WORD)(leadX / 256);
                    sightOffsetY = (WORD)(leadY / 256);

                    if (breathFeedbackModal ||
                        LevelManager_GetMode() == LEVEL_MANAGER_MODE_LEVEL3 ||
                        LevelManager_GetMode() == LEVEL_MANAGER_MODE_LEVEL4) {
                        /* Capture while the shot target is still active.  On L3/L4
                         * the decision to show Replay is made after hit scoring. */
                        CaptureShotSight(&shotSnapshot, (WORD)(aimX + sightOffsetX),
                                         (WORD)(aimY + sightOffsetY));
                        /* The final sample must be the exact impact-calculation
                         * tip, not a position from the preceding video frame. */
                        SightReplay_Add(&sightReplay, shotSnapshot.sightX, shotSnapshot.sightY);
                        SightReplay_Freeze(&sightReplay);
                        replayEndSoundPlayed = FALSE;
                    }
                    TargetsHandler_ClearFeedbackHit();
                    /* Capture the visible target's delay before hit scoring
                     * can hide it. CheckHit overwrites it on a successful shot;
                     * a miss uses the delay of the nearest exposed target. */
                    hitDelayTicks = TargetsHandler_GetShotImpact(aimX, aimY,
                        sightOffsetX, sightOffsetY, &shotMarkerX, &shotMarkerY);
                    if (TargetsHandler_CheckHit(aimX, aimY, sightOffsetX, sightOffsetY,
                                                &hitDelayTicks, &hitScore, &hitVolume)) {
                        RegisterHit();
                        Sound_PlayHit(hitDelayTicks, hitVolume);
                        lastShotHit = TRUE;
                        lastShotScore = hitScore;
                        resultFlashColor = GetFlashColorForScore(hitScore);

                        if (state.sessionScore <= (65535 - hitScore)) {
                            state.sessionScore = (UWORD)(state.sessionScore + hitScore);
                        } else {
                            state.sessionScore = 65535;
                        }
                    } else {
                        lastShotHit = FALSE;
                        lastShotScore = SCORE_MISS;
                        resultFlashColor = SCORE_FLASH_MISS_COLOR;
                        Sound_PlaySpeechMiss(hitDelayTicks);
                    }

                    /* Record Fire: L5 shows every impact; L6 shows misses only.
                     * A successful L6 shot removes its target immediately and
                     * never interrupts the remaining target's exposure timer. */
                    if (LevelManager_GetMode() == LEVEL_MANAGER_MODE_LEVEL5 ||
                        (LevelManager_GetMode() == LEVEL_MANAGER_MODE_LEVEL6 && !lastShotHit)) {
                        shotMarkerModal = TRUE;
                        shotMarkerArmed = FALSE;
                        TargetsHandler_SetPaused(TRUE);
                    }

                    if (LevelManager_GetMode() == LEVEL_MANAGER_MODE_LEVEL3 ||
                        LevelManager_GetMode() == LEVEL_MANAGER_MODE_LEVEL4) {
                        /* Manual: POOR in any category or BELOW AVG location.
                         * Misses always use the static crosshair, never Replay. */
                        BOOL badHit =
                            lastShotHit && (!breathFeedbackOK || !positionFeedbackStable ||
                                            lastShotScore <= SCORE_BELOW_AVG);
                        if (badHit) {
                            breathFeedbackModal = TRUE;
                            breathFeedbackArmed = FALSE;
                            /* Snapshot and Replay samples were captured before
                             * TargetsHandler_CheckHit removed the struck target. */
                        } else {
                            shotMarkerModal = TRUE;
                            shotMarkerArmed = FALSE;
                        }
                        TargetsHandler_SetPaused(TRUE);
                    }
                    resultFlashTicks = RESULT_FLASH_TICKS;
                    TargetsHandler_RecordShot(lastShotHit);
                    SyncDistanceGroupCheckpoint(&groupCheckpoint, state.sessionScore);
                    targetsComplete = TargetsHandler_IsComplete();
                    if ((LevelManager_GetMode() == LEVEL_MANAGER_MODE_LEVEL5 ||
                         LevelManager_GetMode() == LEVEL_MANAGER_MODE_LEVEL6)) {
                        recordPenalties += TargetsHandler_RecordTakePenalty();
                        /* Capture the actual phase status before ammo exhaustion
                         * accounts for unpresented targets as misses. */
                        if (shotMarkerModal) {
                            if (TargetsHandler_RecordPhaseResolved()) {
                                if ((UWORD)(GetHitCount() - recordHitsAtStart) >= 15)
                                    shotMarkerEndStatus = recordPhase == 0
                                        ? "PHASE I COMPLETED" : "LEVEL COMPLETED";
                            } else if (ammoCount == 0) {
                                shotMarkerEndStatus = "OUT OF AMMO";
                            }
                        }
                        /* No further shots are possible: account for remaining
                         * targets as misses instead of waiting for empty exposures. */
                        if (ammoCount == 0)
                            TargetsHandler_RecordExhaustAmmo();
                    }

                    /* A single-magazine L1-L4 level ends when its 30 rounds are spent,
                     * even if a distance refire would otherwise be pending. */
                    if ((LevelManager_GetMode() != LEVEL_MANAGER_MODE_LEVEL5 &&
                         LevelManager_GetMode() != LEVEL_MANAGER_MODE_LEVEL6) &&
                        (targetsComplete || ammoCount == 0)) {
                        levelCompleted = targetsComplete;
                        /* Out of ammo: hits of the unfinished/failed group
                         * attempt are not shown or counted in the Summary. */
                        if (!targetsComplete) {
                            RestoreDistanceGroupCheckpoint(&groupCheckpoint, &state.sessionScore);
                        }
                        state.finalShotValid = TRUE;
                        state.finalShotHitSnap = lastShotHit;
                        state.finalShotScoreSnap = lastShotScore;

                        if (outSummary) {
                            UWORD totalTime = (UWORD)ElapsedSecondsSince(&state.roundStartStamp);

                            outSummary->levelQualified = targetsComplete;
                            outSummary->score = ScaleSummaryScore(state.sessionScore);
                            outSummary->accuracy = CalculateAccuracyPercent(state.sessionScore);
                            outSummary->totalTime = totalTime;
                            /* Full Course levels do not award time bonuses. */
                            outSummary->timeBonus =
                                LevelManager_GetMode() == LEVEL_MANAGER_MODE_DEMO &&
                                        state.sessionScore > 0
                                    ? CalculateTimeBonus(totalTime, outSummary->accuracy)
                                    : 0;
                            /* L1-L4 have no simultaneous targets, so no tactical penalties. */
                            outSummary->penalties = 0;
                            outSummary->summaryLastShotHit = state.finalShotHitSnap;
                            outSummary->summaryLastShotScore = state.finalShotScoreSnap;
                        }

                        StopBirdAmbient(&state);
                        roundEnding = TRUE;
                        sessionComplete = TRUE;

                        DateStamp(&finalScoreStamp);
                        finalScoreStampValid = TRUE;
                    } else if ((LevelManager_GetMode() != LEVEL_MANAGER_MODE_LEVEL5 &&
                                LevelManager_GetMode() != LEVEL_MANAGER_MODE_LEVEL6) &&
                               (ammoCount % LevelManager_GetConfig()->magazineSize) == 0) {
                        StartReloadPrompt(&state);
                        shotNeedsRelease = TRUE;
                    }
                }
            }

            if (!roundEnding && !showFinalScore && reloadState != RELOAD_STATE_NONE) {
                WORD reloadMouseDX = 0;
                WORD reloadMouseDY = 0;
                BOOL reloadUp;
                BOOL reloadDown;

                /* Mouse reload uses the raw vertical gesture, independently
                 * of sight inertia: move up, then move down.  Peek rather
                 * than consume the delta so the same movement still reaches
                 * the normal aiming code later in this frame. */
                Input_PeekMouseDelta(&reloadMouseDX, &reloadMouseDY);
                (void)reloadMouseDX;
                reloadUp = RangeControlUp();
                reloadDown = RangeControlDown();
                if (gPrimaryControl == RANGE_CONTROL_MOUSE ||
                    gPrimaryControl == RANGE_CONTROL_GYRO) {
                    reloadUp = (reloadMouseDY < 0) ? TRUE : FALSE;
                    reloadDown = (reloadMouseDY > 0) ? TRUE : FALSE;
                }

                /* Fire during reload is ignored completely.  Consume the edge
                 * here so it cannot be applied immediately after the magazine
                 * is seated.  If Fire is held, require a release before the
                 * next valid shot.
                 */
                if (RangeControlFirePressed() || RangeControlFireDown()) {
                    shotNeedsRelease = TRUE;
                }

                if (reloadNeedsNeutral) {
                    if (!reloadUp && !reloadDown) {
                        reloadNeedsNeutral = FALSE;
                    }
                } else if (reloadState == RELOAD_STATE_WAIT_PUSH) {
                    if (reloadUp) {
                        Sound_PlayReloadMagOut();
                        reloadState = RELOAD_STATE_WAIT_PULL;
                    }
                } else if (reloadState == RELOAD_STATE_WAIT_PULL) {
                    if (reloadDown) {
                        Sound_PlayReloadMagIn();
                        StartReloadFinishing(&state);
                        reloadPauseStampValid = FALSE;
                        shotNeedsRelease = TRUE;
                    }
                }
            }

            if (!roundEnding && !showFinalScore) {
                UpdateReloadFinishing(&state);
                UpdateReloadSpeech(&state);
                if (recordReloadPending && reloadState == RELOAD_STATE_NONE) {
                    /* Only a completed manual magazine change starts a new
                     * phase/attempt. Never change the forced position setting. */
                    ammoCount = 20;
                    /* Unpause before spawning to avoid shifting the new target
                     * timestamp by the entire preceding reload duration. */
                    TargetsHandler_SetPaused(FALSE);
                    TargetsHandler_RecordStartPhaseDelayed(recordPhase, 2 * 50);
                    TargetScoring_SaveCheckpoint();
                    recordHitsAtStart = GetHitCount();
                    recordScoreAtStart = state.sessionScore;
                    recordPenaltiesAtStart = recordPenalties;
                    recordReloadPending = FALSE;
                    shotNeedsRelease = TRUE;
                }
            }

            if (!roundEnding) {
                TargetsHandler_Tick();
                /* An expired presentation is recorded inside Tick() and may
                 * complete (pass) a distance group as well. */
                SyncDistanceGroupCheckpoint(&groupCheckpoint, state.sessionScore);
                /* Timed target expiration is a missed presentation, not a fired shot.
                 * End normally when the last target expires. */
                if (!LevelManager_GetConfig()->untimedTargets) {
                    UWORD expired = TargetsHandler_ConsumeExpiredPresentations();
                    if (expired != 0)
                        Sound_PlayTargetTimeout();
                    if (expired != 0 &&
                        (LevelManager_GetMode() != LEVEL_MANAGER_MODE_LEVEL5 &&
                         LevelManager_GetMode() != LEVEL_MANAGER_MODE_LEVEL6) &&
                        TargetsHandler_IsComplete()) {
                        levelCompleted = TRUE;
                        state.finalShotValid = TRUE;
                        state.finalShotHitSnap = FALSE;
                        state.finalShotScoreSnap = SCORE_MISS;
                        if (outSummary) {
                            UWORD totalTime = (UWORD)ElapsedSecondsSince(&state.roundStartStamp);
                            outSummary->levelQualified = TRUE;
                            outSummary->score = ScaleSummaryScore(state.sessionScore);
                            outSummary->accuracy = CalculateAccuracyPercent(state.sessionScore);
                            outSummary->totalTime = totalTime;
                            outSummary->timeBonus = 0;
                            outSummary->penalties = 0;
                            outSummary->summaryLastShotHit = FALSE;
                            outSummary->summaryLastShotScore = SCORE_MISS;
                        }
                        StopBirdAmbient(&state);
                        roundEnding = TRUE;
                        sessionComplete = TRUE;
                        DateStamp(&finalScoreStamp);
                        finalScoreStampValid = TRUE;
                    }
                }
            }

            /* Record Fire (Levels 5-6): check the 15/20 standard separately for each phase.
             * No intermediate SUMMARY is displayed. A failed phase starts
             * REFIRE through the normal manual Reload procedure. */
            if ((LevelManager_GetMode() == LEVEL_MANAGER_MODE_LEVEL5 ||
                 LevelManager_GetMode() == LEVEL_MANAGER_MODE_LEVEL6) &&
                !roundEnding && !showFinalScore && !recordReloadPending &&
                reloadState == RELOAD_STATE_NONE && TargetsHandler_RecordPhaseComplete()) {
                UWORD phaseHits = (UWORD)(GetHitCount() - recordHitsAtStart);
                if (phaseHits < 15) {
                    TargetScoring_RestoreCheckpoint();
                    gHitCount = recordHitsAtStart;
                    state.sessionScore = recordScoreAtStart;
                    recordPenalties = recordPenaltiesAtStart;
                    recordRefireNotice = TRUE;
                    rangeRefireModal = TRUE;
                    rangeRefireArmed = FALSE;
                } else if (recordPhase == 0) {
                    recordPhase = 1;
                    recordPhaseNotice = TRUE;
                    rangeRefireModal = TRUE;
                    rangeRefireArmed = FALSE;
                } else {
                    levelCompleted = TRUE;
                    state.finalShotValid = TRUE;
                    state.finalShotHitSnap = lastShotHit;
                    state.finalShotScoreSnap = lastShotScore;
                    if (outSummary) {
                        UWORD totalTime = (UWORD)ElapsedSecondsSince(&state.roundStartStamp);
                        outSummary->levelQualified = TRUE;
                        outSummary->score = ScaleSummaryScore(state.sessionScore);
                        outSummary->accuracy = CalculateAccuracyPercent(state.sessionScore);
                        outSummary->totalTime = totalTime;
                        outSummary->timeBonus = 0;
                        outSummary->penalties = recordPenalties;
                        outSummary->summaryLastShotHit = state.finalShotHitSnap;
                        outSummary->summaryLastShotScore = state.finalShotScoreSnap;
                    }
                    StopBirdAmbient(&state);
                    roundEnding = TRUE;
                    sessionComplete = TRUE;
                    DateStamp(&finalScoreStamp);
                    finalScoreStampValid = TRUE;
                }
                if (!roundEnding) {
                    TargetsHandler_SetPaused(TRUE);
                    if (!recordPhaseNotice) {
                        recordReloadPending = TRUE;
                        StartReloadPrompt(&state);
                    }
                    shotNeedsRelease = TRUE;
                }
            }

            {
                WORD mouseDX = 0;
                WORD mouseDY = 0;
                BOOL mouseMoving;
                int dirX = (RangeControlRight() ? 1 : 0) - (RangeControlLeft() ? 1 : 0);
                int dirY = (RangeControlDown() ? 1 : 0) - (RangeControlUp() ? 1 : 0);

                /* Treat mouse movement as another directional input source.
                 * It deliberately feeds the existing sight-motion model
                 * instead of changing ringX/ringY directly.  This preserves
                 * the same acceleration, inertia and deceleration used by
                 * joystick and keyboard aiming. */
                Input_GetMouseDelta(&mouseDX, &mouseDY);
                mouseMoving =
                    (gPrimaryControl == RANGE_CONTROL_MOUSE && (mouseDX != 0 || mouseDY != 0))
                        ? TRUE
                        : FALSE;

                if (gPrimaryControl == RANGE_CONTROL_MOUSE) {
                    /* Filter mouse pulses before the existing sight-motion
                     * model. Preserve fractional movement across frames. */
                    static LONG mouseFractionX = 0, mouseFractionY = 0;
                    LONG sx, sy;
                    mouseFractionX += (LONG)mouseDX * gMouseSensitivity;
                    mouseFractionY += (LONG)mouseDY * gMouseSensitivity;
                    sx = mouseFractionX / 100;
                    sy = mouseFractionY / 100;
                    mouseFractionX -= sx * 100;
                    mouseFractionY -= sy * 100;
                    mouseDX = (WORD)sx;
                    mouseDY = (WORD)sy;
                    mouseMoving = (mouseDX != 0 || mouseDY != 0) ? TRUE : FALSE;
                    if (mouseDX < 0)
                        dirX = -1;
                    else if (mouseDX > 0)
                        dirX = 1;

                    if (mouseDY < 0)
                        dirY = -1;
                    else if (mouseDY > 0)
                        dirY = 1;
                }

                if (gPrimaryControl == RANGE_CONTROL_GYRO) {
                    /* GYRO MOUSE: the air/gyro mouse already carries the
                     * shooter's real tremor and breathing, so its counts move
                     * the sight directly (scaled by the GYRO sensitivity, which
                     * may exceed 100 % for small wrist angles), without
                     * the joystick acceleration/inertia model and without the
                     * simulated hand sway and breathing (held at rest below,
                     * so they resume as soon as another control is chosen). */
                    static LONG gyroFractionX = 0, gyroFractionY = 0;
                    LONG gx, gy;
                    gyroFractionX += (LONG)mouseDX * gGyroSensitivity;
                    gyroFractionY += (LONG)mouseDY * gGyroSensitivity;
                    gx = gyroFractionX / 100;
                    gy = gyroFractionY / 100;
                    gyroFractionX -= gx * 100;
                    gyroFractionY -= gy * 100;
                    ringX = (WORD)(ringX + gx);
                    ringY = (WORD)(ringY + gy);
                    if (gyroRecenterPending) {
                        /* Same centred position as at the start of a session. */
                        ringX = (SCR_W - REARSIGHT_W) / 2;
                        ringY = (SCR_H - REARSIGHT_H) / 2;
                        leadX = 0;
                        leadY = 0;
                        gyroHistCount = 0; /* the jump is not shooter motion */
                        gyroHistPos = 0;
                        gyroRecenterPending = FALSE;
                    }
                    dirX = 0;
                    dirY = 0;
                    vx = 0;
                    vy = 0;
                    mouseMoving = TRUE; /* keeps sway/breathing at rest */
                }

                if (dirX != 0) {
                    if (prevDirX == 0 || dirX != prevDirX) {
                        ringX += (WORD)dirX;
                        holdX = 1;
                        vx = 0;
                        ax = 0;
                    } else {
                        if (holdX < 0xFFFF) {
                            holdX++;
                        }

                        if (holdX >= START_DELAY) {
                            LONG target = (LONG)dirX * V_MAX;
                            LONG dv = target - vx;

                            vx += dv / ACCEL_DIV;

                            if (vx < V_MIN && vx > -V_MIN) {
                                vx = (LONG)dirX * V_MIN;
                            }

                            ax += vx;

                            while (ax >= 256) {
                                ax -= 256;
                                ringX++;
                            }

                            while (ax <= -256) {
                                ax += 256;
                                ringX--;
                            }
                        }
                    }
                } else {
                    holdX = 0;
                    prevDirX = 0;
                    vx = (vx * DECAY_NUM) / DECAY_DEN;

                    if (vx < V_STOP && vx > -V_STOP) {
                        vx = 0;
                    }

                    ax += vx;

                    while (ax >= 256) {
                        ax -= 256;
                        ringX++;
                    }

                    while (ax <= -256) {
                        ax += 256;
                        ringX--;
                    }

                    if (vx == 0) {
                        ax = 0;
                    }
                }

                if (dirY != 0) {
                    if (prevDirY == 0 || dirY != prevDirY) {
                        ringY += (WORD)dirY;
                        holdY = 1;
                        vy = 0;
                        ay = 0;
                    } else {
                        if (holdY < 0xFFFF) {
                            holdY++;
                        }

                        if (holdY >= START_DELAY) {
                            LONG target = (LONG)dirY * V_MAX;
                            LONG dv = target - vy;

                            vy += dv / ACCEL_DIV;

                            if (vy < V_MIN && vy > -V_MIN) {
                                vy = (LONG)dirY * V_MIN;
                            }

                            ay += vy;

                            while (ay >= 256) {
                                ay -= 256;
                                ringY++;
                            }

                            while (ay <= -256) {
                                ay += 256;
                                ringY--;
                            }
                        }
                    }
                } else {
                    holdY = 0;
                    prevDirY = 0;
                    vy = (vy * DECAY_NUM) / DECAY_DEN;

                    if (vy < V_STOP && vy > -V_STOP) {
                        vy = 0;
                    }

                    ay += vy;

                    while (ay >= 256) {
                        ay -= 256;
                        ringY++;
                    }

                    while (ay <= -256) {
                        ay += 256;
                        ringY--;
                    }

                    if (vy == 0) {
                        ay = 0;
                    }
                }

                {
                    BOOL joystickMoving;
                    WORD handSwayDeltaX;
                    WORD breathDeltaY;

                    joystickMoving = (dirX != 0 || dirY != 0 || mouseMoving) ? TRUE : FALSE;
                    handSwayDeltaX = UpdateHandSway(&state, joystickMoving);
                    breathDeltaY = UpdateBreathing(&state, joystickMoving);

                    if (!joystickMoving && handSwayDeltaX != 0) {
                        ringX = (WORD)(ringX + handSwayDeltaX);
                    }

                    if (!joystickMoving && breathDeltaY != 0) {
                        ringY = (WORD)(ringY + breathDeltaY);
                    }
                }

                prevDirX = dirX;
                prevDirY = dirY;
            }

            if (ringX < -OVERSCAN_X_TOTAL) {
                ringX = -OVERSCAN_X_TOTAL;
            }

            if (ringX > SCR_W - REARSIGHT_W + OVERSCAN_X_TOTAL) {
                ringX = (SCR_W - REARSIGHT_W + OVERSCAN_X_TOTAL);
            }

            if (ringY < 0) {
                ringY = 0;
            }

            if (ringY > SCR_H - REARSIGHT_H + OVERSCAN_Y) {
                ringY = (SCR_H - REARSIGHT_H + OVERSCAN_Y);
            }

            /* Recent sight positions for the GYRO MOUSE assessment. */
            gyroHistX[gyroHistPos] = ringX;
            gyroHistY[gyroHistPos] = ringY;
            gyroHistPos = (UWORD)((gyroHistPos + 1) % GYRO_HISTORY_FRAMES);
            if (gyroHistCount < GYRO_HISTORY_FRAMES) {
                gyroHistCount++;
            }

            {
                LONG targetLeadX = (vx * LEAD_MAX_FP) / V_MAX;
                LONG targetLeadY = (vy * LEAD_MAX_FP) / V_MAX;

                if (state.handSwayLeadTargetX != 0 && vx == 0 && vy == 0) {
                    targetLeadX += state.handSwayLeadTargetX;
                }

                if (state.breathLeadTargetY != 0 && vx == 0 && vy == 0) {
                    targetLeadY += state.breathLeadTargetY;
                }

                targetLeadX = ClampLeadFP(targetLeadX);
                targetLeadY = ClampLeadFP(targetLeadY);

                leadX += (targetLeadX - leadX) / LEAD_FOLLOW_DIV;
                leadY += (targetLeadY - leadY) / LEAD_FOLLOW_DIV;

                if (vx == 0 && vy == 0 && state.breathLeadTargetY == 0 &&
                    state.handSwayLeadTargetX == 0) {
                    leadX = (leadX * LEAD_DECAY_NUM) / LEAD_DECAY_DEN;
                    leadY = (leadY * LEAD_DECAY_NUM) / LEAD_DECAY_DEN;

                    if (leadX < LEAD_STOP_FP && leadX > -LEAD_STOP_FP) {
                        leadX = 0;
                    }

                    if (leadY < LEAD_STOP_FP && leadY > -LEAD_STOP_FP) {
                        leadY = 0;
                    }
                }
            }
        }

        {
            WORD frontRecoilY;
            WORD rearRecoilY;
            WORD frontX;
            WORD frontY;
            struct RastPort *rp = useDBuf ? Gfx_GetDrawRastPort() : &Gfx_GetScreen()->RastPort;

            if (!paused) {
                currentFrontRecoilY = RecoilOffsetY(&recoilActive, &recoilTick);
                currentRearRecoilY = RearRecoilOffsetY(currentFrontRecoilY, rearRecoilHistory);
            }

            frontRecoilY = currentFrontRecoilY;
            rearRecoilY = currentRearRecoilY;
            frontX = (WORD)(ringX - RING_OFFSET_X + (leadX / 256));
            frontY = (WORD)(ringY - RING_OFFSET_Y + (leadY / 256) + frontRecoilY);
            /* Record only live aiming frames, not recoil, pause or overlays.
             * FRONT_AIM is the same tip origin used when resolving a shot. */
            if (!paused && !roundEnding && !showFinalScore && reloadState == RELOAD_STATE_NONE &&
                !recoilActive && LevelManager_GetMode() != LEVEL_MANAGER_MODE_DEMO &&
                (LevelManager_GetMode() != LEVEL_MANAGER_MODE_LEVEL5 &&
                 LevelManager_GetMode() != LEVEL_MANAGER_MODE_LEVEL6)) {
                SightReplay_Add(&sightReplay, (WORD)(frontX + FRONT_AIM_X),
                                (WORD)(frontY + FRONT_AIM_Y));
            }

            if (haveBg) {
                WaitBlit();
                BltBitMap(&bg, 0, 0, rp->BitMap, 0, 0, SCR_W, SCR_H, 0xC0, 0xFF, NULL);
                WaitBlit();
            }

            if (!roundEnding) {
                TargetsHandler_Draw(rp);
            }

            WaitBlit();
            BltBitMap(&maskSrcBm, 0, 0, &maskTmpBm, 0, 0, FRONTSIGHT_W, FRONTSIGHT_H, 0xC0, 0xFF,
                      NULL);
            WaitBlit();

            {
                WORD occX = ringX + OCCL_REL_X;
                WORD occY = ringY + rearRecoilY + OCCL_REL_Y;
                WORD ix;
                WORD iy;
                WORD iw;
                WORD ih;

                if (IntersectRect(frontX, frontY, FRONTSIGHT_W, FRONTSIGHT_H, occX, occY, OCCL_W,
                                  OCCL_H, &ix, &iy, &iw, &ih)) {
                    WORD relX = (WORD)(ix - frontX);
                    WORD relY = (WORD)(iy - frontY);

                    SetAPen(&maskTmpRP, 0);
                    RectFill(&maskTmpRP, relX, relY, relX + iw - 1, relY + ih - 1);
                }
            }

            DrawMaskedClipped(&frontSight.bm, tempMaskPlane, rp, frontX, frontY, FRONTSIGHT_W,
                              FRONTSIGHT_H);
            DrawMaskedClipped(&rearSight.bm, rearSight.mask, rp, ringX, (WORD)(ringY + rearRecoilY),
                              REARSIGHT_W, REARSIGHT_H);

            if (!roundEnding) {
                if (resultFlashTicks > 0) {
                    DrawResultFlash(rp, resultFlashColor);

                    if (!paused) {
                        resultFlashTicks--;
                    }
                }

                DrawHitCounter(rp, hudFont);
                DrawLevelTitle(rp, hudFont);
                DrawPrimaryControl(rp, hudFont);
                DrawAmmoBlocks(rp, hudFont, ammoCount);
                DrawWindStatus(rp, hudFont);
                DrawLastShotResult(rp, hudFont, shotTaken, lastShotHit);
                DrawShotQuality(rp, hudFont, shotTaken, lastShotHit, lastShotScore);
                DrawCenterStatusText(rp, hudFont, paused, showFinalScore);
                DrawReloadStatusText(rp, hudFont, reloadState != RELOAD_STATE_NONE, paused,
                                     showFinalScore);
                DrawAccuracy(rp, hudFont, showFinalScore);

                /* Special-mode corner vignette is the topmost Range layer. */
                DrawSpecialModeVignette(rp);

                if (useDBuf) {
                    Gfx_SwapBuffers();
                }

                /* Input becomes live only after a complete sight picture has
                 * been drawn (and, with double buffering, swapped on screen).
                 */
                if (!sightPresented && !LevelManager_GetConfig()->untimedTargets)
                    TargetsHandler_SetPaused(FALSE);
                sightPresented = TRUE;
            } else if (!endScreenDrawn) {
                if (haveBg) {
                    WaitBlit();
                    BltBitMap(&bg, 0, 0, rp->BitMap, 0, 0, SCR_W, SCR_H, 0xC0, 0xFF, NULL);
                    WaitBlit();
                }

                DrawEndRoundOverlay(rp, hudFont, levelCompleted, state.finalShotHitSnap,
                                    state.finalShotScoreSnap, state.sessionScore);

                if (useDBuf) {
                    Gfx_SwapBuffers();
                }

                endScreenDrawn = TRUE;
            }
        }

        if (roundEnding && !recoilActive && ShotCooldownReady(shotCooldownActive, &lastShotStamp) &&
            finalScoreStampValid && ElapsedSecondsSince(&finalScoreStamp) >= 4UL) {
            sessionComplete = TRUE;
            break;
        }

        WaitTOF();
    }

    StopBirdAmbient(&state);
    Sound_Shutdown();
    TargetsHandler_Shutdown();

    if (haveBg) {
        UWORD p;
        for (p = 0; p < 5; p++) {
            if (bg.Planes[p]) {
                FreeRaster(bg.Planes[p], SCR_W, SCR_H);
                bg.Planes[p] = NULL;
            }
        }
    }

    if (tempMaskPlane) {
        FreeRaster(tempMaskPlane, FRONTSIGHT_W, FRONTSIGHT_H);
        tempMaskPlane = NULL;
    }

    if (hudFont) {
        CloseFont(hudFont);
    }

    Bob_Free(&feedbackSight);
    for (feedbackIndex = 0; feedbackIndex < feedbackTargetLoaded; ++feedbackIndex)
        Bob_Free(&feedbackTargets[feedbackIndex]);
    Bob_Free(&frontSight);
    Bob_Free(&rearSight);

#undef ringX
#undef ringY
#undef ax
#undef ay
#undef vx
#undef vy
#undef prevDirX
#undef prevDirY
#undef holdX
#undef holdY
#undef leadX
#undef leadY
#undef shotCooldownActive
#undef shotNeedsRelease
#undef recoilActive
#undef recoilTick
#undef rearRecoilHistory
#undef resultFlashTicks
#undef resultFlashColor
#undef lastShotStamp
#undef paused
#undef shotTaken
#undef lastShotHit
#undef lastShotScore
#undef currentFrontRecoilY
#undef currentRearRecoilY
#undef ammoCount
#undef reloadState
#undef reloadNeedsNeutral
#undef reloadSpeechStamp
#undef reloadSpeechStampValid
#undef reloadSpeechFirstPromptPending
#undef reloadFinishStamp
#undef reloadFinishStampValid
#undef showFinalScore
#undef sessionComplete
#undef roundEnding
#undef levelCompleted

    return state.sessionComplete;
}
