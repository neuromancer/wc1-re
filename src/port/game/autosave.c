/* SDL campaign checkpoints: the autosave in slot 8, which the existing
 * SaveGame serializer keeps in the original 828-byte SAVEGAME.WLD format,
 * and the retry after a lost mission, from its start or from the last
 * autopilot arrival. */
#include "wc1.h"

#include <errno.h>

/* The panel's second line, below the first. */
#define SDL_RETRY_LINE_HEIGHT 11

/* A ship flying with the player, as the autopilot left it. */
typedef struct SdlCheckpointShip {
    short missionShip;
    FixedVector position;
    FixedVector right;
    FixedVector up;
    FixedVector forward;
    FixedVector velocity;
    int speed;
    int fuel;
    short damage;
    short armor[4];
    short shield[2];
    short maximumShield[2];
    short gunEnergy;
    signed char hullDamage;
    signed char ionDriveDamage;
    signed char pilotHitPoints;
    signed char destroyedWeapons;
    signed char communicator;
    signed char weapons[0x47];
} SdlCheckpointShip;

/* The mission at the last autopilot arrival. Its nav point's other ships
 * are rebuilt from the mission's tables, as on arrival. */
typedef struct SdlFlightCheckpoint {
    short navPoint;
    CampaignState campaign;
    PilotRecord pilots[9];
    MissionHeaderDisk header;
    MissionNavPoint navPoints[MISSION_NAV_POINT_COUNT];
    MissionShipRecord missionShips[MISSION_SHIP_STORAGE_COUNT];
    MissionObjective objectives[MISSION_OBJECTIVE_COUNT];
    signed char flightPath[MISSION_OBJECTIVE_COUNT];
    signed char objectiveCount;
    signed char flightPathIndex;
    signed char objective;
    short playerKills;
    short wingmanKills;
    short medalScore;
    int playerDestroyed;
    int wingmanKilled;
    short wingman; /* nYourWingman's mission ship, or -1 */
    signed char componentDamage[COMPONENT_COUNT];
    int releaseWeapon;
    enum ObjectType gunType;
    short shipCount;
    SdlCheckpointShip ships[10];
} SdlFlightCheckpoint;

static int autosaveEnabled;
/* 0: ask before replacing an occupied slot; 1: this campaign owns it;
 * -1: disabled for the current game, including any saves loaded within it. */
static int autosavePermission;
static CampaignState missionCheckpoint;
static PilotRecord missionPilots[9];
static int missionCheckpointValid;
static SdlFlightCheckpoint flightCheckpoint;
static int flightCheckpointValid;
/* The retry prompt chose it: SdlResumeFlightCheckpoint applies it. */
static int flightCheckpointPending;

void SdlCaptureMissionCheckpoint(void)
{
    missionCheckpointValid = !nTrainSimActive && stCampaignState.currentSeries > 0;
    missionCheckpoint = stCampaignState;
    memcpy(missionPilots, aPilotEntriesList, sizeof(missionPilots));
    flightCheckpointValid = 0;
    flightCheckpointPending = 0;
}

/* The flags a lost mission leaves for the barracks. */
static void SdlClearMissionOutcome(void)
{
    bPlayerEjectedThisMission = 0;
    bPromotionPending = 0;
    bOfficeVisitPending = 0;
    bPlayerShipTypeChanged = 0;
    nPendingMedalIndex = -1;
    nPostSeriesSequence = -1;
    nPlayerCollisionObject = -1;
    nArcadeState = 0;
    bEscapePressedFlag = 0;
}

void SdlRestoreMissionCheckpoint(void)
{
    if (!missionCheckpointValid)
        return;
    stCampaignState = missionCheckpoint;
    memcpy(aPilotEntriesList, missionPilots, sizeof(missionPilots));
    CorrectPointers();
    /* Ships, damage, ammunition and objectives are rebuilt by mission setup.
     * Restore campaign changes (including deaths/ace flags) before that setup. */
    SdlClearMissionOutcome();
}

static void SdlCaptureCheckpointShip(SdlCheckpointShip *ship, short obj)
{
    ship->missionShip = nShipMissionIndices[obj];
    ship->position = aShipPositionsArray[obj];
    ship->right = aShipRightVector[obj];
    ship->up = aShipUpVector[obj];
    ship->forward = aShipFwdVec[obj];
    ship->velocity = aShipVelocity[obj];
    ship->speed = anShipSpeed[obj];
    ship->fuel = anShipFuelsTable[obj];
    ship->damage = asShipAccumulatedDmg[obj];
    memcpy(ship->armor, aasShipArmor[obj], sizeof(ship->armor));
    memcpy(ship->shield, aasShipShield[obj], sizeof(ship->shield));
    memcpy(ship->maximumShield, aasShipMaximumShieldTable[obj], sizeof(ship->maximumShield));
    ship->gunEnergy = asShipWpnEnergyList[obj];
    ship->hullDamage = acShipDmg[obj];
    ship->ionDriveDamage = acShipIonDriveDmg[obj];
    ship->pilotHitPoints = acPilotHitPointsArray[obj];
    ship->destroyedWeapons = acShipDestroyedWeaponCountArray[obj];
    ship->communicator = acShipCommunicatorArray[obj];
    memcpy(ship->weapons, aShipWeaponsTable[obj], sizeof(ship->weapons));
}

static void SdlRestoreCheckpointShip(const SdlCheckpointShip *ship, short obj)
{
    aShipPositionsArray[obj] = ship->position;
    aShipRightVector[obj] = ship->right;
    aShipUpVector[obj] = ship->up;
    aShipFwdVec[obj] = ship->forward;
    aShipVelocity[obj] = ship->velocity;
    anShipSpeed[obj] = ship->speed;
    anShipFuelsTable[obj] = ship->fuel;
    asShipAccumulatedDmg[obj] = ship->damage;
    memcpy(aasShipArmor[obj], ship->armor, sizeof(ship->armor));
    memcpy(aasShipShield[obj], ship->shield, sizeof(ship->shield));
    memcpy(aasShipMaximumShieldTable[obj], ship->maximumShield, sizeof(ship->maximumShield));
    asShipWpnEnergyList[obj] = ship->gunEnergy;
    acShipDmg[obj] = ship->hullDamage;
    acShipIonDriveDmg[obj] = ship->ionDriveDamage;
    acPilotHitPointsArray[obj] = ship->pilotHitPoints;
    acShipDestroyedWeaponCountArray[obj] = ship->destroyedWeapons;
    acShipCommunicatorArray[obj] = ship->communicator;
    memcpy(aShipWeaponsTable[obj], ship->weapons, sizeof(ship->weapons));
    recalc_max_velocity(obj);
}

/* The player and its teammates, which stay with it between nav points. */
static int SdlFliesWithPlayer(short obj)
{
    return (aeObjectClass[obj] == OBJECT_CLASS_SHIP ||
            aeObjectClass[obj] == OBJECT_CLASS_CAPITAL_SHIP) &&
        acShipSpawnNavPt[obj] == -1 && aeSpecialManeuvers[obj] != SPECIAL_MANEUVER_UNKNOWN_9;
}

static const SdlCheckpointShip *SdlFindCheckpointShip(short missionShip)
{
    short index;

    for (index = 0; index < flightCheckpoint.shipCount; index++) {
        if (flightCheckpoint.ships[index].missionShip == missionShip)
            return &flightCheckpoint.ships[index];
    }
    return NULL;
}

void SdlCaptureFlightCheckpoint(void)
{
    SdlFlightCheckpoint *checkpoint = &flightCheckpoint;
    short obj;

    if (!missionCheckpointValid)
        return;
    checkpoint->navPoint = nCurrentNavigationPoint;
    checkpoint->campaign = stCampaignState;
    memcpy(checkpoint->pilots, aPilotEntriesList, sizeof(checkpoint->pilots));
    checkpoint->header = stCurrentMissionHeader;
    memcpy(checkpoint->navPoints, aMissionNavPoints, sizeof(checkpoint->navPoints));
    memcpy(checkpoint->missionShips, aMissionShips, sizeof(checkpoint->missionShips));
    memcpy(checkpoint->objectives, aMissionObjectivesArray, sizeof(checkpoint->objectives));
    memcpy(checkpoint->flightPath, abFlightPathList, sizeof(checkpoint->flightPath));
    checkpoint->objectiveCount = cMissionObjectiveCountValue;
    checkpoint->flightPathIndex = cCurrentNavPtIdx;
    checkpoint->objective = cCurrentObjective;
    checkpoint->playerKills = nPlayerKillTotal;
    checkpoint->wingmanKills = nWingmanKillCount;
    checkpoint->medalScore = nMissionMedalScoreValue;
    checkpoint->playerDestroyed = bCurrentPlayerDestroyed;
    checkpoint->wingmanKilled = nCurrentWingmanKilledThisMission;
    checkpoint->wingman = nYourWingman != -1 ? nShipMissionIndices[nYourWingman] : -1;
    memcpy(checkpoint->componentDamage, acPlayerComponentDamageList,
           sizeof(checkpoint->componentDamage));
    checkpoint->releaseWeapon = nSelectedReleaseWeaponIndex;
    checkpoint->gunType = eSelectedGunType;
    checkpoint->shipCount = 0;
    for (obj = 0; obj < 10; obj++) {
        if (SdlFliesWithPlayer(obj))
            SdlCaptureCheckpointShip(&checkpoint->ships[checkpoint->shipCount++], obj);
    }
    flightCheckpointValid = 1;
}

/* Before init_mission: the campaign as it was at the checkpoint. */
static void SdlRestoreFlightCheckpointCampaign(void)
{
    stCampaignState = flightCheckpoint.campaign;
    memcpy(aPilotEntriesList, flightCheckpoint.pilots, sizeof(aPilotEntriesList));
    CorrectPointers();
    SdlClearMissionOutcome();
}

void SdlResumeFlightCheckpoint(void)
{
    SdlFlightCheckpoint *checkpoint = &flightCheckpoint;
    const SdlCheckpointShip *ship;
    short index;
    short obj;

    if (!flightCheckpointPending)
        return;
    flightCheckpointPending = 0;
    /* init_mission set the mission up from its start. */
    stCampaignState = checkpoint->campaign;
    CorrectPointers();
    stCurrentMissionHeader = checkpoint->header;
    memcpy(aMissionNavPoints, checkpoint->navPoints, sizeof(aMissionNavPoints));
    memcpy(aMissionShips, checkpoint->missionShips, sizeof(aMissionShips));
    memcpy(aMissionObjectivesArray, checkpoint->objectives, sizeof(aMissionObjectivesArray));
    memcpy(abFlightPathList, checkpoint->flightPath, sizeof(abFlightPathList));
    cMissionObjectiveCountValue = checkpoint->objectiveCount;
    cCurrentNavPtIdx = checkpoint->flightPathIndex;
    cCurrentObjective = checkpoint->objective;
    nPlayerKillTotal = checkpoint->playerKills;
    nWingmanKillCount = checkpoint->wingmanKills;
    nMissionMedalScoreValue = checkpoint->medalScore;
    bCurrentPlayerDestroyed = checkpoint->playerDestroyed;
    nCurrentWingmanKilledThisMission = checkpoint->wingmanKilled;
    /* Teammates lost before the checkpoint stay lost. */
    for (obj = 1; obj < 10; obj++) {
        if (SdlFliesWithPlayer(obj) && SdlFindCheckpointShip(nShipMissionIndices[obj]) == NULL) {
            if (aeObjectClass[obj] == OBJECT_CLASS_CAPITAL_SHIP)
                FreePacketAndClear(&apObjShapeArray[obj], 0);
            remove_object(obj);
        }
    }
    /* Ships that joined at a nav point after the start join here. */
    for (index = 0; index < checkpoint->shipCount; index++) {
        ship = &checkpoint->ships[index];
        obj = find_ship_index(ship->missionShip);
        if (obj == -1) {
            obj = init_ship(ship->missionShip, checkpoint->navPoint);
            aMissionShips[ship->missionShip] = checkpoint->missionShips[ship->missionShip];
        }
        if (obj != -1)
            SdlRestoreCheckpointShip(ship, obj);
    }
    memcpy(acPlayerComponentDamageList, checkpoint->componentDamage,
           sizeof(acPlayerComponentDamageList));
    nSelectedReleaseWeaponIndex = checkpoint->releaseWeapon;
    eSelectedGunType = checkpoint->gunType;
    nYourWingman = find_ship_index(checkpoint->wingman);
    /* RunSpaceFlight starts at the player's nav point, as for the original's
       start override, and LaunchPlayerShip skips the carrier's launch. */
    aMissionShips[stCurrentMissionHeader.playerMissionShip].navPoint = checkpoint->navPoint;
    bEscapePressedFlag = 1;
}

/* ShowModalTextPanel's panel, with a second line. */
static short SdlShowTwoLinePanel(const char *first, const char *second)
{
    ShortRect bounds = stModalTextBounds;
    short halfWidth;
    short secondHalfWidth;

    if (pModalTextPanel == 0)
        pModalTextPanel = AllocateTaggedMemory(sizeof(ModalTextPanel), 0);
    if (pModalTextPanel == 0)
        return 0;
    if (InitializeModalTextPanel(pModalTextPanel, 0, stModalTextBounds, cBlackColour,
                                 cBlackColour, cBlackColour) == 0)
        goto failed;
    halfWidth = MeasureTextPixelWidthClamped(first) / 2;
    secondHalfWidth = MeasureTextPixelWidthClamped(second) / 2;
    if (secondHalfWidth > halfWidth)
        halfWidth = secondHalfWidth;
    RestoreModalTextPanel(pModalTextPanel);
    bounds.left = 159 - halfWidth;
    bounds.right = 161 + halfWidth;
    bounds.bottom += SDL_RETRY_LINE_HEIGHT;
    if (InitializeModalTextPanel(pModalTextPanel, 0, bounds, cViewportClearColour,
                                 cBlueColour, cRedColour) == 0)
        goto failed;
    DrawModalTextPanel(pModalTextPanel, 0, 6, 2, "%s", first);
    DrawModalTextPanel(pModalTextPanel, 0, 6 + SDL_RETRY_LINE_HEIGHT, 2, "%s", second);
    DIBslam();
    DIBslamReal();
    return 1;

failed:
    ReleasePacketHandle(pModalTextPanel);
    pModalTextPanel = 0;
    return 0;
}

int SdlRetryMission(void)
{
    int key = 0;
    int savedCursorShowCount = nMouseCursorShowCount;
    void (*savedPump)(void) = pCurrentEventManagerPump;
    short shown;

    if (!missionCheckpointValid)
        return 0;
    SdlStopVoice();
    SdlSuspendMouseGrab();
    /* Read discrete choices without the legacy joystick-to-mouse polling. */
    SetEventManagerPump(NULL);
    SdlSetJoystickRetryMode(1);
    nMouseCursorShowCount = 0;
    if (flightCheckpointValid)
        shown = SdlShowTwoLinePanel(C_("font0", "Enter/A/1: Retry  Esc/B/2: Continue story"),
                                    C_("font0", "C/X/3: Last autopilot checkpoint"));
    else
        shown = ShowModalTextPanel(0, C_("font0", "Enter/A/1: Retry  Esc/B/2: Continue story"));
    if (shown != 0) {
        FlushInputEvents();
        do {
            key = WaitForStreamInputKey();
            if (key == 'c')
                key = 'C';
        } while (key != VK_RETURN && key != VK_ESCAPE &&
                 (key != 'C' || !flightCheckpointValid));
        ReleaseModalTextPanel();
    }
    FlushInputEvents();
    ClearDebugPauseFlags();
    SdlSetJoystickRetryMode(0);
    SetEventManagerPump(savedPump);
    nMouseCursorShowCount = savedCursorShowCount;
    SdlResumeMouseGrab();
    if (key == 'C') {
        SdlRestoreFlightCheckpointCampaign();
        flightCheckpointPending = 1;
    } else if (key == VK_RETURN) {
        /* A restart begins without the checkpoint. */
        flightCheckpointValid = 0;
        SdlRestoreMissionCheckpoint();
    } else {
        return 0;
    }
    /* Rewind the flight music's stream and drop a pending trigger, so the
     * death or ejection music cannot run on into the relaunch. */
    StopMusicUnlessSuppressed();
    ClearStreamerTrigger();
    return 1;
}

void SdlConfigureAutosave(int enabled)
{
    autosaveEnabled = enabled != 0;
    autosavePermission = 0;
}

void SdlResetAutosave(void)
{
    /* A return to the title screen or a new campaign starts a fresh game.
     * Keep the launcher's persistent enabled/disabled preference intact. */
    autosavePermission = 0;
    missionCheckpointValid = 0;
    flightCheckpointValid = 0;
    flightCheckpointPending = 0;
}

void SdlResumeAutosave(int resumeAutosave)
{
    /* Loading another save must not undo a declined overwrite. Otherwise,
     * only loading the autosave itself permits continuing it without a prompt. */
    if (autosavePermission < 0)
        return;
    autosavePermission = resumeAutosave ? 1 : 0;
}

void SdlAutosaveCampaign(void)
{
    SaveGameDiskRecord previous;
    SaveGameRecord checkpoint = {0};
    short file;
    int valid;

    if (!autosaveEnabled || autosavePermission < 0 || !bCampaignActive ||
        nTrainSimActive || stCampaignState.currentSeries <= 0)
        return;

    if (SdlSwcFlightActive()) {
        /* The SWC host has its own renderer and slot file. Keep the same
         * permission policy and use SaveGame's shared record conversion. */
        if (autosavePermission == 0 && LoadGame(SDL_AUTOSAVE_SLOT, &checkpoint)) {
            const SDL_MessageBoxButtonData buttons[] = {
                {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 0, "Keep saved game"},
                {0, 1, "Replace autosave"}
            };
            SDL_MessageBoxData dialog = {SDL_MESSAGEBOX_WARNING, SDL_GetKeyboardFocus(),
                "SWC autosave", "Replace the previous campaign's autosave?",
                2, buttons, NULL};
            int answer = 0;

            if (SDL_ShowMessageBox(&dialog, &answer) != 0 || answer != 1) {
                autosavePermission = -1;
                return;
            }
        }
        if (SdlSaveSwcGame(SDL_AUTOSAVE_SLOT) == 0) {
            autosavePermission = 1;
            return;
        }
        autosavePermission = -1;
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "SWC autosave failed",
            SDL_GetError(), SDL_GetKeyboardFocus());
        return;
    }

    PromptInsertNumberedDisk(0x10);
    file = OpenDataFileOrDie(SdlSaveGameFileName());
    if (file < 0 && errno == ENOENT) {
        CreateEmptySaveGameFile();
        file = OpenDataFileOrDie(SdlSaveGameFileName());
    }
    if (file < 0)
        goto failed;
    /* Unlike EnsureSaveGameFile, never recreate an existing file of an
     * unexpected size. Also distinguish an unreadable slot from an empty one. */
    valid = filelength(file) == 8 * sizeof(SaveGameDiskRecord) &&
        _lseek(file, SDL_AUTOSAVE_SLOT * sizeof(previous), SEEK_SET) != -1 &&
        _read(file, &previous, sizeof(previous)) == sizeof(previous);
    CloseDataFile(file);
    if (!valid)
        goto failed;

    if (autosavePermission == 0 && previous.occupied != 0) {
        int confirmed = 0;
        int savedCursorShowCount = nMouseCursorShowCount;

        /* The cursor can already be hidden after the initial simulator.
         * Preserve its visibility across the same text panel used by saves. */
        nMouseCursorShowCount = 0;
        SdlSuspendMouseGrab();
        if (ShowModalTextPanel(0, C_("font0", "Overwrite autosave? (Y/N)")) != 0) {
            FlushInputEvents();
            confirmed = toupper((unsigned char)WaitForStreamInputKey()) == 'Y';
            ReleaseModalTextPanel();
        }
        SdlResumeMouseGrab();
        nMouseCursorShowCount = savedCursorShowCount;
        if (!confirmed) {
            autosavePermission = -1;
            return;
        }
    }

    strcpy(checkpoint.description, "autosave");
    checkpoint.occupied = 1;
    checkpoint.campaign = stCampaignState;
    memcpy(checkpoint.pilots, aPilotEntriesList, sizeof(checkpoint.pilots));
    memcpy(checkpoint.objectives, aMissionObjectivesArray,
           sizeof(checkpoint.objectives));
    if (!SaveGame(SDL_AUTOSAVE_SLOT, &checkpoint))
        goto failed;
    autosavePermission = 1;
    return;

failed:
    autosavePermission = -1;
    fprintf(stderr, "Cannot autosave to slot 8 in %s.\n", SdlSaveGameFileName());
    {
        char message[256];

        SDL_snprintf(message, sizeof(message), "Could not read or write %s.\n"
            "Autosave is off for this game. Check the file and its permissions.\n"
            "You can still use manual save slots 1-7.", SdlSaveGameFileName());
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Autosave failed", message, hMainWindow);
    }
}
