/* SDL2 campaign and retail simulator host. Mission state, input, world updates,
 * flight dynamics, navigation and player weapons use the existing WC1 core. Mac
 * projection, cinematic cameras and object definitions live at this boundary. */
#include "wc1.h"
#include "swc.h"
#include "threedo.h"
#include "swc_objects.h"

#include <stdio.h>
#include <string.h>

typedef struct SwcFlightImages {
    SwcRasterImage *views;
    SwcBuffer exhaust;
    uint32_t count;
    int unavailable;
} SwcFlightImages;

enum SwcFlightScene {
    SWC_FLIGHT_TITLE,
    SWC_FLIGHT_DEATH,
    SWC_FLIGHT_EJECTION
};

enum { SWC_TITLE_CONTINUE = 3 };

static int swcFlightActive;
unsigned char aSwcWeaponAmmo[10][10]; /* Mac loadout byte +9 per slot. */
static int swcMouseAfterburner;
static int swcRightClickPending;
static Uint32 swcLastRightClick;
static int swcReleaseWeaponPending;
static int swcGunFirePending;
static int swcBothButtonsHeld;
static int swcJoystickSteering;
static int swcJoystickAfterburner;
static int swcJoystickClickPending;
static unsigned int swcJoystickButtons;
static Uint32 swcLastJoystickClick;

/* Borrowed only while SdlRunSwcMission owns these presentation resources. */
static SDL_Window *swcCinemaWindow;
static SDL_Renderer *swcCinemaRenderer;
static SwcCmf *swcCinemaCockpitCmf;
static const SwcCmf *swcCinemaSpaceCmf;
static SDL_Color *swcCinemaColors;
static SwcFlightImages *swcCinemaImages;
static SDL_Texture *swcRasterCanvas;
static SDL_Texture *swcCockpitTexture;
static int swcFlightCockpitModel = -1;
static SwcTextFont swcPauseFont;
static SDL_Texture *swcStarTextures[10];
static SDL_Rect swcStarBounds[10];
static int swcObjectDistances[SPACE_OBJECT_COUNT];
static int swcExhaustFrame = -1;
static short swcExhaustOffsets[SPACE_OBJECT_COUNT][3];
int nSwcCinemaResult;

static void SwcTransformObjectsToView(void);

/* CODE_02 generate_stars +0x38cc: eight dust particles in a 5,000-unit
 * volume, then seven stars using PLNT/1 frames 32..41. Random3DO's upper
 * bound is exclusive; WC1's generate_stars uses 1,400 and includes frame 42. */
static void SwcGenerateStars(void)
{
    FixedVector origin = {0};
    short object;
    short distance;
    short pitch;
    short yaw;

    for (object = 34; object < 49; object++) {
        if (object < 42) {
            distance = RandomBelowOrEqual(4999);
            start_dust(object, origin, distance,
                signed_random(distance) * 256, signed_random(distance) * 256);
        } else {
            aeObjectClass[object] = OBJECT_CLASS_STAR;
            pitch = signed_random(45);
            yaw = signed_random(45);
            copy_frame(EYE_OBJECT, 63);
            rotate_about_j(yaw, &aShipRightVector[63], &aShipFwdVec[63]);
            rotate_about_i(pitch, &aShipUpVector[63], &aShipFwdVec[63]);
            ScaleFixedVector(&aShipFwdVec[63], 15000 * 256, &aShipPositionsArray[object]);
            asObjectViewFrames[object] = (32 + RandomBelowOrEqual(9));
        }
    }
}

/* CODE_02 update_star_field +0x39f2. Retain the common hazard objects,
 * with the Mac's camera offset, respawn ranges and exclusive choices. */
static void SwcUpdateStarField(void)
{
    FixedVector cameraMotion;
    FixedVector viewMotion;
    FixedVector origin;
    int distance;
    int shift;
    short choice;
    short object;
    short pitch;
    short yaw;

    vPreviousStarFieldMotion = vStarFieldMotion;
    ScaleFixedVector(&aShipFwdVec[EYE_OBJECT], 200 * 256, &cameraMotion);
    ScaleFixedVector(&aShipVelocity[EYE_OBJECT], 20 * 256, &vStarFieldMotion);
    AddFixedVectors(&cameraMotion, &vStarFieldMotion, &vStarFieldMotion);
    ComputeVectorDelta(&vPreviousStarFieldMotion, &vStarFieldMotion, &origin);
    for (object = 34; object < 49; object++) {
        if (asObjectScreenXList[object] != (short)0x8001)
            continue;
        choice = RandomBelowOrEqual(6);
        if (pActiveHazardField == NULL) {
            if (aeObjectClass[object] == OBJECT_CLASS_ASTEROID ||
                (int)aeObjectClass[object] == 0x21 || aeObjectClass[object] == OBJECT_CLASS_NULL) {
                set_objects_data(object, OBJECT_TYPE_SPACE_DUST, -1);
                choice = 0;
            }
        } else if (object < 42) {
            extra_hazard(object);
        }
        if (aeObjectClass[object] == OBJECT_CLASS_STAR && choice == 0) {
            if (anObjectYawRotation[0] == 0 && anObjPitchRot[0] == 0)
                continue;
            copy_frame(EYE_OBJECT, 63);
            if (anObjPitchRot[0] != 0) {
                pitch = anObjPitchRot[0] < 0 ? -45 : 45;
                yaw = signed_random(45);
            } else {
                /* Random3DO(0,1) is zero, so pitch wins when both turn. */
                yaw = anObjectYawRotation[0] < 0 ? -45 : 45;
                pitch = signed_random(45);
            }
            rotate_about_i(pitch, &aShipUpVector[63], &aShipFwdVec[63]);
            rotate_about_j(yaw, &aShipRightVector[63], &aShipFwdVec[63]);
            ScaleFixedVector(&aShipFwdVec[63], 15000 * 256, &aShipPositionsArray[object]);
            asObjectViewFrames[object] = (32 + RandomBelowOrEqual(4));
            break;
        }
        if (aeObjectClass[object] == OBJECT_CLASS_DUST && choice < 2) {
            transform_to_objects_frame(&aShipVelocity[EYE_OBJECT], &viewMotion, EYE_OBJECT);
            ScaleFixedVector(&viewMotion, 10 * 256, &viewMotion);
            if (viewMotion.z < 0)
                distance = asObjectCollisionRadius[EYE_OBJECT] + RandomBelowOrEqual(141);
            else
                distance = asObjectCollisionRadius[EYE_OBJECT] * 2 + RandomBelowOrEqual(1249) +
                    RandomBelowOrEqual(SDL_max(0, (viewMotion.z >> 8) - 1)) * 2;
            shift = viewMotion.z <= 0 ? 512 : 256;
            start_dust(object, origin, distance,
                viewMotion.x + signed_random((distance >> 1)) * shift,
                viewMotion.y + signed_random((distance >> 1)) * shift);
            break;
        }
    }
    if (pActiveHazardField != NULL)
        update_hazards();
}

/* CODE_02 shrink_vector +0x57c8 and shrink +0x5828. The Mac always
 * halves once and repeats until every component is below 0xf00. */
static void SwcShrinkCameraVector(FixedVector *vector)
{
    do {
        vector->x >>= 1;
        vector->y >>= 1;
        vector->z >>= 1;
    } while (vector->x <= -0xf00 || vector->x >= 0xf00 ||
             vector->y <= -0xf00 || vector->y >= 0xf00 ||
             vector->z <= -0xf00 || vector->z >= 0xf00);
}

/* CODE_04 point_at +0x1aa4, using the Mac vector reduction above. */
static void SwcPointCameraAt(short object, FixedVector point)
{
    FixedVector direction;

    ComputeVectorDelta(&aShipPositionsArray[object], &point, &direction);
    SwcShrinkCameraVector(&direction);
    aShipFwdVec[object] = direction;
    fix_objects_ijk(object);
}

/* CODE_02 battle_view +0x58f6. Same fleet-centre calculation as WC1's
 * SetFleetOverviewView, but Mac point_at uses a different reduction limit. */
static void SwcBattleView(void)
{
    FixedVector centre = {0};
    FixedVector orientation = {255, 255, 255};
    FixedVector offset;
    int ships = 0;
    int maximumRange = 1200 * 256;
    int playerRange = maximumRange;
    int distance;
    int object;

    for (object = 0; object < 10; object++) {
        if (aeObjectClass[object] >= OBJECT_CLASS_SHIP)
            ships++;
    }
    if (ships > 1) {
        for (object = 0; object < 10; object++) {
            if (aeObjectClass[object] >= OBJECT_CLASS_SHIP) {
                centre.x += aShipPositionsArray[object].x / ships;
                centre.y += aShipPositionsArray[object].y / ships;
                centre.z += aShipPositionsArray[object].z / ships;
            }
        }
        for (object = 9; object >= 0; object--) {
            if (aeObjectClass[object] < OBJECT_CLASS_SHIP)
                continue;
            ComputeVectorDelta(&centre, &aShipPositionsArray[object], &offset);
            distance = Vector_magnitude(&offset);
            maximumRange = SDL_max(maximumRange, distance);
            if (object == 0)
                playerRange = distance;
        }
        if (maximumRange <= 8000 * 256)
            playerRange = maximumRange;
    } else {
        position_relative_ijk(&centre, 0, 400, 400, 400);
    }
    distance = (playerRange >> 3) * 9 + 700 * 256;
    aShipPositionsArray[63] = centre;
    aShipRightVector[63] = orientation;
    aShipUpVector[63] = orientation;
    SwcPointCameraAt(63, aShipPositionsArray[0]);
    ScaleFixedVector(&aShipRightVector[63], distance >> 2, &offset);
    AddFixedVectors(&aShipPositionsArray[63], &offset, &aShipPositionsArray[63]);
    ScaleFixedVector(&aShipUpVector[63], 150 * 256, &offset);
    AddFixedVectors(&aShipPositionsArray[63], &offset, &aShipPositionsArray[63]);
    ScaleFixedVector(&aShipFwdVec[63], distance, &offset);
    AddFixedVectors(&aShipPositionsArray[63], &offset, &aShipPositionsArray[63]);
    aShipPositionsArray[EYE_OBJECT] = aShipPositionsArray[63];
    aShipRightVector[EYE_OBJECT] = orientation;
    aShipUpVector[EYE_OBJECT] = orientation;
    SwcPointCameraAt(EYE_OBJECT,
        maximumRange < 10000 * 256 ? centre : aShipPositionsArray[0]);
}

/* CODE_02 set_eye_direction_and_position +0x25d8, views 4 and 14.
 * Keep the shared cockpit/autopilot cases; scene view 16 has its own updater. */
void SdlUpdateSwcFlightCamera(void)
{
    FixedVector direction;
    FixedVector destination;
    FixedVector delta;

    if (nCameraViewMode == 14) {
        SwcBattleView();
    } else if (nCameraViewMode == 4) {
        if (aeObjectClass[cViewObject] != OBJECT_CLASS_NULL) {
            ComputeVectorDelta(&aShipPositionsArray[EYE_OBJECT],
                &aShipPositionsArray[cViewObject], &direction);
            destination = aShipFwdVec[0];
            SetVectorFixedPoint(&destination,
                (bAlternateChaseView ? -500 : -700));
            AddFixedVectors(&destination, &aShipPositionsArray[cViewObject], &destination);
            ComputeVectorDelta(&aShipPositionsArray[EYE_OBJECT], &destination, &delta);
            divide_vector(&delta, (bAlternateChaseView ? 7 : 25) * 256,
                &aShipVelocity[EYE_OBJECT]);
            SwcShrinkCameraVector(&direction);
            aShipFwdVec[EYE_OBJECT] = direction;
            fix_objects_ijk(EYE_OBJECT);
            nEyeRollTargetValue = match_roll_orientation(EYE_OBJECT, cViewObject);
            if (nEyeRollTargetValue != 0) {
                if (abs(nEyeRollTargetValue) < 5) {
                    aShipUpVector[EYE_OBJECT] = aShipUpVector[0];
                    nEyeRollTargetValue = 0;
                } else {
                    nEyeRollRate = 4;
                    rotate_eye_to_goal();
                    rotate_object(EYE_OBJECT);
                }
            }
        }
        AddFixedVectors(&aShipPositionsArray[EYE_OBJECT], &aShipVelocity[EYE_OBJECT],
            &aShipPositionsArray[EYE_OBJECT]);
    } else {
        set_eye_direction_and_position();
    }
}

/* CODE_01 DoViewsMenu +0x3052 and process_player_input: Y/D/F select
 * cockpit/battle/chase. CODE_02 new_view +0x3190 supplies initial placement. */
static void SwcSelectFlightView(int view)
{
    FixedVector offset;

    nCameraViewMode = view;
    cViewObject = 0;
    cCurrentCockpitView = view == 0 ? 0 : 4;
    asObjectCollisionRadius[EYE_OBJECT] = MaxShort(10, asObjectCollisionRadius[0]);
    if (view == 4) {
        /* The actual case-4 target is +0x35ba: -0x4b000, or 1,200
         * units behind the ship. Ghidra's decompiler misreads this case. */
        ScaleFixedVector(&aShipFwdVec[0], -1200 * 256, &offset);
        AddFixedVectors(&aShipPositionsArray[0], &offset, &aShipPositionsArray[EYE_OBJECT]);
        aShipUpVector[EYE_OBJECT] = aShipUpVector[0];
        aShipFwdVec[EYE_OBJECT] = offset;
        fix_objects_ijk(EYE_OBJECT);
    }
    zero_vector(&aShipVelocity[EYE_OBJECT]);
    remove_nav_pointer();
    SdlUpdateSwcFlightCamera();
    swcExhaustFrame = -1;
    SwcGenerateStars();
}

static void SwcSetObjectData(ObjectTypeData saved[OBJECT_TYPE_COUNT])
{
    /* CODE_08 +0x0286/+0x47cc. The shared runtime has the same object IDs
       through 57, but packed seven-byte loadouts. */
    int type;

    memcpy(saved, aObjectTypeData, sizeof(aObjectTypeData));
    memcpy(aObjectTypeData, swcObjectDefinitions, sizeof(aObjectTypeData));
    for (type = 0; type < 22; type++) {
        ObjectTypeData *data = &aObjectTypeData[type];

        data->lifetime = swcShipFuel[type];
        data->weaponLoadout[0] = swcWeaponCounts[type];
        memcpy(data->weaponLoadout + 1, swcWeaponLoadouts[type],
               sizeof(swcWeaponLoadouts[type]));
    }
}

int SdlSwcFlightActive(void)
{
    return swcFlightActive;
}

SDL_Texture *SdlCreateSwcTexture(SDL_Renderer *renderer,
                                  const SwcBuffer *set, uint32_t index,
                                  const SDL_Color colors[256])
{
    SwcFrame frame;
    SDL_Surface *surface;
    SDL_Texture *texture = NULL;
    uint8_t *pixels;
    uint32_t *row;
    SDL_Color color;
    int x;
    int y;

    if (SwcGetFramePtr(set, index, &frame) != 0)
        return NULL;
    if (frame.width == 0 || frame.height == 0) {
        SDL_SetError("Empty SWC flight image");
        return NULL;
    }
    if (frame.encoding == SWC_FRAME_ARGB) {
        row = SDL_malloc((size_t)frame.width * frame.height * 4);
        if (row == NULL) {
            SDL_OutOfMemory();
            return NULL;
        }
        if (SwcDecodeArgbFrame(&frame, row, (size_t)frame.width * frame.height) == 0)
            texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
                SDL_TEXTUREACCESS_STATIC, frame.width, frame.height);
        if (texture != NULL &&
            (SDL_UpdateTexture(texture, NULL, row, frame.width * 4) != 0 ||
             SdlSetSwcPremultipliedBlend(texture) != 0)) {
            SDL_DestroyTexture(texture);
            texture = NULL;
        }
        SDL_free(row);
        return texture;
    }
    pixels = SDL_malloc((size_t)frame.width * frame.height);
    if (pixels == NULL) {
        SDL_OutOfMemory();
        return NULL;
    }
    if (SwcDecodeFrame(&frame, pixels, (size_t)frame.width * frame.height) != 0) {
        SDL_free(pixels);
        return NULL;
    }
    surface = SDL_CreateRGBSurfaceWithFormat(0, frame.width, frame.height,
                                             32, SDL_PIXELFORMAT_ARGB8888);
    if (surface != NULL) {
        for (y = 0; y < frame.height; y++) {
            row = (uint32_t *)((uint8_t *)surface->pixels + y * surface->pitch);
            for (x = 0; x < frame.width; x++) {
                color = colors[pixels[y * frame.width + x]];
                row[x] = pixels[y * frame.width + x] == 0 ? 0 :
                    UINT32_C(0xff000000) | (uint32_t)color.r << 16 |
                    (uint32_t)color.g << 8 | color.b;
            }
        }
        texture = SDL_CreateTextureFromSurface(renderer, surface);
        if (texture != NULL)
            SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
        SDL_FreeSurface(surface);
    }
    SDL_free(pixels);
    return texture;
}

static int SwcLoadFlightImages(const SwcCmf *cockpit, const SwcCmf *space,
                                enum ObjectType type, SwcFlightImages *images)
{
    SwcBuffer set = {0};
    const SwcCmf *cmf;
    char chunkType[5];
    uint32_t chunk = 1;
    uint32_t expected = 0;
    uint32_t count;
    uint32_t index;
    size_t entry;
    SwcFrame frame;
    int result = -1;

    if (images->views != NULL || images->unavailable)
        return 0;
    cmf = space;
    SDL_strlcpy(chunkType, "OBJT", sizeof(chunkType));
    /* CODE_08 get_Mac_mem +0x0050..+0x022c, followed by CODE_03
       init_3Space_objects aliases. Mac OBJT IDs differ from WC1 packets. */
    switch (type) {
    case OBJECT_TYPE_THRUSTERS: chunk = 1; expected = 20; break;
    /* Retail CODE_03 init_3Space_objects +0x0b34/+0x0b42 gives the
       capital ships' flak (fire_flack) the laser's shape and animation. */
    case OBJECT_TYPE_LASER_CANNON:
    case OBJECT_TYPE_TURRET: chunk = 7; expected = 4; break;
    case OBJECT_TYPE_NEUTRON_PARTICLE_GUN:
        cmf = cockpit; chunk = 9; expected = 6; break;
    case OBJECT_TYPE_MASS_DRIVER_CANNON: chunk = 8; expected = 3; break;
    case OBJECT_TYPE_EXPLOSION0: chunk = 2; expected = 15; break;
    case OBJECT_TYPE_EXPLOSION1: chunk = 3; expected = 20; break;
    case OBJECT_TYPE_EXPLOSION2: chunk = 4; expected = 22; break;
    case OBJECT_TYPE_LASER_SPARK: chunk = 10; expected = 6; break;
    /* CODE_04 unwarp +0x6072..+0x6092 and warp +0x6152..+0x6172 load
       OBJT/15 into the jump flash's shape (0x2e2e = 57 * 0xcc + 0xc2). */
    case OBJECT_TYPE_HYPERSPACE_JUMP_FLASH: chunk = 15; expected = 10; break;
    case OBJECT_TYPE_RED_SPARK: chunk = 12; expected = 4; break;
    case OBJECT_TYPE_BLUE_SPARK: chunk = 11; expected = 4; break;
    case OBJECT_TYPE_SPARK_TRAIL: chunk = 13; expected = 8; break;
    case OBJECT_TYPE_DEBRIS_METAL_SHEET:
    case OBJECT_TYPE_DEBRIS_WING: chunk = 6; expected = 29; break;
    case OBJECT_TYPE_DEBRIS_SHIP_GIRDER_CHUNK:
    case OBJECT_TYPE_DEBRIS_SHIP_TUBING:
    case OBJECT_TYPE_DEBRIS_GLASS:
    case OBJECT_TYPE_DEBRIS_O_RING:
    case OBJECT_TYPE_DEBRIS_PIPE: chunk = 5; expected = 33; break;
    case OBJECT_TYPE_SPACE_MINE:
        cmf = cockpit; chunk = 16; expected = 14; break;
    case OBJECT_TYPE_EJECTED_PILOT:
        /* CODE_14 ejection_sequence +0x07d0 requests CKPT/17, which is
         * absent from the demo's CMFs. Keep the pilot's physics/camera
         * when that art is missing; never substitute a different shape. */
        SDL_strlcpy(chunkType, "CKPT", sizeof(chunkType));
        chunk = 17;
        expected = 13;
        for (entry = 0; entry < space->chunkCount; entry++) {
            if (space->chunks[entry].id == chunk &&
                memcmp(space->chunks[entry].type, chunkType, 4) == 0)
                break;
        }
        if (entry == space->chunkCount) {
            cmf = cockpit;
            for (entry = 0; entry < cockpit->chunkCount; entry++) {
                if (cockpit->chunks[entry].id == chunk &&
                    memcmp(cockpit->chunks[entry].type, chunkType, 4) == 0)
                    break;
            }
            if (entry == cockpit->chunkCount) {
                fprintf(stderr, "SWC ejection pilot artwork CKPT/17 is absent from the demo data\n");
                images->unavailable = 1;
                return 0;
            }
        }
        break;
    /* CODE_04 load_ship +0x04d2..+0x054e loads the two asteroid sets;
       CODE_05 set_objects_data +0x02b0 assigns the first set to rock fragments. */
    case OBJECT_TYPE_ASTEROID1:
    case OBJECT_TYPE_ASTEROID3:
    case OBJECT_TYPE_ASTEROID5:
    case OBJECT_TYPE_ROCK_CHUNK: chunk = 17; expected = 12; break;
    case OBJECT_TYPE_ASTEROID2:
    case OBJECT_TYPE_ASTEROID4:
    case OBJECT_TYPE_ASTEROID6: chunk = 18; expected = 12; break;
    default:
        if (type >= OBJECT_TYPE_SWC_WRECKAGE_BASE && type < OBJECT_TYPE_COUNT) {
            SDL_strlcpy(chunkType, "DBRS", sizeof(chunkType));
            chunk = type - OBJECT_TYPE_SWC_WRECKAGE_BASE + 1;
            expected = 12;
        } else if (type >= OBJECT_TYPE_DUMB_FIRE_MISSILE &&
            type <= OBJECT_TYPE_IMAGE_RECOGNITION_MISSILE) {
            SDL_snprintf(chunkType, sizeof(chunkType), "MS%02d",
                         type - OBJECT_TYPE_DUMB_FIRE_MISSILE);
            expected = 22;
        } else if (aObjectTypeData[type].objectClass >= OBJECT_CLASS_SHIP) {
            cmf = aObjectTypeData[type].objectClass == OBJECT_CLASS_CAPITAL_SHIP ?
                space : cockpit;
            SDL_snprintf(chunkType, sizeof(chunkType), "%s%02d",
                         cmf == space ? "SH" : "ST", type);
            expected = 37;
        } else {
            return SDL_SetError("Unsupported SWC flight object type %d", type);
        }
        break;
    }
    if (SwcCMGetChunk(cmf, chunkType, chunk, &set) != 0)
        return -1;
    if (SwcGetFrameCount(&set, &count) != 0)
        goto done;
    /* Some shape sets carry an extra frame, which retail ignores, and the
     * 3DO's spark trail has only the four frames its animation shows; accept
     * those counts and still validate every frame. */
    if (count != expected && !(expected == 37 && count == 38) &&
        !(type == OBJECT_TYPE_SWC_WRECKAGE_BASE + 1 && count == 15) &&
        !(type == OBJECT_TYPE_SPARK_TRAIL && count == 4)) {
        SDL_SetError("Unexpected SWC frame count in %s/%u", chunkType, chunk);
        goto done;
    }
    images->views = SDL_calloc(count, sizeof(*images->views));
    if (images->views == NULL) {
        SDL_OutOfMemory();
        goto done;
    }
    images->count = count;
    for (index = 0; index < count; index++) {
        if (SwcGetFramePtr(&set, index, &frame) != 0)
            goto done;
        /* The final red-spark frame is intentionally empty. */
        if (frame.width == 0 || frame.height == 0)
            continue;
        if (SdlLoadSwcRasterImage(&set, index, &images->views[index]) != 0)
            goto done;
    }
    /* load_ship +0x0638 loads STxx/MSxx chunk 3 from Spaceflight.CMF.
       Its offsets and six-word exhaust records remain little endian on Mac. */
    if (aObjectTypeData[type].objectClass == OBJECT_CLASS_SHIP ||
        aObjectTypeData[type].objectClass == OBJECT_CLASS_MISSILE) {
        short *words;
        size_t word;
        size_t cursor;
        size_t views = SDL_min(count, 37);

        if (SwcCMGetChunk(space, chunkType, 3, &images->exhaust) != 0)
            goto done;
        if (images->exhaust.size % 2 != 0 || images->exhaust.size < views * 2) {
            SDL_SetError("Truncated SWC exhaust table %.4s", chunkType);
            goto done;
        }
        words = (short *)images->exhaust.data;
        for (word = 0; word < images->exhaust.size / 2; word++) {
            unsigned short value = images->exhaust.data[word * 2] |
                (unsigned short)images->exhaust.data[word * 2 + 1] << 8;
            words[word] = (short)value;
        }
        for (index = 0; index < views; index++) {
            if (words[index] == -1)
                continue;
            if (words[index] < (short)(views * 2) || (words[index] & 1) != 0)
                goto invalidExhaust;
            cursor = (unsigned short)words[index] / 2;
            for (;;) {
                if (cursor >= images->exhaust.size / 2)
                    goto invalidExhaust;
                if (words[cursor] == -1)
                    break;
                if (images->exhaust.size / 2 - cursor < 6 ||
                    words[cursor] < 0 || words[cursor] > 3 || words[cursor + 1] < 0)
                    goto invalidExhaust;
                cursor += 6;
            }
        }
        aObjectTypeData[type].animation = images->exhaust.data;
    }
    result = 0;
done:
    SDL_free(set.data);
    return result;
invalidExhaust:
    SDL_SetError("Invalid SWC exhaust record %.4s", chunkType);
    goto done;
}

/* Retail initialize_cockpit 0x01030964 and GameMode 0x01037046:
 * select PCShipV00..05 and clut 251..256; player type 10 uses cockpit 5.
 * Indexed space images also acquire the selected palette when cached. */
static int SwcInitializeCockpit(int model, const char *resourceFork)
{
    SwcBuffer set = {0};
    char path[PATH_MAX];
    char relative[64];
    char chunkType[5];
    int object;
    uint32_t frame;

    if (model == OBJECT_TYPE_DRALTHI)
        model = 5;
    if (model < 0 || model > 5)
        return SDL_SetError("Unsupported SWC cockpit model %d", model);
    if (model != swcFlightCockpitModel) {
        SdlFreeSwcCockpit();
        SDL_DestroyTexture(swcCockpitTexture);
        swcCockpitTexture = NULL;
        swcFlightCockpitModel = -1;
        swcExhaustFrame = -1;
        SwcCMClose(swcCinemaCockpitCmf);
        for (object = 0; object < OBJECT_TYPE_COUNT; object++) {
            for (frame = 0; frame < swcCinemaImages[object].count; frame++)
                SdlFreeSwcRasterImage(&swcCinemaImages[object].views[frame]);
            SDL_free(swcCinemaImages[object].views);
            if (swcCinemaImages[object].exhaust.data != NULL) {
                aObjectTypeData[object].animation = NULL;
                SDL_free(swcCinemaImages[object].exhaust.data);
            }
            SDL_zero(swcCinemaImages[object]);
        }
        for (frame = 0; frame < SDL_arraysize(swcStarTextures); frame++) {
            SDL_DestroyTexture(swcStarTextures[frame]);
            swcStarTextures[frame] = NULL;
        }
        SDL_snprintf(relative, sizeof(relative), "CMFs/PCShipV%02d.CMF", model);
        if (!SdlResolvePath(relative, path, sizeof(path)) ||
            SwcCMOpen(path, swcCinemaCockpitCmf) != 0 ||
            (!SwcUsing3doArchive() &&
             SwcReadPalette(resourceFork, 251 + model, swcCinemaColors) != 0))
            return -1;
        /* Mac simulator chunks retain the Hornet's PC00 tag; the 3DO's are
         * pcship.v04's own. */
        SDL_snprintf(chunkType, sizeof(chunkType), "PC%02d",
                     model == 4 && !SwcUsing3doArchive() ? 0 : model);
        if (SwcCMGetChunk(swcCinemaCockpitCmf, chunkType, 1, &set) != 0)
            return -1;
        swcCockpitTexture = SdlCreateSwcTexture(swcCinemaRenderer, &set, 0, swcCinemaColors);
        SDL_free(set.data);
        if (swcCockpitTexture == NULL)
            return -1;
        swcFlightCockpitModel = model;
    }
    return SdlInitSwcCockpit(swcCinemaRenderer, swcCinemaCockpitCmf,
        swcCinemaSpaceCmf, swcCinemaColors, swcRasterCanvas, model);
}

static void SwcInitCharacters(void)
{
    ResetCampaignData();
    /* CODE_07 InitCharacters +0x13fc copies ARMSTRONG / MAVERICK from
     * the ninth pilot record at expanded DATA/0 +0x2a70. */
    SDL_strlcpy(stCampaignState.currentPilot->name, "ARMSTRONG",
                sizeof(stCampaignState.currentPilot->name));
    SDL_strlcpy(stCampaignState.currentPilot->callsign, "MAVERICK",
                sizeof(stCampaignState.currentPilot->callsign));
}

static int SwcStartMissionShips(void)
{
    short records[9];
    short record;
    short count = 1;
    short index;
    short prior;
    short slot;

    records[0] = stCurrentMissionHeader.playerMissionShip;
    for (index = 0; index < 8; index++) {
        record = stCurrentMissionHeader.initialMissionShips[index];
        if (record < 0)
            continue;
        if (!is_alive(aMissionShips[record].behaviour.pilot) || find_ships_sphere(record) != -1)
            continue;
        for (prior = 0; prior < count && records[prior] != record; prior++) {
        }
        if (prior != count)
            continue;
        if ((int)aMissionShips[record].type < 0 ||
            (aObjectTypeData[aMissionShips[record].type].objectClass < OBJECT_CLASS_SHIP &&
             aMissionShips[record].type != OBJECT_TYPE_ASTEROID_FIELD &&
             aMissionShips[record].type != OBJECT_TYPE_MINE_FIELD))
            return SDL_SetError("Unsupported SWC entry-nav object");
        records[count++] = record;
    }
    memset(aeObjectClass, 0, sizeof(aeObjectClass));
    memset(asObjectCounterArray, 0xff, sizeof(asObjectCounterArray));
    memset(anObjPitchRot, 0, sizeof(anObjPitchRot));
    memset(anObjectYawRotation, 0, sizeof(anObjectYawRotation));
    memset(anObjectRollRotationList, 0, sizeof(anObjectRollRotationList));
    memset(acPlayerComponentDamageList, 0, sizeof(acPlayerComponentDamageList));
    clear_cockpit_damage();
    memset(acObjCollisionGraceTicks, 0, sizeof(acObjCollisionGraceTicks));
    memset(nShipMissionIndices, 0xff, sizeof(nShipMissionIndices));
    memset(abHazardObjects, 0xff, sizeof(abHazardObjects));
    memset(acShipSpawnNavPt, 0xff, sizeof(acShipSpawnNavPt));
    memset(acTurnRegulatorsArray, 0, sizeof(acTurnRegulatorsArray));
    memset(acTurnIntervalArray, 0, sizeof(acTurnIntervalArray));
    memset(apObjShapeArray, 0, sizeof(apObjShapeArray));
    pActiveHazardField = NULL;
    nCurrentHazardFieldTotal = 0;
    nActiveHazards = 0;
    nYourWingman = -1;
    nCarrierMissionShipIndexValue = -1;
    nPlayerKillTotal = 0;
    nWingmanKillCount = 0;
    nMissionMedalScoreValue = stCampaignState.missionScore = 0;
    nCurrentWingmanKilledThisMission = 0;
    /* CODE_09 GameFlow +0x1ba6..+0x1bc6 resets pending postflight events.
     * These globals are outside ResetCampaignData's campaign template. */
    nPostSeriesSequence = -1;
    nPendingMedalIndex = -1;
    bPlayerEjectedThisMission = 0;
    bPromotionPending = 0;
    bOfficeVisitPending = 0;
    bPlayerShipTypeChanged = 0;
    bRadioSilence = 0;
    clear_message_time();
    nEnemySighting = 0x7fff;
    nTargetLockMode = 0;
    bEngageAllowed = 0;
    nAutoEngageTimer = -1;
    nCommSpeakerObject = -1;
    bIntroSecondaryScene = 0;
    nCurrentNavigationPoint = stCurrentMissionHeader.entryNavPoint;
    stCampaignState.playerShipType = aMissionShips[stCurrentMissionHeader.playerMissionShip].type;
    bInitialFormationSetup = 1;
    for (index = 0; index < count; index++) {
        record = records[index];
        if (index == 0) {
            aMissionShips[record].navPoint = nCurrentNavigationPoint;
            set_objects_data(0, aMissionShips[record].type, -1);
            Set_up_ship_info(0, record, -1);
            slot = 0;
        } else {
            /* Both originals use init_ship: it registers hazards without
             * taking a ship slot, checks pilot survival and gracefully stops
             * spawning when all nine non-player ship slots are occupied. */
            slot = init_ship(record, nCurrentNavigationPoint);
            if (slot < 0)
                continue;
            if (nYourWingman == -1 && is_team_member(record) &&
                aiPilotLevel[slot] > 4 && aiPilotLevel[slot] < 14)
                nYourWingman = slot;
        }
        asObjectScreenXList[slot] = 0x8001;
        if (aMissionShips[record].type == OBJECT_TYPE_TIGERS_CLAW)
            nCarrierMissionShipIndexValue = record;
    }
    bInitialFormationSetup = 0;
    Build_objective_list();
    /* The shared action-sphere setup applies entry triggers, wave selection
     * and hazards as well as ships. Reuse it for the starting nav too. */
    set_up_action_sphere(stCurrentMissionHeader.entryNavPoint);
    count = 1;
    for (index = 1; index < 10; index++) {
        if (aeObjectClass[index] != OBJECT_CLASS_NULL) {
            count = index + 1;
            if (nYourWingman == -1 && is_team_member(nShipMissionIndices[index]) &&
                aiPilotLevel[index] > 4 && aiPilotLevel[index] < 14)
                nYourWingman = index;
        }
    }
    for (index = 0; index < ACTIVE_MISSION_SHIP_COUNT; index++) {
        if (aMissionShips[index].type == OBJECT_TYPE_TIGERS_CLAW) {
            nCarrierMissionShipIndexValue = index;
            break;
        }
    }
    initialize_direction_view_frames();
    nNavPointerObject = -1;
    nCameraViewMode = 0;
    bAlternateChaseView = 0;
    cViewObject = 0;
    cCurrentCockpitView = 0;
    nCannedSceneMode = 0;
    nCurrentSpaceFrameValue = 0;
    swcExhaustFrame = -1;
    nRenderedSpaceFrame = 0;
    bCurrentPlayerDestroyed = 0;
    /* Title combat disables damage; restore the launcher's cheat choice
     * whenever New Game recreates the mission. */
    bPlayerVulnerable = nOriginDevUnlock == 0;
    bPlayerCollisionResponse = nOriginDevUnlock == 0;
    bPlayerCollisionsEnabled = 1;
    bLandingAuthorized = 0;
    nPlayerCollisionObject = -1;
    nInFlightMusicActive = 0;
    nArcadeState = 0;
    nTrainSimActive = 0;
    nExternalViewShip = -1;
    nTargetLockCountdown = -1;
    bTargetLockAcquired = 0;
    bTargetLockReadoutDirty = 0;
    memset(aCockpitHudMessageSlotsTable, 0, sizeof(aCockpitHudMessageSlotsTable));
    memset(acVduModeStackDepth, 0, sizeof(acVduModeStackDepth));
    memset(ausVduModeStack, 0, sizeof(ausVduModeStack));
    ausVduModeStack[0] = 1;
    acVduModeStackDepth[1] = 0;
    /* CODE_03 init_vdus +0x0918 starts the right VDU in target mode. */
    ausVduModeStack[8] = 3;
    ResetCommMenuChoices(0);
    SetPendingMenuAction(0);
    nScreenWidth = SWC_FRAME_WIDTH;
    copy_frame(0, EYE_OBJECT);
    aShipPositionsArray[EYE_OBJECT] = aShipPositionsArray[0];
    asObjectCollisionRadius[EYE_OBJECT] = asObjectCollisionRadius[0];
    SwcGenerateStars();
    return count;
}

static void SwcResetFlightInput(void)
{
    FlushInputEvents();
    SDL_zero(stPreviousFlightInput);
    bHostPrimaryMouseButton = 0;
    bHostSecondaryMouseButton = 0;
    bCurrentKey = SCAN_NONE;
    cPreviousKey = SCAN_NONE;
    stRotationInput.x = 0;
    stRotationInput.y = 0;
    stRotationInput.z = 0;
    bFlightRollLatch = 0;
    bMouseCursorVisible = 0;
    bMouseAfterburnerControl = 0;
    nMouseYawInput = 0;
    nMousePitchInput = 0;
    swcMouseAfterburner = 0;
    swcRightClickPending = 0;
    swcReleaseWeaponPending = 0;
    swcGunFirePending = 0;
    swcBothButtonsHeld = 0;
    swcJoystickSteering = 0;
    swcJoystickAfterburner = 0;
    swcJoystickClickPending = 0;
    swcJoystickButtons = 0;
    SdlEndJoystickSpaceflight();
}

static void SwcCentreFlightMouse(void)
{
    SwcResetFlightInput();
    nHostMouseMessageX = (stSpaceBufferViewport.left + stSpaceBufferViewport.right) / 2;
    nHostMouseMessageY = (stSpaceBufferViewport.top + stSpaceBufferViewport.bottom) / 2;
    WarpMouseTo(nHostMouseMessageX, nHostMouseMessageY);
    bMouseCursorVisible = 1;
}

/* The Mac menus' key equivalents use Command; as for the option shortcuts
   (swc_options.c), other platforms use Control. */
static int SwcMenuShortcut(Uint16 modifiers)
{
#ifdef __APPLE__
    return (modifiers & KMOD_GUI) != 0;
#else
    return (modifiers & KMOD_CTRL) != 0;
#endif
}

static int SwcCharacterHeld(const Uint8 *keys, SDL_Keycode character)
{
    SDL_Scancode code = SDL_GetScancodeFromKey(character);

    return code != SDL_SCANCODE_UNKNOWN && keys[code];
}

/* CODE_01 SetGInputForChar +0x3ec4: present SWC's flight keys as the WC1
 * keys the shared input code reads, and leave out WC1's other keys. */
static void SwcTranslateFlightKeys(const Uint8 *keys, Uint8 translated[SDL_NUM_SCANCODES])
{
    memset(translated, 0, SDL_NUM_SCANCODES);
    translated[SDL_SCANCODE_UP] = keys[SDL_SCANCODE_UP] || keys[SDL_SCANCODE_KP_8] ||
        SwcCharacterHeld(keys, SDLK_i) || SwcCharacterHeld(keys, SDLK_8);
    translated[SDL_SCANCODE_DOWN] = keys[SDL_SCANCODE_DOWN] || keys[SDL_SCANCODE_KP_2] ||
        SwcCharacterHeld(keys, SDLK_k) || SwcCharacterHeld(keys, SDLK_2);
    translated[SDL_SCANCODE_LEFT] = keys[SDL_SCANCODE_LEFT] || keys[SDL_SCANCODE_KP_4] ||
        SwcCharacterHeld(keys, SDLK_j) || SwcCharacterHeld(keys, SDLK_4);
    translated[SDL_SCANCODE_RIGHT] = keys[SDL_SCANCODE_RIGHT] || keys[SDL_SCANCODE_KP_6] ||
        SwcCharacterHeld(keys, SDLK_l) || SwcCharacterHeld(keys, SDLK_6);
    translated[SDL_SCANCODE_KP_7] = keys[SDL_SCANCODE_KP_7] || SwcCharacterHeld(keys, SDLK_7);
    translated[SDL_SCANCODE_KP_9] = keys[SDL_SCANCODE_KP_9] || SwcCharacterHeld(keys, SDLK_9);
    translated[SDL_SCANCODE_KP_1] = keys[SDL_SCANCODE_KP_1] || SwcCharacterHeld(keys, SDLK_1);
    translated[SDL_SCANCODE_KP_3] = keys[SDL_SCANCODE_KP_3] || SwcCharacterHeld(keys, SDLK_3);
    translated[SDL_SCANCODE_COMMA] = SwcCharacterHeld(keys, SDLK_COMMA) ||
        SwcCharacterHeld(keys, SDLK_LESS);
    translated[SDL_SCANCODE_PERIOD] = SwcCharacterHeld(keys, SDLK_PERIOD) ||
        SwcCharacterHeld(keys, SDLK_GREATER) || keys[SDL_SCANCODE_KP_PERIOD];
    translated[SDL_SCANCODE_EQUALS] = SwcCharacterHeld(keys, SDLK_EQUALS) ||
        SwcCharacterHeld(keys, SDLK_PLUS) || keys[SDL_SCANCODE_KP_PLUS];
    translated[SDL_SCANCODE_MINUS] = SwcCharacterHeld(keys, SDLK_MINUS) ||
        SwcCharacterHeld(keys, SDLK_UNDERSCORE) || keys[SDL_SCANCODE_KP_MINUS];
    translated[SDL_SCANCODE_TAB] = keys[SDL_SCANCODE_TAB];
    translated[SDL_SCANCODE_SPACE] = keys[SDL_SCANCODE_SPACE];
}

static void SwcFlightTick(const Uint8 *heldKeys, Uint32 mouseButtons)
{
    Uint8 keys[SDL_NUM_SCANCODES];
    InputDeviceSample joystick;
    Uint32 now = SDL_GetTicks();
    short throttle;
    int haveJoystick;
    int enhancedJoystick = SdlJoystickHasEnhancedControls();
    int joystickModifier;
    int joystickGuns;
    int steeringKey;
    int secondaryButton;
    int bothButtons;

    if (bCurrentPlayerDestroyed || nArcadeState != 0) {
        SwcResetFlightInput();
        return;
    }
    SwcTranslateFlightKeys(heldKeys, keys);
    haveJoystick = SdlReadSwcJoystickFlightSample(&joystick);
    if (!enhancedJoystick && (joystick.buttons & JOY_BUTTON2) &&
        !(swcJoystickButtons & JOY_BUTTON2)) {
        swcJoystickAfterburner = swcJoystickClickPending &&
            (now - swcLastJoystickClick) <= 20 * 1000 / 60;
        swcLastJoystickClick = now;
        swcJoystickClickPending = 1;
    }
    if (!(joystick.buttons & JOY_BUTTON2))
        swcJoystickAfterburner = 0;
    if (!enhancedJoystick &&
        (joystick.buttons & (JOY_BUTTON1 | JOY_BUTTON2)) ==
            (JOY_BUTTON1 | JOY_BUTTON2) &&
        (swcJoystickButtons & (JOY_BUTTON1 | JOY_BUTTON2)) !=
            (JOY_BUTTON1 | JOY_BUTTON2) && !swcJoystickAfterburner)
        swcReleaseWeaponPending = 1;
    swcJoystickButtons = joystick.buttons;
    joystickModifier = !enhancedJoystick && (joystick.buttons & JOY_BUTTON2) &&
        !swcJoystickAfterburner;
    joystickGuns = (joystick.buttons & JOY_BUTTON1) &&
        (enhancedJoystick ||
         (joystick.buttons & (JOY_BUTTON1 | JOY_BUTTON2)) !=
             (JOY_BUTTON1 | JOY_BUTTON2) || swcJoystickAfterburner);
    /* All steering uses Win32 player_input. The SDL adapter selects the
       active device and supplies one stable sample, including modifiers. */
    SdlSetKeyboardSnapshot(keys);
    steeringKey = PollKeyboardState();
    if (steeringKey == SCAN_NONE && haveJoystick &&
        (joystick.x != 0 || joystick.y != 0 || swcJoystickSteering || joystickModifier)) {
        swcJoystickSteering = 1;
        bMouseCursorVisible = 0;
        /* Weapons/double clicks are sampled below, also retaining taps
           between ticks. Only the original roll/throttle modifier goes
           through the legacy joystick branch. */
        aInputDevSamples[nCurrentActiveInputDevice].buttons = joystickModifier ? JOY_BUTTON2 : 0;
        asInputButton2DoubleClick[nCurrentActiveInputDevice] = 0;
        get_player_input();
        aInputDevSamples[nCurrentActiveInputDevice] = joystick;
    } else if (steeringKey == SCAN_NONE && bMouseCursorVisible) {
        /* Feed player_input's mouse branch each tick; the firing buttons stay
           out of the queue. */
        secondaryButton = (mouseButtons & SDL_BUTTON_RMASK) != 0;
        QueueInputEvent(INPUT_EVENT_MOUSE_MOVE, (unsigned short)nHostMouseMessageX,
                        (unsigned short)nHostMouseMessageY, 0, 0, secondaryButton, 0);
    } else {
        /* Keyboard steering takes over until the next mouse movement.
           Release each keyboard axis independently, even if another is held. */
        if (!(nUpArrowKeyState || nDownArrowKeyState || nHomeState ||
              nPageUpKeyState || nEndKeyDown || nPageDownKeyHeld))
            stRotationInput.x = 0;
        if (!(nLeftArrowKeyState || nRightArrowKeyHeld || nHomeState ||
              nPageUpKeyState || nEndKeyDown || nPageDownKeyHeld))
            stRotationInput.y = 0;
        if (!(nInsertKeyDown || nDeleteKeyDown ||
              nOemCommaKeyPressed || nOemPeriodKeyStatus))
            stRotationInput.z = 0;
        bMouseCursorVisible = 0;
    }
    player_input();
    /* WC1 recentres the pointer when right-button roll/throttle ends. */
    if (bMouseCursorVisible) {
        nHostMouseMessageX = stMouseCursorState.x;
        nHostMouseMessageY = stMouseCursorState.y;
    }
    SdlSetKeyboardSnapshot(NULL);

    /* SetGInputForChar's speed and afterburner keys (process_player_input
       +0x3d04..+0x3d30). Poll held keys separately so thrust can change while
       steering, without host key repeat. */
    throttle = keys[SDL_SCANCODE_EQUALS] - keys[SDL_SCANCODE_MINUS];
    if (throttle != 0)
        accelerate(throttle);
    if (keys[SDL_SCANCODE_TAB] ||
        (swcMouseAfterburner && (mouseButtons & SDL_BUTTON_RMASK)) ||
        swcJoystickAfterburner)
        your_afterburner();
    bothButtons = (mouseButtons & (SDL_BUTTON_LMASK | SDL_BUTTON_RMASK)) ==
        (SDL_BUTTON_LMASK | SDL_BUTTON_RMASK);
    if (bothButtons && !swcBothButtonsHeld && !swcMouseAfterburner)
        swcReleaseWeaponPending = 1;
    swcBothButtonsHeld = bothButtons;
    if (keys[SDL_SCANCODE_SPACE] || joystickGuns ||
        (swcGunFirePending && !bothButtons &&
         (enhancedJoystick ||
          (joystick.buttons & (JOY_BUTTON1 | JOY_BUTTON2)) !=
              (JOY_BUTTON1 | JOY_BUTTON2) || swcJoystickAfterburner)) ||
        ((mouseButtons & SDL_BUTTON_LMASK) && (!bothButtons || swcMouseAfterburner)))
        fire_players_lasers();
    swcGunFirePending = 0;
    if (swcReleaseWeaponPending) {
        swcReleaseWeaponPending = 0;
        if (nSelectedReleaseWeaponIndex >= 0) {
            ShipWeaponSlot *slot = &((ShipWeaponSlot *)&aShipWeaponsTable[0][1])[
                nSelectedReleaseWeaponIndex];

            if (slot->type == OBJECT_TYPE_SPACE_MINE)
                drop_player_mine(0);
            else if (nExternalViewShip == -1)
                nExternalViewShip = fire_missile(0);
        }
    }
    players_flight_dynamics();
    /* Use the same world update and periodic hazard checks as Win32. */
    SdlCaptureFlightPoses();
    Update_3Space();
    if (nArcadeState == 1) {
        /* Landing ends FlyingLoop in SWC GameFlow. Do not let another
           movement/collision pass damage the ship after docking. */
        SwcResetFlightInput();
        return;
    }
    /* CODE_13 check_stranded +0x1630: losing the carrier ends flight once
       there are no enemies within 30,000 units. Death takes precedence. */
    if (!bCurrentPlayerDestroyed && nArcadeState == 0 && nCannedSceneMode == 0 &&
        nCarrierMissionShipIndexValue >= 0 &&
        nCarrierMissionShipIndexValue < ACTIVE_MISSION_SHIP_COUNT)
        check_stranded();
    if (aeSpecialManeuvers[0] == SPECIAL_MANEUVER_AFTERBURNER)
        SdlPlaySwcSound(12, 127);
    else
        SdlStopSwcAfterburnerSound();
    check_next_wave();
    /* Retail CODE_09 check_arcade_waves +0x04d6 and Draw_3Space_Frame
     * +0x0694. Advance on simulation ticks, including in cockpitless views;
     * redraws and pauses must not consume time or award extra points. */
    if (nTrainSimActive && nArcadeState == 0 && !bCurrentPlayerDestroyed) {
        if (nArcadeBonusCountdown > 0) {
            if (--nArcadeBonusCountdown == 0) {
                if (Vector_magnitude(&aShipPositionsArray[0]) > 0x271000)
                    zero_vector(&aShipPositionsArray[0]);
                nCurrentArcadeScore += nArcadeWaveBonusValue;
                if (nCurrentWave == -1)
                    nArcadeState = 1;
                else
                    nArcadeWave++;
            }
        } else {
            nCurrentArcadeScore++;
            if (--nArcadeTimeRemaining <= 0)
                nArcadeState = 4;
        }
    }
    /* CODE_09 check_midgame: once the last mission's Kilrathi base (mission
       ship 18) is gone, the war ends after any transmission. */
    if (nArcadeState == 0 && !SdlSwcTransmitting() && nCampaignDataSet == 2 &&
        stCampaignState.currentSeries == 4 && stCampaignState.currentMission == 3 &&
        aMissionShips[18].state != 0)
        nArcadeState = 6;
    /* CODE_13 update_cockpit checks one objective per frame, including
       unselected objectives; flag_reached owns the escort-wait latch. */
    if (cCurrentObjective >= 0 && cCurrentObjective < cMissionObjectiveCountValue &&
        objective_lost(cCurrentObjective))
        cycle_next_objective();
    if (cMissionObjectiveCountValue > 0)
        update_objective_location(((unsigned short)(nCurrentSpaceFrameValue - 1) % cMissionObjectiveCountValue));
    SwcUpdateStarField();
    /* CODE_09 Draw_3Space_Frame projects objects before CODE_13 checks
     * targets. Catch-up simulation ticks must not reuse the last render. */
    SwcTransformObjectsToView();
    if (IsCommChoiceMenuOpen()) {
        if (bCurrentPlayerDestroyed || !CanOpenCommMenu() ||
            (GetPendingMenuAction() == 2 &&
             (cCommMenuRecipient <= 0 || cCommMenuRecipient >= 10 ||
              aeObjectClass[cCommMenuRecipient] < OBJECT_CLASS_SHIP ||
              aeSpecialManeuvers[cCommMenuRecipient] == SPECIAL_MANEUVER_UNKNOWN_9)))
            CloseCommChoiceMenu();
        else
            RefreshCommunicationMenu();
    }
    SdlUpdateSwcCockpit();
    nRenderedSpaceFrame++;
}

/* CODE_04 transform_objects_to_your_view +0x4150: 32-bit depth and scale,
 * with a 16-bit cache only for WC1's targeting code. */
static void SwcTransformObjectsToView(void)
{
    FixedVector direction;
    FixedVector *view;
    int distance;
    int eyeRadius = asObjectCollisionRadius[EYE_OBJECT] * 256;
    int radius;
    int64_t scale;
    short dustSize;
    short object;

    nClosestVisibleObject = -1;
    draw_nav_pointer();
    memset(swcObjectDistances, 0, sizeof(swcObjectDistances));
    for (object = 0; object <= SPACE_LAST_MOVING_OBJECT; object++) {
        if (aeObjectClass[object] == OBJECT_CLASS_NULL ||
            aeObjectClass[object] == OBJECT_CLASS_FIXED_OBJECT || object == nNavPointerObject)
            continue;
        asPreviousObjectDistance[object] = asObjDistancesTable[object];
        asObjDistancesTable[object] = 0;
        asObjectScreenXList[object] = 0x8001;
        if (aeObjectClass[object] == OBJECT_CLASS_FUTURION)
            continue;
        if (aeObjectClass[object] == OBJECT_CLASS_STAR ||
            aeObjectClass[object] == OBJECT_CLASS_PLANET)
            direction = aShipPositionsArray[object];
        else
            ComputeVectorDelta(&aShipPositionsArray[EYE_OBJECT], &aShipPositionsArray[object], &direction);
        distance = Vector_magnitude(&direction);
        if (distance < eyeRadius || distance == 0 ||
            (aeObjectClass[object] == OBJECT_CLASS_DUST && distance > 5000 * 256))
            continue;
        view = &aObjectViewPositionsList[object];
        transform_to_objects_frame(&direction, view, EYE_OBJECT);
        SdlRefineViewPosition(&direction, view);
        if (view->z < eyeRadius || view->z == 0 || DivideFixed(view->z, distance) < 0x94)
            continue;
        radius = asObjectCollisionRadius[object] * 256;
        if (distance <= radius)
            distance = radius + 1;
        if (aeObjectClass[object] >= OBJECT_CLASS_EXPLOSION) {
            /* +0x434e divides the positive 64-bit value 0xa00000*256.
             * Widen before multiplying so nearby sprites cannot wrap. */
            scale = INT64_C(0xa0000000) / (distance - radius);
            scale = ((int64_t)awObjectScales[object] * scale) >> 16;
            asObjScreenScalesArray[object] = SDL_clamp(scale, 0, 8192);
            if (asObjScreenScalesArray[object] <= 4)
                continue;
        }
        swcObjectDistances[object] = distance >> 8;
        asObjectScreenXList[object] = (((int64_t)view->x * 0xa000 / view->z) >> 8);
        asObjectScreenYArray[object] = (((int64_t)view->y * 0xa000 / view->z) >> 8);
        switch (aeObjectClass[object]) {
        case OBJECT_CLASS_STAR:
            swcObjectDistances[object] = 0x7ffe;
            break;
        case OBJECT_CLASS_PLANET:
            swcObjectDistances[object] = 0x7ffd;
            if (asObjScreenScalesArray[object] == 0xff)
                set_background_objects_rotation(object, &direction);
            break;
        case OBJECT_CLASS_DUST:
            dustSize = (MultiplyFixed(0x2100, DivideFixed(eyeRadius, distance)) >> 8);
            dustSize = SDL_min(dustSize, 3);
            asObjectViewFrames[object] = (((asObjectCounterArray[object] + nCurrentSpaceFrameValue) & 3) +
                (asObjScreenAngles[object] & 0x10) + (3 - dustSize) * 4);
            break;
        case OBJECT_CLASS_MISSILE:
        case OBJECT_CLASS_SHIP:
        case OBJECT_CLASS_CAPITAL_SHIP:
            get_right_shape(object, &direction);
            break;
        default:
            break;
        }
        asObjDistancesTable[object] = (short)SDL_min(swcObjectDistances[object], UINT16_MAX);
    }
}

static int SwcDrawFlight(SDL_Renderer *renderer, SDL_Texture *cockpit,
                          const SwcCmf *cockpitCmf, const SwcCmf *spaceCmf,
                          const SDL_Color colors[256],
                          SwcFlightImages images[OBJECT_TYPE_COUNT],
                          int cockpitless)
{
    static const SDL_Rect frameBorder[] = {
        {0, 0, SWC_FRAME_WIDTH, 6},
        {0, 6, 8, SWC_FRAME_HEIGHT - 12},
        {SWC_FRAME_WIDTH - 8, 6, 8, SWC_FRAME_HEIGHT - 12},
        {0, SWC_FRAME_HEIGHT - 6, SWC_FRAME_WIDTH, 6}
    };
    SDL_Rect rectangle;
    SDL_Rect objectBounds[10] = {{0}};
    SwcRasterImage *image;
    SwcBuffer stars = {0};
    SwcFrame star;
    char text[80];
    short object;
    short frame;
    short sorted[SPACE_OBJECT_COUNT];
    short count = 0;
    short index;
    /* Retail draw_sorted_objects_to_buffer +0x00c0 selects the cockpit's
       forward origin; external/cockpitless views retain (160,100). */
    int centreY = !cockpitless && nCameraViewMode <= 3 ? swcCockpitViewCenter.y : 100;

    if (!SdlDrawingInterpolatedFrame())
        SdlRecordDrawnFlightView();
    SwcTransformObjectsToView();
    /* Draw_3Space_Frame creates transient attachments after projection.
       Redraws retain their local offsets and consume no further randomness. */
    if (swcExhaustFrame != nCurrentSpaceFrameValue) {
        for (object = 10; object <= SPACE_LAST_MOVING_OBJECT; object++) {
            if (aeObjectClass[object] == OBJECT_CLASS_FIXED_OBJECT &&
                aeObjectTypeList[object] == OBJECT_TYPE_THRUSTERS)
                remove_object(object);
        }
    }
    for (object = 0; object < 10; object++) {
        if ((aeObjectClass[object] == OBJECT_CLASS_SHIP ||
             aeObjectClass[object] == OBJECT_CLASS_MISSILE) &&
            asObjectScreenXList[object] != (short)0x8001 &&
            SwcLoadFlightImages(cockpitCmf, spaceCmf,
                aeObjectTypeList[object], &images[aeObjectTypeList[object]]) != 0)
            return -1;
    }
    if (swcExhaustFrame != nCurrentSpaceFrameValue)
        place_exhaust_on_ships();
    for (object = 10; object <= SPACE_LAST_MOVING_OBJECT; object++) {
        if (aeObjectClass[object] == OBJECT_CLASS_FIXED_OBJECT) {
            short parent = acObjOwnersTable[object];

            if (parent < 0 || parent >= 10 || asObjectScreenXList[parent] == (short)0x8001) {
                remove_object(object);
                continue;
            }
            if (swcExhaustFrame != nCurrentSpaceFrameValue) {
                swcExhaustOffsets[object][0] = asObjectScreenXList[object];
                swcExhaustOffsets[object][1] = asObjectScreenYArray[object];
                swcExhaustOffsets[object][2] = asObjDistancesTable[object];
            } else {
                asObjectScreenXList[object] = swcExhaustOffsets[object][0];
                asObjectScreenYArray[object] = swcExhaustOffsets[object][1];
                asObjDistancesTable[object] = swcExhaustOffsets[object][2];
            }
            swcObjectDistances[object] = swcObjectDistances[parent] + (short)asObjDistancesTable[object];
        }
    }
    reposition_fixed_child_objects();
    swcExhaustFrame = nCurrentSpaceFrameValue;
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    if (SDL_RenderClear(renderer) != 0)
        return -1;
    if (SdlDrawSwcSpaceGlare() != 0)
        return -1;
    for (object = nCameraViewMode > 3 ? 0 : 1;
         object <= SPACE_LAST_MOVING_OBJECT; object++) {
        if ((aeObjectClass[object] < OBJECT_CLASS_EXPLOSION &&
             aeObjectClass[object] != OBJECT_CLASS_STAR && aeObjectClass[object] != OBJECT_CLASS_DUST) ||
            (aeObjectClass[object] == OBJECT_CLASS_FIXED_OBJECT &&
             (acObjOwnersTable[object] < 0 || acObjOwnersTable[object] >= 10 ||
              asObjectScreenXList[acObjOwnersTable[object]] == (short)0x8001 ||
              (acObjOwnersTable[object] == 0 && nCameraViewMode <= 3))) ||
            asObjectScreenXList[object] == (short)0x8001 || object == nNavPointerObject)
            continue;
        index = count++;
        while (index > 0 && swcObjectDistances[sorted[index - 1]] < swcObjectDistances[object]) {
            sorted[index] = sorted[index - 1];
            index--;
        }
        sorted[index] = object;
    }
    for (index = 0; index < count; index++) {
        object = sorted[index];
        /* CODE_02 +0x0142: class 4 dust is one palette-128 pixel.
         * Class 2 stars use unscaled MacDraw2 with the sprite's origin. */
        if (aeObjectClass[object] == OBJECT_CLASS_DUST) {
            if (SDL_SetRenderDrawColor(renderer, colors[0x80].r,
                    colors[0x80].g, colors[0x80].b, 255) != 0 ||
                SDL_RenderDrawPoint(renderer, 160 + asObjectScreenXList[object],
                    centreY + asObjectScreenYArray[object]) != 0)
                return -1;
            continue;
        }
        if (aeObjectClass[object] == OBJECT_CLASS_STAR) {
            frame = (asObjectViewFrames[object] - 32);
            if (frame < 0 || frame >= (short)SDL_arraysize(swcStarTextures))
                return SDL_SetError("Invalid SWC star frame %d", asObjectViewFrames[object]);
            if (swcStarTextures[frame] == NULL) {
                if (SwcCMGetChunk(cockpitCmf, "PLNT", 1, &stars) != 0)
                    return -1;
                if (SwcGetFramePtr(&stars, (frame + 32), &star) == 0) {
                    swcStarBounds[frame] = (SDL_Rect){star.x, star.y, star.width, star.height};
                    swcStarTextures[frame] = SdlCreateSwcTexture(renderer, &stars,
                        (frame + 32), colors);
                }
                SDL_free(stars.data);
                SDL_zero(stars);
                if (swcStarTextures[frame] == NULL)
                    return -1;
            }
            rectangle = swcStarBounds[frame];
            rectangle.x += 160 + asObjectScreenXList[object];
            rectangle.y += centreY + asObjectScreenYArray[object];
            if (SDL_RenderCopy(renderer, swcStarTextures[frame], NULL, &rectangle) != 0)
                return -1;
            continue;
        }
        if (SwcLoadFlightImages(cockpitCmf, spaceCmf,
                               aeObjectTypeList[object], &images[aeObjectTypeList[object]]) != 0)
            return -1;
        if (images[aeObjectTypeList[object]].unavailable)
            continue;
        frame = asObjectViewFrames[object];
        if (frame < 0 || (uint32_t)frame >= images[aeObjectTypeList[object]].count)
            return SDL_SetError("Unsupported SWC frame %d for object type %d",
                                frame, aeObjectTypeList[object]);
        image = &images[aeObjectTypeList[object]].views[frame];
        if (SdlDrawSwcRotatedImage(renderer, swcRasterCanvas, image, colors,
                160 + asObjectScreenXList[object], centreY + asObjectScreenYArray[object],
                asObjScreenAngles[object], (unsigned short)asObjScreenScalesArray[object],
                asObjectFlipArray[object], object < 10 ? &objectBounds[object] : NULL) != 0)
            return -1;
    }
    /* CODE_13 update_cockpit draws the HUD and instruments only in
       cockpit views. External views include the player's own ship. */
    if (nCameraViewMode > 3)
        goto border;
    if (SdlDrawSwcSpaceHud(objectBounds, cockpitless) != 0)
        return -1;
    if (!cockpitless) {
        rectangle = (SDL_Rect){swcCockpitOffset.x, swcCockpitOffset.y, 320, 240};
        if (SDL_RenderCopy(renderer, cockpit, NULL, &rectangle) != 0 ||
            SdlDrawSwcCockpit() != 0)
            return -1;
    }
    if (SdlDrawSwcHud() != 0 || (!cockpitless && SdlDrawSwcCockpitDamage() != 0))
        return -1;
border:
    /* CODE_01 DrawBorder +0x065c: fixed 8x6 margins over all cockpit layers. */
    if (SDL_SetRenderDrawColor(renderer, colors[255].r, colors[255].g,
            colors[255].b, 255) != 0 ||
        SDL_RenderFillRects(renderer, frameBorder, SDL_arraysize(frameBorder)) != 0)
        return -1;
    /* Retail check_arcade_waves owns independent text layers: neither
     * cockpit banking nor an external camera moves/hides the score. */
    if (nTrainSimActive) {
        SDL_snprintf(text, sizeof(text), "Score: %d", nCurrentArcadeScore);
        if (SdlDrawSwcProportionalText(renderer, &swcPauseFont, 10, 16, colors[0x84], text) != 0)
            return -1;
        SDL_snprintf(text, sizeof(text), "Time: %d", nArcadeTimeRemaining);
        if (SdlDrawSwcProportionalText(renderer, &swcPauseFont, 220, 16, colors[0x84], text) != 0)
            return -1;
        if (nArcadeBonusCountdown > 0) {
            SDL_snprintf(text, sizeof(text), "%s %d complete. Bonus %d",
                nCurrentWave == -1 ? "Mission" : "Wave",
                (nCurrentWave == -1 ? nTrainSimMission : nArcadeWave) + 1, nArcadeWaveBonusValue);
            if (SdlDrawSwcProportionalText(renderer, &swcPauseFont,
                    (320 - SdlSwcTextWidth(&swcPauseFont, text)) / 2, 32, colors[0x84], text) != 0)
                return -1;
        }
    }
    return 0;
}

/* Smooth spaceflight: the steps are drawn as before but not shown. Frames
 * like this one show the flight elapsed/interval of the way from the step
 * before to the last, one each display refresh, and change nothing the
 * game keeps. */
static int SwcPresentInBetweenFrame(SDL_Renderer *renderer, SDL_Texture *cockpit,
                                    const SwcCmf *cockpitCmf, const SwcCmf *spaceCmf,
                                    const SDL_Color colors[256],
                                    SwcFlightImages images[OBJECT_TYPE_COUNT],
                                    int cockpitless, Uint32 elapsed, Uint32 interval)
{
    int result;

    if (!SdlBeginInterpolatedFlightFrame((int)SDL_min(256, elapsed * 256 / SDL_max(1, interval))))
        return 0;
    result = SwcDrawFlight(renderer, cockpit, cockpitCmf, spaceCmf, colors, images, cockpitless);
    if (result == 0)
        SdlPresentSwcFrame(renderer);
    SdlEndInterpolatedFlightFrame();
    return result;
}

/* CODE_09 FlyingLoop +0x0ab8: the pause message, three centred lines; the
 * first two name the port's pause keys. */
static int SwcDrawPauseMessage(SDL_Renderer *renderer, const SDL_Color colors[256])
{
    static const char *const lines[] = {
#ifdef __APPLE__
        "Press Cmd-P or Esc again",
#else
        "Press Ctrl-P or Esc again",
#endif
        "to continue", "playing Super Wing Commander."
    };
    int line;

    for (line = 0; line < (int)SDL_arraysize(lines); line++) {
        if (SdlDrawSwcProportionalText(renderer, &swcPauseFont,
                160 - SdlSwcTextWidth(&swcPauseFont, lines[line]) / 2, 180 + line * 20,
                colors[0x81], lines[line]) != 0)
            return -1;
    }
    return 0;
}

static int SwcConfirmMissionRetry(SDL_Window *window, SDL_Renderer *renderer,
                                  const SDL_Color colors[256])
{
    SDL_Event event;
    int result = SWC_MOVIE_ERROR;
    const char *prompt = C_("font0", "Enter/A/1: Retry  Esc/B/2: Continue story");

    /* Retry mode reads the input still pending; then drop its keys too. */
    SdlSetJoystickRetryMode(1);
    SDL_FlushEvents(SDL_KEYDOWN, SDL_KEYUP);
    for (;;) {
        if (SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255) != 0 ||
            SDL_RenderClear(renderer) != 0 ||
            SdlDrawSwcProportionalText(renderer, &swcPauseFont,
                160 - SdlSwcTextWidth(&swcPauseFont, prompt) / 2, 120,
                colors[0x81], prompt) != 0)
            break;
        SdlPresentSwcFrame(renderer);
        if (!SDL_WaitEventTimeout(&event, 16) || SdlHandleSwcEvent(window, &event, 0))
            continue;
        if (event.type == SDL_QUIT) {
            result = SWC_MOVIE_QUIT;
            break;
        }
        if (event.type == SDL_KEYDOWN && !event.key.repeat) {
            if (event.key.keysym.sym == SDLK_RETURN || event.key.keysym.sym == SDLK_KP_ENTER) {
                result = SWC_MOVIE_FINISHED;
                break;
            }
            if (event.key.keysym.sym == SDLK_ESCAPE) {
                result = SWC_MOVIE_SKIPPED;
                break;
            }
        }
    }
    SdlSetJoystickRetryMode(0);
    return result;
}

/* CODE_14 visit_the_cinema +0x000c: view 12's camera. As in the original,
 * no key skips it. */
int SdlSwcVisitCinema(int view, int obj, short frames)
{
    SDL_Event event;
    Uint32 previous;
    Uint32 current;
    Uint32 elapsed = 0;
    Uint32 interval = SDL_max(1, nFrameIntervalMs);
    int savedView = nCameraViewMode;
    signed char savedViewObject = cViewObject;
    signed char savedCockpit = cCurrentCockpitView;
    int focused;
    int result = 0;

    if (swcCinemaRenderer == NULL || view != 12 || obj != 0)
        return SDL_SetError("SWC autopilot camera is unavailable");
    SwcResetFlightInput();
    nCameraViewMode = view;
    cViewObject = obj;
    cCurrentCockpitView = 4;
    asObjectCollisionRadius[EYE_OBJECT] = MaxShort(10, asObjectCollisionRadius[obj]);
    copy_frame(0, EYE_OBJECT);
    position_relative_ijk(&aShipPositionsArray[EYE_OBJECT], 0, 500, 0, 2000);
    zero_vector(&aShipVelocity[EYE_OBJECT]);
    look_at(0);
    set_eye_direction_and_position();
    SwcGenerateStars();
    remove_nav_pointer();
    SdlStopSwcAfterburnerSound();
    SdlPlaySwcSound(17, 255); /* CODE_14 visit_the_cinema +0x0028. */
    focused = (SDL_GetWindowFlags(swcCinemaWindow) & SDL_WINDOW_INPUT_FOCUS) != 0;
    SdlResetFrameInterpolation();
    previous = SDL_GetTicks();
    while (frames > 0) {
        current = SDL_GetTicks();
        if (focused)
            elapsed += SDL_min(current - previous, 250);
        previous = current;
        while (SDL_PollEvent(&event)) {
            if (SdlHandleSwcEvent(swcCinemaWindow, &event, 0))
                continue;
            if (event.type == SDL_QUIT ||
                (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_CLOSE)) {
                result = 1;
                goto done;
            }
            if (event.type == SDL_WINDOWEVENT) {
                if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST ||
                    event.window.event == SDL_WINDOWEVENT_MINIMIZED)
                    focused = 0;
                else if (event.window.event == SDL_WINDOWEVENT_FOCUS_GAINED ||
                         event.window.event == SDL_WINDOWEVENT_RESTORED)
                    focused = (SDL_GetWindowFlags(swcCinemaWindow) & SDL_WINDOW_INPUT_FOCUS) != 0;
            }
        }
        SDL_SetWindowMouseGrab(swcCinemaWindow, focused ? SDL_TRUE : SDL_FALSE);
        SDL_ShowCursor(focused ? SDL_DISABLE : SDL_ENABLE);
        if (!focused)
            elapsed = 0;
        SdlPauseSwcSound(!focused);
        if (!focused) {
            if (SwcDrawFlight(swcCinemaRenderer, NULL, swcCinemaCockpitCmf,
                    swcCinemaSpaceCmf, swcCinemaColors, swcCinemaImages, 1) != 0) {
                result = -1;
                goto done;
            }
            SdlPresentSwcFrame(swcCinemaRenderer);
        }
        if (frames > 0 && elapsed >= interval) {
            nTickCount60Hz = (unsigned int)((uint64_t)current * 60 / 1000);
            SdlCaptureFlightPoses();
            Update_3Space();
            SwcUpdateStarField();
            check_next_wave();
            /* CODE_13 update_cockpit +0x0316..+0x034e also runs during
               external views and checks one objective per space frame. */
            if (cCurrentObjective >= 0 && cCurrentObjective < cMissionObjectiveCountValue &&
                objective_lost(cCurrentObjective))
                cycle_next_objective();
            if (cMissionObjectiveCountValue > 0)
                update_objective_location(((unsigned short)nCurrentSpaceFrameValue % cMissionObjectiveCountValue));
            if (SwcDrawFlight(swcCinemaRenderer, NULL, swcCinemaCockpitCmf,
                              swcCinemaSpaceCmf, swcCinemaColors, swcCinemaImages, 1) != 0) {
                result = -1;
                goto done;
            }
            /* Smooth spaceflight shows the steps, but the last, through the
               frames between them. */
            if (!SdlFrameInterpolationEnabled() || frames == 1)
                SdlPresentSwcFrame(swcCinemaRenderer);
            nRenderedSpaceFrame++;
            frames--;
            elapsed -= interval;
        }
        if (focused && frames > 0 &&
            SwcPresentInBetweenFrame(swcCinemaRenderer, NULL, swcCinemaCockpitCmf,
                swcCinemaSpaceCmf, swcCinemaColors, swcCinemaImages, 1, elapsed, interval) != 0) {
            result = -1;
            goto done;
        }
        SDL_Delay(!focused ? 8 : 1);
    }
done:
    SdlResetFrameInterpolation();
    SdlStopSwcSound(17);
    SdlPauseSwcSound(0);
    nCameraViewMode = savedView;
    cViewObject = savedViewObject;
    cCurrentCockpitView = savedCockpit;
    SdlUpdateSwcFlightCamera();
    SwcGenerateStars();
    SwcResetFlightInput();
    return result;
}

/* CODE_02 set_eye_direction_and_position's Mac-only case 16 +0x2a3a.
 * CODE_04 try2point_object_at_object +0x319e limits each Q8 direction
 * component to three units per update. WC1's camera switch ends at 15. */
static void SwcUpdateSceneCamera(void)
{
    FixedVector delta;
    FixedVector adjustment;
    int object;

    if (aeObjectClass[cViewObject] == OBJECT_CLASS_NULL) {
        for (object = 1; object < 10; object++) {
            if (aeObjectClass[object] >= OBJECT_CLASS_SHIP) {
                cViewObject = object;
                break;
            }
        }
        return;
    }
    ComputeVectorDelta(&aShipPositionsArray[EYE_OBJECT],
        &aShipPositionsArray[cViewObject], &delta);
    adjustment = delta;
    NormalizeFixedVector(&adjustment);
    ComputeVectorDelta(&aShipFwdVec[EYE_OBJECT], &adjustment, &adjustment);
    adjustment.x = SDL_clamp(adjustment.x, -3, 3);
    adjustment.y = SDL_clamp(adjustment.y, -3, 3);
    adjustment.z = SDL_clamp(adjustment.z, -3, 3);
    AddFixedVectors(&aShipFwdVec[EYE_OBJECT], &adjustment,
        &aShipFwdVec[EYE_OBJECT]);
    fix_objects_ijk(EYE_OBJECT);
    if (Vector_magnitude(&delta) > 0x138800) {
        /* Mac shrink_vector +0x57c8 halves all components until each is
         * below 0xf00. WC1's same-named helper has a different limit. */
        SwcShrinkCameraVector(&delta);
        AddFixedVectors(&aShipVelocity[EYE_OBJECT], &delta,
            &aShipVelocity[EYE_OBJECT]);
        if (Vector_magnitude(&aShipVelocity[EYE_OBJECT]) > 0x5000) {
            NormalizeFixedVector(&aShipVelocity[EYE_OBJECT]);
            ScaleFixedVector(&aShipVelocity[EYE_OBJECT], 0x5000,
                &aShipVelocity[EYE_OBJECT]);
        }
    } else {
        ScaleFixedVector(&aShipVelocity[EYE_OBJECT], -12, &adjustment);
        AddFixedVectors(&aShipVelocity[EYE_OBJECT], &adjustment,
            &aShipVelocity[EYE_OBJECT]);
    }
    AddFixedVectors(&aShipPositionsArray[EYE_OBJECT], &aShipVelocity[EYE_OBJECT],
        &aShipPositionsArray[EYE_OBJECT]);
}

/* The title, death and ejection scenes (CODE_07 +0x1c86, CODE_14 +0x362a
 * and +0x07c4) on the live space renderer and view 16. After the title,
 * SKIPPED replays the intro film and FINISHED starts a new campaign. */
static int SwcRunFlightScene(enum SwcFlightScene scene, int canContinue)
{
    static const MissionShipRecord titleShips[4] = {
        {.type = OBJECT_TYPE_DRALTHI, .side = SIDE_KILRATHI, .leader = -1,
         .field_9 = -1, .missionType = MISSION_TYPE_PATROL, .navPoint = 16,
         .position = {0, 0, 0}, .pitch = -155, .speed = 40,
         .rating = 4, .behaviour = {.pilot = 4}, .leaderMissionIndex = -1},
        {.type = OBJECT_TYPE_DRALTHI, .side = SIDE_KILRATHI, .leader = -1,
         .field_9 = -1, .missionType = MISSION_TYPE_PATROL, .navPoint = 16,
         .position = {256000, 0, 0}, .pitch = -155, .speed = 40,
         .rating = 4, .behaviour = {.pilot = 4}, .leaderMissionIndex = 32},
        {.type = OBJECT_TYPE_HORNET, .side = SIDE_IMPERIAL, .leader = -1,
         .field_9 = -1, .missionType = MISSION_TYPE_PATROL, .navPoint = 16,
         .position = {768000, 0, 512000}, .pitch = -155, .speed = 40,
         .rating = 4, .behaviour = {.pilot = 4}, .leaderMissionIndex = -1},
        {.type = OBJECT_TYPE_HORNET, .side = SIDE_IMPERIAL, .leader = -1,
         .field_9 = -1, .missionType = MISSION_TYPE_PATROL, .navPoint = 16,
         .position = {1024000, 0, 512000}, .pitch = -155, .speed = 40,
         .rating = 4, .behaviour = {.pilot = 4}, .leaderMissionIndex = 34}
    };
    MissionShipRecord savedShips[4];
    MissionNavPoint savedNav = aMissionNavPoints[16];
    SwcBuffer menu = {0};
    SwcTextFont font = {0};
    SwcFrame frame;
    SDL_Texture *menuTextures[3] = {NULL, NULL, NULL};
    SDL_Cursor *savedCursor = SDL_GetCursor();
    SDL_Rect bounds[3];
    SDL_Event event;
    SDL_Point mouse = {-1, -1};
    char failure[256];
    SDL_Scancode armedKey = SDL_SCANCODE_UNKNOWN;
    Uint32 previous;
    Uint32 now;
    Uint32 elapsed = 50;
    unsigned int ticks = 0;
    int sides[2];
    int focused;
    int mouseDown = 0;
    int activate;
    int configured = 0;
    int titleMenu = scene == SWC_FLIGHT_TITLE;
    int smooth;
    int selected = canContinue ? 2 : 1;
    int savedVulnerable = bPlayerVulnerable;
    short pilot = -1;
    int cursorVisible = SDL_ShowCursor(SDL_QUERY);
    int object;
    int index;
    int result = SWC_MOVIE_ERROR;

    SwcResetFlightInput();
    SDL_SetWindowMouseGrab(swcCinemaWindow, SDL_FALSE);
    SDL_ShowCursor(titleMenu ? SDL_ENABLE : SDL_DISABLE);
    if (titleMenu) {
        SDL_SetCursor(SDL_GetDefaultCursor());
        if (SwcCMGetChunk(swcCinemaSpaceCmf, "RCRM", 47, &menu) != 0)
            goto done;
        for (index = 0; index < 3; index++) {
            if (SwcGetFramePtr(&menu, index, &frame) != 0)
                goto done;
            bounds[index] = (SDL_Rect){frame.x, frame.y, frame.width, frame.height};
            menuTextures[index] = SdlCreateSwcTexture(swcCinemaRenderer,
                &menu, index, swcCinemaColors);
            if (menuTextures[index] == NULL)
                goto done;
        }
        /* Expanded DATA/0 mission records 32..35 (+0xa0a + index*76),
         * nav 16 (+0x14ba + 16*88). No campaign mission is borrowed. */
        memcpy(savedShips, &aMissionShips[32], sizeof(savedShips));
        memcpy(&aMissionShips[32], titleShips, sizeof(titleShips));
        memset(&aMissionNavPoints[16], 0, sizeof(aMissionNavPoints[16]));
        aMissionNavPoints[16].type = 1;
        configured = 1;
        memset(aeObjectClass, 0, sizeof(aeObjectClass));
        memset(nShipMissionIndices, 0xff, sizeof(nShipMissionIndices));
        memset(acShipTargetTable, 0xff, sizeof(acShipTargetTable));
        zero_vector(&aShipPositionsArray[0]);
        zero_vector(&aShipVelocity[0]);
        nCurrentNavigationPoint = 16;
        nCurrentWave = -1;
        cMissionObjectiveCountValue = 0;
        nYourWingman = -1;
        nCannedSceneMode = 1;
        bCurrentPlayerDestroyed = 0;
        bPlayerVulnerable = 0;
        nArcadeState = 0;
        bInitialFormationSetup = 1;
        for (index = 0; index < 4; index++) {
            set_objects_data((index + 1), titleShips[index].type, -1);
            Set_up_ship_info((index + 1), (index + 32), 16);
            find_next_ship_turn_slot((index + 1));
        }
        bInitialFormationSetup = 0;
        cViewObject = 1;
        SdlPlaySwcMusic("VICTORY.MooV", 50);
    } else {
        if (SdlCreateSwcHudTextFont(swcCinemaRenderer, &font, 10) != 0)
            goto done;
        cViewObject = 0;
        remove_nav_pointer();
        if (scene == SWC_FLIGHT_EJECTION) {
            if (SwcLoadFlightImages(swcCinemaCockpitCmf, swcCinemaSpaceCmf,
                    OBJECT_TYPE_EJECTED_PILOT, &swcCinemaImages[OBJECT_TYPE_EJECTED_PILOT]) != 0)
                goto done;
            pilot = find_vacant_3d_object();
            /* WC1's starfield owns slots 34..48 and repopulates them
             * on camera changes. Keep the pilot outside that range. */
            if (pilot >= 34 && pilot < 49) {
                for (pilot = 49; pilot <= SPACE_LAST_MOVING_OBJECT; pilot++) {
                    if (aeObjectClass[pilot] == OBJECT_CLASS_NULL)
                        break;
                }
                if (pilot > SPACE_LAST_MOVING_OBJECT)
                    pilot = -1;
            }
            if (pilot == -1) {
                /* A full effects pool must not prevent escape. Reclaim
                 * one transient effect, preserving ships and hazards. */
                for (object = 10; object <= SPACE_LAST_MOVING_OBJECT; object++) {
                    if ((object < 34 || object >= 49) &&
                        (aeObjectClass[object] == OBJECT_CLASS_EXPLOSION ||
                         aeObjectClass[object] == OBJECT_CLASS_DEBRIS ||
                         aeObjectClass[object] == OBJECT_CLASS_PROJECTILE)) {
                        pilot = object;
                        remove_object(pilot);
                        break;
                    }
                }
            }
            if (pilot == -1) {
                SDL_SetError("No free SWC object slot for the ejected pilot");
                goto done;
            }
            set_objects_data(pilot, OBJECT_TYPE_EJECTED_PILOT, -1);
            asObjectCounterArray[pilot] = 32000;
            copy_frame(0, pilot);
            aShipPositionsArray[pilot] = aShipPositionsArray[0];
            ScaleFixedVector(&aShipUpVector[pilot], -0x500, &aShipVelocity[pilot]);
            AddFixedVectors(&aShipVelocity[pilot], &aShipVelocity[0], &aShipVelocity[pilot]);
            cViewObject = pilot;
            /* The pilot has left the ship; later ship damage must not
             * change the already-selected ejection into a player death. */
            bPlayerVulnerable = 0;
            SdlPlaySwcMusic("EJECT-IM.MooV", 50);
        } else {
            SdlPlaySwcMusic("FUNERAL.MooV", 50);
        }
    }
    nCameraViewMode = 16;
    cCurrentCockpitView = 4;
    asObjectCollisionRadius[EYE_OBJECT] = MaxShort(10,
        asObjectCollisionRadius[cViewObject]);
    copy_frame(cViewObject, EYE_OBJECT);
    position_relative_ijk(&aShipPositionsArray[EYE_OBJECT], cViewObject, 500, 0, 2000);
    zero_vector(&aShipVelocity[EYE_OBJECT]);
    look_at(cViewObject);
    SwcUpdateSceneCamera();
    SwcGenerateStars();
    nRenderedSpaceFrame = 0;
    focused = (SDL_GetWindowFlags(swcCinemaWindow) & SDL_WINDOW_INPUT_FOCUS) != 0;
    SdlResetFrameInterpolation();
    previous = SDL_GetTicks();
    for (;;) {
        now = SDL_GetTicks();
        activate = 0;
        while (SDL_PollEvent(&event)) {
            if (SdlHandleSwcEvent(swcCinemaWindow, &event, 0))
                continue;
            if (event.type == SDL_QUIT || (event.type == SDL_WINDOWEVENT &&
                event.window.event == SDL_WINDOWEVENT_CLOSE)) {
                result = SWC_MOVIE_QUIT;
                goto done;
            }
            if (event.type == SDL_WINDOWEVENT) {
                if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST ||
                    event.window.event == SDL_WINDOWEVENT_MINIMIZED) {
                    focused = 0;
                    armedKey = SDL_SCANCODE_UNKNOWN;
                    mouseDown = 0;
                } else if (event.window.event == SDL_WINDOWEVENT_FOCUS_GAINED ||
                           event.window.event == SDL_WINDOWEVENT_RESTORED) {
                    focused = (SDL_GetWindowFlags(swcCinemaWindow) & SDL_WINDOW_INPUT_FOCUS) != 0;
                }
            }
            if (!focused)
                continue;
            /* Title_Sequence and the camera scenes run with the Actions
             * menu, and so Pause, disabled; Escape skips only scenes. */
            if (event.type == SDL_KEYDOWN && !event.key.repeat) {
                if (!titleMenu && (event.key.keysym.sym == SDLK_ESCAPE ||
                           event.key.keysym.sym == SDLK_BACKSPACE)) {
                    armedKey = event.key.keysym.scancode;
                } else if (event.key.keysym.sym == SDLK_SPACE ||
                    event.key.keysym.sym == SDLK_RETURN ||
                    event.key.keysym.sym == SDLK_KP_ENTER) {
                    armedKey = event.key.keysym.scancode;
                } else if (titleMenu &&
                    (event.key.keysym.sym == SDLK_UP || event.key.keysym.sym == SDLK_DOWN ||
                     event.key.keysym.sym == SDLK_LEFT || event.key.keysym.sym == SDLK_RIGHT ||
                     event.key.keysym.sym == SDLK_TAB)) {
                    /* Retail CODE_07 Title_Sequence +0x2018..+0x20d4: either
                     * step wraps between two choices; Continue needs a game. */
                    if (canContinue)
                        selected = 3 - selected;
                    SdlPlaySwcSound(30, 255);
                }
            }
            if (event.type == SDL_KEYUP && armedKey != SDL_SCANCODE_UNKNOWN &&
                event.key.keysym.scancode == armedKey) {
                if (!titleMenu && (event.key.keysym.sym == SDLK_ESCAPE ||
                                   event.key.keysym.sym == SDLK_BACKSPACE)) {
                    result = SWC_MOVIE_SKIPPED;
                    goto done;
                }
                activate = 1;
                armedKey = SDL_SCANCODE_UNKNOWN;
            }
            if (titleMenu && event.type == SDL_MOUSEMOTION) {
                mouse = (SDL_Point){event.motion.x, event.motion.y};
                for (index = 1; index <= 2; index++) {
                    if ((index != 2 || canContinue) &&
                        SDL_PointInRect(&mouse, &bounds[index]))
                        selected = index;
                }
            }
            if (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT)
                mouseDown = 1;
            if (event.type == SDL_MOUSEBUTTONUP && event.button.button == SDL_BUTTON_LEFT) {
                mouse = (SDL_Point){event.button.x, event.button.y};
                if (mouseDown) {
                    if (!titleMenu) {
                        activate = 1;
                    } else {
                        for (index = 1; index <= 2; index++) {
                            if ((index != 2 || canContinue) &&
                                SDL_PointInRect(&mouse, &bounds[index])) {
                                selected = index;
                                activate = 1;
                            }
                        }
                    }
                }
                mouseDown = 0;
            }
        }
        SdlPauseSwcSound(!focused);
        if (activate && focused && (titleMenu || ticks > 40)) {
            result = titleMenu && selected == 2 ? SWC_TITLE_CONTINUE : SWC_MOVIE_FINISHED;
            break;
        }
        if (focused)
            elapsed += SDL_min(now - previous, 250);
        else
            elapsed = 0;
        previous = now;
        /* Unfocused scenes still redraw the frozen picture, including
         * after window exposure, resize or fullscreen changes. */
        smooth = focused && SdlFrameInterpolationEnabled();
        if (!focused)
            goto draw_scene;
        if (elapsed < 50) {
            /* Smooth spaceflight draws the scene between the steps too. */
            if (smooth && SdlBeginInterpolatedFlightFrame(elapsed * 256 / 50))
                goto draw_scene;
            SDL_Delay(8);
            continue;
        }
        elapsed %= 50;
        if (titleMenu) {
            sides[0] = sides[1] = 0;
            for (object = 1; object < 10; object++) {
                if (aeObjectClass[object] < OBJECT_CLASS_SHIP)
                    continue;
                sides[aeShipSide[object] != SIDE_IMPERIAL]++;
                if (aeObjectClass[object] == OBJECT_CLASS_SHIP &&
                    (Vector_magnitude(&aShipPositionsArray[object]) >> 8) > 100000 &&
                    aeSpecialManeuvers[object] != SPECIAL_MANEUVER_UNKNOWN_9)
                    Explosion(object);
            }
            for (index = 0; index < 4; index++) {
                if (sides[titleShips[index].side != SIDE_IMPERIAL] == 0) {
                    aMissionShips[index + 32].state = 0;
                    init_ship((index + 32), 16);
                }
            }
        } else if (ticks == 40) {
            Explosion(0);
        } else if (ticks > 40 && !wingman_dead() && !any_enemy(nYourWingman, 14000)) {
            aeShipMissionType[nYourWingman] = MISSION_TYPE_COME_HOME;
        }
        nTickCount60Hz = (unsigned int)((uint64_t)now * 60 / 1000);
        SdlCaptureFlightPoses();
        Update_3Space();
        SwcUpdateSceneCamera();
        SwcUpdateStarField();
        nRenderedSpaceFrame++;
        ticks++;
draw_scene:
        if (SwcDrawFlight(swcCinemaRenderer, NULL, swcCinemaCockpitCmf,
                swcCinemaSpaceCmf, swcCinemaColors, swcCinemaImages, 1) != 0)
            goto done;
        if (titleMenu) {
            if (SDL_RenderCopy(swcCinemaRenderer, menuTextures[0], NULL, &bounds[0]) != 0 ||
                (nRenderedSpaceFrame % 6 < 4 &&
                 SDL_RenderCopy(swcCinemaRenderer, menuTextures[selected], NULL, &bounds[selected]) != 0))
                goto done;
        } else if (ticks > 40 &&
            SdlDrawSwcProportionalText(swcCinemaRenderer, &font,
                scene == SWC_FLIGHT_EJECTION ? 10 :
                    160 - SdlSwcTextWidth(&font, "Press <sp> to continue") / 2,
                200, swcCinemaColors[129], "Press <sp> to continue") != 0) {
            goto done;
        }
        /* Smooth spaceflight shows the steps through the frames between
           them, which the display's refresh paces. */
        if (!smooth || SdlDrawingInterpolatedFrame())
            SdlPresentSwcFrame(swcCinemaRenderer);
        if (SdlDrawingInterpolatedFrame()) {
            SdlEndInterpolatedFlightFrame();
            continue;
        }
        if (titleMenu && ticks > 10000) {
            result = SWC_MOVIE_SKIPPED;
            break;
        }
        if (!smooth)
            SDL_Delay(8);
    }
done:
    SdlEndInterpolatedFlightFrame();
    SdlResetFrameInterpolation();
    SDL_strlcpy(failure, SDL_GetError(), sizeof(failure));
    if (scene == SWC_FLIGHT_EJECTION) {
        /* Skipping the presentation still loses the abandoned ship. */
        if (pilot != -1 && ticks <= 40 && result == SWC_MOVIE_SKIPPED)
            Explosion(0);
        bPlayerVulnerable = savedVulnerable;
    }
    if (configured) {
        memcpy(&aMissionShips[32], savedShips, sizeof(savedShips));
        aMissionNavPoints[16] = savedNav;
    }
    if (titleMenu)
        SdlStopSwcMusic();
    SdlStopSwcSounds();
    if (titleMenu && (result == SWC_MOVIE_FINISHED || result == SWC_TITLE_CONTINUE))
        SdlPlaySwcSound(31, 255);
    if (titleMenu && savedCursor != NULL)
        SDL_SetCursor(savedCursor);
    SDL_ShowCursor(cursorVisible);
    SDL_DestroyTexture(font.texture);
    for (index = 0; index < 3; index++)
        SDL_DestroyTexture(menuTextures[index]);
    SDL_free(menu.data);
    SwcResetFlightInput();
    if (result == SWC_MOVIE_ERROR)
        SDL_SetError("%s", failure);
    return result;
}

int SdlRunSwcMission(const char *missionPath, int cockpitless, int fullscreen,
                     int credits)
{
    SwcCmf cockpitCmf = {0};
    SwcCmf spaceCmf = {0};
    SwcBuffer campaignData = {0};
    unsigned char *savedCampaignData = pMissionCampaignInfo;
    SwcFlightImages images[OBJECT_TYPE_COUNT] = {{0}};
    ObjectTypeData savedObjects[OBJECT_TYPE_COUNT];
    CampaignState simulatorCampaign;
    PilotRecord simulatorPilots[9];
    CampaignState titleCampaign;
    PilotRecord titlePilots[9];
    int canContinue = 0;
    int newCampaign;
    int nextDataSet;
    int jazzDeath;
    short flownSeries;
    short flownMission;
    short nextSeries;
    short nextMission;
    short sequence;
    short requiredScore;
    int seriesFailed;
    unsigned char *seriesData;
    short simulatorDataSet = 0;
    int simulatorActive = 0;
    int simulatorCompleted = 0;
    int retail = 0;
    int threeDo;
    SDL_RWops *retailFile;
    enum SwcCarrierVisit carrierVisit = SWC_CARRIER_PREFLIGHT;
    SDL_Color colors[256];
    SDL_Window *window = NULL;
    SDL_Renderer *renderer = NULL;
    Viewport savedSpaceBuffer = stSpaceBufferViewport;
    Viewport *savedMouseViewport = stMouseCursorState.viewport;
    void (*savedInputPump)(void) = pCurrentEventManagerPump;
    int savedCockpitlessView = bCockpitlessView;
    SDL_Event event;
    Uint32 windowFlags;
    Uint32 previous;
    Uint32 current;
    Uint32 tickInterval;
    Uint32 elapsed = 0;
    Uint32 lastDraw = 0;
    int redraw = 1;
    int smooth;
    char path[PATH_MAX];
    char failure[256];
    int shipCount;
    int object;
    int view;
    int paused = 0;
    int focused = 1;
    int savedCursorVisible = -1;
    int objectsConfigured = 0;
    int movieResult;
    int choice;
    int menuKey;
    int plainKey;
    int flying;
    int done = 0;
    int result = -1;

    SwcInitCharacters();
    nSwcBossmanDeath = 0;
    nCampaignDataSet = 0;
    /* The 3DO release keeps every chunk in one packet archive. */
    threeDo = SwcIs3doArchive(missionPath);
    if (threeDo && SwcOpen3doArchive(missionPath) != 0)
        goto done;
    if (SdlLoadSwcMissionData(missionPath, 1, 0) != 0)
        goto done;
    if (threeDo) {
        retail = 1;
    } else if (SdlResolvePath("CMFs/Office.CMF", path, sizeof(path))) {
        retailFile = SDL_RWFromFile(path, "rb");
        if (retailFile != NULL) {
            retail = 1;
            SDL_RWclose(retailFile);
        }
        SDL_ClearError();
    }
    if (!SdlResolvePath("CMFs/Spaceflight.CMF", path, sizeof(path)) ||
        SwcCMOpen(path, &spaceCmf) != 0)
        goto done;
    /* 3DO cels carry their own colours, and there is no resource fork. */
    if (threeDo) {
        path[0] = '\0';
        SwcGet3doUiColors(colors);
    } else if (!SdlFindSwcResources(NULL, path, sizeof(path)) ||
        SwcReadPalette(path, 251, colors) != 0) {
        SDL_SetError("Cannot read the SWC palette. Keep the application with its "
                     "resource fork (a MacBinary copy also works) or place the raw fork "
                     "beside the CMFs directory.");
        goto done;
    }
    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_TIMER |
                 SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER) != 0)
        goto done;
    savedCursorVisible = SDL_ShowCursor(SDL_QUERY);
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "nearest");
    windowFlags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
    if (fullscreen)
        windowFlags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
    window = SDL_CreateWindow("Super Wing Commander",
                               SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 960, 720,
                               windowFlags);
    if (window == NULL)
        goto done;
#ifdef _WIN32
    SDL_StopTextInput();
#endif
    renderer = SdlCreateSwcRenderer(window);
    if (renderer == NULL || SDL_RenderSetLogicalSize(renderer, 320, 240) != 0)
        goto done;
    swcRasterCanvas = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
        SDL_TEXTUREACCESS_STREAMING, SWC_FRAME_WIDTH, SWC_FRAME_HEIGHT);
    if (swcRasterCanvas == NULL ||
        SDL_SetTextureBlendMode(swcRasterCanvas, SDL_BLENDMODE_BLEND) != 0 ||
        (threeDo && SdlSetSwcPremultipliedBlend(swcRasterCanvas) != 0))
        goto done;
    if (SdlCreateSwcHudTextFont(renderer, &swcPauseFont, 10) != 0)
        goto done;
    /* Prepare shared mission state for the briefing map. No flight ticks or
       player input run while visiting the carrier or watching launch. */
    swcFlightActive = 1;
    bSwcWaitingForEscort = 0;
    nSwcCinemaResult = 0;
    swcCinemaWindow = window;
    swcCinemaRenderer = renderer;
    swcCinemaCockpitCmf = &cockpitCmf;
    swcCinemaSpaceCmf = &spaceCmf;
    swcCinemaColors = colors;
    swcCinemaImages = images;
    SwcSetObjectData(savedObjects);
    objectsConfigured = 1;
    srand(1);
    shipCount = SwcStartMissionShips();
    if (shipCount < 0 || SwcInitializeCockpit(stCampaignState.playerShipType, path) != 0)
        goto done;
    /* CODE_12 SetupSWStuff +0x4926 loads preferences before sound starts. */
    SdlLoadSwcOptions(path);
    if (SdlLoadSwcSaves(missionPath, retail) != 0) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "SWC saves unavailable", SDL_GetError(), window);
        SDL_ClearError();
    }
    if (SdlInitSwcSound(path) != 0)
        goto done;
    SetEventManagerPump(NULL);
    stMouseCursorState.viewport = &stSpaceBufferViewport;
    bCockpitlessView = 0;
    SetViewportRect(&stSpaceBufferViewport, 0, 0, 319, 199);
    if (SdlInitSwcMusic() != 0)
        goto done;
    SDL_ShowWindow(window);
    SDL_RaiseWindow(window);
    SDL_PumpEvents();
    /* The launcher's Credits action replaces the Apple menu's About item
       (retail CODE_01 DoAppleMenu +0x2a86): show only the roll, then leave. */
    if (credits) {
        if (SdlShowSwcCredits(window, renderer, path) != SWC_MOVIE_ERROR)
            result = 0;
        goto done;
    }
    movieResult = SdlPlaySwcStartup(window, renderer, path, 0);
    if (movieResult == SWC_MOVIE_ERROR)
        goto done;
    if (movieResult == SWC_MOVIE_QUIT) {
        result = 0;
        goto done;
    }
title_menu:
    SdlResetAutosave();
    SdlStopSwcSounds();
    SdlStopSwcMusic();
    SwcResetFlightInput();
    paused = 0;
    elapsed = 0;
    bSwcWaitingForEscort = 0;
    nSwcCinemaResult = 0;
    /* Title combat can destroy ships and change pilot/objective state.
     * Recreate the campaign on each menu visit and again on New Game. */
    SwcInitCharacters();
    nCampaignDataSet = 0;
    if (SdlLoadSwcMissionData(missionPath, 1, 0) != 0 || SwcStartMissionShips() < 0 ||
        SwcInitializeCockpit(stCampaignState.playerShipType, path) != 0)
        goto done;
    movieResult = SwcRunFlightScene(SWC_FLIGHT_TITLE, canContinue || nSwcContinueSlot >= 0);
    if (movieResult == SWC_MOVIE_ERROR)
        goto done;
    if (movieResult == SWC_MOVIE_SKIPPED) {
        movieResult = SdlPlaySwcStartup(window, renderer, path, 1);
        if (movieResult == SWC_MOVIE_ERROR)
            goto done;
        if (movieResult != SWC_MOVIE_QUIT)
            goto title_menu;
    }
    if (movieResult == SWC_MOVIE_QUIT) {
        result = 0;
        goto done;
    }
    if (movieResult == SWC_TITLE_CONTINUE) {
        if (canContinue) {
            stCampaignState = titleCampaign;
            memcpy(aPilotEntriesList, titlePilots, sizeof(titlePilots));
            CorrectPointers();
        } else if (SdlLoadSwcGame(nSwcContinueSlot) != 0) {
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Cannot continue", SDL_GetError(), window);
            goto title_menu;
        }
    } else {
        canContinue = 0;
        nSwcBossmanDeath = 0;
        SwcInitCharacters();
    }
    nCampaignDataSet = stCampaignState.campaignIndex;
    newCampaign = movieResult != SWC_TITLE_CONTINUE;
    bCampaignActive = 1;
    if (SdlLoadSwcCampaignData(missionPath, &campaignData) != 0)
        goto done;
prepare_mission:
    if (stCampaignState.currentSeries < 1 || stCampaignState.currentSeries > 13 ||
        stCampaignState.currentMission < 0 || stCampaignState.currentMission >=
            pMissionCampaignInfo[(stCampaignState.currentSeries - 1) * 90 + 2]) {
        SDL_SetError("Invalid SWC campaign mission");
        goto done;
    }
    if (SdlLoadSwcMissionData(missionPath, stCampaignState.currentSeries,
                            stCampaignState.currentMission) != 0)
        goto done;
    shipCount = SwcStartMissionShips();
    if (shipCount < 0 || SwcInitializeCockpit(stCampaignState.playerShipType, path) != 0)
        goto done;
    /* CODE_09 squadron +0x84 calls opening_scene before StartNewCampaign
       and GameFlow. Continue skips the opening and restores the session. */
    movieResult = newCampaign ? SdlPlaySwcOpening(window, renderer) : SWC_MOVIE_FINISHED;
    newCampaign = 0;
    if (movieResult == SWC_MOVIE_ERROR)
        goto done;
    if (movieResult == SWC_MOVIE_QUIT) {
        result = 0;
        goto done;
    }
    SdlAutosaveCampaign();
carrier_room:
    movieResult = SdlRunSwcCarrier(window, renderer, missionPath, path, carrierVisit);
    carrierVisit = SWC_CARRIER_PREFLIGHT;
    if (movieResult == -1)
        goto done;
    if (movieResult == SWC_MOVIE_QUIT) {
        result = 0;
        goto done;
    }
    if (movieResult == SWC_CARRIER_LOADED) {
        canContinue = 0;
        newCampaign = 0;
        if (SdlLoadSwcCampaignData(missionPath, &campaignData) != 0)
            goto done;
        goto prepare_mission;
    }
    if (movieResult == SWC_CARRIER_TITLE) {
        titleCampaign = stCampaignState;
        memcpy(titlePilots, aPilotEntriesList, sizeof(titlePilots));
        canContinue = 1;
        goto title_menu;
    }
    if (movieResult == SWC_CARRIER_SIMULATOR) {
        /* Retail CODE_14 ArcadeGame +0x2bbc preserves the campaign and
         * data set, then runs four missions from the chosen enemy, wrapping
         * at mission 4. Keep the mission-retry checkpoint untouched. */
        simulatorCampaign = stCampaignState;
        memcpy(simulatorPilots, aPilotEntriesList, sizeof(simulatorPilots));
        simulatorDataSet = nCampaignDataSet;
        simulatorActive = 1;
        simulatorCompleted = 0;
        nCurrentArcadeScore = 0;
        nCampaignDataSet = 0;
        stCampaignState.currentSeries = 0;
        goto simulator_mission;
    }
    canContinue = 0;
    SdlCaptureMissionCheckpoint();
launch_mission:
    movieResult = SdlPlaySwcLaunch(window, renderer, stCampaignState.playerShipType);
    if (movieResult == SWC_MOVIE_ERROR)
        goto done;
    if (movieResult == SWC_MOVIE_QUIT) {
        result = 0;
        goto done;
    }
begin_flight:
    /* Carrier/movie input never advances shared WC1 flight state. */
    paused = 0;
    elapsed = 0;
    redraw = 1;
    SdlResetFrameInterpolation();
    focused = (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) != 0;
    SdlUpdateSwcFlightMusic();
    SdlPauseSwcSound(!focused);
    SwcResetFlightInput();
    SetEventManagerPump(NULL);
    stMouseCursorState.viewport = &stSpaceBufferViewport;
    /* Input retains Win32's 320x200 viewport, independent of cockpit layout. */
    bCockpitlessView = 0;
    SetViewportRect(&stSpaceBufferViewport, 0, 0, 319, 199);
    bHostPrimaryMouseButton = 0;
    bHostSecondaryMouseButton = 0;
    nCurrentSpaceFrameValue = 0;
    swcExhaustFrame = -1;
    nRenderedSpaceFrame = 0;
    SwcTransformObjectsToView();
    SdlUpdateSwcCockpit();
    SetSpaceFlightFrameTiming();
    tickInterval = nFrameIntervalMs;
    for (object = 1; object < shipCount; object++) {
        if (SwcLoadFlightImages(&cockpitCmf, &spaceCmf,
                                aeObjectTypeList[object], &images[aeObjectTypeList[object]]) != 0)
            goto done;
    }
    previous = SDL_GetTicks();
    SDL_ShowWindow(window);
    SDL_RaiseWindow(window);
    /* Mouse grabbing does not hide the system cursor. The WC1
       bMouseCursorVisible flag controls steering input, not SDL visibility. */
    SDL_ShowCursor(focused ? SDL_DISABLE : SDL_ENABLE);
    if (focused) {
        SDL_SetWindowMouseGrab(window, SDL_TRUE);
        SwcCentreFlightMouse();
    }
    while (!done) {
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_JOYDEVICEREMOVED)
                SwcResetFlightInput();
            /* Rebound keys and mouse buttons become the inputs SWC reads.
               Gamepad buttons turn into keys only below, and stay as they are. */
            SdlSwcKeymapTranslateEvent(&event);
            if (SdlHandleSwcEvent(window, &event, 1)) {
                redraw = 1;
                continue;
            }
            if (event.type == SDL_WINDOWEVENT || event.type == SDL_KEYDOWN ||
                event.type == SDL_MOUSEWHEEL)
                redraw = 1;
            if (event.type == SDL_QUIT)
                done = 1;
            if (event.type == SDL_WINDOWEVENT) {
                if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST ||
                    event.window.event == SDL_WINDOWEVENT_MINIMIZED) {
                    focused = 0;
                    elapsed = 0;
                    SwcResetFlightInput();
                    SDL_SetWindowMouseGrab(window, SDL_FALSE);
                    SDL_ShowCursor(SDL_ENABLE);
                } else if (event.window.event == SDL_WINDOWEVENT_FOCUS_GAINED ||
                           event.window.event == SDL_WINDOWEVENT_RESTORED) {
                    focused = (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) != 0;
                    previous = SDL_GetTicks();
                    if (focused && !paused) {
                        SDL_ShowCursor(SDL_DISABLE);
                        SDL_SetWindowMouseGrab(window, SDL_TRUE);
                        SwcCentreFlightMouse();
                    }
                } else if ((event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED ||
                            event.window.event == SDL_WINDOWEVENT_DISPLAY_CHANGED) &&
                           focused && !paused) {
                    SDL_SetWindowMouseGrab(window, SDL_FALSE);
                    SDL_SetWindowMouseGrab(window, SDL_TRUE);
                }
            }
            if (focused && !paused) {
                /* SDL_RenderSetLogicalSize already converts these positions
                   to 320x240, including window scaling and letterboxing. */
                if (event.type == SDL_MOUSEMOTION) {
                    swcJoystickSteering = 0;
                    nHostMouseMessageX = SDL_clamp(event.motion.x,
                                                   stSpaceBufferViewport.left, stSpaceBufferViewport.right);
                    nHostMouseMessageY = SDL_clamp(event.motion.y,
                                                   stSpaceBufferViewport.top, stSpaceBufferViewport.bottom);
                    bMouseCursorVisible = 1;
                } else if (event.type == SDL_MOUSEWHEEL &&
                           !bCurrentPlayerDestroyed && nArcadeState == 0) {
                    int wheel = event.wheel.y;

                    if (event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED)
                        wheel = -wheel;
                    if (wheel != 0)
                        accelerate(wheel > 0 ? 1 : -1);
                } else if (event.type == SDL_MOUSEBUTTONDOWN &&
                           event.button.button == SDL_BUTTON_LEFT) {
                    /* Preserve clicks that begin and end between simulation ticks. */
                    swcGunFirePending = 1;
                } else if ((event.type == SDL_MOUSEBUTTONDOWN ||
                            event.type == SDL_MOUSEBUTTONUP) &&
                           event.button.button == SDL_BUTTON_RIGHT) {
                    nHostMouseMessageX = SDL_clamp(event.button.x,
                                                   stSpaceBufferViewport.left, stSpaceBufferViewport.right);
                    nHostMouseMessageY = SDL_clamp(event.button.y,
                                                   stSpaceBufferViewport.top, stSpaceBufferViewport.bottom);
                    if (event.type == SDL_MOUSEBUTTONDOWN) {
                        /* WC1 uses a timing-only window of 20 ticks at 60 Hz.
                           Recentring after the first click must not cancel it. */
                        swcMouseAfterburner = swcRightClickPending &&
                            (event.button.timestamp - swcLastRightClick) <=
                                20 * 1000 / 60;
                        swcLastRightClick = event.button.timestamp;
                        swcRightClickPending = 1;
                    } else {
                        swcMouseAfterburner = 0;
                    }
                    bMouseCursorVisible = 1;
                }
            }
            if (event.type == SDL_KEYDOWN && !event.key.repeat) {
                /* CODE_01 get_player_input +0x4634..+0x46fe: Command keys go
                   to the menus, other characters to SetGInputForChar, and F1-F3
                   select views. Control and Option chords type no letter. */
                menuKey = SwcMenuShortcut(event.key.keysym.mod);
                plainKey = !(event.key.keysym.mod & (KMOD_CTRL | KMOD_GUI | KMOD_ALT));
                flying = focused && !paused && !bCurrentPlayerDestroyed && nArcadeState == 0;
                view = -1;
                switch (event.key.keysym.sym) {
                case SDLK_SPACE:
                    if (plainKey && focused && !paused)
                        swcGunFirePending = 1;
                    break;
                case SDLK_RETURN:
                case SDLK_KP_ENTER:
                    if (plainKey && focused && !paused)
                        swcReleaseWeaponPending = 1;
                    break;
                case SDLK_EQUALS:
                case SDLK_MINUS:
                    /* Actions menu Accelerate/Decelerate (Cmd-= / Cmd--);
                       the plain keys are polled by SwcFlightTick. */
                    if (menuKey && flying)
                        accelerate(event.key.keysym.sym == SDLK_EQUALS ? 1 : -1);
                    break;
                case SDLK_a:
                    if ((plainKey || menuKey) && flying && !nTrainSimActive) {
                        FixedVector departure = aShipPositionsArray[0];

                        auto_pilot_sequence();
                        if (nSwcCinemaResult < 0)
                            goto done;
                        if (nSwcCinemaResult > 0) {
                            result = 0;
                            goto done;
                        }
                        focused = (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) != 0;
                        SDL_SetWindowMouseGrab(window, focused ? SDL_TRUE : SDL_FALSE);
                        SDL_ShowCursor(focused ? SDL_DISABLE : SDL_ENABLE);
                        /* Travel can move the ship by an entire nav leg.
                         * Reposition the selected camera at the arrival. */
                        if (!equ_vector(&departure, &aShipPositionsArray[0]))
                            SwcSelectFlightView(nCameraViewMode);
                        elapsed = 0;
                        previous = SDL_GetTicks();
                        if (focused)
                            SwcCentreFlightMouse();
                    }
                    break;
                case SDLK_t:
                    if ((plainKey || menuKey) && focused && !paused)
                        cycle_onscreen_targets();
                    break;
                case SDLK_g:
                    if ((plainKey || menuKey) && focused && !paused)
                        select_new_gun();
                    break;
                case SDLK_w:
                    if ((plainKey || menuKey) && focused && !paused) {
                        select_new_release_weapon((enum ObjectType)-1);
                        SdlSwcLockOff();
                    }
                    break;
                case SDLK_b:
                case SDLK_r:
                case SDLK_h:
                    /* Break/Attack Msg, Req Land/Form Wing and Help me out
                       here! (Actions menu items 13, 16 and 15). */
                    if (plainKey && flying)
                        SdlSwcCommunicate(event.key.keysym.sym == SDLK_b ? 0 :
                                          event.key.keysym.sym == SDLK_r ? 1 : 2);
                    break;
                case SDLK_e:
                    /* Taunt Enemy (Actions menu item 14). Eject from Ship has
                       no key; the computer's Eject page offers it. */
                    if (plainKey && flying)
                        SdlSwcCommunicate(3);
                    break;
                case SDLK_c:
                    /* process_player_input +0x3e56: InflightComputer. */
                    if (plainKey && flying) {
                        SwcResetFlightInput();
                        movieResult = SdlShowSwcComputer(window, renderer, path);
                        if (movieResult == SWC_MOVIE_ERROR)
                            goto done;
                        if (movieResult == SWC_MOVIE_QUIT) {
                            result = 0;
                            goto done;
                        }
                        focused = (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) != 0;
                        SwcResetFlightInput();
                        elapsed = 0;
                        previous = SDL_GetTicks();
                        if (focused)
                            SwcCentreFlightMouse();
                    }
                    break;
                case SDLK_F1:
                    /* Ctrl+F1 keeps this port's cockpitless view. */
                    if (event.key.keysym.mod & KMOD_CTRL) {
                        cockpitless = !cockpitless;
                        if (focused && !paused)
                            SwcCentreFlightMouse();
                    } else {
                        view = 0;
                    }
                    break;
                case SDLK_F2:
                    view = 14;
                    break;
                case SDLK_F3:
                    view = 4;
                    break;
                case SDLK_y:
                case SDLK_d:
                case SDLK_f:
                    /* Views menu: Cmd-Y cockpit, Cmd-D battle, Cmd-F chase. */
                    if (menuKey)
                        view = event.key.keysym.sym == SDLK_y ? 0 :
                            event.key.keysym.sym == SDLK_d ? 14 : 4;
                    break;
                case SDLK_ESCAPE:
                case SDLK_p:
                    /* Cmd-P pauses, as the Actions menu's Pause did; Escape and
                       Back pause too. */
                    if (event.key.keysym.sym == SDLK_p && !menuKey)
                        break;
                    paused = !paused;
                    elapsed = 0;
                    previous = SDL_GetTicks();
                    SwcResetFlightInput();
                    SDL_SetWindowMouseGrab(window,
                        focused && !paused ? SDL_TRUE : SDL_FALSE);
                    SDL_ShowCursor(focused && !paused ? SDL_DISABLE : SDL_ENABLE);
                    if (focused && !paused)
                        SwcCentreFlightMouse();
                    break;
                default:
                    break;
                }
                /* process_player_input +0x3de8..+0x3e56: the cockpit view
                   always applies; battle and chase return to the cockpit. */
                if (view >= 0 && flying) {
                    if (view == nCameraViewMode)
                        view = 0;
                    if (view != nCameraViewMode)
                        SwcSelectFlightView(view);
                }
            }
        }
        if (done)
            break;
        SdlPauseSwcSound(!focused || paused);
        current = SDL_GetTicks();
        if (focused && !paused)
            elapsed += SDL_min(current - previous, 250);
        else
            elapsed = 0;
        previous = current;
        while (elapsed >= tickInterval && nArcadeState == 0 && !bCurrentPlayerDestroyed) {
            nTickCount60Hz = (unsigned int)((uint64_t)SDL_GetTicks() * 60 / 1000);
            SwcFlightTick(SdlSwcKeymapKeyboardState(SDL_GetKeyboardState(NULL)),
                          SdlSwcKeymapMouseButtons(SDL_GetMouseState(NULL, NULL)));
            elapsed -= tickInterval;
            redraw = 1;
        }
        if ((nArcadeState >= 1 && nArcadeState <= 4) || nArcadeState == 6 ||
            bCurrentPlayerDestroyed) {
            SdlStopSwcSounds();
            SdlStopSwcMusic();
            SDL_SetWindowMouseGrab(window, SDL_FALSE);
            SwcResetFlightInput();
            if (IsCommChoiceMenuOpen())
                CloseCommChoiceMenu();
            if (simulatorActive) {
                if (nArcadeState == 1 && !bCurrentPlayerDestroyed && ++simulatorCompleted < 4) {
                    nTrainSimMission = (nTrainSimMission + 1) % 4;
                    goto simulator_mission;
                }
                /* Show the player's death (CODE_14 death_sequence) before the
                 * scores, which retail cut straight to. */
                if (bCurrentPlayerDestroyed) {
                    movieResult = SwcRunFlightScene(SWC_FLIGHT_DEATH, 0);
                    if (movieResult == SWC_MOVIE_ERROR)
                        goto done;
                    if (movieResult == SWC_MOVIE_QUIT) {
                        result = 0;
                        goto done;
                    }
                }
                stCampaignState = simulatorCampaign;
                memcpy(aPilotEntriesList, simulatorPilots, sizeof(simulatorPilots));
                nCampaignDataSet = simulatorDataSet;
                simulatorActive = 0;
                nTrainSimActive = 0;
                if (SdlLoadSwcMissionData(missionPath, stCampaignState.currentSeries,
                        stCampaignState.currentMission) != 0)
                    goto done;
                shipCount = SwcStartMissionShips();
                if (shipCount < 0 || SwcInitializeCockpit(stCampaignState.playerShipType, path) != 0)
                    goto done;
                carrierVisit = SWC_CARRIER_SIMULATOR_RESULTS;
                goto carrier_room;
            }
            if (nArcadeState == 6) {
                /* HandleMidGame 64 ends in the credits; GameFlow then returns
                   to the title. */
                movieResult = SdlPlaySwcCampaignTransition(window, renderer, 64, 0,
                                                           nCampaignDataSet);
                if (movieResult == SWC_MOVIE_ERROR)
                    goto done;
                if (movieResult != SWC_MOVIE_QUIT)
                    movieResult = SdlShowSwcCredits(window, renderer, path);
                if (movieResult == SWC_MOVIE_ERROR)
                    goto done;
                if (movieResult != SWC_MOVIE_QUIT)
                    goto title_menu;
                result = 0;
                goto done;
            }
            if (nArcadeState == 2) {
                movieResult = SwcRunFlightScene(SWC_FLIGHT_EJECTION, 0);
                if (movieResult == SWC_MOVIE_ERROR)
                    goto done;
                if (movieResult == SWC_MOVIE_QUIT) {
                    result = 0;
                    goto done;
                }
                nArcadeState = 2;
                check_stranded();
                if (nArcadeState != 3) {
                    choice = SwcConfirmMissionRetry(window, renderer, colors);
                    if (choice == SWC_MOVIE_FINISHED)
                        goto retry_mission;
                    if (choice != SWC_MOVIE_SKIPPED) {
                        result = choice == SWC_MOVIE_QUIT ? 0 : -1;
                        goto done;
                    }
                    /* CODE_09 GameFlow +0x1ec0..+0x1ef2: rescue costs one
                     * promotion point; first ejection queues medal 3. */
                    nArcadeState = 0;
                    bPlayerEjectedThisMission = 1;
                    stCampaignState.promotionScore = MaxShort(0,
                        (stCampaignState.promotionScore - 1));
                    stCampaignState.elapsedDate.year++;
                    if (stCampaignState.elapsedDate.year == 1)
                        nPendingMedalIndex = 3;
                    bOfficeVisitPending = 1;
                }
            } else if (nArcadeState == 4 || bCurrentPlayerDestroyed) {
                /* CODE_09 GameFlow +0x1b8e: death leads to the player's funeral,
                   without landing or PostMission statistics. */
                movieResult = SwcRunFlightScene(SWC_FLIGHT_DEATH, 0);
                if (movieResult == SWC_MOVIE_ERROR)
                    goto done;
                if (movieResult != SWC_MOVIE_QUIT) {
                    choice = SwcConfirmMissionRetry(window, renderer, colors);
                    if (choice == SWC_MOVIE_FINISHED)
                        goto retry_mission;
                    if (choice != SWC_MOVIE_SKIPPED) {
                        result = choice == SWC_MOVIE_QUIT ? 0 : -1;
                        goto done;
                    }
                    movieResult = SdlRunSwcCarrier(window, renderer, missionPath, path,
                                                    SWC_CARRIER_PLAYER_FUNERAL);
                }
                if (movieResult == SWC_MOVIE_ERROR)
                    goto done;
                if (movieResult != SWC_MOVIE_QUIT)
                    goto title_menu;
                result = 0;
                goto done;
            }
            if (nArcadeState == 3) {
                movieResult = SdlShowSwcEnding(window, renderer, path, SWC_ENDING_STRANDED);
                if (movieResult == SWC_MOVIE_ERROR)
                    goto done;
                if (movieResult != SWC_MOVIE_QUIT) {
                    choice = SwcConfirmMissionRetry(window, renderer, colors);
                    if (choice == SWC_MOVIE_FINISHED)
                        goto retry_mission;
                    if (choice != SWC_MOVIE_SKIPPED) {
                        result = choice == SWC_MOVIE_QUIT ? 0 : -1;
                        goto done;
                    }
                    goto title_menu;
                }
                result = 0;
                goto done;
            }
            cleanup_objectives();
            movieResult = bPlayerEjectedThisMission ? SWC_MOVIE_FINISHED :
                SdlPlaySwcLanding(window, renderer, stCampaignState.playerShipType, evaluate_damage(0));
            if (movieResult == SWC_MOVIE_ERROR)
                goto done;
            if (movieResult != SWC_MOVIE_QUIT) {
                /* CODE_09 PostMission +0x1672 shares WC1's player/wingman
                   statistics and badges. Keep the flown mission selected. */
                PostMission();
                flownSeries = stCampaignState.currentSeries;
                flownMission = stCampaignState.currentMission;
                nextSeries = flownSeries;
                nextMission = flownMission;
                nextDataSet = nCampaignDataSet;
                seriesFailed = 0;
                if (retail) {
                    seriesData = pMissionCampaignInfo + (flownSeries - 1) * 90;
                    sequence = flownMission + 1 >= seriesData[2] ? (signed char)seriesData[5] : -1;
                    if (sequence != -1 && (unsigned int)stCampaignState.seriesHistoryCount >=
                            SDL_arraysize(stCampaignState.seriesHistory)) {
                        SDL_SetError("SWC campaign series history is full");
                        goto done;
                    }
                    memcpy(&requiredScore, seriesData + 3, sizeof(requiredScore));
                    seriesFailed = stCampaignState.seriesScore + PlayersMissionScore() < requiredScore;
                    UpdateSeries();
                    /* SWC does not suppress repeated warp sequences as WC1
                     * does. Keep the completed mission for debriefing/tests. */
                    nPostSeriesSequence = sequence;
                    nextSeries = stCampaignState.currentSeries;
                    nextMission = stCampaignState.currentMission;
                    stCampaignState.currentSeries = flownSeries;
                    stCampaignState.currentMission = flownMission;
                }
                /* Retail GameFlow 0x0109232a skips promotion/debriefing after
                 * rescue. Random3DO's upper bound is exclusive. */
                if (!bPlayerEjectedThisMission) {
                    if (retail && RandomBelowOrEqual(4) + stCampaignState.promotionScore > 7) {
                        stCampaignState.promotionScore = 0;
                        bPromotionPending = stCampaignState.currentPilot->rank <
                            (nCampaignDataSet == 0 ? 3 : 4);
                        bOfficeVisitPending |= bPromotionPending;
                    }
                    /* Retail DeBriefing 0x0103144e uses Bossman's saved
                     * status in this scene, then restores Jazz's live slot. */
                    jazzDeath = stCampaignState.personalityDeathMission[2];
                    if (nCampaignDataSet == 2 && flownSeries == 2 && flownMission == 2)
                        stCampaignState.personalityDeathMission[2] = nSwcBossmanDeath;
                    movieResult = SdlRunSwcCarrier(window, renderer, missionPath, path,
                                                    SWC_CARRIER_DEBRIEFING);
                    stCampaignState.personalityDeathMission[2] = jazzDeath;
                    if (movieResult == SWC_MOVIE_ERROR)
                        goto done;
                    if (retail && movieResult != SWC_MOVIE_QUIT && bPromotionPending)
                        stCampaignState.currentPilot->rank++;
                }
                /* Retail GameFlow 0x010923ce handles a series transition
                 * before the funeral/ordinary awards. Ship-change offices
                 * precede the warp; campaign completions award the medal first. */
                if (retail && movieResult != SWC_MOVIE_QUIT && nPostSeriesSequence != -1) {
                    if (nPostSeriesSequence == 64 && nPendingMedalIndex >= 0) {
                        nCurrentConversationMedalIndex = nPendingMedalIndex;
                        movieResult = SdlRunSwcCarrier(window, renderer, missionPath, path, SWC_CARRIER_MEDAL);
                        if (movieResult == SWC_MOVIE_ERROR)
                            goto done;
                        nPendingMedalIndex = -1;
                    }
                    if (movieResult != SWC_MOVIE_QUIT && bOfficeVisitPending &&
                        nPostSeriesSequence != 65 && nPostSeriesSequence != 0 && nPostSeriesSequence != 1) {
                        movieResult = SdlRunSwcCarrier(window, renderer, missionPath, path, SWC_CARRIER_OFFICE);
                        if (movieResult == SWC_MOVIE_ERROR)
                            goto done;
                        bOfficeVisitPending = 0;
                    }
                    if (movieResult != SWC_MOVIE_QUIT && nPostSeriesSequence != 64) {
                        movieResult = SdlPlaySwcCampaignTransition(window, renderer, nPostSeriesSequence,
                            nPostSeriesSequence == 2 || nPostSeriesSequence == 4 ? nextSeries : seriesFailed,
                            nCampaignDataSet);
                        if (movieResult == SWC_MOVIE_ERROR)
                            goto done;
                    }
                    if (movieResult != SWC_MOVIE_QUIT && nextSeries == -1) {
                        if (nCampaignDataSet == 2) {
                            movieResult = SdlShowSwcEnding(window, renderer, path, SWC_ENDING_CAMPAIGN);
                            if (movieResult == SWC_MOVIE_ERROR)
                                goto done;
                            if (movieResult != SWC_MOVIE_QUIT)
                                goto title_menu;
                        } else {
                            /* MoveNewCampaign retains career and pilot state,
                             * reloads CMP data and clears the series history. */
                            nextDataSet++;
                            movieResult = SdlPlaySwcCampaignTransition(window, renderer, -1, 0, nextDataSet);
                            if (movieResult == SWC_MOVIE_ERROR)
                                goto done;
                            nextSeries = 1;
                            nextMission = 0;
                        }
                    }
                }
                if (movieResult != SWC_MOVIE_QUIT && nCurrentWingmanKilledThisMission) {
                    /* GameFlow +0x218c dispatches the lost-wingman service
                       after any debriefing. The flown mission remains selected. */
                    movieResult = SdlRunSwcCarrier(window, renderer, missionPath, path,
                                                    SWC_CARRIER_WINGMAN_FUNERAL);
                    if (movieResult == SWC_MOVIE_ERROR)
                        goto done;
                }
                /* Retail 0x0109254e..0x0109257c also handles pending office
                 * visits and medals when no series transition was selected. */
                if (retail && movieResult != SWC_MOVIE_QUIT && bOfficeVisitPending) {
                    movieResult = SdlRunSwcCarrier(window, renderer, missionPath, path,
                                                    SWC_CARRIER_OFFICE);
                    if (movieResult == SWC_MOVIE_ERROR)
                        goto done;
                    if (movieResult != SWC_MOVIE_QUIT)
                        bOfficeVisitPending = 0;
                }
                if (retail && movieResult != SWC_MOVIE_QUIT && nPendingMedalIndex >= 0) {
                    nCurrentConversationMedalIndex = nPendingMedalIndex;
                    movieResult = SdlRunSwcCarrier(window, renderer, missionPath, path,
                                                    SWC_CARRIER_MEDAL);
                    if (movieResult == SWC_MOVIE_ERROR)
                        goto done;
                    if (movieResult != SWC_MOVIE_QUIT)
                        nPendingMedalIndex = -1;
                }
            }
            if (movieResult != SWC_MOVIE_QUIT) {
                if (retail) {
                    if (nextDataSet != nCampaignDataSet) {
                        nCampaignDataSet = nextDataSet;
                        stCampaignState.campaignIndex = nCampaignDataSet;
                        stCampaignState.seriesHistoryCount = 0;
                        memset(stCampaignState.seriesHistory, 0, sizeof(stCampaignState.seriesHistory));
                        if (SdlLoadSwcCampaignData(missionPath, &campaignData) != 0)
                            goto done;
                        if (nCampaignDataSet == 2) {
                            /* Retail CorrectPointers 0x010704d8/0x01070536
                             * restores these records before their replacements join. */
                            static const PilotRecord bossman = {"CHEN", "BOSSMAN", 1, 2, 73, 94, 2};
                            static const PilotRecord paladin = {"TAGGART", "PALADIN", 2, 2, 72, 48, 2};

                            aPilotEntriesList[2] = bossman;
                            aPilotEntriesList[5] = paladin;
                        }
                    }
                    stCampaignState.currentSeries = nextSeries;
                    stCampaignState.currentMission = nextMission;
                    /* Retail UpdateDate 0x01091dea advances exactly one day
                     * within a system, five on arrival (WC1 randomizes it). */
                    pCurrentCampaignDate->day += nextMission == 0 ? 5 : 1;
                    if (pCurrentCampaignDate->day >= 366) {
                        pCurrentCampaignDate->day -= 365;
                        pCurrentCampaignDate->year++;
                    }
                    /* Retail UpdateStoryEvents 0x01091942 introduces the
                     * replacement pilots at these two mission boundaries. */
                    if (nCampaignDataSet == 2 && nextMission == 1) {
                        if (nextSeries == 2) {
                            static const PilotRecord jazz = {"COLSON", "JAZZ", 1, 0, 4, 5, 2};

                            nSwcBossmanDeath = stCampaignState.personalityDeathMission[2];
                            aPilotEntriesList[2] = jazz;
                            stCampaignState.personalityDeathMission[2] = 0;
                        } else if (nextSeries == 3) {
                            static const PilotRecord doomsday = {"MONTCLAIR", "DOOMSDAY", 0, 0, 7, 11, 2};

                            aPilotEntriesList[5] = doomsday;
                            stCampaignState.personalityDeathMission[5] = 0;
                        }
                    }
                    goto prepare_mission;
                }
                goto title_menu;
            }
            result = 0;
            goto done;
        }
        /* Smooth spaceflight shows the steps through the frames between
           them while the flight runs; a pause shows the step itself, and
           what follows it starts from there. */
        smooth = focused && !paused && SdlFrameInterpolationEnabled();
        if (!smooth)
            SdlResetFrameInterpolation();
        /* Like Win32, draw after updating the world. Polling input need not
           rasterize the same CMF sprites again between simulation ticks.
           Periodic redraws also expire option notices while paused. */
        if (redraw || current - lastDraw >= tickInterval) {
            if (SwcDrawFlight(renderer, swcCockpitTexture, &cockpitCmf, &spaceCmf, colors,
                              images, cockpitless) != 0)
                goto done;
            if (paused && SwcDrawPauseMessage(renderer, colors) != 0)
                goto done;
            if (!smooth)
                SdlPresentSwcFrame(renderer);
            lastDraw = SDL_GetTicks();
            redraw = 0;
        }
        /* The display's refresh paces these frames. */
        if (smooth) {
            if (SwcPresentInBetweenFrame(renderer, swcCockpitTexture, &cockpitCmf, &spaceCmf,
                    colors, images, cockpitless, elapsed, tickInterval) != 0)
                goto done;
            continue;
        }
        /* Do not add another polling delay when rendering used the time
           remaining until the next physics tick. */
        current = elapsed + (SDL_GetTicks() - previous);
        if (!focused || paused)
            SDL_Delay(8);
        else if (current < tickInterval)
            SDL_Delay(SDL_min(8, tickInterval - current));
    }
    result = 0;
    goto done;
simulator_mission:
    stCampaignState.currentMission = nTrainSimMission;
    if (SdlLoadSwcMissionData(missionPath, 0, nTrainSimMission) != 0)
        goto done;
    shipCount = SwcStartMissionShips();
    if (shipCount < 0 || SwcInitializeCockpit(4, path) != 0)
        goto done;
    /* SwcStartMissionShips already loads the first action sphere's ships. */
    nTrainSimActive = 1;
    nArcadeWave = 0;
    nArcadeBonusCountdown = 0;
    nCurrentWave = aMissionNavPoints[nCurrentNavigationPoint + 1].type == 2 ? 2 : -1;
    FigureArcadeTime();
    goto begin_flight;
retry_mission:
    SdlRestoreMissionCheckpoint();
    if (SdlLoadSwcMissionData(missionPath, stCampaignState.currentSeries,
                            stCampaignState.currentMission) != 0)
        goto done;
    shipCount = SwcStartMissionShips();
    if (shipCount < 0 || SwcInitializeCockpit(stCampaignState.playerShipType, path) != 0)
        goto done;
    paused = 0;
    elapsed = 0;
    bSwcWaitingForEscort = 0;
    nSwcCinemaResult = 0;
    goto launch_mission;
done:
    SDL_strlcpy(failure, SDL_GetError(), sizeof(failure));
    pMissionCampaignInfo = savedCampaignData;
    SDL_free(campaignData.data);
    if (simulatorActive) {
        stCampaignState = simulatorCampaign;
        memcpy(aPilotEntriesList, simulatorPilots, sizeof(simulatorPilots));
        nCampaignDataSet = simulatorDataSet;
    }
    nTrainSimActive = 0;
    SdlFreeSwcSound();
    SdlSetKeyboardSnapshot(NULL);
    SwcResetFlightInput();
    if (swcFlightActive) {
        SdlEndJoystickSpaceflight();
        SetCinematicFrameTiming();
    }
    stSpaceBufferViewport = savedSpaceBuffer;
    stMouseCursorState.viewport = savedMouseViewport;
    SetEventManagerPump(savedInputPump);
    bCockpitlessView = savedCockpitlessView;
    swcFlightActive = 0;
    bCampaignActive = 0;
    swcCinemaWindow = NULL;
    swcCinemaRenderer = NULL;
    swcCinemaCockpitCmf = NULL;
    swcCinemaSpaceCmf = NULL;
    swcCinemaColors = NULL;
    swcCinemaImages = NULL;
    if (objectsConfigured)
        memcpy(aObjectTypeData, savedObjects, sizeof(aObjectTypeData));
    if (window != NULL)
        SDL_SetWindowMouseGrab(window, SDL_FALSE);
    if (savedCursorVisible >= 0)
        SDL_ShowCursor(savedCursorVisible);
    for (object = 0; object < OBJECT_TYPE_COUNT; object++) {
        for (view = 0; (uint32_t)view < images[object].count; view++)
            SdlFreeSwcRasterImage(&images[object].views[view]);
        SDL_free(images[object].views);
        SDL_free(images[object].exhaust.data);
    }
    SdlFreeSwcCockpit();
    SDL_DestroyTexture(swcCockpitTexture);
    swcCockpitTexture = NULL;
    swcFlightCockpitModel = -1;
    SDL_DestroyTexture(swcRasterCanvas);
    swcRasterCanvas = NULL;
    SDL_DestroyTexture(swcPauseFont.texture);
    SDL_zero(swcPauseFont);
    SdlFreeSwcOptions();
    for (view = 0; view < (int)SDL_arraysize(swcStarTextures); view++) {
        SDL_DestroyTexture(swcStarTextures[view]);
        swcStarTextures[view] = NULL;
    }
    SDL_DestroyRenderer(renderer);
    SdlShutdownJoysticks();
    SDL_DestroyWindow(window);
    SDL_Quit();
    SwcCMClose(&spaceCmf);
    SwcCMClose(&cockpitCmf);
    SwcClose3doArchive();
    if (result != 0)
        SDL_SetError("%s", failure);
    return result;
}
