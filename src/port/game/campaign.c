/* SDL campaign selection and Win32 Secret Missions compatibility. */
#include "wc1.h"

int nPilotTransferState;
int nPilotTransferCampaign = 1;
int nLaunchCampaign;
int bLaunchSm15;

/* SM2 plays the same whichever release supplied its files; DOS installs
 * take its Kilrathi Saga logical files 80-84 from SdlCompleteDosInstallTable. */
int SdlPlayingSm2(void)
{
    return nCampaignDataSet == 2 && !SdlSwcFlightActive();
}

short SdlDebriefingWingmanFrame(short personality)
{
    if (SdlPlayingSm2()) {
        if (personality == 2)
            return 15; /* Jazz replaces Bossman. */
        if (personality == 5)
            return 16; /* Doomsday replaces Paladin. */
    }
    return personality + 9;
}

/* PCSHIP.V05 splits the Dralthi hull across two frames (#68). */
void SdlDrawDralthiOnDeck(short x, short y)
{
    if (bScrambleCanopyClosed == 0)
        DrawSpriteDefault(&stSceneBuffer, x + 80, y - 20,
                          pScrambleCanopyShape, nScrambleCanopyOffset);
    DrawSpriteDefault(&stSceneBuffer, x + 120, y + 28,
                      pScrambleShipShape, nSceneScrambleCanopyFrameValue);
    DrawSpriteDefault(&stSceneBuffer, x, y, pScrambleCockpitShapePtr, 0);
    DrawSpriteDefault(&stSceneBuffer, x + 320, y + 56,
                      pScrambleCockpitShapePtr, 1);
}

const ScrambleShipDetail *SdlDralthiLandingDetail(short slot)
{
    /* DOS SM2.EXE's landing damage positions for PCSHIP.V05, packet 5. */
    static const ScrambleShipDetail details[32] = {
        {3,   8, 60}, {3,   5, 63}, {3,  67, 58}, {3, 135, 69},
        {3, 158, 76}, {3, 205, 59}, {3, 238, 62}, {3, 250, 60},
        {3, 348, 63}, {3, 390, 58}, {4,  20,  9}, {4,  24, 39},
        {4,  39, 35}, {4,  40, 55}, {4,  48, 48}, {4,  49, 29},
        {4,  56, 25}, {4,  54, 47}, {4,  75, 46}, {4,  93, 47},
        {4, 136, 49}, {4, 174, 54}, {4, 183, 44}, {5,   3, 23},
        {5,  25, 20}, {5,   8, 52}, {5,  53, 37}, {6, 172, 44},
        {7, 134, 49}, {1,  53, 32}, {0,   2, 15}, {2,   2, 34}
    };

    return &details[slot];
}

/* The save file follows the launch (issue #50): COVERT.WLD for SM1.5
 * (issue #47), CRUSADE.WLD for the DOS SM2.EXE, and otherwise SAVEGAME.WLD,
 * where the pilot transfer finds WC1's and SM1's pilots. */
const char *SdlSaveGameFileName(void)
{
    if (nPilotTransferState == 1)
        return "SAVEGAME.WLD";
    if (bLaunchSm15)
        return "COVERT.WLD";
    return nLaunchCampaign == 2 && SdlUsingDosData() ? "CRUSADE.WLD" : "SAVEGAME.WLD";
}

/* SM2's captured-Dralthi disguise, as DOS SM2.EXE plays it (issue #31): in a
 * sphere whose wave links to itself, Kilrathi ignore the player's Dralthi
 * until its guns hit one of theirs. */
static int bSdlSm2Disguised;

/* Each sphere starts without the disguise. */
void SdlSm2ClearDisguise(void)
{
    bSdlSm2Disguised = 0;
}

/* Whether the sphere's wave link of this type to linkedNav starts the
 * disguise, instead of activating its sphere as in WC1. */
int SdlSm2StartDisguise(short navPoint, short linkedNav, short type)
{
    /* g_playerShip: the type of the player's mission ship. */
    if (!SdlPlayingSm2() || linkedNav != navPoint || type == 0 ||
        aMissionShips[stCurrentMissionHeader.playerMissionShip].type !=
            OBJECT_TYPE_DRALTHI)
        return 0;
    bSdlSm2Disguised = 1;
    return 1;
}

int SdlSm2Disguised(void)
{
    return bSdlSm2Disguised;
}

/* Whether the ship scanner, looking for enemies, overlooks other: a Kilrathi
 * ship passes over a Dralthi on the other side while the disguise holds. */
int SdlSm2Overlooks(short scanner, short other)
{
    return bSdlSm2Disguised && aeObjectTypeList[other] == OBJECT_TYPE_DRALTHI &&
        aeShipSide[scanner] == SIDE_KILRATHI;
}

/* A gun shot that a Confederation Dralthi fired and that hit a Kilrathi
 * ship ends the disguise. */
void SdlSm2DisguiseHit(short shooter, short victim)
{
    if (bSdlSm2Disguised && shooter >= 0 && shooter < SPACE_OBJECT_COUNT &&
        aeShipSide[victim] == SIDE_KILRATHI &&
        aeObjectTypeList[shooter] == OBJECT_TYPE_DRALTHI &&
        aeShipSide[shooter] == SIDE_IMPERIAL)
        bSdlSm2Disguised = 0;
}

void SdlSetSm2Pilots(PilotRecord *pilots, int fresh)
{
    /* SM2.EXE initial roster (0x4a92d8); LoadGame (0x4686bc) changes
     * only names, retaining the statistics of transferred/saved pilots. */
    static const PilotRecord jazz = {"COLSON", "JAZZ", 3, 2, 18, 23, 3};
    static const PilotRecord doomsday = {"MONTCLAIR", "DOOMSDAY", 3, 2, 18, 23, 3};
    size_t size = fresh ? sizeof(PilotRecord) : offsetof(PilotRecord, portrait);

    memcpy(&pilots[2], &jazz, size);
    memcpy(&pilots[5], &doomsday, size);
}

void SdlSetCampaignShips(void)
{
    /* SM2.EXE replaces object records 10 and 14 and the ace names (0x4a63c4).
     * Preserve loaded resources when changing campaigns. */
    static const unsigned char dralthiWeapons[0x47] = {
        6, 26, 0, 0, 0, 61, 0, 0, 26, 0, 0, 0, 62, 0, 0,
        28, 0, 0, 0, 59, 0, 0, 28, 0, 0, 0, 60, 0, 1,
        29, 0, 0, 0, 56, 0, 1, 29, 0, 0, 0, 58, 0, 1
    };
    static const ObjectTypeData hriss = {
        "Hriss", OBJECT_CLASS_SHIP, 140, 140, 1024, 4, 200000, 6, 6000,
        33, 20, NULL, 716, 8, 8, 16, 1200,
        {6, 25, 0, 0, 0, 41, 0, 0, 25, 0, 0, 0, 44, 0, 0,
         26, 0, 0, 0, 21, 0, 0, 26, 0, 0, 0, 30, 0, 0,
         29, 0, 0, 0, 31, 0, 0, 29, 0, 0, 0, 31, 0, 1},
        150, 180, 160, 170, 150, 150, NULL, NULL
    };
    static unsigned char originalDralthiWeapons[sizeof(dralthiWeapons)];
    static unsigned char originalSnakeirWeapons[sizeof(aObjectTypeData[0].weaponLoadout)];
    static ObjectTypeData originalSpikeri;
    static const char *originalAces[4];
    static int active;
    ObjectTypeData *ship = &aObjectTypeData[OBJECT_TYPE_SPIKERI];
    ObjectTypeData *dralthi = &aObjectTypeData[OBJECT_TYPE_DRALTHI];
    ObjectTypeData *snakeir = &aObjectTypeData[OBJECT_TYPE_SNAKEIR];
    unsigned char *animation = ship->animation;
    int sm2 = SdlPlayingSm2();
    int ace;

    if (SdlSwcFlightActive() || sm2 == active)
        return;
    if (sm2) {
        originalSpikeri = *ship;
        memcpy(originalDralthiWeapons, dralthi->weaponLoadout,
               sizeof(originalDralthiWeapons));
        memcpy(originalSnakeirWeapons, snakeir->weaponLoadout,
               sizeof(originalSnakeirWeapons));
        memcpy(originalAces, apszKilrathiAceNames, sizeof(originalAces));
    }
    memcpy(ship, sm2 ? &hriss : &originalSpikeri, offsetof(ObjectTypeData, shapeSet));
    ship->animation = animation;
    memcpy(dralthi->weaponLoadout, sm2 ? dralthiWeapons : originalDralthiWeapons,
           sizeof(originalDralthiWeapons));
    /* DOS SM2 gives the Snakeir the same weapon mounts as the Fralthi (#69). */
    memcpy(snakeir->weaponLoadout,
           sm2 ? aObjectTypeData[OBJECT_TYPE_FRALTHI].weaponLoadout
               : originalSnakeirWeapons,
           sizeof(snakeir->weaponLoadout));
    for (ace = 0; ace < 4; ace++)
        apszKilrathiAceNames[ace] = sm2 ? "Drakhai" : originalAces[ace];
    active = sm2;
}

int SdlValidateExpansionSave(const CampaignState *campaign)
{
    unsigned char *series;
    int valid;
    int sm2 = campaign->campaignIndex == 2;
    short logicalFile;

    if (campaign->campaignIndex < 1 || campaign->campaignIndex > 2)
        return 0;
    logicalFile = asCampaignPilotFiles[campaign->campaignIndex];

    if (!SdlHasSecretMissions(campaign->campaignIndex) || campaign->currentSeries < 1 ||
        campaign->currentSeries > (sm2 ? 9 : 8) || campaign->currentMission < 0 ||
        campaign->seriesHistoryCount < 0 || campaign->seriesHistoryCount >= 8 ||
        campaign->playerShipType < OBJECT_TYPE_HORNET ||
        (campaign->playerShipType > OBJECT_TYPE_RAPTOR &&
         !(sm2 && campaign->playerShipType == OBJECT_TYPE_DRALTHI)) ||
        GetPacketSize(pDiskFileRecords[logicalFile].name, 1) != 1170)
        return 0;
    series = PacketLoad(pDiskFileRecords[logicalFile].name, 1, NULL, 0, 0);
    if (!series)
        return 0;
    valid = campaign->currentMission < series[(campaign->currentSeries - 1) * 90 + 2];
    ReleasePacketHandle(series);
    return valid;
}

int SdlTransferPilot(short slot, short campaign)
{
    SaveGameRecord source;

    if (!SdlHasSecretMissions(campaign) || !LoadGame(slot, &source) ||
        source.campaign.campaignIndex >= campaign)
        return 0;
    /* TRANSFER.EXE 0x417bc7: initial campaign + all nine pilots, medals and
     * badges. Deaths, aces, dates and mission progress use the initial state.
     * Start in memory; the existing save/autosave UI chooses a destination. */
    ResetCampaignData();
    memcpy(aPilotEntriesList, source.pilots, sizeof(source.pilots));
    memcpy(stCampaignState.medals, source.campaign.medals, sizeof(stCampaignState.medals));
    memcpy(stCampaignState.badges, source.campaign.badges, sizeof(stCampaignState.badges));
    stCampaignState.campaignIndex = nCampaignDataSet = campaign;
    if (campaign == 2)
        SdlSetSm2Pilots(aPilotEntriesList, 0);
    CorrectPointers();
    LoadPacketIntoBuffer(asCampaignPilotFiles[campaign], 0, pConstellationDefinitionsPtr);
    LoadPacketIntoBuffer(asCampaignPilotFiles[campaign], 1, pMissionCampaignInfo);
    LoadMissionData(1, 0);
    Build_objective_list();
    bCampaignActive = 1;
    bCampaignStartupMode = bPanRoomTransition = 0;
    nQueuedCampaignIndex = -1;
    /* Done transferring: the autosave goes to the new campaign's save file. */
    nPilotTransferState = 2;
    SdlResetAutosave();
    SdlAutosaveCampaign();
    return 1;
}
