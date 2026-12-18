/**
 * @file
 * @ingroup campaign
 * @brief Scramble, landing and funeral scenes, and the animation demo.
 *
 * Address range 407710-40975f. The initialized scene tables precede their
 * diagnostic and subtitle literals, which end before the following AI state.
 */
#ifndef SDL_PORT
#include <signal.h>
#include <dos.h>
#endif
#include <sys/types.h>
#include "wc1.h"
#include <memory.h>

/* The scene callers pass their series byte as a word. */
unsigned int init_3Space_objects(short scene);

static signed char cScrambleLeftWalkerFrame = 7; /* 0x00465768 */
static signed char cScrambleRightWalkerFrame = 10; /* 0x0046576c */
/* 0x00465770 */
static signed char acScrambleWalkerOverlayFrames[8] = {
    3, 4, 5, 3, 4, 6, 6, 3
};
static short nScrambleLeftWalkerX = 70; /* 0x00465778 */
static short nScrambleRightWalkerX = 170; /* 0x0046577c */
static short nScrambleBackgroundX = 0; /* 0x00465780 */
/* 0x00465788 */
static unsigned short ausScrambleActorAnimationA[8] = {
    0, 1, 2, 3, 4, 5, 0x80, 0
};
/* 0x00465798 */
static unsigned short ausScrambleActorAnimationB[11] = {
    0, 0, 1, 2, 2, 2, 2, 2, 1, 1, 0x80
};
/* 0x004657b0 */
static ScrambleAnimationActor aScrambleAnimationActors[5] = {
    { 0, 0, 0, 0,  2,  0, 0,
      ausScrambleActorAnimationA, 0, 0, 0, 0 },
    { 0, 0, 0, 0, 10,  0, 0,
      ausScrambleActorAnimationB, 0, 0, 0, 0 },
    { 0, 0, 0, 0, 13,  0, 0,
      ausScrambleActorAnimationB, 0, 0, 0, 0 },
    { 0, 0, 0, 0,  0, -1, 0, 0, 0, 0, 0, 0 },
    { 0, 0, 0, 0,  1, -1, 0, 0, 0, 0, 0, 0 }
};
/* 0x00465828 */
static ScrambleShipDetail aaScrambleShipDetails[4][32] = {
    {
        {  2,   23,   5 }, {  3, -112,  16 },
        {  6,  -94, -23 }, {  6,  -26,   5 },
        {  7,  -58, -11 }, {  7,  -98,   5 },
        {  7,  -14,  13 }, {  7,   60,   6 },
        {  7,  149,  24 }, {  9, -112, -24 },
        {  9,  -99,  -9 }, {  9, -116,  18 },
        {  9,  -81,  15 }, {  9,  -41,   9 },
        {  9,  -54,   1 }, {  9,  -12, -14 },
        {  9,   45,  18 }, {  9,   75,  11 },
        {  9,  130,  14 }, {  9,  166,  24 },
        {  0,  -68, -35 }, {  0,  -19,  -9 },
        {  0,   68,  13 }, {  8,  -76, -18 },
        {  8,  -33,  -1 }, {  8,   97,  31 },
        { 10,  -86,  10 }, { 10, -117,  47 },
        { 10,    9,   0 }, {  1, -111,  52 },
        {  1,  -50,  15 }, {  1,   75,   5 }
    },
    {
        {  3,  -88,  20 }, {  6,  -57,  29 },
        {  7, -139,  63 }, {  7,  -72,   5 },
        {  7,  -14,  28 }, {  9,  -91, -34 },
        {  9, -113, -14 }, {  9, -132,  33 },
        {  9,  -95,  34 }, {  9,  -60,  12 },
        {  9, -155,  52 }, {  9,  -66,  51 },
        {  9,  -56,  44 }, {  9,   44,  35 },
        {  9,   57,  25 }, {  9,   59,  -1 },
        {  9,  123,  41 }, {  9,  148,  30 },
        {  0, -135,  -2 }, {  0, -100,  59 },
        {  8,  -40,  11 }, { 10, -157, -19 },
        { 10,  -77,  35 }, {  6,  248,  17 },
        {  7,  300,  41 }, {  9,  172,  27 },
        {  9,  194,  12 }, {  9,  291,  17 },
        {  9,  290,  35 }, {  0,  233,  20 },
        {  8,  206,  17 }, { 10,  187,  42 }
    },
    {
        {  3,  -97,  -6 }, {  3,   89,   9 },
        {  6,  151,  -4 }, {  7,  -91, -39 },
        {  7,  -78, -16 }, {  7,  -56,  41 },
        {  7,  124,   1 }, {  7, -118,   0 },
        {  9, -107, -37 }, {  9, -127,  38 },
        {  9, -102,  21 }, {  9,  -67,  35 },
        {  9,  -54, -14 }, {  9,   12,  34 },
        {  9,   35,  39 }, {  9,   31,  21 },
        {  9,  130,  35 }, {  9,  185,  10 },
        {  0,  -42,  -3 }, {  0,   75,  35 },
        {  0,  177,  42 }, {  8, -126, -39 },
        { 10,  -16,  37 }, { 10,  148,   5 },
        {  1,   -3,  45 }, {  6,  160,  38 },
        {  7,  154,  16 }, {  9,  188,   3 },
        {  9,  150,  37 }, {  9,  214,  31 },
        {  9,  302,  16 }, {  8,  200,  15 }
    },
    {
        {  6,  103,  18 }, {  7, -114,   4 },
        {  7, -142,  39 }, {  7,   48,  23 },
        {  7,   88,  44 }, {  9,  -67, -30 },
        {  9, -134, -24 }, {  9,  -82,  -1 },
        {  9,  -45,  19 }, {  9, -153,  46 },
        {  9,   -8,  48 }, {  9,   11,  24 },
        {  9,   64,  27 }, {  9,  141,  38 },
        {  9,  154,  12 }, {  0, -105, -20 },
        {  0,   18,  14 }, {  0,  134,  20 },
        {  8, -153, -11 }, { 10,  -76,  64 },
        { 10,   33,  18 }, {  1,  -85, -28 },
        {  1, -154,  14 }, {  1,  148,  21 },
        {  3,  198,  23 }, {  6,  260,  14 },
        {  7,  238,  19 }, {  9,  165,  14 },
        {  9,  221,  22 }, {  0,  246,  16 },
        {  8,  221,  33 }, {  1,  282,  22 }
    }
};
/* 0x00465aa8 */
static int anLandingDamageDetailCounts[4] = {
    0, 8, 16, 24
};
/* 0x00465ab8 */
static const char *apszLandingDamageComments[4] = {
    NC_("font0", "You got away pretty clean, sir!"),
    NC_("font0", "Looks like it got a little hot out there, sir!"),
    NC_("font0", "You sure got yourself shot up, sir!"),
    NC_("font0", "Glad to see you made it back alive, sir.")
};
/* 0x00465ac8 */
static signed char acLandingCanopyFramesHeavy[24] = {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 10,
    10, 10, 8, 7, 6, 5, 4, 3, 2, 1, 0, 0x40
};
/* 0x00465ae0 */
static signed char acLandingCanopyFramesLight[24] = {
    0, 1, 2, 3, 11, 12, 13, 14, 14, 14, 14, 14,
    14, 14, 13, 12, 11, 3, 2, 1, 0, 0x40, 0, 0
};
/* 0x00465af8 */
static signed char acLandingCanopyFramesModerate[16] = {
    0, 15, 16, 17, 18, 19, 19, 18,
    17, 16, 15, 0, 0x40, 0, 0, 0
};
/* 0x00465b08 */
static const signed char *apLandingCanopyFrames[4] = {
    acLandingCanopyFramesLight,
    acLandingCanopyFramesModerate,
    acLandingCanopyFramesHeavy,
    acLandingCanopyFramesHeavy
};
/* 0x00465b18 */
static ShortPoint aFuneralParticleOrigins[7] = {
    { 234, 83 }, { 248, 85 }, { 260, 80 }, { 273, 78 },
    { 286, 75 }, { 299, 76 }, { 310, 74 }
};
/* 0x00465b38 */
static short asFuneralSceneBySeries[13] = {
    0, 1, 1, 1, 1, 1, 2, 3, 2, 3, 3, 2, 3
};
static int bFuneralShowTheEnd = 0; /* 0x00465b54 */

short nSceneScrambleShipDetailCountValue; /* 0x005a86cc */
signed char acScrambleShipDetailSlots[24]; /* 0x005a86d0 */
signed char cCutsceneScrambleWalkTime; /* 0x005a86e8 */
struct Shape *pCurrentConversationSpecialShape; /* 0x005a86ec */
ShortPoint aFuneralParticlesArray[7]; /* 0x005a86f0 */
struct Shape *pSceneScrambleBgShapePtr; /* 0x005a870c */
short nFuneralParticleDistance; /* 0x005a8710 */
short nScrambleBackdropPositionY; /* 0x005a8712 */
short nScrambleBackgroundRightCoordX; /* 0x005a8714 */
ShortPoint stCutsceneFuneralForeground; /* 0x005a8718 */
short nSceneFuneralMainScale; /* 0x005a871c */
short nFuneralRifleFrame; /* 0x005a871e */
short nCutsceneFuneralBaseX; /* 0x005a8720 */
short nCutsceneFuneralBasePosY; /* 0x005a8722 */
/* The player's ship on the flight deck (DOS g_deckShipX/g_deckShipY). */
ShortPoint stScramblePlayerShipPos; /* 0x005a8724 */
short nFuneralParticleScale; /* 0x005a8728 */
struct Shape *pCurrentScrambleHangarShape; /* 0x005a872c */
struct Shape *pScrambleCockpitShapePtr; /* 0x005a8730 */
short nSceneScrambleWalkerPositionY; /* 0x005a8734 */

/* Function start: 0x407710 */
short __stdcall GetShapeFrameExtent(short x, short y,
                                    struct Shape *shape, short frame,
                                    short extent)
{
    short bounds[4];

    GetShapeFrameBounds(bounds, x, y, shape, frame);
    return bounds[extent];
}

/* Function start: 0x407750 */
unsigned int AnimateScrambleWalk(short ticks)
{
    signed char elapsed;

    nFrameSkipCounter = 1;
    for (elapsed = 0; elapsed < ticks; elapsed++) {
        PumpWindowMessages();
        nFrameSkipCounter--;
        if (nFrameSkipCounter < 1) {
            nFrameSkipCounter = nFrameSkip;
            DrawSpriteDefault(&stSceneBuffer,
                              nScrambleBackgroundX, 0,
                              pCurrentScrambleHangarShape, 0);
            DrawSpriteDefault(&stSceneBuffer,
                              (nScrambleBackgroundX +
                                      320),
                              0, pCurrentScrambleHangarShape, 1);
            DrawSpriteDefault(&stSceneBuffer,
                              (nScrambleBackgroundX +
                                      640),
                              0, pCurrentScrambleHangarShape, 0);
            DrawSpriteDefault(&stSceneBuffer,
                              (nScrambleBackgroundX +
                                      960),
                              0, pCurrentScrambleHangarShape, 1);

            nSceneScrambleWalkerPositionY =
                127 - GetShapeFrameExtent(
                    0, 0, pCurrentScrambleHangarShape,
                    cScrambleLeftWalkerFrame, 3);
            DrawSpriteDefault(&stSceneBuffer,
                              nScrambleLeftWalkerX,
                              nSceneScrambleWalkerPositionY,
                              pCurrentScrambleHangarShape,
                              cScrambleLeftWalkerFrame);
            DrawSpriteDefault(
                &stSceneBuffer, nScrambleLeftWalkerX,
                nSceneScrambleWalkerPositionY,
                pCurrentScrambleHangarShape,
                acScrambleWalkerOverlayFrames[
                    cScrambleWalkerPair * 2]);

            nSceneScrambleWalkerPositionY =
                137 - GetShapeFrameExtent(
                    0, 0, pCurrentScrambleHangarShape,
                    cScrambleRightWalkerFrame, 3);
            DrawSpriteDefault(&stSceneBuffer,
                              nScrambleRightWalkerX,
                              nSceneScrambleWalkerPositionY,
                              pCurrentScrambleHangarShape,
                              cScrambleRightWalkerFrame);
            DrawSpriteDefault(
                &stSceneBuffer, nScrambleRightWalkerX,
                nSceneScrambleWalkerPositionY,
                pCurrentScrambleHangarShape,
                acScrambleWalkerOverlayFrames[
                    cScrambleWalkerPair * 2 + 1]);
            RefreshMemoryStatusOverlay();
            DIBslam();
            DIBslamReal();

            cScrambleLeftWalkerFrame++;
            if (cScrambleLeftWalkerFrame > 19)
                cScrambleLeftWalkerFrame = 7;
            cScrambleRightWalkerFrame++;
            if (cScrambleRightWalkerFrame > 19)
                cScrambleRightWalkerFrame = 7;
        }
        nScrambleBackgroundX =
            nScrambleBackgroundX - 12;
        nScrambleRightWalkerX =
            nScrambleRightWalkerX + 3;
        nScrambleLeftWalkerX =
            nScrambleLeftWalkerX + 2;
        if (bEscapePressedFlag == 1)
            break;
    }
    return 0;
}

/* Function start: 0x4079C0 */
unsigned int PlayScrambleHangarScene(void)
{
    int soundHandle; /* Unset in the original; ignored by the Win32 callee. */

#ifdef SDL_PORT
    soundHandle = 0;
#endif
    if (nMemoryConfig == 1)
#ifdef SDL_PORT
        /* The function takes none; WebAssembly traps the argument. */
        SceneLeaveHook();
#else
        SceneLeaveHook(0x1b);
#endif
    else
        PreloadMusicTrackHook(MUSIC_SCRAMBLE);
    spacetrack(MUSIC_SCRAMBLE, 1, -1);

    InitializeConversationViewport();
    cScrambleLeftWalkerFrame = 7;
    cScrambleRightWalkerFrame = 10;
    nScrambleLeftWalkerX = 70;
    nScrambleBackgroundX = 0;
    nScrambleRightWalkerX = 170;
    pCurrentScrambleHangarShape =
        FetchDiskPacketRetrying(DISK_FILE_SCRAMBLE_VGA, 0, 0);
    cScrambleWalkerPair =
        ((RandomWord() + 3) % 4);
    PlaySfxWaveFileByNumber(14, -1, 0);
    bEscapePressedFlag = 0;

    AnimateScrambleWalk(24);
    if (bEscapePressedFlag != 1) {
        cScrambleLeftWalkerFrame = 21;
        cScrambleRightWalkerFrame = 24;
        nScrambleLeftWalkerX = 90;
        nScrambleRightWalkerX = 200;
        nSceneScrambleWalkerPositionY = -14;
        nFrameSkipCounter = 1;
        for (cCutsceneScrambleWalkTime = 0;
             cCutsceneScrambleWalkTime < 24;
             cCutsceneScrambleWalkTime++) {
            PumpWindowMessages();
            nFrameSkipCounter--;
            if (nFrameSkipCounter < 1) {
                nFrameSkipCounter = nFrameSkip;
                DrawSpriteDefault(&stSceneBuffer,
                                  nScrambleBackgroundX, 0,
                                  pCurrentScrambleHangarShape, 2);
                DrawSpriteDefault(&stSceneBuffer,
                                  (nScrambleBackgroundX +
                                          320),
                                  0, pCurrentScrambleHangarShape, 2);
                DrawSpriteDefault(&stSceneBuffer,
                                  (nScrambleBackgroundX +
                                          640),
                                  0, pCurrentScrambleHangarShape, 2);
                DrawSpriteDefault(&stSceneBuffer,
                                  nScrambleLeftWalkerX,
                                  nSceneScrambleWalkerPositionY,
                                  pCurrentScrambleHangarShape,
                                  cScrambleLeftWalkerFrame);
                DrawSpriteDefault(&stSceneBuffer,
                                  nScrambleRightWalkerX,
                                  nSceneScrambleWalkerPositionY,
                                  pCurrentScrambleHangarShape,
                                  cScrambleRightWalkerFrame);
                RefreshMemoryStatusOverlay();
                DIBslam();
                DIBslamReal();

                cScrambleLeftWalkerFrame++;
                if (cScrambleLeftWalkerFrame > 26)
                    cScrambleLeftWalkerFrame = 21;
                cScrambleRightWalkerFrame++;
                if (cScrambleRightWalkerFrame > 26)
                    cScrambleRightWalkerFrame = 21;
            }
            nScrambleBackgroundX =
                (nScrambleBackgroundX - 12);
            nScrambleLeftWalkerX =
                (nScrambleLeftWalkerX + 2);
            nScrambleRightWalkerX =
                (nScrambleRightWalkerX + 3);
            if (bEscapePressedFlag == 1)
                break;
        }

        if (bEscapePressedFlag != 1) {
            cScrambleLeftWalkerFrame = 7;
            cScrambleRightWalkerFrame = 10;
            AnimateScrambleWalk(24);
        }
    }

    FlushSoundEffectsAndLog(soundHandle, 10);
    ReleasePacketHandle(pCurrentScrambleHangarShape);
    ResetScreenClipToFullHeight();
    return 0;
}

/* Function start: 0x407C90 */
unsigned int DrawScrambleActor(short actorIndex)
{
    signed char frame;
    short x;
    unsigned char control;
    signed char animationFrame;
    short y;

    frame = 0;
    if ((animationFrame = aScrambleAnimationActors[
             actorIndex].animationFrame) != -1) {
        if (aScrambleAnimationActors[
                actorIndex].animationState != 0xa000) {
            animationFrame++;
            do {
                frame = aScrambleAnimationActors[
                    actorIndex].animation[animationFrame];
                control = (unsigned char)frame & 0xc0;
                switch (control) {
                    case 0:
                        aScrambleAnimationActors[
                            actorIndex].animationFrame++;
                        break;
                    case 0x40:
                        aScrambleAnimationActors[
                            actorIndex].animationState = 0;
                        animationFrame--;
                        break;
                    case 0x80:
                        animationFrame = frame & 0x3f;
                        aScrambleAnimationActors[
                            actorIndex].animationFrame = animationFrame;
                        break;
                }
            } while (control != 0);
        } else
            frame = animationFrame;
    }

    frame += aScrambleAnimationActors[actorIndex].baseFrame;
    x = nScrambleBackgroundRightCoordX +
        (aScrambleAnimationActors[actorIndex].x +=
         aScrambleAnimationActors[actorIndex].deltaX);
    y = nScrambleBackdropPositionY +
        (aScrambleAnimationActors[actorIndex].y +=
         aScrambleAnimationActors[actorIndex].deltaY);
    DrawSpriteScaled(
        pScrambleView,
        x,
        y,
        aScrambleAnimationActors[actorIndex].shape,
        frame,
        aScrambleAnimationActors[actorIndex].angle,
        aScrambleAnimationActors[actorIndex].scale,
        aScrambleAnimationActors[actorIndex].flip);
    return 0;
}

/* Function start: 0x407D90 */
unsigned int ConfigureScrambleActor(short x, short y, short deltaX,
                                    short deltaY, struct Shape *shape,
                                    short scale, short angle,
                                    signed char flip, short actorIndex)
{
    aScrambleAnimationActors[actorIndex].x = x;
    aScrambleAnimationActors[actorIndex].y = y;
    aScrambleAnimationActors[actorIndex].deltaX = deltaX;
    aScrambleAnimationActors[actorIndex].deltaY = deltaY;
    aScrambleAnimationActors[actorIndex].shape = shape;
    if (aScrambleAnimationActors[actorIndex].animationFrame != -1)
        aScrambleAnimationActors[actorIndex].animationFrame = 0;
    aScrambleAnimationActors[actorIndex].scale = scale;
    aScrambleAnimationActors[actorIndex].angle = angle;
    aScrambleAnimationActors[actorIndex].flip = flip;
    return 0;
}

/* Function start: 0x407E10 */
unsigned int DrawScrambleFrame(void)
{
    short detailIndex;
    short detailSlot;
    const ScrambleShipDetail *detail;

    nFrameSkipCounter--;
    if (nFrameSkipCounter < 1) {
        nFrameSkipCounter = nFrameSkip;

        DrawSpriteDefault(&stSceneBuffer,
                          (nScrambleBackgroundRightCoordX - 1),
                          nScrambleBackdropPositionY,
                          pSceneScrambleBgShapePtr, 0);
        DrawSpriteDefault(&stSceneBuffer,
                          nScrambleBackgroundRightCoordX,
                          nScrambleBackdropPositionY,
                          pSceneScrambleBgShapePtr, 1);
        DrawScrambleActor(0);
        DrawScrambleActor(3);
        DrawScrambleActor(4);
        DrawScrambleActor(2);

        if (bScrambleCanopyClosed == 0
#ifdef SDL_PORT
            && stCampaignState.playerShipType != OBJECT_TYPE_DRALTHI
#endif
        ) {
            DrawSpriteDefault(&stSceneBuffer,
                              (stScramblePlayerShipPos.x + 40),
                              (stScramblePlayerShipPos.y - 40),
                              pScrambleCanopyShape,
                              nScrambleCanopyOffset);
        }

        switch (stCampaignState.playerShipType) {
        case OBJECT_TYPE_HORNET:
            DrawSpriteDefault(&stSceneBuffer,
                              (stScramblePlayerShipPos.x + 10),
                              (stScramblePlayerShipPos.y - 25),
                              pScrambleShipShape,
                              nSceneScrambleCanopyFrameValue);
            DrawSpriteDefault(&stSceneBuffer, stScramblePlayerShipPos.x,
                              stScramblePlayerShipPos.y,
                              pScrambleCockpitShapePtr, 0);
            DrawSpriteScaled(&stSceneBuffer,
                             stScrambleCockpitDetail.x,
                             stScrambleCockpitDetail.y,
                             pScrambleCockpitShapePtr, 1,
                             nScrambleCockpitAngle, 255, 0);
            break;
        case OBJECT_TYPE_RAPIER:
            DrawSpriteDefault(&stSceneBuffer,
                              (stScramblePlayerShipPos.x + 10),
                              (stScramblePlayerShipPos.y - 16),
                              pScrambleShipShape,
                              nSceneScrambleCanopyFrameValue);
            DrawSpriteDefault(&stSceneBuffer, stScramblePlayerShipPos.x,
                              stScramblePlayerShipPos.y,
                              pScrambleCockpitShapePtr, 0);
            DrawSpriteDefault(&stSceneBuffer,
                              (stScramblePlayerShipPos.x + 153),
                              (stScramblePlayerShipPos.y + 5),
                              pScrambleCockpitShapePtr, 2);
            DrawSpriteDefault(&stSceneBuffer,
                              stScrambleCockpitDetail.x,
                              stScrambleCockpitDetail.y,
                              pScrambleCockpitShapePtr, 1);
            break;
        case OBJECT_TYPE_SCIMITAR:
            DrawSpriteDefault(&stSceneBuffer,
                              (stScramblePlayerShipPos.x + 10),
                              (stScramblePlayerShipPos.y - 15),
                              pScrambleShipShape,
                              nSceneScrambleCanopyFrameValue);
            DrawSpriteDefault(&stSceneBuffer, stScramblePlayerShipPos.x,
                              stScramblePlayerShipPos.y,
                              pScrambleCockpitShapePtr, 0);
            DrawSpriteDefault(&stSceneBuffer,
                              (stScramblePlayerShipPos.x + 148),
                              stScramblePlayerShipPos.y,
                              pScrambleCockpitShapePtr, 2);
            DrawSpriteDefault(&stSceneBuffer,
                              stScrambleCockpitDetail.x,
                              stScrambleCockpitDetail.y,
                              pScrambleCockpitShapePtr, 1);
            break;
        case OBJECT_TYPE_RAPTOR:
            DrawSpriteDefault(&stSceneBuffer,
                              (stScramblePlayerShipPos.x + 10),
                              (stScramblePlayerShipPos.y - 11),
                              pScrambleShipShape,
                              nSceneScrambleCanopyFrameValue);
            DrawSpriteDefault(&stSceneBuffer, stScramblePlayerShipPos.x,
                              stScramblePlayerShipPos.y,
                              pScrambleCockpitShapePtr, 0);
            DrawSpriteDefault(&stSceneBuffer,
                              (stScramblePlayerShipPos.x + 158),
                              (stScramblePlayerShipPos.y + 6),
                              pScrambleCockpitShapePtr, 2);
            DrawSpriteDefault(&stSceneBuffer,
                              stScrambleCockpitDetail.x,
                              stScrambleCockpitDetail.y,
                              pScrambleCockpitShapePtr, 1);
            break;
#ifdef SDL_PORT
        case OBJECT_TYPE_DRALTHI:
            SdlDrawDralthiOnDeck(stScramblePlayerShipPos.x,
                                 stScramblePlayerShipPos.y);
            break;
#endif
        }

        if (nSceneScrambleShipDetailCountValue > 0
#ifdef SDL_PORT
            && ((unsigned)stCampaignState.playerShipType <= OBJECT_TYPE_RAPTOR ||
                stCampaignState.playerShipType == OBJECT_TYPE_DRALTHI)
#endif
        ) {
            detailIndex = 0;
            do {
                detailSlot = acScrambleShipDetailSlots[detailIndex];
#ifdef SDL_PORT
                if (stCampaignState.playerShipType == OBJECT_TYPE_DRALTHI)
                    detail = SdlDralthiLandingDetail(detailSlot);
                else
#endif
                    detail = &aaScrambleShipDetails[
                        stCampaignState.playerShipType][detailSlot];
                DrawSpriteDefault(&stSceneBuffer,
                                  (stScramblePlayerShipPos.x + detail->x),
                                  (stScramblePlayerShipPos.y + detail->y),
                                  pScrambleDetailShape,
                                  detail->frame);
                detailIndex++;
            } while (detailIndex < nSceneScrambleShipDetailCountValue);
        }

        if (bScrambleCanopyClosed == 1) {
            if (stScrambleOverlay.x != -1000) {
                DrawSpriteDefault(&stSceneBuffer,
                                  stScrambleOverlay.x,
                                  stScrambleOverlay.y,
                                  pScrambleOverlayShape, 0);
            }
            DrawSpriteDefault(&stSceneBuffer, 100, 127,
                              pScrambleCanopyShape,
                              nScrambleCanopyOffset);
        }
        RefreshMemoryStatusOverlay();
        DIBslam();
        DIBslamReal();
    }
    return 0;
}

/* Preserve the scramble actor and sound declaration context. */
unsigned int ConfigureScrambleActor(short x, short y, short deltaX,
                                    short deltaY, struct Shape *shape,
                                    short scale, short angle,
                                    signed char flip, short actorIndex);
void FlushSoundEffectsAndLog(int soundHandle, short fadeTicks);
unsigned int ReleaseMusicTrackHook(short track);

/* Function start: 0x408200 (Mac symbol: scramble) */
unsigned int scramble(void)
{
    struct Shape *actorShape;
    short frame;
    int scrambleSound;
    int canopySound; /* Unset after the Win32 sound-call replacements. */

#ifdef SDL_PORT
    scrambleSound = 0;
    canopySound = 0;
#endif
    nScrambleCanopyOffset = 0;
    nSceneScrambleCanopyFrameValue = 0;
    stScrambleOverlay.x = -1000;
    nSceneScrambleShipDetailCountValue = 0;
    if (bEscapePressedFlag == 0) {
        InitializeConversationViewport();
        cCockpitLogicalFile =
            (stCampaignState.playerShipType + 17);
#ifdef SDL_PORT
        if (stCampaignState.playerShipType == OBJECT_TYPE_DRALTHI)
            cCockpitLogicalFile = 81;
#endif
        pScrambleCockpitShapePtr = FetchDiskPacketRetrying(
            cCockpitLogicalFile, 8, 0);
        pSceneScrambleBgShapePtr =
            FetchDiskPacketRetrying(DISK_FILE_SCRAMBLE_VGA, 1, 0);
        bScrambleCanopyClosed = 0;
        pScrambleCanopyShape =
            FetchDiskPacketRetrying(DISK_FILE_SCRAMBLE_VGA, 2, 0);
        pScrambleShipShape =
            FetchDiskPacketRetrying(DISK_FILE_SCRAMBLE_VGA, 3, 0);
        actorShape = FetchDiskPacketRetrying(DISK_FILE_SCRAMBLE_VGA, 4, 0);
        nScrambleBackdropPositionY = 0;
        pScrambleView = &stSceneBuffer;
        nScrambleBackgroundRightCoordX = 64;

        ConfigureScrambleActor(130, 94, 1, 0, actorShape,
                               0x100, 0, 0, 0);
        ConfigureScrambleActor(160, 120, 0, 0, actorShape,
                               0x100, 0, 0, 2);
        ConfigureScrambleActor(260, 100, -3, 0, actorShape,
                               0xff, 0, 0x10, 3);
        ConfigureScrambleActor(260, 100, -3, 0, actorShape,
                               0xff, 0, 0x10, 4);
        PlaySfxWaveFileByNumber(17, -1, 0);
        bEscapePressedFlag = 0;

        switch (stCampaignState.playerShipType) {
        case OBJECT_TYPE_HORNET:
            stScramblePlayerShipPos.x = -40;
            stScramblePlayerShipPos.y = 96;
            stScrambleCockpitDetail.x = stScramblePlayerShipPos.x - 55;
            stScrambleCockpitDetail.y = stScramblePlayerShipPos.y - 25;
            nScrambleCockpitAngle = 316;
            break;
        case OBJECT_TYPE_RAPIER:
            stScramblePlayerShipPos.x = -30;
            stScramblePlayerShipPos.y = 80;
            stScrambleCockpitDetail.x = stScramblePlayerShipPos.x + 15;
            stScrambleCockpitDetail.y = stScramblePlayerShipPos.y - 4;
            break;
        case OBJECT_TYPE_SCIMITAR:
            stScramblePlayerShipPos.x = -40;
            stScramblePlayerShipPos.y = 86;
            stScrambleCockpitDetail.x = stScramblePlayerShipPos.x + 44;
            stScrambleCockpitDetail.y = stScramblePlayerShipPos.y - 3;
            break;
        case OBJECT_TYPE_RAPTOR:
            stScramblePlayerShipPos.x = -40;
            stScramblePlayerShipPos.y = 80;
            stScrambleCockpitDetail.x = stScramblePlayerShipPos.x + 18;
            stScrambleCockpitDetail.y = stScramblePlayerShipPos.y - 13;
            break;
#ifdef SDL_PORT
        case OBJECT_TYPE_DRALTHI:
            stScramblePlayerShipPos.x = -172;
            stScramblePlayerShipPos.y = 66;
            break;
#endif
        }

        nFrameSkipCounter = 1;
        for (frame = 0; frame < 10; frame++) {
            PumpWindowMessages();
            DrawScrambleFrame();
            stScramblePlayerShipPos.y =
                (stScramblePlayerShipPos.y - 2);
            stScrambleCockpitDetail.y =
                (stScrambleCockpitDetail.y - 2);
            stScramblePlayerShipPos.x =
                (stScramblePlayerShipPos.x + 4);
            stScrambleCockpitDetail.x =
                (stScrambleCockpitDetail.x + 4);
            nScrambleBackgroundRightCoordX--;
            if (bEscapePressedFlag == 1)
                break;
        }

        if (bEscapePressedFlag != 1) {
            nFrameSkipCounter = 1;
            for (frame = 0; frame < 27; frame++) {
                PumpWindowMessages();
                DrawScrambleFrame();
                stScramblePlayerShipPos.x += 4;
                stScrambleCockpitDetail.x += 4;
                nScrambleBackgroundRightCoordX--;
                nScrambleCanopyOffset++;
                if (nSceneScrambleCanopyFrameValue < 25)
                    nSceneScrambleCanopyFrameValue++;
                if (bEscapePressedFlag == 1)
                    break;
            }
            if (bEscapePressedFlag != 1) {
                FlushSoundEffectsAndLog(scrambleSound, 0);
                nScrambleCanopyOffset--;
                PlaySfxWaveFileByNumber(SOUND_CANOPY, -1, 0);
                nFrameSkipCounter = 1;
                for (frame = 0; frame < 23; frame++) {
                    PumpWindowMessages();
                    if (frame == 22)
                        nFrameSkipCounter = 1;
                    DrawScrambleFrame();
                    switch (stCampaignState.playerShipType) {
                    case OBJECT_TYPE_HORNET:
                        nScrambleCockpitAngle =
                            (nScrambleCockpitAngle + 2);
                        break;
                    case OBJECT_TYPE_RAPIER:
                    case OBJECT_TYPE_RAPTOR:
                        stScrambleCockpitDetail.x =
                            (stScrambleCockpitDetail.x - 2);
                        break;
                    case OBJECT_TYPE_SCIMITAR:
                        if (frame == 21)
                            stScrambleCockpitDetail.y++;
                        else
                            stScrambleCockpitDetail.x =
                                (stScrambleCockpitDetail.x - 2);
                        break;
                    }
                    if (nSceneScrambleCanopyFrameValue < 35)
                        nSceneScrambleCanopyFrameValue++;
                    if (bEscapePressedFlag == 1)
                        break;
                }

                FlushSoundEffectsAndLog(canopySound, 0);
                PlaySfxWaveFileByNumber(16, -1, 0);
                if (bEscapePressedFlag != 1)
                    WaitForSceneAdvance(60, 0);
            }

        }

        bEscapePressedFlag = 0;
        ReleasePacketHandle(pScrambleCockpitShapePtr);
        ReleasePacketHandle(pSceneScrambleBgShapePtr);
        ReleasePacketHandle(pScrambleCanopyShape);
        ReleasePacketHandle(pScrambleShipShape);
        ReleasePacketHandle(actorShape);
        FlushSoundEffects();
        ResetScreenClipToFullHeight();
    }

    if (nMemoryConfig == 0) {
        StopMusicUnlessSuppressed();
        ReleaseMusicTrackHook(MUSIC_SCRAMBLE);
    }
    return 0;
}

/* Preserve the landing resource and event declaration context. */
void *FetchDiskPacketRetrying(short logicalFile, short section, short flags);
unsigned int spacetrack(int track, int mode, short enabled);
void __stdcall SetEventManagerPump(void (*pump)(void));
unsigned int ReleaseTextFont(short fontIndex);

/* Function start: 0x408650 (Mac symbol: landing) */
unsigned int landing(signed char damageLevel)
{
    struct Shape *actorShape;
    short frame;
    signed char detail;
    signed char prior;
    int landingSound;
    int canopySound; /* Unset after the Win32 sound-call replacements. */

#ifdef SDL_PORT
    landingSound = 0;
    canopySound = 0;
#endif
    PreloadMusicTrackHook(MUSIC_LANDING);
    spacetrack(MUSIC_LANDING, 2, 1);
    SetEventManagerPump(PollJoystickButtonEvents);
    InitializeConversationViewport();
    nSceneScrambleShipDetailCountValue =
        anLandingDamageDetailCounts[damageLevel];
    for (frame = 0;
         frame < nSceneScrambleShipDetailCountValue;
         frame++) {
        do {
            detail = RandomInRange(0, 31);
            for (prior = 0; prior < frame; prior++) {
                if (acScrambleShipDetailSlots[prior] ==
                    detail)
                    break;
            }
        } while (prior < frame);
        acScrambleShipDetailSlots[frame] = detail;
    }

    cCockpitLogicalFile =
        (stCampaignState.playerShipType + 17);
#ifdef SDL_PORT
    if (stCampaignState.playerShipType == OBJECT_TYPE_DRALTHI)
        cCockpitLogicalFile = 81;
#endif
    pScrambleCockpitShapePtr =
        FetchDiskPacketRetrying(
            cCockpitLogicalFile, 8, 0);
    pSceneScrambleBgShapePtr =
        FetchDiskPacketRetrying(DISK_FILE_SCRAMBLE_VGA, 1, 0);
    pScrambleShipShape =
        FetchDiskPacketRetrying(DISK_FILE_SCRAMBLE_VGA, 3, 0);
    actorShape = FetchDiskPacketRetrying(DISK_FILE_SCRAMBLE_VGA, 4, 0);
#ifdef SDL_PORT
    if (stCampaignState.playerShipType == OBJECT_TYPE_DRALTHI)
        pScrambleDetailShape = FetchDiskPacketRetrying(cCockpitLogicalFile, 5, 0);
    else
#endif
        pScrambleDetailShape =
            FetchDiskPacketRetrying(DISK_FILE_SCRAMBLE_VGA, 9, 0);
    pScrambleOverlayShape =
        FetchDiskPacketRetrying(DISK_FILE_SCRAMBLE_VGA, 5, 0);
    bScrambleCanopyClosed = 1;
    pScrambleCanopyShape =
        FetchDiskPacketRetrying(DISK_FILE_SCRAMBLE_VGA, 6, 0);
    InitializeConversationText();
    nScrambleBackdropPositionY = 0;
    pScrambleView = &stSceneBuffer;
    nScrambleBackgroundRightCoordX = 32;
    ConfigureScrambleActor(140, 88, 2, 0, actorShape,
                           0x80, 0, 0, 3);
    ConfigureScrambleActor(139, 88, 2, 0, actorShape,
                           0x80, 0, 0, 4);
    ConfigureScrambleActor(240, 94, -1, 0, actorShape,
                           0x100, 0, 0x10, 0);
    ConfigureScrambleActor(160, 120, 0, 0, actorShape,
                           0x100, 0, 0, 2);
    nScrambleCanopyOffset = 0;
    nSceneScrambleCanopyFrameValue = 34;
    stScrambleOverlay.x = -1000;

    switch (stCampaignState.playerShipType) {
    case OBJECT_TYPE_HORNET:
        stScramblePlayerShipPos.x = 124;
        stScramblePlayerShipPos.y = 140;
        stScrambleCockpitDetail.x = 69;
        stScrambleCockpitDetail.y = 115;
        nScrambleCockpitAngle = 360;
        break;
    case OBJECT_TYPE_RAPIER:
        stScramblePlayerShipPos.x = 124;
        stScramblePlayerShipPos.y = 130;
        stScrambleCockpitDetail.x = 94;
        stScrambleCockpitDetail.y = 125;
        break;
    case OBJECT_TYPE_SCIMITAR:
        stScramblePlayerShipPos.y = 134;
        stScrambleCockpitDetail.y = 132;
        stScramblePlayerShipPos.x = 124;
        stScrambleCockpitDetail.x = 124;
        break;
#ifdef SDL_PORT
    case OBJECT_TYPE_DRALTHI:
        stScramblePlayerShipPos.x = 0;
        stScramblePlayerShipPos.y = 100;
        break;
#endif
    case OBJECT_TYPE_RAPTOR:
        stScramblePlayerShipPos.x = 124;
        stScramblePlayerShipPos.y = 126;
        stScrambleCockpitDetail.x = 96;
        stScrambleCockpitDetail.y = 113;
        break;
    }

    frame = 0;
    bEscapePressedFlag = 0;
    PlaySfxWaveFileByNumber(17, -1, 0);
    nFrameSkipCounter = 1;
    for (; frame < 30; frame++) {
        PumpWindowMessages();
        DrawScrambleFrame();
        stScramblePlayerShipPos.y =
            (stScramblePlayerShipPos.y - 2);
        stScrambleCockpitDetail.y =
            (stScrambleCockpitDetail.y - 2);
        if (bEscapePressedFlag == 1)
            break;
    }

    FlushSoundEffectsAndLog(landingSound, 0);
    if (bEscapePressedFlag != 1) {
        short canopyFrame;
        const signed char *canopyFrames;

        stScrambleOverlay.x =
            (stScramblePlayerShipPos.x + 180);
        canopyFrames = apLandingCanopyFrames[damageLevel];
        stScrambleOverlay.y =
            (stScramblePlayerShipPos.y + 50);
#ifdef SDL_PORT
        if (stCampaignState.playerShipType == OBJECT_TYPE_DRALTHI) {
            stScrambleOverlay.x = stScramblePlayerShipPos.x + 280;
            stScrambleOverlay.y = stScramblePlayerShipPos.y + 84;
        }
#endif
        PlaySfxWaveFileByNumber(SOUND_CANOPY, -1, 0);
        nFrameSkipCounter = 1;
        for (canopyFrame = 0; canopyFrame < 30; canopyFrame++) {
            PumpWindowMessages();
            if (nRenderedSpaceFrame == 29)
                nFrameSkipCounter = 1;
            DrawScrambleFrame();
            stScrambleOverlay.y--;
            stScrambleOverlay.x =
                (stScrambleOverlay.x - 4);
            switch (stCampaignState.playerShipType) {
            case OBJECT_TYPE_HORNET:
                nScrambleCockpitAngle =
                    (nScrambleCockpitAngle - 2);
                break;
            case OBJECT_TYPE_RAPIER:
            case OBJECT_TYPE_RAPTOR:
                stScrambleCockpitDetail.x =
                    (stScrambleCockpitDetail.x + 2);
                break;
            case OBJECT_TYPE_SCIMITAR:
                if (canopyFrame == 0)
                    stScrambleCockpitDetail.y--;
                else
                    stScrambleCockpitDetail.x =
                        (stScrambleCockpitDetail.x + 2);
                break;
            }
            if (canopyFrame > 6 && *canopyFrames != 0x40) {
                nScrambleCanopyOffset = *canopyFrames;
                canopyFrames++;
            }
            if (bEscapePressedFlag == 1)
                break;
        }

        FlushSoundEffectsAndLog(canopySound, 0);
        if (bEscapePressedFlag != 1) {
            ClearViewport(&stCurrentConvTextViewport,
                          cBlackColour);
            FormatTextBufferFromStart(
                "%X%Y%F%s%P", 0, 160,
                cBlueColour,
                C_("font0", apszLandingDamageComments[damageLevel]));
            DIBslam();
            DIBslamReal();
            ReleaseTextFont(0);
            WaitForSceneAdvance(300, 0);
        }
    }

    bEscapePressedFlag = 0;
    ReleasePacketHandle(pScrambleCockpitShapePtr);
    ReleasePacketHandle(pSceneScrambleBgShapePtr);
    ReleasePacketHandle(pScrambleShipShape);
    ReleasePacketHandle(actorShape);
    ReleasePacketHandle(pScrambleDetailShape);
    ReleasePacketHandle(pScrambleOverlayShape);
    ReleasePacketHandle(pScrambleCanopyShape);
    ResetScreenClipToFullHeight();
    ClearViewport(&stCurrentConvTextViewport,
                  cBlackColour);
    StopMusicUnlessSuppressed();
    ReleaseMusicTrackHook(MUSIC_LANDING);
    return 0;
}

/* Function start: 0x408B30 (Mac symbol: funeral_player) */
unsigned int funeral_player(void)
{
    short index;

    nFrameSkipCounter--;
    if (nFrameSkipCounter < 1) {
        nFrameSkipCounter = nFrameSkip;
        DrawConstellationField();
        nSceneFuneralMainScale =
            (0x7000L / nFuneralMainDist);
        DrawSpriteDefault(&stSceneBuffer,
                          nCutsceneFuneralBaseX,
                          nCutsceneFuneralBasePosY,
                          pCurrentConversationSpecialShape, 0);
        DrawSpriteScaled(&stSceneBuffer,
                         nFuneralCasketPositionX,
                         nFuneralCasketPosY,
                         pCurrentConversationSpecialShape,
                         8, 0, nSceneFuneralMainScale, 0);
        DrawSpriteDefault(&stSceneBuffer,
                          nCutsceneFuneralBaseX,
                          nCutsceneFuneralBasePosY,
                          pCurrentConversationSpecialShape, 1);
        DrawSpriteDefault(&stSceneBuffer,
                          nCutsceneFuneralBaseX,
                          nCutsceneFuneralBasePosY,
                          pCurrentConversationSpecialShape,
                          nCutsceneFuneralGuardFrame);
        DrawSpriteDefault(&stSceneBuffer,
                          nCutsceneFuneralBaseX,
                          nCutsceneFuneralBasePosY,
                          pCurrentConversationSpecialShape,
                          nFuneralRifleFrame);

        nFuneralParticleScale =
            (0x1000L / nFuneralParticleDistance);
        for (index = 0; index < 7; index++) {
            if (aFuneralParticlesArray[index].x != 0) {
                DrawSpriteScaled(
                    &stSceneBuffer,
                    aFuneralParticlesArray[index].x,
                    aFuneralParticlesArray[index].y,
                    pCurrentConversationSpecialShape, 9, 0,
                    nFuneralParticleScale, 0);
                aFuneralParticlesArray[index].x -= 6;
                aFuneralParticlesArray[index].y -= 6;
                if (stSceneBuffer.top >
                    aFuneralParticlesArray[index].y)
                    aFuneralParticlesArray[index].x = 0;
            }
        }

        DrawSpriteDefault(&stSceneBuffer,
                          stCutsceneFuneralForeground.x,
                          stCutsceneFuneralForeground.y,
                          pCurrentConversationSpecialShape, 7);
        DrawSpriteDefault(&stSceneBuffer,
                          (stCutsceneFuneralForeground.x + 180),
                          stCutsceneFuneralForeground.y,
                          pCurrentConversationSpecialShape, 6);
        if (bFuneralShowTheEnd != 0)
            print_subtitle(&stSceneBuffer, 56,
                           C_("intro", "THE END"));
        RefreshMemoryStatusOverlay();
        DIBslam();
        DIBslamReal();
    }
    return 0;
}

/* Function start: 0x408D50 (Mac symbol: funeral_wingman) */
unsigned int funeral_wingman(char *text, short duration)
{
    AddPCName(text);
    ClearViewport(&stCurrentConvTextViewport,
                  cBlackColour);
    FormatTextBufferFromStart("%X%Y%F%s%P",
                              0, 160,
                              nConvTextColorValue,
                              szTxtWorkspaceBuffer);
    nFrameSkipCounter = 1;
    SetFrameTimerPeriodDirect(duration);
    while ((short)IsFrameTickElapsed() == 0) {
        PumpWindowMessages();
        funeral_player();
        if (bEscapePressedFlag == 1)
            break;
        if (CheckEscaped() != 0)
            break;
    }
    return 0;
}

/* Preserve the funeral resource and scene declaration context. */
void *FetchDiskPacketRetrying(short logicalFile, short section, short flags);
void FreePacketAndClear(void *slot, unsigned short releaseFlags);
unsigned int InitializeConstellationField(Viewport *viewport,
                                          short direction, short density);
void __stdcall FadeViewportPaletteToColour(Viewport *viewport,
                                           unsigned short colour,
                                           short enabled);
unsigned int SceneDirector(short sceneType, unsigned char *sceneData,
                           unsigned char *textData);

/* Function start: 0x408DE0 (Mac symbol: funeral_sequence) */
unsigned int funeral_sequence(int playerFuneral)
{
    int *packet;
    unsigned char *sceneData;
    unsigned char *textData;
    unsigned char *followupSceneData;
    short frame;
    unsigned char *followupTextData;
    short volley;
    short particle;
    short scenePair;

    PreloadMusicTrackHook(MUSIC_FUNERAL);
    nFuneralSequenceActive = 1;
    spacetrack(MUSIC_FUNERAL, 1, 0);
    packet = FetchDiskPacketRetrying(
        asCampaignBriefingFiles[nCampaignDataSet],
        0, 0);
    bFuneralShowTheEnd = 0;

    if (playerFuneral != 0) {
#ifdef SDL_PORT
        /* The original reads zero alignment words for series 0 and 14.
         * Keep those results without indexing outside the native table. */
        if (stCampaignState.currentSeries == 0 ||
            stCampaignState.currentSeries == 14)
            scenePair = 0;
        else
#endif
            scenePair = (
                asFuneralSceneBySeries[
                    stCampaignState.currentSeries - 1] * 2);
        followupSceneData = (unsigned char *)packet + packet[0];
        followupTextData = (unsigned char *)packet + packet[1];
        sceneData = (unsigned char *)packet + packet[scenePair + 2];
        textData = (unsigned char *)packet + packet[scenePair + 3];
        pIntroFont =
            FetchDiskPacketRetrying(DISK_FILE_TITLE_VGA, 1, 0);
    } else {
        followupSceneData = (unsigned char *)packet + packet[10];
        followupTextData = (unsigned char *)packet + packet[11];
        sceneData = (unsigned char *)packet + packet[12];
        textData = (unsigned char *)packet + packet[13];
    }

    InitializeConversationViewport();
    nFuneralCasketPositionX = 180;
    nFuneralCasketPosY = 70;
    stCutsceneFuneralForeground.x = 30;
    nFuneralMainDist = 112;
    nFuneralParticleDistance = 16;
    nCutsceneFuneralGuardFrame = 2;
    nFuneralRifleFrame = 4;
    nCutsceneFuneralBasePosY = 0;
    nCutsceneFuneralBaseX = 0;
    stCutsceneFuneralForeground.y = 0;
    for (particle = 0; particle < 7; particle++) {
        aFuneralParticlesArray[particle].x = 0;
    }

    frame = 0;
    InitializeConversationText();
    init_constellation(0);
    pCurrentConversationSpecialShape =
        FetchDiskPacketRetrying(DISK_FILE_BRIEFING_VGA, 9, 0);
    ClearViewport(&stSceneBuffer, cPrimaryViewBufferColour);
    InitializeConstellationField(&stSceneBuffer, -1, 16);
    bEscapePressedFlag = 0;
    PumpWindowMessages();
    SceneDirector(3, sceneData, textData);

    if (bEscapePressedFlag != 1) {
        ClearViewport(&stSceneBuffer, cPrimaryViewBufferColour);
        ClearViewport(&stCurrentConvTextViewport,
                      cBlackColour);
        nFrameSkipCounter = 1;
        for (; frame < 10; frame++) {
            PumpWindowMessages();
            funeral_player();
            if (bEscapePressedFlag == 1)
                break;
        }

        if (bEscapePressedFlag != 1) {
            FormatTextBufferFromStart(
                C_("font0", "%X%Y%FCompany...%P"), 0, 160,
                cBlueColour);
            nFrameSkipCounter = 1;
            for (frame = 0; frame < 15; frame++) {
                PumpWindowMessages();
                funeral_player();
                if (bEscapePressedFlag == 1)
                    break;
            }
            ClearViewport(&stCurrentConvTextViewport,
                          cBlackColour);

            if (bEscapePressedFlag != 1) {
                frame = 0;
                nFrameSkipCounter = 1;
                FormatTextBufferFromStart(
                    C_("font0", "%X%YAtten-SHUN!%P"), 0, 160);
                for (; frame < 10; frame++) {
                    PumpWindowMessages();
                    funeral_player();
                    if (frame == 0)
                        PlaySfxWaveFileByNumber(SOUND_ATTENTION, -1, 0);
                    if (bEscapePressedFlag == 1)
                        break;
                }

                if (bEscapePressedFlag != 1) {
                    nCutsceneFuneralGuardFrame = 3;
                    frame = 0;
                    nFrameSkipCounter = 1;
                    for (; frame < 10; frame++) {
                        PumpWindowMessages();
                        funeral_player();
                        if (bEscapePressedFlag == 1)
                            break;
                    }

                    if (bEscapePressedFlag != 1) {
                        ClearViewport(
                            &stCurrentConvTextViewport,
                            cBlackColour);
                        nFrameSkipCounter = 1;
                        FormatTextBufferFromStart(
                            C_("font0", "%X%YPrepare arms!%P"),
                            0, 160);
                        for (frame = 10; frame != 0; frame--) {
                            PumpWindowMessages();
                            funeral_player();
                        }

                        frame = 0;
                        nFuneralRifleFrame = 5;
                        nFrameSkipCounter = 1;
                        for (; frame < 10; frame++) {
                            PumpWindowMessages();
                            funeral_player();
                            if (frame == 0)
                                PlaySfxWaveFileByNumber(0x1f, -1, 0);
                            if (bEscapePressedFlag == 1)
                                break;
                        }

                        if (bEscapePressedFlag != 1) {
                            SceneDirector(3, followupSceneData,
                                          followupTextData);
                            ClearViewport(&stSceneBuffer,
                                          cPrimaryViewBufferColour);

                            if (bEscapePressedFlag != 1) {
                                for (volley = 0; volley < 3; volley++) {
                                    ClearViewport(
                                        &stCurrentConvTextViewport,
                                        cBlackColour);
                                    FormatTextBufferFromStart(
                                        C_("font0", "%X%Y%FFire!%P"),
                                        0, 160, cBlueColour);
                                    if (volley == 1)
                                        PlaySfxWaveFileByNumber(
                                            0x1e, -1, 0);

                                    frame = 0;
                                    nFrameSkipCounter = 1;
                                    for (; frame < 10; frame++) {
                                        PumpWindowMessages();
                                        funeral_player();
                                        if (volley > 0) {
                                            nFuneralCasketPositionX--;
                                            if (nFuneralCasketPositionX %
                                                    2 == 0)
                                                nFuneralCasketPosY--;
                                            nFuneralMainDist++;
                                            if (nFuneralCasketPositionX <
                                                160) {
                                                stCutsceneFuneralForeground.x +=
                                                    2;
                                                nCutsceneFuneralBaseX++;
                                            }
                                        }
                                        if (bEscapePressedFlag == 1)
                                            break;
                                    }

                                    ClearViewport(
                                        &stCurrentConvTextViewport,
                                        cBlackColour);
                                    if (bEscapePressedFlag == 1)
                                        break;

                                    nFuneralParticleDistance = 16;
                                    for (particle = 0;
                                         particle < 7;
                                         particle++) {
                                        aFuneralParticlesArray[particle].x =
                                            (
                                                aFuneralParticleOrigins[
                                                    particle].x +
                                                nCutsceneFuneralBaseX);
                                        aFuneralParticlesArray[particle].y =
                                            (
                                                aFuneralParticleOrigins[
                                                    particle].y +
                                                nCutsceneFuneralBasePosY);
                                    }

                                    frame = 0;
                                    PlaySfxWaveFileByNumber(0x1d, -1, 0);
                                    nFrameSkipCounter = 1;
                                    for (; frame < 24; frame++) {
                                        PumpWindowMessages();
                                        funeral_player();
                                        if (volley > 0) {
                                            nFuneralCasketPositionX--;
                                            if (nFuneralCasketPositionX %
                                                    2 == 0)
                                                nFuneralCasketPosY--;
                                            nFuneralMainDist++;
                                            if (nFuneralCasketPositionX <
                                                160) {
                                                stCutsceneFuneralForeground.x +=
                                                    2;
                                                nCutsceneFuneralBaseX++;
                                            }
                                        }
                                        nFuneralParticleDistance++;
                                        if (bEscapePressedFlag == 1)
                                            break;
                                    }

                                    if (bEscapePressedFlag == 1)
                                        break;
                                }

                                if (bEscapePressedFlag != 1) {
                                    frame = 0;
                                    nFrameSkipCounter = 1;
                                    SetMusBreakpt(0, 0);
                                    while (bEscapePressedFlag == 0) {
                                        PumpWindowMessages();
                                        funeral_player();
                                        nFuneralCasketPositionX--;
                                        if (nFuneralCasketPositionX % 2 ==
                                            0)
                                            nFuneralCasketPosY--;
                                        frame++;
                                        nFuneralMainDist++;
                                        nCutsceneFuneralBaseX++;
                                        stCutsceneFuneralForeground.x += 2;
                                        nFuneralParticleDistance++;
                                        if (frame == 110 &&
                                            playerFuneral != 0)
                                            bFuneralShowTheEnd = 1;

                                        if (nMusicPlaybackMode == 0 ||
                                            nWaitForMusicEnabled == 0 ||
                                            nMusicPlaybackMode == 3) {
                                            if (frame > 160)
                                                break;
                                        } else if (GetMusicMode() != 0) {
                                            break;
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    if (playerFuneral != 0)
        FreePacketAndClear(&pIntroFont, 0);
    ReleasePacketHandle(packet);
    ReleasePacketHandle(pCurrentConversationSpecialShape);
    free_constellation();
    ReleaseTextFont(0);
    ResetScreenClipToFullHeight();
    FadeViewportPaletteToColour(&stScreenView, cBlackColour, 1);
    ClearViewport(&stScreenView, cBlackColour);
    RestoreGamePalette();
    bEscapePressedFlag = 0;
    ClearInputKeyStatePreservingModifiers();
    FlushInputEvents();
    nFuneralSequenceActive = 0;
    StopMusicUnlessSuppressed();
    free_inflight_music();
    ReleaseMusicTrackHook(MUSIC_FUNERAL);
    return 0;
}

/* Function start: 0x4094E0 */
unsigned int RunAnimationDemoLoop(signed char animation)
{
    switch (animation) {
    case 0:
        init_3Space_objects(stCampaignState.currentSeries);
        InitializeCockpitResources(0);
        death_sequence();
        WaitForInputKey();
        break;
    case 1:
        init_3Space_objects(stCampaignState.currentSeries);
        InitializeCockpitResources(0);
        LaunchPlayerShip();
        WaitForInputKey();
        break;
    case 2:
        Briefing(stCampaignState.currentSeries,
                 stCampaignState.currentMission);
        break;
    case 3:
        PlayScrambleHangarScene();
        break;
    case 4:
        scramble();
        WaitForInputKey();
        break;
    case 5:
        init_3Space_objects(stCampaignState.currentSeries);
        ShowCarrierLaunchSequence(1);
        free_constellation();
        free_3Space();
        WaitForInputKey();
        break;
    case 6:
        landing(3);
        WaitForInputKey();
        break;
    case 7:
        Title_Sequence();
        break;
    case 8:
        RecRoom();
        break;
    case 10:
        DeBriefing(stCampaignState.currentSeries,
                   stCampaignState.currentMission);
        break;
    case 11:
        funeral_sequence(1);
        break;
    case 12:
        AwardCampaignMedal(nCurrentConversationMedalIndex);
        break;
    case 13:
        BarracksScreen();
        break;
    }

    switch (animation) {
    case 14:
        landing((animation - 14));
        WaitForInputKey();
        break;
    case 15:
        Office();
        break;
    case 16:
        ShowCampaignVictorySequence();
        break;
    case 17:
        ShowTigerClawEscapeScene();
        break;
    case 18:
        ShowMeanwhileTransition(0, 0);
        WaitForInputKey();
        ShowMeanwhileTransition(0, 1);
        WaitForInputKey();
        break;
    case 19:
        ShowMeanwhileTransition(1, 0);
        WaitForInputKey();
        ShowMeanwhileTransition(1, 1);
        WaitForInputKey();
        break;
    case 20:
        ShowMeanwhileTransition(2, 0);
        WaitForInputKey();
        ShowMeanwhileTransition(2, 1);
        WaitForInputKey();
        break;
    case 21:
        ShowMeanwhileTransition(3, 0);
        WaitForInputKey();
        ShowMeanwhileTransition(3, 1);
        WaitForInputKey();
        break;
    case 22:
        funeral_sequence(0);
        break;
    case 23:
        ShowMeanwhileTransition(4, 1);
        WaitForInputKey();
        break;
    case 24:
        ShowMeanwhileTransition(5, 0);
        WaitForInputKey();
        ShowMeanwhileTransition(5, 1);
        WaitForInputKey();
        break;
    case 25:
        ShowMeanwhileTransition(6, 0);
        WaitForInputKey();
        break;
    }
    exit_squadron("Animation demo over.");
    return 0;
}
