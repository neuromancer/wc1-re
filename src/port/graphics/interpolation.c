/* Smooth spaceflight (issues #5 and #38): between the steps, frames drawn
 * with each object part of the way from its previous pose. An in-between
 * frame restores everything it writes, so the simulation is the same with or
 * without it; the view runs one step behind. WC1's frames are drawn here;
 * SWC draws its own between SdlBeginInterpolatedFlightFrame and
 * SdlEndInterpolatedFlightFrame (swc_flight.c). */
#include "wc1.h"

#include "video_internal.h"

#include <math.h>
#include <stddef.h>

/* Orientation vectors are Q8; a step turning more than this per component
   (about 22 degrees) is a cut, such as a view change, not motion. */
#define INTERPOLATION_MAX_TURN 96

#define FLIGHT_SCREEN_PIXELS (SDL_PORT_FRAME_WIDTH * SDL_PORT_FRAME_HEIGHT)

typedef struct SavedRange {
    void *data;
    size_t size;
} SavedRange;

#define SAVED(name) {(void *)&(name), sizeof(name)}

/* Everything an in-between frame writes, restored after it. */
static const SavedRange g_aSavedFlightState[] = {
    SAVED(aeObjectClass), SAVED(acObjOwnersTable), SAVED(nYourWingman),
    SAVED(abHazardObjects),
    SAVED(aShipPositionsArray), SAVED(aShipFwdVec), SAVED(aShipRightVector),
    SAVED(aShipUpVector), SAVED(asPreviousObjectDistance),
    SAVED(asObjDistancesTable), SAVED(asObjectScreenXList),
    SAVED(asObjectScreenYArray), SAVED(aObjectViewPositionsList),
    SAVED(asObjScreenScalesArray), SAVED(asObjScreenAngles),
    SAVED(asObjectFlipArray), SAVED(asObjectViewFrames), SAVED(apObjShapeArray),
    SAVED(asObjectDrawPosX), SAVED(asObjectDrawPosY), SAVED(anSortedObjects),
    SAVED(anEventObjectDepthPlacedList), SAVED(nClosestVisibleObject),
    SAVED(nNavPointerObject), SAVED(cLastTargetObject), SAVED(DAT_0046c05c),
    SAVED(nStoredMouseCursorPosX), SAVED(nSavedMouseCursorY),
    SAVED(pszPendingHudMessage), SAVED(nPendingHudMessageColour),
    SAVED(nTargetLockCountdown), SAVED(nTargetLockMode),
    SAVED(stMouseCursorState), SAVED(awObjectScales),
    SAVED(stRotationInput), SAVED(bStickIndicatorFrameState)
};

static int g_bFrameInterpolation;
static int g_bFlightFrameDeferred;
static int g_bInterpolatedPass;
static int g_bPreviousPosesValid;
/* The view as RenderSpaceViewFrame left it, the step's presented screen, and
   the pixels RunSpaceFlight drew in between (the instruments, issue #51). */
static unsigned char g_abFlightViewScreen[FLIGHT_SCREEN_PIXELS];
static unsigned char g_abFlightStepScreen[FLIGHT_SCREEN_PIXELS];
static unsigned char g_abFlightOverlayMask[FLIGHT_SCREEN_PIXELS];
static int g_bFlightViewCaptured;
/* Whether the step is one of RunSpaceFlight's own, which draw the
   instruments over the view after it; the autopilot's fly-by and the death
   camera draw nothing over it. */
static int g_bFlightLoopStep;
/* The view and the object it watches that each step was drawn with, and
   those the previous poses were drawn with: a change of either is a cut,
   which the eye does not move across. */
static int g_nDrawnView = -1;
static signed char g_cDrawnViewObject = -1;
static int g_nCapturedView = -1;
static signed char g_cCapturedViewObject = -1;
/* What a scene draws over its view after drawing it, for in-between frames
   to draw again: the title's subtitles and credits, its zooming logo, and
   the simulator's zooming Get Ready. Each holds for one deferred frame. */
static const char *g_pszOverlaySubtitle;
static short g_nOverlaySubtitleColour;
static int g_bOverlayLogo;
static short g_nOverlayLogoFrom;
static short g_nOverlayLogoTo;
static short g_nOverlayLogoY;
static const char *g_pszOverlayZoomText;
static short g_nOverlayZoomX;
static short g_nOverlayZoomY;
static short g_nOverlayZoomFrom;
static short g_nOverlayZoomTo;
/* Shapes a scene draws over its view, as the endings' ships and planet, for
   this step and the last; the id matches them up. */
#define VIEW_OVERLAY_SPRITES 24
typedef struct ViewOverlaySprite {
    int id;
    struct Shape *shape;
    short frame;
    short flip;
    short x;
    short y;
    short scale;
} ViewOverlaySprite;
static ViewOverlaySprite g_aOverlaySprites[VIEW_OVERLAY_SPRITES];
static int g_nOverlaySprites;
static ViewOverlaySprite g_aPreviousOverlaySprites[VIEW_OVERLAY_SPRITES];
static int g_nPreviousOverlaySprites;
/* How many times a step of the scene is presented, and how many of the
   deferred step's presents have been made: the campaign victory presents
   each of its steps twice. */
static int g_nStepPresents = 1;
static int g_nStepPresentsMade;
/* The view buffer as the step's Draw_3Space_Frame found it, which the step
   drew on: clear, or a hyperspace jump's flash (warp, unwarp and the Tiger's
   Claw's escape). */
static unsigned char g_abStepViewBackground[FLIGHT_SCREEN_PIXELS];
static Viewport g_stStepViewBuffer;
static int g_bStepViewBackgroundValid;
/* The view buffer as an in-between frame finds it, put back after it. */
static unsigned char g_abPassViewBuffer[FLIGHT_SCREEN_PIXELS];
static Uint32 g_dwInterpolatedPresentMs = 16;
static unsigned char *g_pSavedFlightState;
static size_t g_nSavedFlightStateSize;

/* The previous step's poses. */
static FixedVector g_aPreviousPositions[SPACE_OBJECT_COUNT];
static FixedVector g_aPreviousVelocities[SPACE_OBJECT_COUNT];
static FixedVector g_aPreviousFwd[SPACE_OBJECT_COUNT];
static FixedVector g_aPreviousRight[SPACE_OBJECT_COUNT];
static FixedVector g_aPreviousUp[SPACE_OBJECT_COUNT];
static enum ObjectClass g_aePreviousClass[SPACE_OBJECT_COUNT];
static enum ObjectType g_aePreviousType[SPACE_OBJECT_COUNT];
static unsigned short g_awPreviousScales[SPACE_OBJECT_COUNT];

/* Child objects' offsets from their parents, as reposition_fixed_child_objects
   read them in the step's own drawing; it leaves them absolute. */
static short g_asChildScreenX[SPACE_OBJECT_COUNT];
static short g_asChildScreenY[SPACE_OBJECT_COUNT];
static unsigned short g_asChildDistance[SPACE_OBJECT_COUNT];
static int g_bChildOffsetsValid;
/* The objects the step drew: one made after its drawing, as the Tiger's
   Claw's jump flash, shows from the next step on. */
static enum ObjectClass g_aeDrawnClass[SPACE_OBJECT_COUNT];
/* Where the step's transform put each object. Objects made or moved after
   it, as respawned stars and hazards, stay out of the in-between frames. */
static enum ObjectClass g_aeTransformedClass[SPACE_OBJECT_COUNT];
static FixedVector g_aTransformedPositions[SPACE_OBJECT_COUNT];
static unsigned char g_abHiddenInBetween[SPACE_OBJECT_COUNT];
/* The screen scales the step drew with, and the step before: those of a
   planet, a star and dust are the scene's own, which the transform keeps.
   The campaign victory grows its planet after drawing each step. */
static short g_asDrawnScales[SPACE_OBJECT_COUNT];
static short g_asPreviousDrawnScales[SPACE_OBJECT_COUNT];
static int g_bDrawnScalesValid;
static int g_bPreviousDrawnScalesValid;

void SdlSetFrameInterpolation(int enabled)
{
    g_bFrameInterpolation = enabled != 0;
}

int SdlFrameInterpolationEnabled(void)
{
    return g_bFrameInterpolation;
}

int SdlDrawingInterpolatedFrame(void)
{
    return g_bInterpolatedPass;
}

/* The overlays a scene draws over its view, for the frame it defers next. */
void SdlSetViewOverlaySubtitle(short colour, const char *text)
{
    g_nOverlaySubtitleColour = colour;
    g_pszOverlaySubtitle = text;
}

/* The title logo at the distance of the step before and of this one. */
void SdlSetViewOverlayLogo(short fromDistance, short toDistance, short y)
{
    g_bOverlayLogo = 1;
    g_nOverlayLogoFrom = fromDistance;
    g_nOverlayLogoTo = toDistance;
    g_nOverlayLogoY = y;
}

/* Zooming intro text at the scale of the step before and of this one. */
void SdlSetViewOverlayZoomText(const char *text, short x, short y,
                               short fromScale, short toScale)
{
    g_pszOverlayZoomText = text;
    g_nOverlayZoomX = x;
    g_nOverlayZoomY = y;
    g_nOverlayZoomFrom = fromScale;
    g_nOverlayZoomTo = toScale;
}

/* A scaled shape the scene draws over its view this step, as DrawSpriteScaled
   draws it. */
void SdlSetViewOverlaySprite(int id, struct Shape *shape, short frame,
                             short flip, short x, short y, short scale)
{
    ViewOverlaySprite *sprite;

    if (!g_bFrameInterpolation || g_nOverlaySprites >= VIEW_OVERLAY_SPRITES)
        return;
    sprite = &g_aOverlaySprites[g_nOverlaySprites++];
    sprite->id = id;
    sprite->shape = shape;
    sprite->frame = frame;
    sprite->flip = flip;
    sprite->x = x;
    sprite->y = y;
    sprite->scale = scale;
}

/* A scene that presents each step more than once: in-between frames lead
   up to the step over all of its presents. */
void SdlSetFlightStepPresents(int presents)
{
    g_nStepPresents = presents > 1 ? presents : 1;
}

void SdlClearViewOverlay(void)
{
    g_pszOverlaySubtitle = 0;
    g_bOverlayLogo = 0;
    g_pszOverlayZoomText = 0;
}

/* RunSpaceFlight, at its start and end, and the other scenes at theirs:
   nothing to interpolate from, and no frame left waiting. */
void SdlResetFrameInterpolation(void)
{
    g_bPreviousPosesValid = 0;
    g_bChildOffsetsValid = 0;
    g_bFlightFrameDeferred = 0;
    g_bFlightViewCaptured = 0;
    g_bStepViewBackgroundValid = 0;
    g_bDrawnScalesValid = 0;
    g_bPreviousDrawnScalesValid = 0;
    g_nOverlaySprites = 0;
    g_nPreviousOverlaySprites = 0;
    g_nStepPresents = 1;
    g_nStepPresentsMade = 0;
    SdlClearViewOverlay();
}

/* Copies the view buffer's pixels to copy, or back from it. 0 when there is
   no buffer, or one larger than the screen. */
static int CopyViewBuffer(unsigned char *copy, int back)
{
    const Viewport *view = &stSpaceBufferViewport;
    unsigned char *row;
    int width;
    int height;
    int stride;
    int y;

    if (view->pixels == 0 || view->rowOffsets == 0)
        return 0;
    width = view->right - view->left + 1;
    height = view->bottom - view->top + 1;
    if (width <= 0 || height < 2 || width * height > FLIGHT_SCREEN_PIXELS)
        return 0;
    stride = view->rowOffsets[view->top + 1] - view->rowOffsets[view->top];
    row = view->pixels + view->left + view->rowOffsets[view->top];
    for (y = 0; y < height; y++, row += stride) {
        if (back)
            memcpy(row, copy + y * width, (size_t)width);
        else
            memcpy(copy + y * width, row, (size_t)width);
    }
    return 1;
}

/* Before each Update_3Space of a loop that draws spaceflight: RunSpaceFlight
   and the scenes that step it themselves. The scene's shapes drawn over the
   view become the step before's. */
void SdlCaptureFlightPoses(void)
{
    short obj;

    if (!g_bFrameInterpolation)
        return;
    for (obj = 0; obj < SPACE_OBJECT_COUNT; obj++) {
        g_aPreviousPositions[obj] = aShipPositionsArray[obj];
        g_aPreviousVelocities[obj] = aShipVelocity[obj];
        g_aPreviousFwd[obj] = aShipFwdVec[obj];
        g_aPreviousRight[obj] = aShipRightVector[obj];
        g_aPreviousUp[obj] = aShipUpVector[obj];
        g_aePreviousClass[obj] = aeObjectClass[obj];
        g_aePreviousType[obj] = aeObjectTypeList[obj];
        g_awPreviousScales[obj] = awObjectScales[obj];
    }
    g_nCapturedView = g_nDrawnView;
    g_cCapturedViewObject = g_cDrawnViewObject;
    g_bPreviousPosesValid = 1;
    memcpy(g_aPreviousOverlaySprites, g_aOverlaySprites,
           (size_t)g_nOverlaySprites * sizeof(g_aOverlaySprites[0]));
    g_nPreviousOverlaySprites = g_nOverlaySprites;
    g_nOverlaySprites = 0;
    memcpy(g_asPreviousDrawnScales, g_asDrawnScales,
           sizeof(g_asPreviousDrawnScales));
    g_bPreviousDrawnScalesValid = g_bDrawnScalesValid;
}

/* Draw_3Space_Frame, just after transform_objects_to_your_view. */
void SdlSnapshotFlightTransform(void)
{
    if (!g_bFrameInterpolation || g_bInterpolatedPass)
        return;
    memcpy(g_aeTransformedClass, aeObjectClass, sizeof(g_aeTransformedClass));
    memcpy(g_aTransformedPositions, aShipPositionsArray,
           sizeof(g_aTransformedPositions));
}

/* Draw_3Space_Frame, just before reposition_fixed_child_objects. */
void SdlSnapshotFlightChildren(void)
{
    short obj;

    if (!g_bFrameInterpolation || g_bInterpolatedPass)
        return;
    memcpy(g_asChildScreenX, asObjectScreenXList, sizeof(g_asChildScreenX));
    memcpy(g_asChildScreenY, asObjectScreenYArray, sizeof(g_asChildScreenY));
    memcpy(g_asChildDistance, asObjDistancesTable, sizeof(g_asChildDistance));
    memcpy(g_aeDrawnClass, aeObjectClass, sizeof(g_aeDrawnClass));
    memcpy(g_asDrawnScales, asObjScreenScalesArray, sizeof(g_asDrawnScales));
    g_bDrawnScalesValid = 1;
    /* The thrusters place_exhaust_on_ships adds are children, which
       reposition_fixed_child_objects places from their parents. */
    for (obj = 0; obj < SPACE_OBJECT_COUNT; obj++) {
        g_abHiddenInBetween[obj] =
            aeObjectClass[obj] != OBJECT_CLASS_NULL &&
            aeObjectClass[obj] != OBJECT_CLASS_FIXED_OBJECT &&
            (g_aeTransformedClass[obj] == OBJECT_CLASS_NULL ||
             (asObjectScreenXList[obj] == (short)0x8001 &&
              memcmp(&aShipPositionsArray[obj], &g_aTransformedPositions[obj],
                     sizeof(FixedVector)) != 0));
    }
    g_bChildOffsetsValid = 1;
    SdlRecordDrawnFlightView();
    /* Nothing is drawn yet. */
    g_bStepViewBackgroundValid = CopyViewBuffer(g_abStepViewBackground, 0);
    g_stStepViewBuffer = stSpaceBufferViewport;
}

void SdlRecordDrawnFlightView(void)
{
    g_nDrawnView = nCameraViewMode;
    g_cDrawnViewObject = cViewObject;
}

/* RunSpaceFlight, after RenderSpaceViewFrame and before update_cockpit. */
void SdlCaptureFlightView(void)
{
    if (!g_bFrameInterpolation || stScreenView.pixels == 0)
        return;
    memcpy(g_abFlightViewScreen, stScreenView.pixels,
           sizeof(g_abFlightViewScreen));
    g_bFlightViewCaptured = 1;
}

/* The pilot's hand follows the stick in the flight cockpit only: the
   simulator's VDU overlaps it. */
static int PilotHandFollowsStick(void)
{
    return g_bFlightLoopStep && nCameraViewMode == 0 && bCockpitlessView == 0 &&
        nTrainSimActive == 0 && pCurrentPilotHandShapePtr != 0;
}

/* Leaves the present of a drawn step to ThrottleFrameAndDrawFps. flightLoop
   is set for RunSpaceFlight's own steps. */
void SdlDeferFlightFrame(int flightLoop)
{
    size_t pixel;

    g_bFlightFrameDeferred = g_bFrameInterpolation && g_bChildOffsetsValid &&
        (g_bFlightViewCaptured || !flightLoop) && stScreenView.pixels != 0;
    g_bFlightLoopStep = flightLoop != 0;
    g_bFlightViewCaptured = 0;
    g_nStepPresentsMade = 0;
    if (!g_bFlightFrameDeferred) {
        SdlClearViewOverlay();
        return;
    }
    if (!flightLoop) {
        memset(g_abFlightOverlayMask, 0, sizeof(g_abFlightOverlayMask));
        return;
    }
    memcpy(g_abFlightStepScreen, stScreenView.pixels,
           sizeof(g_abFlightStepScreen));
    for (pixel = 0; pixel < FLIGHT_SCREEN_PIXELS; pixel++)
        g_abFlightOverlayMask[pixel] =
            g_abFlightStepScreen[pixel] != g_abFlightViewScreen[pixel];
    /* The pilot's hand stays as the screen shows it: in-between frames
       draw it themselves, and animate_pilot knows what it last drew. */
    if (PilotHandFollowsStick()) {
        int x;
        int y;

        for (y = SDL_max(0, stPilotHandView.top);
             y <= SDL_min(SDL_PORT_FRAME_HEIGHT - 1, stPilotHandView.bottom); y++) {
            for (x = SDL_max(0, stPilotHandView.left);
                 x <= SDL_min(SDL_PORT_FRAME_WIDTH - 1, stPilotHandView.right); x++)
                g_abFlightOverlayMask[y * SDL_PORT_FRAME_WIDTH + x] = 0;
        }
    }
}

int SdlFlightFrameDeferred(void)
{
    return g_bFlightFrameDeferred;
}

static int SaveFlightState(void)
{
    size_t index;
    size_t offset;

    if (g_pSavedFlightState == 0) {
        for (index = 0; index < SDL_arraysize(g_aSavedFlightState); index++)
            g_nSavedFlightStateSize += g_aSavedFlightState[index].size;
        g_pSavedFlightState = malloc(g_nSavedFlightStateSize);
        if (g_pSavedFlightState == 0)
            return 0;
    }
    offset = 0;
    for (index = 0; index < SDL_arraysize(g_aSavedFlightState); index++) {
        memcpy(g_pSavedFlightState + offset, g_aSavedFlightState[index].data,
               g_aSavedFlightState[index].size);
        offset += g_aSavedFlightState[index].size;
    }
    return 1;
}

static void RestoreFlightState(void)
{
    size_t index;
    size_t offset;

    offset = 0;
    for (index = 0; index < SDL_arraysize(g_aSavedFlightState); index++) {
        memcpy(g_aSavedFlightState[index].data, g_pSavedFlightState + offset,
               g_aSavedFlightState[index].size);
        offset += g_aSavedFlightState[index].size;
    }
}

/* The eye's axes between steps (right, up and forward), unrounded: rounded
   to Q8, a slow turn's frames would turn by uneven amounts. */
static double g_aadPreciseEye[3][3];
static int g_bPreciseEye;

static int Lerp(int previous, int current, int alpha)
{
    return previous + (int)(((int64_t)current - previous) * alpha / 256);
}

static void LerpVector(FixedVector *current, const FixedVector *previous,
                       int alpha)
{
    current->x = Lerp(previous->x, current->x, alpha);
    current->y = Lerp(previous->y, current->y, alpha);
    current->z = Lerp(previous->z, current->z, alpha);
}

static int64_t LargestComponent(const FixedVector *vector)
{
    int64_t x = vector->x < 0 ? -(int64_t)vector->x : vector->x;
    int64_t y = vector->y < 0 ? -(int64_t)vector->y : vector->y;
    int64_t z = vector->z < 0 ? -(int64_t)vector->z : vector->z;

    return x > y ? (x > z ? x : z) : (y > z ? y : z);
}

static int64_t LargestDifference(const FixedVector *current,
                                 const FixedVector *previous)
{
    FixedVector difference;

    difference.x = current->x - previous->x;
    difference.y = current->y - previous->y;
    difference.z = current->z - previous->z;
    return LargestComponent(&difference);
}

/* How far an object can move in a step: its velocity before or after. */
static int64_t StepSpeed(int obj)
{
    int64_t speed;

    if (obj < 0 || obj >= SPACE_OBJECT_COUNT)
        return 0;
    speed = LargestComponent(&aShipVelocity[obj]);
    if (LargestComponent(&g_aPreviousVelocities[obj]) > speed)
        speed = LargestComponent(&g_aPreviousVelocities[obj]);
    return speed;
}

/* The eye follows the player, or in an external view the ship it watches
   or the target, and some views place it there without giving it a
   velocity of its own. */
static int64_t EyeStepSpeed(void)
{
    const int followed[] = {
        EYE_OBJECT, 0, cViewObject, nExternalViewShip, acShipTargetTable[0]
    };
    int64_t speed = 0;
    size_t index;

    for (index = 0; index < SDL_arraysize(followed); index++) {
        if (StepSpeed(followed[index]) > speed)
            speed = StepSpeed(followed[index]);
    }
    return speed;
}

/* Part of the way from one step's axis to the next, as long as the steps'
   axes make it there, so that the view keeps its scale. */
static void PreciseAxis(double *axis, const FixedVector *previous,
                        const FixedVector *current, int alpha)
{
    double t = alpha / 256.0;
    double from = sqrt((double)previous->x * previous->x +
                       (double)previous->y * previous->y +
                       (double)previous->z * previous->z);
    double to = sqrt((double)current->x * current->x + (double)current->y * current->y +
                     (double)current->z * current->z);
    double length;
    int component;

    axis[0] = previous->x + (current->x - previous->x) * t;
    axis[1] = previous->y + (current->y - previous->y) * t;
    axis[2] = previous->z + (current->z - previous->z) * t;
    length = sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);
    if (length > 0) {
        for (component = 0; component < 3; component++)
            axis[component] *= (from + (to - from) * t) / length;
    }
}

/* Moves each object part of the way back to its previous pose. Replaced
   objects, jumps and sharp turns show the step's pose. */
static void InterpolatePoses(int alpha)
{
    int64_t moved;
    int64_t speed;
    short obj;

    for (obj = 0; obj < SPACE_OBJECT_COUNT; obj++) {
        /* The eye is no object of its own: set_eye_direction_and_position
           gives it the player's or the camera's pose every step. A change
           of view, or of the object an external view watches, is a cut. */
        if (obj == EYE_OBJECT &&
            (g_nCapturedView != g_nDrawnView ||
             g_cCapturedViewObject != g_cDrawnViewObject))
            continue;
        if (obj != EYE_OBJECT &&
            (aeObjectClass[obj] == OBJECT_CLASS_NULL ||
             aeObjectClass[obj] != g_aePreviousClass[obj] ||
             aeObjectTypeList[obj] != g_aePreviousType[obj] ||
             aeObjectClass[obj] == OBJECT_CLASS_STAR ||
             aeObjectClass[obj] == OBJECT_CLASS_DUST ||
             aeObjectClass[obj] == OBJECT_CLASS_FIXED_OBJECT))
            continue;
        /* An explosion grows, and debris shrinks, by its animation's
           steps (animate_shape): its scale goes part of the way too. */
        if (obj != EYE_OBJECT)
            awObjectScales[obj] = (unsigned short)Lerp(
                g_awPreviousScales[obj], awObjectScales[obj], alpha);
        moved = LargestDifference(&aShipPositionsArray[obj],
                                  &g_aPreviousPositions[obj]);
        speed = obj == EYE_OBJECT ? EyeStepSpeed() : StepSpeed(obj);
        if (moved <= 3 * speed + 256)
            LerpVector(&aShipPositionsArray[obj], &g_aPreviousPositions[obj],
                       alpha);
        if (LargestDifference(&aShipFwdVec[obj], &g_aPreviousFwd[obj]) <=
                INTERPOLATION_MAX_TURN &&
            LargestDifference(&aShipRightVector[obj], &g_aPreviousRight[obj]) <=
                INTERPOLATION_MAX_TURN &&
            LargestDifference(&aShipUpVector[obj], &g_aPreviousUp[obj]) <=
                INTERPOLATION_MAX_TURN) {
            if (obj == EYE_OBJECT) {
                PreciseAxis(g_aadPreciseEye[0], &g_aPreviousRight[obj], &aShipRightVector[obj],
                            alpha);
                PreciseAxis(g_aadPreciseEye[1], &g_aPreviousUp[obj], &aShipUpVector[obj], alpha);
                PreciseAxis(g_aadPreciseEye[2], &g_aPreviousFwd[obj], &aShipFwdVec[obj], alpha);
                g_bPreciseEye = 1;
            }
            LerpVector(&aShipFwdVec[obj], &g_aPreviousFwd[obj], alpha);
            LerpVector(&aShipRightVector[obj], &g_aPreviousRight[obj], alpha);
            LerpVector(&aShipUpVector[obj], &g_aPreviousUp[obj], alpha);
        }
    }
}

int SdlBeginInterpolatedFlightFrame(int alpha)
{
    g_bPreciseEye = 0;
    if (!g_bFrameInterpolation || !SaveFlightState())
        return 0;
    if (g_bPreviousPosesValid && alpha < 256)
        InterpolatePoses(alpha);
    g_bInterpolatedPass = 1;
    return 1;
}

/* transform_objects_to_your_view between steps: the view position from the
   eye's unrounded axes, as dot_product takes it from the rounded ones. */
void SdlRefineViewPosition(const FixedVector *direction, FixedVector *view)
{
    double x = direction->x;
    double y = direction->y;
    double z = direction->z;

    if (!g_bPreciseEye)
        return;
    view->x = (int)((x * g_aadPreciseEye[0][0] + y * g_aadPreciseEye[0][1] +
                     z * g_aadPreciseEye[0][2]) / 256.0);
    view->y = (int)((x * g_aadPreciseEye[1][0] + y * g_aadPreciseEye[1][1] +
                     z * g_aadPreciseEye[1][2]) / 256.0);
    view->z = (int)((x * g_aadPreciseEye[2][0] + y * g_aadPreciseEye[2][1] +
                     z * g_aadPreciseEye[2][2]) / 256.0);
}

void SdlEndInterpolatedFlightFrame(void)
{
    g_bPreciseEye = 0;
    if (!g_bInterpolatedPass)
        return;
    g_bInterpolatedPass = 0;
    RestoreFlightState();
}

/* Where the mouse-steering pointer would be if the mouse moved now; 0 when
   the mouse is outside the window. */
static int LiveSteeringPointer(short *x, short *y)
{
    SDL_Window *window;
    int windowX;
    int windowY;
    int logicalX;
    int logicalY;

    SDL_PumpEvents();
    window = SDL_GetMouseFocus();
    if (window == 0)
        return 0;
    SDL_GetMouseState(&windowX, &windowY);
    if (!SdlMapWindowToLogical(window, windowX, windowY, &logicalX, &logicalY))
        return 0;
    logicalX = SDL_max(0, SDL_min(logicalX, 319));
    logicalY = SDL_max(0, SDL_min(logicalY, 199));
    if (bCockpitlessView != 0) {
        if (cCurrentCockpitView == 0)
            logicalY -= 10;
        else if (cCurrentCockpitView == 1)
            logicalY -= 25;
    }
    *x = (short)logicalX;
    *y = (short)logicalY;
    return 1;
}

/* The scene's scaled shapes, each part of the way from where the step
   before drew it, at the enhanced renderer's resolution where it draws. */
static void DrawViewOverlaySprites(int alpha)
{
    const ViewOverlaySprite *sprite;
    const ViewOverlaySprite *previous;
    int index;
    int match;
    int x;
    int y;
    short scale;

    for (index = 0; index < g_nOverlaySprites; index++) {
        sprite = &g_aOverlaySprites[index];
        previous = sprite;
        for (match = 0; match < g_nPreviousOverlaySprites; match++) {
            if (g_aPreviousOverlaySprites[match].id == sprite->id) {
                previous = &g_aPreviousOverlaySprites[match];
                break;
            }
        }
        /* In 256ths of a pixel. */
        x = previous->x * 256 + (sprite->x - previous->x) * alpha;
        y = previous->y * 256 + (sprite->y - previous->y) * alpha;
        scale = (short)Lerp(previous->scale, sprite->scale, alpha);
        if (!SdlRecordSpaceSprite(&stSpaceBufferViewport, x / 256.0f, y / 256.0f,
                                  sprite->shape, sprite->frame, 0, scale,
                                  sprite->flip))
            DrawSpriteScaled(&stSpaceBufferViewport,
                             (short)Lerp(previous->x, sprite->x, alpha),
                             (short)Lerp(previous->y, sprite->y, alpha),
                             sprite->shape, sprite->frame, 0, scale,
                             sprite->flip);
    }
}

/* The drawing half of RenderSpaceViewFrame at alpha/256 of the way from the
   previous step to this one, presented and then undone. */
void SdlDrawInterpolatedFlightFrame(int alpha)
{
    unsigned char *screen;
    size_t pixel;
    short obj;
    short pointerX;
    short pointerY;
    int passBufferSaved;

    if (!SdlBeginInterpolatedFlightFrame(alpha))
        return;
    /* The mouse-steering pointer follows the mouse between the steps too;
       the steps still steer from the mouse events as before. */
    if (g_bFlightLoopStep && bMouseCursorVisible == 1 &&
        LiveSteeringPointer(&pointerX, &pointerY)) {
        stMouseCursorState.x = pointerX;
        stMouseCursorState.y = pointerY;
    }
    transform_objects_to_your_view();
    for (obj = 0; obj < SPACE_OBJECT_COUNT; obj++) {
        if (aeObjectClass[obj] != OBJECT_CLASS_FIXED_OBJECT)
            continue;
        asObjectScreenXList[obj] = g_asChildScreenX[obj];
        asObjectScreenYArray[obj] = g_asChildScreenY[obj];
        asObjDistancesTable[obj] = g_asChildDistance[obj];
    }
    /* A planet, a star or dust at the scale the step drew it, part of the
       way from the step before's, before its children take theirs. */
    for (obj = 0; obj < SPACE_OBJECT_COUNT && g_bDrawnScalesValid; obj++) {
        if (aeObjectClass[obj] == OBJECT_CLASS_NULL ||
            aeObjectClass[obj] >= OBJECT_CLASS_EXPLOSION)
            continue;
        if (g_bPreviousDrawnScalesValid && g_bPreviousPosesValid &&
            aeObjectClass[obj] == g_aePreviousClass[obj] &&
            aeObjectTypeList[obj] == g_aePreviousType[obj])
            asObjScreenScalesArray[obj] = (short)Lerp(
                g_asPreviousDrawnScales[obj], g_asDrawnScales[obj], alpha);
        else
            asObjScreenScalesArray[obj] = g_asDrawnScales[obj];
    }
    reposition_fixed_child_objects();
    /* Hide what the step did not draw where it is now. The slot keeps its
       class, so no vacant-slot search takes it. */
    for (obj = 0; obj < SPACE_OBJECT_COUNT; obj++) {
        if (g_abHiddenInBetween[obj] ||
            (g_aeDrawnClass[obj] == OBJECT_CLASS_NULL &&
             aeObjectClass[obj] != OBJECT_CLASS_NULL))
            asObjectScreenXList[obj] = (short)0x8001;
    }
    sort_object_depth();
    SdlBeginSpaceFrame(pScreenViewGeometry, cScreenViewMode,
                       bCockpitlessView > 0, cPrimaryViewBufferColour);
    /* Draw on the view buffer as the step found it, clear or a jump's
       flash, and leave it as found. */
    passBufferSaved = CopyViewBuffer(g_abPassViewBuffer, 0);
    if (!g_bStepViewBackgroundValid ||
        g_stStepViewBuffer.pixels != stSpaceBufferViewport.pixels ||
        g_stStepViewBuffer.left != stSpaceBufferViewport.left ||
        g_stStepViewBuffer.top != stSpaceBufferViewport.top ||
        g_stStepViewBuffer.right != stSpaceBufferViewport.right ||
        g_stStepViewBuffer.bottom != stSpaceBufferViewport.bottom ||
        !CopyViewBuffer(g_abStepViewBackground, 1))
        clear_view_buffer();
    draw_sorted_objects_to_buffer();
    if (nCameraViewMode == 0)
        overlay_head_up_display();
    DrawViewOverlaySprites(alpha);
    /* What the scene drew over its view after drawing it, a zoom part of
       the way from the step before. */
    if (g_pszOverlaySubtitle != 0)
        print_subtitle(&stSpaceBufferViewport, g_nOverlaySubtitleColour,
                       g_pszOverlaySubtitle);
    if (g_bOverlayLogo)
        DrawTitleLogo((short)Lerp(g_nOverlayLogoFrom, g_nOverlayLogoTo, alpha),
                      g_nOverlayLogoY);
    if (g_pszOverlayZoomText != 0)
        DrawCenteredScaledIntroText(
            g_pszOverlayZoomText, g_nOverlayZoomX, g_nOverlayZoomY,
            (short)Lerp(g_nOverlayZoomFrom, g_nOverlayZoomTo, alpha));
    if (nTrainSimActive != 0) {
        SetTextContext(&stHudMessageTextContext);
        DrawArcadeScorePanel(10, 10);
    }
    RestoreCockpitExplosionIfVisible();
    dump_buffer_to_screen();
    if (nCameraViewMode == 0)
        RestoreTransientCockpitGraphics();
    if (passBufferSaved)
        CopyViewBuffer(g_abPassViewBuffer, 1);
    else
        ClearViewport(&stSpaceBufferViewport, cPrimaryViewBufferColour);
    /* What the step drew over its view, as it drew it. */
    screen = stScreenView.pixels;
    for (pixel = 0; pixel < FLIGHT_SCREEN_PIXELS; pixel++) {
        if (g_abFlightOverlayMask[pixel])
            screen[pixel] = g_abFlightStepScreen[pixel];
    }
    /* The pilot's hand follows the stick between the steps too, so that it
       does not lag behind it: the step's steering with the stick's now, as
       animate_pilot draws the step's. */
    if (PilotHandFollowsStick()) {
        SdlLiveJoystickSteering(&stRotationInput.x, &stRotationInput.y);
        animate_pilot();
    }
    SdlPresentCurrentFrame(stScreenView.pixels);
    SdlEndInterpolatedFlightFrame();
}

/* Presents the in-between frames due before the next step, the last at the
   step itself; a step presented several times shares the way among them. */
void SdlPresentInterpolatedFlightFrames(long deadline, long interval)
{
    Uint32 start;
    Uint32 now;
    long elapsed;
    int alpha;
    int first;
    int last;
    int frames;

    if (!g_bFlightFrameDeferred)
        return;
    first = g_nStepPresentsMade * 256 / g_nStepPresents;
    g_nStepPresentsMade++;
    last = g_nStepPresentsMade * 256 / g_nStepPresents;
    if (g_nStepPresentsMade >= g_nStepPresents)
        g_bFlightFrameDeferred = 0;
    frames = 0;
    for (;;) {
        now = SDL_GetTicks();
        if (frames > 0 && (long)(deadline - (long)now) <
                              (long)g_dwInterpolatedPresentMs)
            break;
        elapsed = (long)now + (long)g_dwInterpolatedPresentMs -
                  (deadline - interval);
        alpha = interval > 0 ? first + (int)(elapsed * (last - first) / interval)
                             : last;
        if (alpha < first)
            alpha = first;
        if (alpha > last)
            alpha = last;
        start = SDL_GetTicks();
        SdlDrawInterpolatedFlightFrame(alpha);
        g_dwInterpolatedPresentMs = SDL_GetTicks() - start;
        if (g_dwInterpolatedPresentMs < 1)
            g_dwInterpolatedPresentMs = 1;
        if (g_dwInterpolatedPresentMs > 50)
            g_dwInterpolatedPresentMs = 50;
        frames++;
        if (alpha >= last)
            break;
    }
    if (!g_bFlightFrameDeferred)
        SdlClearViewOverlay();
}
