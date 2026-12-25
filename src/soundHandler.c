#include "soundHandler.h"
#include "assets.h"

#include <devices/audio.h>
#include <dos/dosextens.h>
#include <exec/io.h>
#include <exec/memory.h>
#include <exec/types.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

/* Error codes */
#define SOUND_OK 0
#define SOUND_ERR_DEVICE 1
#define SOUND_ERR_SPEECH 2
#define SOUND_ERR_SAMPLE 3
#define SOUND_ERR_VOICE 4

/* Global flags */
static BOOL gAudioDeviceOpened = FALSE;
static struct IOAudio gAudioIO = {0};

extern VOID BeginIO(struct IORequest *);

typedef struct Sample {
    BYTE *data;
    ULONG length;
} Sample;

typedef struct AudioVoice {
    struct MsgPort *port;
    struct IOAudio *io;
    BOOL playing;
    UBYTE channelMap[1];
} AudioVoice;

#define SOUND_11KHZ_PERIOD 321
#define SOUND_16KHZ_PERIOD 222
#define SOUND_22KHZ_PERIOD 161
#define WIND_FILE "audio/Wind.raw"
#define WIND_SAMPLE_TICKS 200UL /* 64000 bytes at 16 kHz, 50 ticks/s */

#define SHOT_VOLUME 64
#define REPLAY_SHOT_VOLUME 40
#define SHOT_CYCLES 1

#define HIT_VOLUME 64
#define HIT_CYCLES 1
#define TIMEOUT_BEEP_VOLUME 48
#define TIMEOUT_BEEP_TICKS 10UL /* 0.2 seconds per tone at 50 Hz */
#define TIMEOUT_BEEP_LENGTH 32UL
#define LOOP_FOREVER_CYCLES 0

#define AUDIO_CH_0_RIGHT_SHOT 1
#define AUDIO_CH_1_LEFT_HIT 2
#define AUDIO_CH_2_LEFT_AMBIENT 4
#define AUDIO_CH_3_RIGHT_SPEECH 8

/* Enhanced audio is reserved for systems with at least 1 MB of physical
 * Chip RAM.  MEMF_TOTAL is important here: MEMF_CHIP alone would only tell
 * us how much Chip RAM happens to be free at the time of the check. */
#define ENHANCED_AUDIO_MIN_CHIP (1024UL * 1024UL)
#define ENHANCED_AUDIO_PATH_PREFIX "audio/enhanced/"
#define ENHANCED_AUDIO_DIR "audio/enhanced"

static BOOL gEnhancedAudioChecked = FALSE;
static BOOL gEnhancedAudioEnabled = FALSE;

/* The distribution uses audio/enhanced in one of two states: either the
 * drawer contains the complete Enhanced Audio set, or it is empty.  A
 * missing drawer is treated exactly like an empty one. */
static BOOL HasEnhancedAudioContent(void) {
    BPTR lock;
    struct FileInfoBlock fib;
    BOOL hasContent = FALSE;

    lock = Lock((STRPTR)ENHANCED_AUDIO_DIR, ACCESS_READ);
    if (!lock) {
        return FALSE;
    }

    if (Examine(lock, &fib) && fib.fib_DirEntryType > 0) {
        /* ExNext() skips the drawer itself.  One entry is enough because a
         * non-empty enhanced drawer is defined to contain the full set. */
        if (ExNext(lock, &fib)) {
            hasContent = TRUE;
        }
    }

    UnLock(lock);
    return hasContent;
}

BOOL Sound_IsEnhancedAudioEnabled(void) {
    if (!gEnhancedAudioChecked) {
        ULONG totalChip = AvailMem(MEMF_CHIP | MEMF_TOTAL);

        /* Low-Chip systems must not touch Enhanced Audio at all.  On larger
         * systems it is enabled only when audio/enhanced exists and is not
         * empty. */
        gEnhancedAudioEnabled =
            (totalChip >= ENHANCED_AUDIO_MIN_CHIP) &&
            HasEnhancedAudioContent();
        gEnhancedAudioChecked = TRUE;
    }

    return gEnhancedAudioEnabled;
}

static BOOL IsEnhancedAudioPath(const char *path) {
    const char *prefix = ENHANCED_AUDIO_PATH_PREFIX;
    size_t prefixLen = strlen(prefix);

    return path && strncmp(path, prefix, prefixLen) == 0;
}

static AudioVoice gShotVoice = {NULL, NULL, FALSE, {AUDIO_CH_0_RIGHT_SHOT}};
static AudioVoice gHitVoice = {NULL, NULL, FALSE, {AUDIO_CH_1_LEFT_HIT}};
static AudioVoice gTitleVoice = {NULL, NULL, FALSE, {AUDIO_CH_2_LEFT_AMBIENT}};
static AudioVoice gSpeechVoice = {NULL, NULL, FALSE, {AUDIO_CH_3_RIGHT_SPEECH}};
static AudioVoice gDrumsVoice = {NULL, NULL, FALSE, {AUDIO_CH_0_RIGHT_SHOT}};

static Sample gShot = {NULL, 0};
static Sample gHit = {NULL, 0};
static Sample gTimeoutBeep = {NULL, 0};
static BOOL gTimeoutBeepPlaying = FALSE;
static UBYTE gTimeoutBeepStage = 0;
static struct DateStamp gTimeoutBeepStamp;
/* Four PCM samples per square-wave cycle; PAL Paula clock / 4f. */
static const UWORD gTimeoutBeepPeriods[3] = {222, 296, 443};
static Sample gTitleMusic = {NULL, 0};
static Sample gSpeechLoop = {NULL, 0};
static Sample gHiScoreFanfare = {NULL, 0};
static Sample gNarratorPrepareToFire = {NULL, 0};
static Sample gSpeechHit = {NULL, 0};
static Sample gSpeechMiss = {NULL, 0};
static Sample gSpeechReload = {NULL, 0};
static Sample gReloadMagOut = {NULL, 0};
static Sample gReloadMagIn = {NULL, 0};
static Sample gBirdCall = {NULL, 0};
static Sample gWind = {NULL, 0};
static struct IOAudio *gWindVolumeIO = NULL;
static BOOL gWindPlaying = FALSE;
static UWORD gWindSpeed = 0;
static UBYTE gWindCyclesUntilBird = 1;
static UBYTE gWindCyclesCompleted = 0;
static struct DateStamp gWindStartStamp;
static UBYTE gWindLastVolume = 255;
static Sample gSpeechExcellent = {NULL, 0};
static Sample gSpeechSuperb = {NULL, 0};
static Sample gSpeechWellDone = {NULL, 0};
static Sample gSpeechUnacceptable = {NULL, 0};

static BOOL gSoundInited = FALSE;
static BOOL gTitleMusicInited = FALSE;
static BOOL gSpeechLoopInited = FALSE;
static BOOL gHiScoreFanfareInited = FALSE;
static BOOL gTitleMusicAvailable = FALSE;
static BOOL gSpeechLoopAvailable = FALSE;
static BOOL gHiScoreFanfareAvailable = FALSE;
static BOOL gNarratorPrepareToFireInited = FALSE;
static BOOL gSpeechHitInited = FALSE;
static BOOL gSpeechHitAvailable = FALSE;
static BOOL gSpeechMissInited = FALSE;
static BOOL gSpeechMissAvailable = FALSE;
static BOOL gSpeechReloadInited = FALSE;
static BOOL gSpeechReloadAvailable = FALSE;
static BOOL gSpeechReloadPlaying = FALSE;
static BOOL gReloadSfxInited = FALSE;
static BOOL gReloadSfxAvailable = FALSE;
static BOOL gBirdAmbientInited = FALSE;
static BOOL gBirdAmbientAvailable = FALSE;
static BOOL gBirdAmbientPlaying = FALSE;
static BOOL gSpeechExcellentInited = FALSE;
static BOOL gSpeechSuperbInited = FALSE;
static BOOL gSpeechWellDoneInited = FALSE;
static BOOL gSpeechUnacceptableInited = FALSE;
static BOOL gSpeechVoiceInited = FALSE;
static BOOL gDrumsVoiceInited = FALSE;
static BOOL gSpeechLoopEnabled = FALSE;
/* A compact, non-DMA queue. The target SFX is scheduled independently of
 * CH3, but the narrator consumes results in the original shot order.
 * 32 slots cover even a full 30-round magazine without a voice completing. */
#define SHOT_AUDIO_QUEUE_SIZE 32
typedef struct ShotAudioEvent {
    struct DateStamp due;
    UBYTE volume;
    BOOL hit;
    BOOL hitSoundPending;
} ShotAudioEvent;

static ShotAudioEvent gShotAudioQueue[SHOT_AUDIO_QUEUE_SIZE];
static UWORD gShotAudioCount = 0;
static UWORD gPendingHitCount = 0;
static BOOL gSoundPaused = FALSE;
static struct DateStamp gPauseStamp;
static SoundError gLastError = SOUND_OK;

static void ResetState(void) {
    gSoundInited = FALSE;
    gShotAudioCount = 0;
    gPendingHitCount = 0;
    gTimeoutBeepPlaying = FALSE;
    gTimeoutBeepStage = 0;
    gSoundPaused = FALSE;
    gShotVoice.playing = FALSE;
    gHitVoice.playing = FALSE;
    gDrumsVoice.playing = FALSE;
    gTitleVoice.playing = FALSE;
    gSpeechReloadPlaying = FALSE;
    gBirdAmbientPlaying = FALSE;
    gWindPlaying = FALSE;
    gWindLastVolume = 255;
    gWindCyclesCompleted = 0;
    gWindCyclesUntilBird = 1;
    gPauseStamp.ds_Days = 0;
    gPauseStamp.ds_Minute = 0;
    gPauseStamp.ds_Tick = 0;
}

static void FreeSample(Sample *sample) {
    if (!sample || !sample->data) {
        return;
    }

    FreeMem(sample->data, sample->length);
    sample->data = NULL;
    sample->length = 0;
}

static void DeleteVoiceIO(AudioVoice *voice) {
    if (!voice) {
        return;
    }

    if (voice->io) {
        DeleteIORequest((struct IORequest *)voice->io);
        voice->io = NULL;
    }

    if (voice->port) {
        while (GetMsg(voice->port)) {
        }

        DeleteMsgPort(voice->port);
        voice->port = NULL;
    }

    voice->playing = FALSE;
}

static void CloseVoice(AudioVoice *voice) {
    if (!voice) {
        return;
    }

    if (voice->io) {
        CloseDevice((struct IORequest *)voice->io);
    }

    DeleteVoiceIO(voice);
}

static void StopVoice(AudioVoice *voice) {
    if (!voice || !voice->io || !voice->playing) {
        return;
    }

    AbortIO((struct IORequest *)voice->io);
    WaitIO((struct IORequest *)voice->io);
    voice->playing = FALSE;
}

static void ReapVoice(AudioVoice *voice) {
    if (!voice || !voice->io || !voice->playing) {
        return;
    }

    if (CheckIO((struct IORequest *)voice->io)) {
        WaitIO((struct IORequest *)voice->io);
        voice->playing = FALSE;
    }
}

static BOOL LoadSample(const char *path, Sample *sample) {
    BPTR fh;
    LONG size;
    BYTE *buf;

    if (!sample) {
        gLastError = SOUND_ERR_READFILE;
        return FALSE;
    }

    /* Files below audio/enhanced are optional by definition.  On a 512 KB
     * Chip machine do not even touch the filesystem or attempt a CHIP
     * allocation for them. */
    if (IsEnhancedAudioPath(path) && !Sound_IsEnhancedAudioEnabled()) {
        sample->data = NULL;
        sample->length = 0;
        gLastError = SOUND_ERR_OPENFILE;
        return FALSE;
    }

    sample->data = NULL;
    sample->length = 0;
    fh = Open((STRPTR)path, MODE_OLDFILE);

    if (!fh) {
        gLastError = SOUND_ERR_OPENFILE;
        return FALSE;
    }

    if (Seek(fh, 0, OFFSET_END) < 0) {
        Close(fh);
        gLastError = SOUND_ERR_FILESIZE;
        return FALSE;
    }

    size = Seek(fh, 0, OFFSET_CURRENT);

    if (size <= 1) {
        Close(fh);
        gLastError = SOUND_ERR_FILESIZE;
        return FALSE;
    }

    if (Seek(fh, 0, OFFSET_BEGINNING) < 0) {
        Close(fh);
        gLastError = SOUND_ERR_FILESIZE;
        return FALSE;
    }

    if (size & 1) {
        size--;
    }

    if (size <= 1) {
        Close(fh);
        gLastError = SOUND_ERR_FILESIZE;
        return FALSE;
    }

    buf = (BYTE *)AllocMem((ULONG)size, MEMF_CHIP);

    if (!buf) {
        Close(fh);
        gLastError = SOUND_ERR_ALLOCMEM;
        return FALSE;
    }

    if (Read(fh, buf, size) != size) {
        FreeMem(buf, (ULONG)size);
        Close(fh);
        gLastError = SOUND_ERR_READFILE;
        return FALSE;
    }

    Close(fh);

    sample->data = buf;
    sample->length = (ULONG)size;
    return TRUE;
}

static BOOL InitVoice(AudioVoice *voice) {
    if (!voice) {
        gLastError = SOUND_ERR_IOREQ;
        return FALSE;
    }

    voice->port = CreateMsgPort();

    if (!voice->port) {
        gLastError = SOUND_ERR_PORT;
        return FALSE;
    }

    voice->io = (struct IOAudio *)CreateIORequest(voice->port, sizeof(struct IOAudio));

    if (!voice->io) {
        gLastError = SOUND_ERR_IOREQ;
        DeleteVoiceIO(voice);
        return FALSE;
    }

    voice->io->ioa_Request.io_Message.mn_Node.ln_Pri = 0;
    voice->io->ioa_Request.io_Command = ADCMD_ALLOCATE;
    voice->io->ioa_Request.io_Flags = ADIOF_NOWAIT;
    voice->io->ioa_Data = voice->channelMap;
    voice->io->ioa_Length = sizeof(voice->channelMap);
    voice->io->ioa_AllocKey = 0;

    if (OpenDevice(AUDIONAME, 0L, (struct IORequest *)voice->io, 0L) != 0) {
        gLastError = SOUND_ERR_OPENDEVICE;
        DeleteVoiceIO(voice);
        return FALSE;
    }

    voice->playing = FALSE;
    return TRUE;
}

static BOOL EnsureSpeechVoice(void) {
    if (gSpeechVoiceInited) {
        return TRUE;
    }

    if (!InitVoice(&gSpeechVoice)) {
        return FALSE;
    }

    gSpeechVoiceInited = TRUE;
    return TRUE;
}

static BOOL EnsureDrumsVoice(void) {
    if (gDrumsVoiceInited) {
        return TRUE;
    }

    if (!InitVoice(&gDrumsVoice)) {
        return FALSE;
    }

    gDrumsVoiceInited = TRUE;
    return TRUE;
}

static void StartVoiceSample(AudioVoice *voice, const Sample *sample, UWORD period, UBYTE volume,
                             UBYTE cycles) {
    if (!voice || !voice->io || !sample || !sample->data || sample->length == 0) {
        return;
    }

    voice->io->ioa_Request.io_Command = CMD_WRITE;
    voice->io->ioa_Request.io_Flags = ADIOF_PERVOL;
    voice->io->ioa_Data = (UBYTE *)sample->data;
    voice->io->ioa_Length = sample->length;
    voice->io->ioa_Period = period;
    voice->io->ioa_Volume = volume;
    voice->io->ioa_Cycles = cycles;

    BeginIO((struct IORequest *)voice->io);

    if (voice->io->ioa_Request.io_Flags & IOF_QUICK) {
        voice->playing = FALSE;
        return;
    }

    voice->playing = TRUE;
}

static void AddTicksToDateStamp(struct DateStamp *stamp, UWORD ticks) {
    LONG totalTicks;

    if (!stamp) {
        return;
    }

    totalTicks = (LONG)stamp->ds_Tick + (LONG)ticks;
    stamp->ds_Minute += totalTicks / 3000;
    stamp->ds_Tick = totalTicks % 3000;
    stamp->ds_Days += stamp->ds_Minute / (24L * 60L);
    stamp->ds_Minute %= 24L * 60L;
}

static LONG CompareDateStamp(const struct DateStamp *a, const struct DateStamp *b) {
    if (a->ds_Days != b->ds_Days) {
        return (LONG)a->ds_Days - (LONG)b->ds_Days;
    }

    if (a->ds_Minute != b->ds_Minute) {
        return (LONG)a->ds_Minute - (LONG)b->ds_Minute;
    }

    return (LONG)a->ds_Tick - (LONG)b->ds_Tick;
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

BOOL Sound_InitTitleMusic(void) {
    if (gTitleMusicInited) {
        gLastError = SOUND_OK;
        return TRUE;
    }

    gLastError = SOUND_OK;
    gTitleMusicAvailable = FALSE;

    if (!LoadSample(TITLE_MUSIC_FILE, &gTitleMusic)) {
        /* Optional asset: missing title music must not block the game. */
        gTitleMusicInited = TRUE;
        gLastError = SOUND_OK;
        return TRUE;
    }

    /* Keep the sample in memory, but allocate the Paula channel only while playing. */
    gTitleMusicAvailable = TRUE;
    gTitleMusicInited = TRUE;
    gLastError = SOUND_OK;
    return TRUE;
}

void Sound_PlayTitleMusic(void) {
    if (!gTitleMusicInited) {
        if (!Sound_InitTitleMusic()) {
            return;
        }
    }

    if (!gTitleMusicAvailable || !gTitleMusic.data || gTitleMusic.length == 0) {
        return;
    }

    if (!gTitleVoice.io) {
        if (!InitVoice(&gTitleVoice)) {
            return;
        }
    }

    ReapVoice(&gTitleVoice);

    if (gTitleVoice.playing) {
        StopVoice(&gTitleVoice);
    }

    StartVoiceSample(&gTitleVoice, &gTitleMusic, SOUND_11KHZ_PERIOD, 64, 1);
}

void Sound_StopTitleMusic(BOOL fadeOut) {
    (void)fadeOut;

    if (!gTitleMusicInited) {
        return;
    }

    ReapVoice(&gTitleVoice);

    if (gTitleVoice.playing) {
        StopVoice(&gTitleVoice);
    }

    /*
     * Title music is optional and only needed while the title screen is active.
     * Release both the Paula channel and the CHIP sample before entering later
     * screens/range code, so a present title track cannot reduce runtime CHIP
     * memory or leave CH2 in a stale state when other optional tracks are absent.
     */
    if (gTitleVoice.io) {
        CloseVoice(&gTitleVoice);
    }

    FreeSample(&gTitleMusic);
    gTitleMusicAvailable = FALSE;
    gTitleMusicInited = FALSE;
    gLastError = SOUND_OK;
}

void Sound_ShutdownTitleMusic(void) {
    Sound_StopTitleMusic(FALSE);
}

BOOL Sound_IsTitleMusicPlaying(void) {
    if (!gTitleMusicInited || !gTitleMusicAvailable || !gTitleVoice.io) {
        return FALSE;
    }

    ReapVoice(&gTitleVoice);
    return gTitleVoice.playing;
}

BOOL Sound_InitSpeechLoop(void) {
    if (gSpeechLoopInited) {
        gLastError = SOUND_OK;
        return TRUE;
    }

    gLastError = SOUND_OK;
    gSpeechLoopAvailable = FALSE;

    if (!LoadSample(DRUMS_LOOP_FILE, &gSpeechLoop)) {
        /* Optional asset: missing drums must not block the game. */
        gSpeechLoopInited = TRUE;
        gSpeechLoopEnabled = FALSE;
        gLastError = SOUND_OK;
        return TRUE;
    }

    /* Optional loop: allocate CH0 only when playback is actually requested. */
    gSpeechLoopAvailable = TRUE;
    gSpeechLoopInited = TRUE;
    gSpeechLoopEnabled = FALSE;
    gLastError = SOUND_OK;
    return TRUE;
}

void Sound_PlaySpeechLoop(void) {
    if (!gSpeechLoopInited) {
        if (!Sound_InitSpeechLoop()) {
            return;
        }
    }

    if (!gSpeechLoopAvailable || !gSpeechLoop.data || gSpeechLoop.length == 0) {
        gSpeechLoopEnabled = FALSE;
        return;
    }

    if (!EnsureDrumsVoice()) {
        return;
    }

    ReapVoice(&gDrumsVoice);

    gSpeechLoopEnabled = TRUE;

    if (!gDrumsVoice.playing) {
        StartVoiceSample(&gDrumsVoice, &gSpeechLoop, SOUND_11KHZ_PERIOD, 48, LOOP_FOREVER_CYCLES);
    }
}

void Sound_StopSpeechLoop(BOOL fadeOut) {
    (void)fadeOut;

    gSpeechLoopEnabled = FALSE;

    if (gDrumsVoiceInited) {
        ReapVoice(&gDrumsVoice);

        if (gDrumsVoice.playing) {
            StopVoice(&gDrumsVoice);
        }

        /*
         * DRUMS_LOOP_FILE is loaded once after leaving the title screen and
         * kept in CHIP RAM.  Only the Paula channel is released here so CH0
         * can be reused by shot samples on the firing range.
         */
        CloseVoice(&gDrumsVoice);
        gDrumsVoiceInited = FALSE;
    }

    gLastError = SOUND_OK;
}

void Sound_ShutdownSpeechLoop(void) {
    Sound_StopSpeechLoop(FALSE);

    if (gSpeechLoopInited) {
        FreeSample(&gSpeechLoop);
        gSpeechLoopAvailable = FALSE;
        gSpeechLoopInited = FALSE;
    }

    gLastError = SOUND_OK;
}

BOOL Sound_IsSpeechLoopPlaying(void) {
    if (!gSpeechLoopInited || !gSpeechLoopAvailable || !gDrumsVoiceInited) {
        return FALSE;
    }

    ReapVoice(&gDrumsVoice);
    return gDrumsVoice.playing;
}

BOOL Sound_InitHiScoreFanfare(void) {
    if (gHiScoreFanfareInited) {
        gLastError = SOUND_OK;
        return TRUE;
    }

    gLastError = SOUND_OK;
    gHiScoreFanfareAvailable = FALSE;

    if (!LoadSample(HISCORE_FANFARE_FILE, &gHiScoreFanfare)) {
        /* Optional asset: missing hi-score fanfare must not block the game. */
        gHiScoreFanfareInited = TRUE;
        gLastError = SOUND_OK;
        return TRUE;
    }

    /* Optional fanfare: allocate CH3 only when playback is actually requested. */
    gHiScoreFanfareAvailable = TRUE;
    gHiScoreFanfareInited = TRUE;
    gLastError = SOUND_OK;
    return TRUE;
}

void Sound_PlayHiScoreFanfare(void) {
    if (!gHiScoreFanfareInited) {
        if (!Sound_InitHiScoreFanfare()) {
            return;
        }
    }

    if (!gHiScoreFanfareAvailable || !gHiScoreFanfare.data || gHiScoreFanfare.length == 0) {
        return;
    }

    gSpeechLoopEnabled = FALSE;

    if (!EnsureSpeechVoice()) {
        return;
    }

    ReapVoice(&gSpeechVoice);

    if (gSpeechVoice.playing) {
        StopVoice(&gSpeechVoice);
    }

    StartVoiceSample(&gSpeechVoice, &gHiScoreFanfare, SOUND_11KHZ_PERIOD, 64, 1);
}

void Sound_StopHiScoreFanfare(BOOL fadeOut) {
    (void)fadeOut;

    if (gSpeechVoiceInited) {
        ReapVoice(&gSpeechVoice);

        if (gSpeechVoice.playing) {
            StopVoice(&gSpeechVoice);
        }
    }

    /* Fanfare is optional transition audio. Free the sample after use. */
    if (gHiScoreFanfareInited) {
        FreeSample(&gHiScoreFanfare);
        gHiScoreFanfareAvailable = FALSE;
        gHiScoreFanfareInited = FALSE;
    }

    gLastError = SOUND_OK;
}

void Sound_ShutdownHiScoreFanfare(void) {
    Sound_StopHiScoreFanfare(FALSE);
}

BOOL Sound_IsHiScoreFanfarePlaying(void) {
    if (!gHiScoreFanfareInited || !gHiScoreFanfareAvailable || !gSpeechVoiceInited) {
        return FALSE;
    }

    ReapVoice(&gSpeechVoice);
    return gSpeechVoice.playing;
}

BOOL Sound_InitNarratorPrepareToFire(void) {
    if (gNarratorPrepareToFireInited) {
        gLastError = SOUND_OK;
        return TRUE;
    }

    gLastError = SOUND_OK;

    if (!LoadSample(SPEECH_PREPARE_TO_FIRE_FILE, &gNarratorPrepareToFire)) {
        /* Optional narrator cue: remember the attempt to avoid floppy I/O on Fire. */
        gNarratorPrepareToFireInited = TRUE;
        gLastError = SOUND_OK;
        return TRUE;
    }

    if (!EnsureSpeechVoice()) {
        FreeSample(&gNarratorPrepareToFire);
        gNarratorPrepareToFireInited = TRUE;
        gLastError = SOUND_OK;
        return TRUE;
    }

    gNarratorPrepareToFireInited = TRUE;
    gLastError = SOUND_OK;
    return TRUE;
}

void Sound_PlayNarratorPrepareToFire(void) {
    if (!gNarratorPrepareToFireInited) {
        if (!Sound_InitNarratorPrepareToFire()) {
            return;
        }
    }

    if (!gNarratorPrepareToFire.data || gNarratorPrepareToFire.length == 0) {
        return;
    }

    gSpeechLoopEnabled = FALSE;

    if (!EnsureSpeechVoice()) {
        return;
    }

    ReapVoice(&gSpeechVoice);

    if (gSpeechVoice.playing) {
        StopVoice(&gSpeechVoice);
    }

    StartVoiceSample(&gSpeechVoice, &gNarratorPrepareToFire, SOUND_22KHZ_PERIOD, 64, 1);
}

void Sound_StopNarratorPrepareToFire(BOOL fadeOut) {
    (void)fadeOut;

    if (!gNarratorPrepareToFireInited) {
        return;
    }

    ReapVoice(&gSpeechVoice);

    if (gSpeechVoice.playing) {
        StopVoice(&gSpeechVoice);
    }
}

void Sound_ShutdownNarratorPrepareToFire(void) {
    if (!gNarratorPrepareToFireInited) {
        return;
    }

    Sound_StopNarratorPrepareToFire(FALSE);
    FreeSample(&gNarratorPrepareToFire);
    gNarratorPrepareToFireInited = FALSE;

    if ((!gSpeechLoopInited || !gSpeechLoopAvailable) &&
        (!gHiScoreFanfareInited || !gHiScoreFanfareAvailable) &&
        (!gSpeechHitInited || !gSpeechHitAvailable) &&
        (!gSpeechMissInited || !gSpeechMissAvailable) &&
        (!gSpeechReloadInited || !gSpeechReloadAvailable) && !gSpeechExcellentInited &&
        !gSpeechSuperbInited && !gSpeechWellDoneInited && !gSpeechUnacceptableInited &&
        gSpeechVoiceInited) {
        CloseVoice(&gSpeechVoice);
        gSpeechVoiceInited = FALSE;
    }

    gLastError = SOUND_OK;
}

BOOL Sound_IsNarratorPrepareToFirePlaying(void) {
    if (!gNarratorPrepareToFireInited) {
        return FALSE;
    }

    ReapVoice(&gSpeechVoice);
    return gSpeechVoice.playing;
}

BOOL Sound_InitSpeechHit(void) {
    if (gSpeechHitInited) {
        gLastError = SOUND_OK;
        return TRUE;
    }

    gLastError = SOUND_OK;
    gSpeechHitAvailable = FALSE;

    /*
     * Speech_Hit is a gameplay cue.  It must be preloaded before entering the
     * firing range, just like Shot/TargetHit, so the first target hit never
     * performs floppy I/O during active gameplay.
     */
    if (!LoadSample(SPEECH_HIT_FILE, &gSpeechHit)) {
        /* Optional speech cue: remember the attempt to avoid retrying on hits. */
        gSpeechHitInited = TRUE;
        gLastError = SOUND_OK;
        return TRUE;
    }

    if (!gSpeechVoiceInited) {
        if (!InitVoice(&gSpeechVoice)) {
            FreeSample(&gSpeechHit);
            gSpeechHitInited = TRUE;
            gLastError = SOUND_OK;
            return TRUE;
        }

        gSpeechVoiceInited = TRUE;
    }

    gSpeechHitAvailable = TRUE;
    gSpeechHitInited = TRUE;
    gLastError = SOUND_OK;
    return TRUE;
}

void Sound_StopSpeechHit(BOOL fadeOut) {
    (void)fadeOut;

    if (!gSpeechHitInited) {
        return;
    }

    ReapVoice(&gSpeechVoice);

    if (gSpeechVoice.playing) {
        StopVoice(&gSpeechVoice);
    }
}

void Sound_ShutdownSpeechHit(void) {
    if (!gSpeechHitInited) {
        return;
    }

    Sound_StopSpeechHit(FALSE);
    FreeSample(&gSpeechHit);
    gSpeechHitAvailable = FALSE;
    gSpeechHitInited = FALSE;
}

BOOL Sound_InitSpeechMiss(void) {
    if (gSpeechMissInited) {
        gLastError = SOUND_OK;
        return TRUE;
    }

    gLastError = SOUND_OK;
    gSpeechMissAvailable = FALSE;

    /*
     * Speech_Miss is a gameplay cue and must already be in memory before the
     * firing range starts.  Missing optional speech must not block gameplay.
     */
    if (!LoadSample(SPEECH_MISS_FILE, &gSpeechMiss)) {
        gSpeechMissInited = TRUE;
        gLastError = SOUND_OK;
        return TRUE;
    }

    if (!EnsureSpeechVoice()) {
        FreeSample(&gSpeechMiss);
        gSpeechMissInited = TRUE;
        gLastError = SOUND_OK;
        return TRUE;
    }

    gSpeechMissAvailable = TRUE;
    gSpeechMissInited = TRUE;
    gLastError = SOUND_OK;
    return TRUE;
}

void Sound_StopSpeechMiss(BOOL fadeOut) {
    (void)fadeOut;

    if (!gSpeechMissInited) {
        return;
    }

    ReapVoice(&gSpeechVoice);
    if (gSpeechVoice.playing) {
        StopVoice(&gSpeechVoice);
    }
}

void Sound_ShutdownSpeechMiss(void) {
    if (!gSpeechMissInited) {
        return;
    }

    Sound_StopSpeechMiss(FALSE);
    FreeSample(&gSpeechMiss);
    gSpeechMissAvailable = FALSE;
    gSpeechMissInited = FALSE;
}

BOOL Sound_InitSpeechReload(void) {
    if (gSpeechReloadInited) {
        gLastError = SOUND_OK;
        return TRUE;
    }

    gLastError = SOUND_OK;
    gSpeechReloadAvailable = FALSE;

    /* Speech_Reload is used during live gameplay.  Preload it before entering
     * the firing range so reload reminders never perform floppy I/O while the
     * simulation is running.
     */
    if (!LoadSample(SPEECH_RELOAD_FILE, &gSpeechReload)) {
        /* Optional speech cue: remember the attempt to avoid retrying in reload. */
        gSpeechReloadInited = TRUE;
        gLastError = SOUND_OK;
        return TRUE;
    }

    if (!EnsureSpeechVoice()) {
        FreeSample(&gSpeechReload);
        gSpeechReloadInited = TRUE;
        gLastError = SOUND_OK;
        return TRUE;
    }

    gSpeechReloadAvailable = TRUE;
    gSpeechReloadInited = TRUE;
    gLastError = SOUND_OK;
    return TRUE;
}

void Sound_PlaySpeechReload(void) {
    if (!gSpeechReloadInited) {
        if (!Sound_InitSpeechReload()) {
            return;
        }
    }

    if (!gSpeechReloadAvailable || !gSpeechReload.data || gSpeechReload.length == 0 ||
        !gSpeechVoiceInited) {
        return;
    }

    ReapVoice(&gSpeechVoice);

    if (!gSpeechVoice.playing) {
        gSpeechReloadPlaying = FALSE;
    }

    if (gSpeechVoice.playing) {
        StopVoice(&gSpeechVoice);
        gSpeechReloadPlaying = FALSE;
    }

    StartVoiceSample(&gSpeechVoice, &gSpeechReload, SOUND_22KHZ_PERIOD, 64, 1);
    gSpeechReloadPlaying = gSpeechVoice.playing;
}

void Sound_StopSpeechReload(BOOL fadeOut) {
    (void)fadeOut;

    if (!gSpeechReloadInited) {
        return;
    }

    ReapVoice(&gSpeechVoice);

    if (!gSpeechVoice.playing) {
        gSpeechReloadPlaying = FALSE;
        return;
    }

    if (gSpeechReloadPlaying) {
        StopVoice(&gSpeechVoice);
        gSpeechReloadPlaying = FALSE;
    }
}

void Sound_ShutdownSpeechReload(void) {
    if (!gSpeechReloadInited) {
        return;
    }

    Sound_StopSpeechReload(FALSE);
    FreeSample(&gSpeechReload);
    gSpeechReloadAvailable = FALSE;
    gSpeechReloadInited = FALSE;
}

BOOL Sound_InitSpeechExcellent(void) {
    if (gSpeechExcellentInited) {
        gLastError = SOUND_OK;
        return TRUE;
    }

    gLastError = SOUND_OK;

    if (!LoadSample(SPEECH_EXCELLENT_FILE, &gSpeechExcellent)) {
        return FALSE;
    }

    if (!EnsureSpeechVoice()) {
        FreeSample(&gSpeechExcellent);
        return FALSE;
    }

    gSpeechExcellentInited = TRUE;
    return TRUE;
}

void Sound_PlaySpeechExcellent(void) {
    if (!gSpeechExcellentInited) {
        if (!Sound_InitSpeechExcellent()) {
            return;
        }
    }

    if (!EnsureSpeechVoice()) {
        return;
    }

    ReapVoice(&gSpeechVoice);

    if (gSpeechVoice.playing) {
        StopVoice(&gSpeechVoice);
    }

    StartVoiceSample(&gSpeechVoice, &gSpeechExcellent, SOUND_22KHZ_PERIOD, 64, 1);
}

void Sound_StopSpeechExcellent(BOOL fadeOut) {
    (void)fadeOut;

    if (!gSpeechExcellentInited) {
        return;
    }

    ReapVoice(&gSpeechVoice);

    if (gSpeechVoice.playing) {
        StopVoice(&gSpeechVoice);
    }
}

void Sound_ShutdownSpeechExcellent(void) {
    if (!gSpeechExcellentInited) {
        return;
    }

    Sound_StopSpeechExcellent(FALSE);
    FreeSample(&gSpeechExcellent);
    gSpeechExcellentInited = FALSE;
}

BOOL Sound_InitSpeechSuperb(void) {
    if (gSpeechSuperbInited) {
        gLastError = SOUND_OK;
        return TRUE;
    }

    gLastError = SOUND_OK;

    if (!LoadSample(SPEECH_SUPERB_FILE, &gSpeechSuperb)) {
        return FALSE;
    }

    if (!EnsureSpeechVoice()) {
        FreeSample(&gSpeechSuperb);
        return FALSE;
    }

    gSpeechSuperbInited = TRUE;
    return TRUE;
}

void Sound_PlaySpeechSuperb(void) {
    if (!gSpeechSuperbInited) {
        if (!Sound_InitSpeechSuperb()) {
            return;
        }
    }

    if (!EnsureSpeechVoice()) {
        return;
    }

    ReapVoice(&gSpeechVoice);

    if (gSpeechVoice.playing) {
        StopVoice(&gSpeechVoice);
    }

    StartVoiceSample(&gSpeechVoice, &gSpeechSuperb, SOUND_22KHZ_PERIOD, 64, 1);
}

void Sound_StopSpeechSuperb(BOOL fadeOut) {
    (void)fadeOut;

    if (!gSpeechSuperbInited) {
        return;
    }

    ReapVoice(&gSpeechVoice);

    if (gSpeechVoice.playing) {
        StopVoice(&gSpeechVoice);
    }
}

void Sound_ShutdownSpeechSuperb(void) {
    if (!gSpeechSuperbInited) {
        return;
    }

    Sound_StopSpeechSuperb(FALSE);
    FreeSample(&gSpeechSuperb);
    gSpeechSuperbInited = FALSE;
}

BOOL Sound_InitSpeechWellDone(void) {
    if (gSpeechWellDoneInited) {
        gLastError = SOUND_OK;
        return TRUE;
    }

    gLastError = SOUND_OK;

    if (!LoadSample(SPEECH_WELL_DONE_FILE, &gSpeechWellDone)) {
        return FALSE;
    }

    if (!EnsureSpeechVoice()) {
        FreeSample(&gSpeechWellDone);
        return FALSE;
    }

    gSpeechWellDoneInited = TRUE;
    return TRUE;
}

void Sound_PlaySpeechWellDone(void) {
    if (!gSpeechWellDoneInited) {
        if (!Sound_InitSpeechWellDone()) {
            return;
        }
    }

    if (!EnsureSpeechVoice()) {
        return;
    }

    ReapVoice(&gSpeechVoice);

    if (gSpeechVoice.playing) {
        StopVoice(&gSpeechVoice);
    }

    StartVoiceSample(&gSpeechVoice, &gSpeechWellDone, SOUND_22KHZ_PERIOD, 64, 1);
}

void Sound_StopSpeechWellDone(BOOL fadeOut) {
    (void)fadeOut;

    if (!gSpeechWellDoneInited) {
        return;
    }

    ReapVoice(&gSpeechVoice);

    if (gSpeechVoice.playing) {
        StopVoice(&gSpeechVoice);
    }
}

void Sound_ShutdownSpeechWellDone(void) {
    if (!gSpeechWellDoneInited) {
        return;
    }

    Sound_StopSpeechWellDone(FALSE);
    FreeSample(&gSpeechWellDone);
    gSpeechWellDoneInited = FALSE;
}

BOOL Sound_InitSpeechUnacceptable(void) {
    if (gSpeechUnacceptableInited) {
        gLastError = SOUND_OK;
        return TRUE;
    }

    gLastError = SOUND_OK;

    if (!LoadSample(SPEECH_UNACCEPTABLE_FILE, &gSpeechUnacceptable)) {
        return FALSE;
    }

    if (!EnsureSpeechVoice()) {
        FreeSample(&gSpeechUnacceptable);
        return FALSE;
    }

    gSpeechUnacceptableInited = TRUE;
    return TRUE;
}

void Sound_PlaySpeechUnacceptable(void) {
    if (!gSpeechUnacceptableInited) {
        if (!Sound_InitSpeechUnacceptable()) {
            return;
        }
    }

    if (!EnsureSpeechVoice()) {
        return;
    }

    ReapVoice(&gSpeechVoice);

    if (gSpeechVoice.playing) {
        StopVoice(&gSpeechVoice);
    }

    StartVoiceSample(&gSpeechVoice, &gSpeechUnacceptable, SOUND_22KHZ_PERIOD, 64, 1);
}

void Sound_StopSpeechUnacceptable(BOOL fadeOut) {
    (void)fadeOut;

    if (!gSpeechUnacceptableInited) {
        return;
    }

    ReapVoice(&gSpeechVoice);

    if (gSpeechVoice.playing) {
        StopVoice(&gSpeechVoice);
    }
}

void Sound_ShutdownSpeechUnacceptable(void) {
    if (!gSpeechUnacceptableInited) {
        return;
    }

    Sound_StopSpeechUnacceptable(FALSE);
    FreeSample(&gSpeechUnacceptable);
    gSpeechUnacceptableInited = FALSE;
}

SoundError Sound_GetLastError(void) {
    return gLastError;
}


/* ADCMD_PERVOL uses a separate request: the main CH2 CMD_WRITE remains
 * outstanding for the duration of the sample and must not be modified. */
static void SetWindVolume(UBYTE volume) {
    if (!gWindVolumeIO || !gTitleVoice.io || !gWindPlaying ||
        volume == gWindLastVolume) return;
    gWindVolumeIO->ioa_Request.io_Command = ADCMD_PERVOL;
    gWindVolumeIO->ioa_Request.io_Flags = 0;
    gWindVolumeIO->ioa_AllocKey = gTitleVoice.io->ioa_AllocKey;
    gWindVolumeIO->ioa_Period = SOUND_16KHZ_PERIOD;
    gWindVolumeIO->ioa_Volume = volume;
    DoIO((struct IORequest *)gWindVolumeIO);
    gWindLastVolume = volume;
}

BOOL Sound_IsWindAmbientEnabled(void) {
    return gBirdAmbientInited && gWind.data && gWind.length == 64000UL && gWindSpeed != 0;
}

void Sound_SetWindSpeed(UWORD mph) {
    if (mph > 30 || (mph % 10) != 0) mph = 0;
    gWindSpeed = mph;
    gWindCyclesCompleted = 0;
    gWindCyclesUntilBird = 1;
    gWindLastVolume = 255;
    if (mph == 0 && gWindPlaying) {
        StopVoice(&gTitleVoice);
        gWindPlaying = FALSE;
    }
}

void Sound_UpdateWindAmbient(void) {
    struct DateStamp now;
    ULONG elapsed;
    UBYTE peak, volume;
    if (!gBirdAmbientInited || !gWind.data || !gWindSpeed || gSoundPaused ||
        !gSoundInited) return;
    if (!gTitleVoice.io && !InitVoice(&gTitleVoice)) return;
    if (!gWindVolumeIO) {
        gWindVolumeIO = (struct IOAudio *)CreateIORequest(gTitleVoice.port, sizeof(struct IOAudio));
        if (!gWindVolumeIO) return;
    }
    gWindVolumeIO->ioa_Request.io_Device = gTitleVoice.io->ioa_Request.io_Device;
    gWindVolumeIO->ioa_Request.io_Unit = gTitleVoice.io->ioa_Request.io_Unit;
    ReapVoice(&gTitleVoice);
    if (gBirdAmbientPlaying) {
        if (!gTitleVoice.playing) gBirdAmbientPlaying = FALSE;
        else return;
    }
    if (gWindPlaying && !gTitleVoice.playing) {
        gWindPlaying = FALSE;
        ++gWindCyclesCompleted;
        if (gWindCyclesCompleted >= gWindCyclesUntilBird &&
            gBirdAmbientAvailable && gBirdCall.data) {
            struct DateStamp stamp;
            DateStamp(&stamp);
            gWindCyclesCompleted = 0;
            gWindCyclesUntilBird = (UBYTE)(1 + ((ULONG)stamp.ds_Tick +
                (ULONG)stamp.ds_Minute * 37UL + (ULONG)stamp.ds_Days * 13UL) % 2UL);
            Sound_PlayBirdAmbient();
            return;
        }
    }
    if (!gWindPlaying) {
        if (gTitleVoice.playing) return;
        StartVoiceSample(&gTitleVoice, &gWind, SOUND_16KHZ_PERIOD, 0, 1);
        gWindPlaying = gTitleVoice.playing;
        gWindLastVolume = 0;
        DateStamp(&gWindStartStamp);
        return;
    }
    DateStamp(&now);
    elapsed = (ULONG)((now.ds_Days - gWindStartStamp.ds_Days) * 86400L * 50L +
                       (now.ds_Minute - gWindStartStamp.ds_Minute) * 3000L +
                       (now.ds_Tick - gWindStartStamp.ds_Tick));
    /* Wind ambience peak volume by speed: 0/10/20/30 MPH. */
    peak = (gWindSpeed >= 30U) ? 48U :
           (gWindSpeed >= 20U) ? 30U :
           (gWindSpeed >= 10U) ? 12U : 0U;
    if (elapsed < 50UL) volume = (UBYTE)(peak * elapsed / 50UL);
    else if (elapsed < 100UL) volume = peak;
    else if (elapsed < WIND_SAMPLE_TICKS)
        volume = (UBYTE)(peak * (WIND_SAMPLE_TICKS - elapsed) / 100UL);
    else volume = 0;
    SetWindVolume(volume);
}

BOOL Sound_InitBirdAmbient(void) {
    if (gBirdAmbientInited) {
        gLastError = SOUND_OK;
        return TRUE;
    }

    gBirdAmbientAvailable = FALSE;
    gBirdAmbientPlaying = FALSE;
    gLastError = SOUND_OK;

    /* Bird_Call is an in-range ambient cue.  Load the sample before entering
     * the firing range so the random ambient loop never performs floppy I/O
     * during active gameplay.
     */
    /* Both standard ambient cues are optional and preloaded before the range.
     * Wind is available on 512 KB Chip RAM systems as well. */
    gBirdAmbientAvailable = LoadSample(BIRD_CALL_FILE, &gBirdCall);
    LoadSample(WIND_FILE, &gWind);
    gBirdAmbientInited = TRUE;
    gLastError = SOUND_OK;
    return TRUE;
}

void Sound_PlayBirdAmbient(void) {
    if (!gSoundInited) {
        return;
    }

    if (!gBirdAmbientInited) {
        if (!Sound_InitBirdAmbient()) {
            return;
        }
    }

    if (!gBirdAmbientAvailable || !gBirdCall.data || gBirdCall.length == 0) {
        return;
    }

    if (!gTitleVoice.io) {
        if (!InitVoice(&gTitleVoice)) {
            return;
        }
    }

    ReapVoice(&gTitleVoice);
    if (!gTitleVoice.playing) {
        gBirdAmbientPlaying = FALSE;
    }

    if (gTitleVoice.playing) {
        StopVoice(&gTitleVoice);
    }
    gWindPlaying = FALSE;

    StartVoiceSample(&gTitleVoice, &gBirdCall, SOUND_22KHZ_PERIOD, 48, 1);
    gBirdAmbientPlaying = gTitleVoice.playing;
}

void Sound_StopBirdAmbient(BOOL fadeOut) {
    (void)fadeOut;

    if (!gBirdAmbientInited) {
        return;
    }

    if (gTitleVoice.io) {
        ReapVoice(&gTitleVoice);

        if (!gTitleVoice.playing) {
            gBirdAmbientPlaying = FALSE;
        }

        if ((gBirdAmbientPlaying || gWindPlaying) && gTitleVoice.playing) {
            StopVoice(&gTitleVoice);
        }
    }

    gBirdAmbientPlaying = FALSE;
    gWindPlaying = FALSE;
    gLastError = SOUND_OK;
}

void Sound_ShutdownBirdAmbient(void) {
    if (!gBirdAmbientInited) {
        return;
    }

    Sound_StopBirdAmbient(FALSE);
    FreeSample(&gBirdCall);
    FreeSample(&gWind);
    if (gWindVolumeIO) {
        DeleteIORequest((struct IORequest *)gWindVolumeIO);
        gWindVolumeIO = NULL;
    }
    gWindPlaying = FALSE;
    gWindCyclesCompleted = 0;
    gWindSpeed = 0;
    gBirdAmbientAvailable = FALSE;
    gBirdAmbientInited = FALSE;

    /* Release CH2 after leaving the range so title music can allocate and play
     * normally on the next title screen.
     */
    if (gTitleVoice.io) {
        CloseVoice(&gTitleVoice);
    }

    gLastError = SOUND_OK;
}

BOOL Sound_IsBirdAmbientPlaying(void) {
    if (!gBirdAmbientInited || !gBirdAmbientAvailable || !gTitleVoice.io) {
        return FALSE;
    }

    ReapVoice(&gTitleVoice);
    if (!gTitleVoice.playing) {
        gBirdAmbientPlaying = FALSE;
    }

    return gBirdAmbientPlaying;
}

BOOL Sound_InitReloadSfx(void) {
    if (gReloadSfxInited) {
        gLastError = SOUND_OK;
        return TRUE;
    }

    gReloadSfxAvailable = FALSE;
    gLastError = SOUND_OK;

    if (!LoadSample(RELOAD_MAG_OUT_FILE, &gReloadMagOut)) {
        gReloadSfxInited = TRUE;
        gLastError = SOUND_OK;
        return TRUE;
    }

    if (!LoadSample(RELOAD_MAG_IN_FILE, &gReloadMagIn)) {
        FreeSample(&gReloadMagOut);
        gReloadSfxInited = TRUE;
        gLastError = SOUND_OK;
        return TRUE;
    }

    gReloadSfxAvailable = TRUE;
    gReloadSfxInited = TRUE;
    gLastError = SOUND_OK;
    return TRUE;
}

static void PlayReloadSfx(const Sample *sample) {
    if (!gSoundInited || !gReloadSfxInited || !gReloadSfxAvailable || !sample || !sample->data ||
        sample->length == 0) {
        return;
    }

    if (!gShotVoice.io) {
        return;
    }

    ReapVoice(&gShotVoice);
    if (gShotVoice.playing) {
        StopVoice(&gShotVoice);
    }

    StartVoiceSample(&gShotVoice, sample, SOUND_22KHZ_PERIOD, 64, 1);
}

void Sound_PlayReloadMagOut(void) {
    PlayReloadSfx(&gReloadMagOut);
}

void Sound_PlayReloadMagIn(void) {
    PlayReloadSfx(&gReloadMagIn);
}

void Sound_ShutdownReloadSfx(void) {
    FreeSample(&gReloadMagOut);
    FreeSample(&gReloadMagIn);
    gReloadSfxAvailable = FALSE;
    gReloadSfxInited = FALSE;
}

BOOL Sound_Init(void) {
    if (gSoundInited) {
        return TRUE;
    }

    ResetState();

    /* Open audio.device if it is not already open */
    if (!gAudioDeviceOpened) {
        if (OpenDevice((STRPTR) "audio.device", 0, (struct IORequest *)&gAudioIO, 0) != 0) {
            gLastError = SOUND_ERR_DEVICE;
            return FALSE;
        }
        gAudioDeviceOpened = TRUE;
    }

    /* Initialize common samples */
    if (!LoadSample(SHOT_FILE, &gShot) || !LoadSample(TARGET_HIT_FILE, &gHit)) {
        return FALSE;
    }

    /* Generate the timeout cue in memory; no audio asset or disk access. */
    if (!gTimeoutBeep.data) {
        ULONG i;
        gTimeoutBeep.data = (BYTE *)AllocMem(TIMEOUT_BEEP_LENGTH, MEMF_CHIP);
        if (gTimeoutBeep.data) {
            gTimeoutBeep.length = TIMEOUT_BEEP_LENGTH;
            for (i = 0; i < TIMEOUT_BEEP_LENGTH; ++i) {
                gTimeoutBeep.data[i] = (i & 2) ? -100 : 100;
            }
        }
    }

    if (!InitVoice(&gShotVoice) || !InitVoice(&gHitVoice)) {
        return FALSE;
    }

    /* Initialize narrator */
    if (!gSpeechVoiceInited) {
        if (!InitVoice(&gSpeechVoice)) {
            gLastError = SOUND_ERR_SPEECH;
            /* Do not return FALSE here - the remaining audio can still work */
        } else {
            gSpeechVoiceInited = TRUE;
        }
    }

    gSoundInited = TRUE;
    gLastError = SOUND_OK;
    return TRUE;
}

void Sound_Shutdown(void) {
    StopVoice(&gShotVoice);
    StopVoice(&gHitVoice);
    StopVoice(&gDrumsVoice);
    StopVoice(&gSpeechVoice);
    StopVoice(&gTitleVoice);

    CloseVoice(&gShotVoice);
    CloseVoice(&gHitVoice);

    if (gDrumsVoiceInited) {
        CloseVoice(&gDrumsVoice);
        gDrumsVoiceInited = FALSE;
    }

    FreeSample(&gShot);
    FreeSample(&gHit);
    FreeSample(&gTimeoutBeep);
    Sound_ShutdownReloadSfx();
    Sound_ShutdownBirdAmbient();

    /* We leave the audio.device open during a normal shutdown */
    ResetState();
    gLastError = SOUND_OK;
}

/* No disk access, blocking delay or additional Paula channels are required.
 * The queue contains metadata only; the samples are already preloaded. */
static void UpdateShotAudio(const struct DateStamp *now) {
    UWORD i;
    ShotAudioEvent *nextHit = NULL;

    if (!gShotAudioCount) {
        return;
    }

    /* Play due metallic hit SFX on CH1 independently of the narrator.
     * If two delayed hits become due together, let the first sample finish.
     * A timeout tone remains lower priority than a hit. */
    if (gPendingHitCount && (!gHitVoice.playing || gTimeoutBeepPlaying)) {
        for (i = 0; i < gShotAudioCount; ++i) {
            ShotAudioEvent *event = &gShotAudioQueue[i];
            if (event->hitSoundPending && CompareDateStamp(now, &event->due) >= 0 &&
                (!nextHit || CompareDateStamp(&event->due, &nextHit->due) < 0)) {
                nextHit = event;
            }
        }
        if (nextHit) {
            if (gTimeoutBeepPlaying) {
                StopVoice(&gHitVoice);
                gTimeoutBeepPlaying = FALSE;
            }
            StartVoiceSample(&gHitVoice, &gHit, SOUND_11KHZ_PERIOD,
                             nextHit->volume, HIT_CYCLES);
            nextHit->hitSoundPending = FALSE;
            --gPendingHitCount;
        }
    }

    if (gSpeechVoiceInited) {
        ReapVoice(&gSpeechVoice);
        if (!gSpeechVoice.playing) {
            gSpeechReloadPlaying = FALSE;
        }
    }

    /* Wait for the preceding speech I/O to finish, rather than estimating
     * its duration. Keep the shot order even when a nearer shot is due
     * before an earlier, more distant one. */
    while (gShotAudioCount) {
        ShotAudioEvent *event = &gShotAudioQueue[0];
        Sample *sample = event->hit ? &gSpeechHit : &gSpeechMiss;
        BOOL available = gSpeechVoiceInited &&
            (event->hit ? gSpeechHitAvailable : gSpeechMissAvailable) &&
            sample->data && sample->length;

        if (event->hitSoundPending || CompareDateStamp(now, &event->due) < 0) {
            return;
        }
        if (available && gSpeechVoice.playing) {
            return;
        }

        --gShotAudioCount;
        if (gShotAudioCount) {
            memmove(&gShotAudioQueue[0], &gShotAudioQueue[1],
                    gShotAudioCount * sizeof(gShotAudioQueue[0]));
        }

        if (available) {
            StartVoiceSample(&gSpeechVoice, sample, SOUND_22KHZ_PERIOD, 64, 1);
            return;
        }
    }
}

static void QueueShotAudio(BOOL hit, UWORD delayTicks, UBYTE volume) {
    ShotAudioEvent *event;
    struct DateStamp now;

    if (!gSoundInited || gSoundPaused || gShotAudioCount >= SHOT_AUDIO_QUEUE_SIZE) {
        return;
    }

    DateStamp(&now);
    event = &gShotAudioQueue[gShotAudioCount++];
    event->due = now;
    AddTicksToDateStamp(&event->due, delayTicks);
    event->volume = volume;
    event->hit = hit;
    event->hitSoundPending = hit;
    if (hit) {
        ++gPendingHitCount;
    }

    if (!delayTicks) {
        ReapVoice(&gHitVoice);
        UpdateShotAudio(&now);
    }
}

void Sound_Update(void) {
    struct DateStamp now;

    if (gSpeechLoopInited && gSpeechLoopAvailable && gDrumsVoiceInited) {
        ReapVoice(&gDrumsVoice);

        if (!gSoundPaused && gSpeechLoopEnabled && !gDrumsVoice.playing) {
            StartVoiceSample(&gDrumsVoice, &gSpeechLoop, SOUND_11KHZ_PERIOD, 48,
                             LOOP_FOREVER_CYCLES);
        }
    }

    if (gBirdAmbientInited && gBirdAmbientAvailable && gTitleVoice.io) {
        ReapVoice(&gTitleVoice);
        if (!gTitleVoice.playing) {
            gBirdAmbientPlaying = FALSE;
        }
    }

    if (gSoundPaused) {
        return;
    }

    if (!gSoundInited) {
        return;
    }

    ReapVoice(&gShotVoice);
    ReapVoice(&gHitVoice);

    if (gTimeoutBeepPlaying) {
        LONG elapsed;
        DateStamp(&now);
        elapsed = (LONG)(now.ds_Days - gTimeoutBeepStamp.ds_Days) * 4320000L +
                  (LONG)(now.ds_Minute - gTimeoutBeepStamp.ds_Minute) * 3000L +
                  (LONG)(now.ds_Tick - gTimeoutBeepStamp.ds_Tick);
        if (elapsed >= 3UL * TIMEOUT_BEEP_TICKS) {
            StopVoice(&gHitVoice);
            gTimeoutBeepPlaying = FALSE;
        } else if (elapsed / TIMEOUT_BEEP_TICKS != gTimeoutBeepStage) {
            gTimeoutBeepStage = (UBYTE)(elapsed / TIMEOUT_BEEP_TICKS);
            StopVoice(&gHitVoice);
            StartVoiceSample(&gHitVoice, &gTimeoutBeep,
                             gTimeoutBeepPeriods[gTimeoutBeepStage],
                             TIMEOUT_BEEP_VOLUME, LOOP_FOREVER_CYCLES);
        }
    }

    if (gShotAudioCount) {
        DateStamp(&now);
        UpdateShotAudio(&now);
    }
}

void Sound_SetPaused(BOOL paused) {
    struct DateStamp now;
    struct DateStamp delta;

    if (!gSoundInited || paused == gSoundPaused) {
        return;
    }

    if (paused) {
        DateStamp(&gPauseStamp);
        if (gTimeoutBeepPlaying) StopVoice(&gHitVoice);
        if (gWindPlaying) {
            StopVoice(&gTitleVoice);
            gWindPlaying = FALSE;
        }
        gSoundPaused = TRUE;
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

    {
        UWORD i;
        for (i = 0; i < gShotAudioCount; ++i) {
            AddDateStampDelta(&gShotAudioQueue[i].due, &delta);
        }
    }
    if (gTimeoutBeepPlaying) {
        AddDateStampDelta(&gTimeoutBeepStamp, &delta);
    }

    gSoundPaused = FALSE;
    if (gTimeoutBeepPlaying) {
        StartVoiceSample(&gHitVoice, &gTimeoutBeep,
                         gTimeoutBeepPeriods[gTimeoutBeepStage],
                         TIMEOUT_BEEP_VOLUME, LOOP_FOREVER_CYCLES);
    }
}

static void Sound_PlayShotAtVolume(UBYTE volume) {
    if (!gSoundInited || !gShotVoice.io || !gShot.data || gShot.length == 0) {
        return;
    }

    ReapVoice(&gShotVoice);
    if (gShotVoice.playing) {
        return;
    }

    StartVoiceSample(&gShotVoice, &gShot, SOUND_11KHZ_PERIOD, volume, SHOT_CYCLES);
}

void Sound_PlayShot(void) {
    Sound_PlayShotAtVolume(SHOT_VOLUME);
}

void Sound_PlayReplayShot(void) {
    Sound_PlayShotAtVolume(REPLAY_SHOT_VOLUME);
}

void Sound_PlayTargetTimeout(void) {
    if (!gSoundInited || gSoundPaused || !gHitVoice.io ||
        !gTimeoutBeep.data || gPendingHitCount) {
        return; /* A target hit takes priority over the timeout cue. */
    }
    ReapVoice(&gHitVoice);
    if (gHitVoice.playing) {
        return; /* Do not interrupt a target-hit sound. */
    }
    DateStamp(&gTimeoutBeepStamp);
    gTimeoutBeepStage = 0;
    gTimeoutBeepPlaying = TRUE;
    StartVoiceSample(&gHitVoice, &gTimeoutBeep, gTimeoutBeepPeriods[0],
                     TIMEOUT_BEEP_VOLUME, LOOP_FOREVER_CYCLES);
}

void Sound_PlayHit(UWORD delayTicks, UBYTE volume) {
    if (volume > HIT_VOLUME) {
        volume = HIT_VOLUME;
    }

    if (!gSoundInited || gSoundPaused || !gHitVoice.io ||
        !gHit.data || gHit.length == 0) {
        return;
    }

    if (gTimeoutBeepPlaying) {
        StopVoice(&gHitVoice);
        gTimeoutBeepPlaying = FALSE;
    }

    QueueShotAudio(TRUE, delayTicks, volume);
}

void Sound_PlaySpeechMiss(UWORD delayTicks) {
    if (!gSpeechMissAvailable || !gSpeechVoiceInited) {
        return;
    }

    /* Only the narrator: misses never play the metallic hit SFX. */
    QueueShotAudio(FALSE, delayTicks, 0);
}

void Sound_FullShutdown(void) {
    /*
     * Release every optional/persistent sample before the final generic
     * sound shutdown.  Several of these samples deliberately survive a
     * normal Sound_Shutdown() because they are reused between screens or
     * gameplay sessions.  They must not survive application exit.
     */
    Sound_ShutdownTitleMusic();
    Sound_ShutdownSpeechLoop();
    Sound_ShutdownHiScoreFanfare();
    Sound_ShutdownNarratorPrepareToFire();
    Sound_ShutdownSpeechHit();
    Sound_ShutdownSpeechMiss();
    Sound_ShutdownSpeechReload();
    Sound_ShutdownSpeechExcellent();
    Sound_ShutdownSpeechSuperb();
    Sound_ShutdownSpeechWellDone();
    Sound_ShutdownSpeechUnacceptable();

    /* Stop and close regular voices and release basic gameplay samples. */
    Sound_Shutdown();

    /* Narrator cleanup */
    if (gSpeechVoiceInited) {
        StopVoice(&gSpeechVoice);
        CloseVoice(&gSpeechVoice);
        gSpeechVoiceInited = FALSE;
    }

    /* Fully close audio.device */
    if (gAudioDeviceOpened) {
        CloseDevice((struct IORequest *)&gAudioIO);
        gAudioDeviceOpened = FALSE;
    }

    /* Forced reset of data structures */
    memset(&gSpeechVoice, 0, sizeof(gSpeechVoice));
    memset(&gAudioIO, 0, sizeof(gAudioIO));

    ResetState();

    /* Give the system a moment to reclaim audio channels */
    Delay(5); // ~0.1 seconds
}