/**
 * @file
 * @ingroup campaign
 * @brief The barracks: campaign save and load.
 *
 * Address range 41a9d0-41c50f. The menu tables precede the modal renderer's
 * literals, then the SAVEGAME.WLD literals; the palette flag that follows
 * starts a separate unit after this file's string pool.
 */
#include "wc1.h"
#ifndef SDL_PORT
#include <process.h>
#endif
#include <sys/stat.h>

#ifdef SDL_PORT
/* BarracksScreen ends the table at the poster outside SM2. */
TitleMenuRegion aBarracksMenuRegions[22] = {
#else
const TitleMenuRegion aBarracksMenuRegions[21] = {
#endif
    { 1, 137, 88, 149, 94 },
    { 1, 110, 88, 136, 94 },
    { 1, 172, 88, 184, 94 },
    { 1, 185, 88, 210, 94 },
    { 1, 133, 98, 146, 107 },
    { 1, 100, 98, 132, 107 },
    { 1, 174, 98, 189, 107 },
    { 1, 190, 98, 220, 107 },
    { 1, 124, 114, 142, 128 },
    { 1, 81, 114, 123, 128 },
    { 1, 178, 114, 197, 128 },
    { 1, 198, 114, 238, 128 },
    { 1, 109, 141, 135, 164 },
    { 1, 50, 141, 108, 164 },
    { 1, 185, 141, 213, 164 },
    { 1, 214, 141, 268, 164 },
    { 1, 288, 39, 311, 85 },
    { 1, 9, 33, 39, 95 },
    { 1, 218, 37, 248, 78 },
    { 1, 86, 44, 181, 78 },
#ifdef SDL_PORT
    /* SM2's poster: the DOS SM2.EXE barracks (147:1039) has this hot spot,
       which the Kilrathi Saga's SM2.EXE dropped and wcdx put back. */
    { 1, 70, 44, 85, 68 },
#endif
    { -1, 0, 0, 0, 0 }
}; /* 0x00463008 */

ShortPoint aBarracksBunkOrigins[8] = {
    {109, 86}, {170, 86}, {98, 95}, {173, 95},
    {78, 110}, {176, 110}, {42, 136}, {183, 136}
}; /* 0x004693c8 */
const char *apszSaveCampaignMenuLabels[2] = {
    NC_("font0", "Save this campaign  "),
    NC_("font0", "Save this campaign  ")
}; /* 0x004693e8 */
#ifdef SDL_PORT
char *apszBarracksMenuLabels[21] = {
#else
char *apszBarracksMenuLabels[20] = {
#endif
    0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0,
    NC_("font0", "Mission Hangar"),
    NC_("font0", "Return to the Bar"),
    NC_("font0", "Quit Wing Commander"),
    NC_("font0", "View your medals"),
#ifdef SDL_PORT
    NC_("font0", "Check poster out")
#endif
}; /* 0x004693f0 */
ShortRect stModalTextBounds = { 24, 40, 296, 60 }; /* 0x00469440 */
ModalTextPanel *pModalTextPanel = 0; /* 0x00469448 */
short asCampaignPilotFiles[3] = {DISK_FILE_CAMP_000, DISK_FILE_CAMP_001, DISK_FILE_CAMP_002}; /* 0x00469450 */
short asCampaignBriefingFiles[3] = {DISK_FILE_BRIEFING_000, DISK_FILE_BRIEFING_001, DISK_FILE_BRIEFING_002}; /* 0x00469458 */
short asMissionDataFiles[3] = {DISK_FILE_MODULE_000, DISK_FILE_MODULE_001, DISK_FILE_MODULE_002}; /* 0x00469460 */

/* Linker commons defined here; LINK orders them by identifier hash. */
int bSavedGameExists; /* 0x005a7d9c */

/* Function start: 0x41A9D0 */
short InitializeModalTextPanel(ModalTextPanel *panel, short fontIndex,
                               ShortRect bounds,
                               short clearColour,
                               short backgroundColour,
                               short borderColour)
{
    *(ShortRect *)&panel->left = bounds;
    panel->previousContext = pCurTextContext;
    pCurTextContext = &panel->context;
    panel->context = stDefaultTxtContext;
    if (fontIndex == -1)
        fontIndex = 1;
    InitializeTextContextFromFont(&panel->context, fontIndex,
                                  clearColour,
                                  backgroundColour);
    panel->viewport = stModalSrcViewport;
    *(ShortRect *)&panel->viewport.left =
        *(ShortRect *)&panel->savedBackground.left =
        *(ShortRect *)&panel->left;
    if (AllocateViewport(&panel->savedBackground, clearColour, 0) == 0)
        return 0;
    CopyViewportContents(&panel->viewport, &panel->savedBackground);
    panel->context.text = szTxtWorkspaceBuffer;
    panel->context.viewport = &panel->viewport;
    ResetStringBuilder(&panel->context);
    EraseTextContextBackground(&panel->context);
    DrawViewportBorder(&panel->viewport, panel->left, panel->top,
                       panel->right, panel->bottom, borderColour);
    return 1;
}

/* Function start: 0x41AAE0 */
void DrawModalTextPanel(ModalTextPanel *panel, short x, short y,
                        unsigned char alignment,
                        const char *format, ...)
{
    char text[84];

    va_list arguments;

    va_start(arguments, format);
    vsprintf(text, format, arguments);
    va_end(arguments);
    SetTextCursor((panel->left + x),
                  (panel->top + y));
    panel->context.alignment = alignment;
    strcat(text, "%P");
    FormatTextBufferFromStart(text);
}

/* Function start: 0x41AB60 */
void RestoreModalTextPanel(ModalTextPanel *panel)
{
    CopyViewportContents(&panel->savedBackground, &panel->viewport);
    free_viewport(&panel->savedBackground);
    pCurTextContext = panel->previousContext;
}

/* Function start: 0x41AB90 */
short ShowModalTextPanel(short fontIndex, const char *format, ...)
{
    ShortRect bounds;
    short halfWidth;
    char text[52];

#ifdef SDL_PORT
    va_list arguments;

    va_start(arguments, format);
    vsprintf(text, format, arguments);
    va_end(arguments);
#else
    vsprintf(text, format, (char *)(&format + 1));
#endif
    bounds = stModalTextBounds;
    if (pModalTextPanel == 0) {
        pModalTextPanel = AllocateTaggedMemory(sizeof(ModalTextPanel), 0);
    }
    if (pModalTextPanel == 0)
        return 0;
    if (InitializeModalTextPanel(pModalTextPanel, fontIndex,
                                 stModalTextBounds,
                                 cBlackColour, cBlackColour,
                                 cBlackColour) == 0) {
        ReleasePacketHandle(pModalTextPanel);
        pModalTextPanel = 0;
        return 0;
    }
    halfWidth = MeasureTextPixelWidthClamped(text);
    halfWidth = (halfWidth * 8 / 16);
    RestoreModalTextPanel(pModalTextPanel);
    bounds.left = (159 - halfWidth);
    bounds.right = (161 + halfWidth);
    if (InitializeModalTextPanel(pModalTextPanel, fontIndex,
                                 bounds, cViewportClearColour,
                                 cBlueColour, cRedColour) == 0) {
        ReleasePacketHandle(pModalTextPanel);
        pModalTextPanel = 0;
        return 0;
    }
    DrawModalTextPanel(pModalTextPanel, 0, 6, 2, text);
    DIBslam();
    DIBslamReal();
    return 1;
}

/* Function start: 0x41AD10 */
void ReleaseModalTextPanel(void)
{
    if (pModalTextPanel != 0) {
        RestoreModalTextPanel(pModalTextPanel);
        ReleasePacketHandle(pModalTextPanel);
        pModalTextPanel = 0;
        DIBslam();
        DIBslamReal();
    }
}

/* Function start: 0x41AD50 */
short AnySavedGames(void)
{
    SaveGameRecord gameRecord;
    short slot;
    short found;

    found = 0;
    for (slot = 0; slot < 8; slot++) {
        if (LoadGame(slot, &gameRecord) != 0) {
            found = 1;
            if (gameRecord.campaign.campaignIndex > 0)
                bSavedGameExists = 1;
        }
    }
    return found;
}

/* Function start: 0x41ADA0 */
void CreateEmptySaveGameFile(void)
{
    SaveGameDiskRecord diskRecord;
    SaveGameRecord gameRecord;
    SaveGameDiskObjective *diskObjective;
    MissionObjective *gameObjective;
    unsigned char *diskBytes;
    unsigned char *gameBytes;
    short *diskDeathMission;
    int *gameDeathMission;
    short file;
    short slot;
    int index;
    SaveGameDiskCampaignState *diskCampaign = &diskRecord.campaign;

    slot = 0;
    gameRecord.occupied = 0;
    PromptInsertNumberedDisk(0x10);
#ifdef SDL_PORT
    file = CreateDataFile(SdlSaveGameFileName());
#else
    file = CreateDataFile("SAVEGAME.WLD");
#endif
    if (file >= 0) {
        for (; slot < 8; slot++) {
            sprintf(gameRecord.description, "game %d", slot + 1);
            diskBytes = (unsigned char *)diskRecord.description;
            gameBytes = (unsigned char *)gameRecord.description;
            memcpy(diskBytes, gameBytes, sizeof(diskRecord.description));
            diskRecord.occupied = gameRecord.occupied;
            memcpy(diskRecord.pilots, gameRecord.pilots,
                   sizeof(diskRecord.pilots));
            diskCampaign->currentPilot =
                (int)gameRecord.campaign.currentPilot;
            diskCampaign->playerShipType =
                (short)gameRecord.campaign.playerShipType;

            diskBytes = diskCampaign->medals;
            gameBytes = gameRecord.campaign.medals;
            for (index = 0; index < 5; index++) {
                diskBytes[index] = gameBytes[index];
            }

            diskBytes = diskCampaign->badges;
            gameBytes = gameRecord.campaign.badges;
            for (index = 0; index < 12; index++) {
                diskBytes[index] = gameBytes[index];
            }

            diskCampaign->currentMission =
                gameRecord.campaign.currentMission;
            diskCampaign->currentSeries =
                gameRecord.campaign.currentSeries;
            diskCampaign->seriesHistoryCount =
                gameRecord.campaign.seriesHistoryCount;
            diskBytes = (unsigned char *)
                diskCampaign->seriesHistory;
            gameBytes = (unsigned char *)
                gameRecord.campaign.seriesHistory;
            for (index = 0; index < 8; index++) {
                diskBytes[index] = gameBytes[index];
            }

            gameDeathMission =
                gameRecord.campaign.personalityDeathMission;
            diskDeathMission =
                diskCampaign->personalityDeathMission;
            for (; diskDeathMission <
                       diskCampaign->personalityDeathMission + 8;
                 gameDeathMission++, diskDeathMission++) {
                *diskDeathMission = *gameDeathMission;
            }

            diskBytes = diskCampaign->aceFlags;
            gameBytes = gameRecord.campaign.aceFlags;
            for (index = 0; index < 4; index++) {
                diskBytes[index] = gameBytes[index];
            }
            diskCampaign->currentDate =
                gameRecord.campaign.currentDate;
            diskCampaign->elapsedDate.day =
                gameRecord.campaign.elapsedDate.day;
            diskCampaign->elapsedDate.year =
                gameRecord.campaign.elapsedDate.year;
            diskCampaign->promotionScore =
                gameRecord.campaign.promotionScore;
            diskCampaign->missionScore =
                gameRecord.campaign.missionScore;
            diskCampaign->seriesScore =
                gameRecord.campaign.seriesScore;
            diskCampaign->campaignIndex =
                gameRecord.campaign.campaignIndex;

            gameObjective = gameRecord.objectives;
            diskObjective = diskRecord.objectives;
            for (; diskObjective < diskRecord.objectives + 16;
                 gameObjective++, diskObjective++) {
                diskObjective->mapX = gameObjective->mapX;
                diskObjective->mapY = gameObjective->mapY;
                diskObjective->field_4 = gameObjective->field_4;
                diskObjective->type = gameObjective->type;
                diskObjective->index = gameObjective->index;
                diskObjective->flags = gameObjective->flags;
                diskObjective->displayName =
                    (int)gameObjective->displayName;
                diskObjective->name = (int)gameObjective->name;
                gameBytes = (unsigned char *)&gameObjective->position;
                diskBytes = (unsigned char *)&diskObjective->position;
                ((FixedVector *)diskBytes)->x = ((FixedVector *)gameBytes)->x;
                ((FixedVector *)diskBytes)->y = ((FixedVector *)gameBytes)->y;
                ((FixedVector *)diskBytes)->z = ((FixedVector *)gameBytes)->z;
            }

            WriteDataFileAtOffset(file,
                                  slot * 0x33c, 0x33c,
                                  &diskRecord);
        }
        CloseDataFile(file);
    }
}

/* Function start: 0x41B020 */
void EnsureSaveGameFile(void)
{
    short file;
    long length;

    PromptInsertNumberedDisk(0x10);
#ifdef SDL_PORT
    file = OpenDataFileOrDie(SdlSaveGameFileName());
#else
    file = OpenDataFileOrDie("SAVEGAME.WLD");
#endif
    if (file < 0) {
        CreateEmptySaveGameFile();
        return;
    }
    length = filelength(file);
    CloseDataFile(file);
    if (length != 0x19e0)
        CreateEmptySaveGameFile();
}

/* Function start: 0x41B070 */
void InitializeBarracksAnimation(BarracksAnimationState *state)
{
    short bunk;

    for (bunk = 0; bunk < 8; bunk++) {
        state->bunks[bunk].animationFrame =
            RandomInRange(0, 13);
        state->bunks[bunk].animationPeriod =
            (RandomInRange(0, 12) + 13);
        state->bunks[bunk].animationTick = 0;
    }
    state->fallingY = -99;
    state->fallingDelay = 20;
    state->impactFrame = 49;
    state->blinkDelay = 0;
    state->fallingVelocity = 0;
    state->animationTick = 0;
    state->menuLabel = 0;
    state->eyesOpen = 1;
}

/* Function start: 0x41B0E0 */
void FreeBarracksMenuLabel(char **label)
{
    if (*label != 0 &&
        *label != apszSaveCampaignMenuLabels[0] &&
        *label != apszSaveCampaignMenuLabels[1]) {
        ReleasePacketHandle(*label);
        *label = 0;
    }
}

/* Function start: 0x41B110 */
void SetAwakenBarracksMenuLabel(char **label, short series, short mission,
                                char *description)
{
    FreeBarracksMenuLabel(label);
#ifdef SDL_PORT
    /* MSVC 4.20 accepts %Fs as its legacy far-string conversion. */
    sprintf(szTxtWorkspaceBuffer, C_("font0", "Awaken %s."), description);
#else
    sprintf(szTxtWorkspaceBuffer, "Awaken %Fs.", description);
#endif
    *label = AllocateTaggedMemory(
        strlen(szTxtWorkspaceBuffer) + 2, 0);
    DosMemcpy(*label, szTxtWorkspaceBuffer,
              strlen(szTxtWorkspaceBuffer) + 2);
}

/* Function start: 0x41B180 */
void FreeBarracksMenuLabels(void)
{
    const char *saveCampaignLabel;
    short bunk;

    saveCampaignLabel = apszSaveCampaignMenuLabels[0];
    for (bunk = 0; bunk < 8; bunk++) {
        if (apszBarracksMenuLabels[bunk * 2] !=
            saveCampaignLabel) {
            FreeBarracksMenuLabel(
                &apszBarracksMenuLabels[bunk * 2]);
            FreeBarracksMenuLabel(
                &apszBarracksMenuLabels[bunk * 2 + 1]);
            saveCampaignLabel =
                apszSaveCampaignMenuLabels[0];
        }
    }
    stCurrentRoomMenu.currentLabel = 0;
}

/* Function start: 0x41B1E0 */
short SaveGame(short slot, SaveGameRecord *gameRecord)
{
    int index;
    SaveGameDiskRecord diskRecord;
    SaveGameDiskCampaignState *diskCampaign = &diskRecord.campaign;
    SaveGameDiskObjective *diskObjective;
    MissionObjective *gameObjective;
    unsigned char *diskBytes;
    short *diskDeathMission;
    int *gameDeathMission;
    short file;
    int written;

#ifdef SDL_PORT
    if (!SdlSwcFlightActive())
#endif
        PromptInsertNumberedDisk(0x10);
    diskBytes = (unsigned char *)diskRecord.description;
    memcpy(diskBytes, gameRecord->description,
           sizeof(diskRecord.description));
    diskRecord.occupied = gameRecord->occupied;
    memcpy(diskRecord.pilots, gameRecord->pilots,
           sizeof(diskRecord.pilots));
    diskCampaign->currentPilot =
        (int)gameRecord->campaign.currentPilot;
    diskCampaign->playerShipType =
        (short)gameRecord->campaign.playerShipType;
    diskBytes = diskCampaign->medals;
    for (index = 0; index < 5; index++) {
        diskBytes[index] = gameRecord->campaign.medals[index];
    }

    diskBytes = diskCampaign->badges;
    for (index = 0; index < 12; index++) {
        diskBytes[index] = gameRecord->campaign.badges[index];
    }
    diskCampaign->currentMission =
        gameRecord->campaign.currentMission;
    diskCampaign->currentSeries =
        gameRecord->campaign.currentSeries;
    diskCampaign->seriesHistoryCount =
        gameRecord->campaign.seriesHistoryCount;
    diskBytes = (unsigned char *)diskCampaign->seriesHistory;
    for (index = 0; index < 8; index++) {
        diskBytes[index] =
            gameRecord->campaign.seriesHistory[index];
    }

    gameDeathMission = gameRecord->campaign.personalityDeathMission;
    diskDeathMission = diskCampaign->personalityDeathMission;
    for (; diskDeathMission <
               diskCampaign->personalityDeathMission + 8;
         gameDeathMission++, diskDeathMission++) {
        *diskDeathMission = *gameDeathMission;
    }

    diskBytes = diskCampaign->aceFlags;
    for (index = 0; index < 4; index++) {
        diskBytes[index] = gameRecord->campaign.aceFlags[index];
    }
    diskCampaign->currentDate =
        gameRecord->campaign.currentDate;
    diskCampaign->elapsedDate.day =
        gameRecord->campaign.elapsedDate.day;
    diskCampaign->elapsedDate.year =
        gameRecord->campaign.elapsedDate.year;
    diskCampaign->promotionScore =
        gameRecord->campaign.promotionScore;
    diskCampaign->missionScore =
        gameRecord->campaign.missionScore;
    diskCampaign->seriesScore =
        gameRecord->campaign.seriesScore;
    diskCampaign->campaignIndex =
        gameRecord->campaign.campaignIndex;

    gameObjective = gameRecord->objectives;
    diskObjective = diskRecord.objectives;
    for (; diskObjective < diskRecord.objectives + 16;
         gameObjective++, diskObjective++) {
        diskObjective->mapX = gameObjective->mapX;
        diskObjective->mapY = gameObjective->mapY;
        diskObjective->field_4 = gameObjective->field_4;
        diskObjective->type = gameObjective->type;
        diskObjective->index = gameObjective->index;
        diskObjective->flags = gameObjective->flags;
        diskObjective->displayName =
            (int)gameObjective->displayName;
        diskObjective->name = (int)gameObjective->name;
        diskObjective->position = gameObjective->position;
    }

#ifdef SDL_PORT
    if (SdlSwcFlightActive())
        return SdlWriteSwcSaveGame(slot, &diskRecord);
    file = OpenDataFileOrDie(SdlSaveGameFileName());
#else
    file = OpenDataFileOrDie("SAVEGAME.WLD");
#endif
#ifdef SDL_PORT
    /* An automatic checkpoint must not report a short write as a success. */
    written = file >= 0 &&
        _lseek(file, slot * sizeof(diskRecord), SEEK_SET) != -1 &&
        _write(file, &diskRecord, sizeof(diskRecord)) == sizeof(diskRecord);
#else
    written = WriteDataFileAtOffset(file,
                                    slot * 0x33c, 0x33c,
                                    &diskRecord);
#endif
    CloseDataFile(file);
    return ((written != 0) & (file >= 0)) & 1;
}

/* Function start: 0x41B420 */
short PromptForTextInput(short x, short y, const char *prompt,
                         char *destination, short maximumLength,
                         short inputMode)
{
    ModalTextPanel panel;
    ShortRect bounds;
    short result;

    result = 0;
    bounds.top = y;
    bounds.left = x;
    bounds.bottom = (y + 20);
    InitializeModalTextPanel(&panel, 0,
                             stModalTextBounds,
                             cBlackColour, cBlackColour,
                             cBlackColour);
    bounds.right = (x +
        (MeasureTextPixelWidthClamped("M") * maximumLength +
         MeasureTextPixelWidthClamped(prompt)) * 16 / 15);
    RestoreModalTextPanel(&panel);
    if (InitializeModalTextPanel(&panel, 0,
                                 bounds,
                                 cViewportClearColour,
                                 cBlueColour, cRedColour) != 0) {
        DrawModalTextPanel(&panel, 3, 6, 0, prompt);
        DIBslam();
        DIBslamReal();
        if (ReadTextInput(destination, maximumLength, inputMode) != 0)
            result = 1;
        RestoreModalTextPanel(&panel);
    }
    return result;
}

/* Function start: 0x41B550 */
int WarnLoadGameFirst(void)
{
    InputEventState event;
    short key;

    LeaveAllocationScope();
    key = 0;
    if (ShowModalTextPanel(0, C_("font0", "Load a game first.")) != 0) {
        while (PollInputEvent(&event, INPUT_EVENT_FILTER_ALL) != 0) {
        }
        key = WaitForInputKey();
        while (PollInputEvent(&event, INPUT_EVENT_FILTER_ALL) != 0) {
        }
        ReleaseModalTextPanel();
    }
    EnterAllocationScope();
    return key;
}

/* Function start: 0x41B5C0 */
void SaveGameWithNamePrompt(short slot, CampaignState *campaign,
                            PilotRecord *pilots,
                            MissionObjective *objectives)
{
    SaveGameRecord gameRecord;
    char oldLabel[40];
    char *separator;

#ifdef SDL_PORT
    if (slot == SDL_AUTOSAVE_SLOT) {
        if (ShowModalTextPanel(1, _("Slot 8 is reserved for autosave.")) != 0) {
            FlushInputEvents();
            WaitForInputKey();
            ReleaseModalTextPanel();
        }
        return;
    }
#endif
    if (bCampaignActive == 0) {
        WarnLoadGameFirst();
        return;
    }
    DosStrcpy(oldLabel,
              apszBarracksMenuLabels[slot * 2]);
    if (strcmp(oldLabel,
               apszSaveCampaignMenuLabels[0]) == 0)
        oldLabel[0] = 0;
    separator = DosStrchr(oldLabel, ' ');
    if (separator != 0)
        DosStrcpy(oldLabel, separator + 1);
    separator = DosStrchr(oldLabel, '.');
    if (separator != 0)
        *separator = 0;
    DosStrcpy(gameRecord.description, oldLabel);
    if (PromptForTextInput(40, 24, _("Game Name: "),
                           gameRecord.description, 16, 1) != 0) {
        gameRecord.occupied = 1;
        gameRecord.campaign = *campaign;
        memcpy(gameRecord.pilots, pilots,
               sizeof(gameRecord.pilots));
        DosMemcpy(gameRecord.objectives, objectives,
                  sizeof(gameRecord.objectives));
        if (SaveGame(slot, &gameRecord) == 0)
            ShowModalMessage(_("Error: Game %s not saved."),
                             gameRecord.description);
    }
}

/* Function start: 0x41B710 */
int LoadGame(short slot, SaveGameRecord *gameRecord)
{
    int index;
    SaveGameDiskRecord diskRecord;
    SaveGameDiskObjective *diskObjective;
    MissionObjective *gameObjective;
    unsigned char *diskBytes;
    int *gameDeathMission;
    short *diskDeathMission;
    short file;
    short fileOpen;
    int read;
    SaveGameDiskCampaignState *diskCampaign = &diskRecord.campaign;

#ifdef SDL_PORT
    memset(&diskRecord, 0, sizeof(diskRecord));
    if (SdlSwcFlightActive()) {
        if (!SdlReadSwcSaveGame(slot, &diskRecord))
            return 0;
        fileOpen = 1;
        read = 1;
        file = -1;
    } else
#endif
    {
        PromptInsertNumberedDisk(0x10);
#ifdef SDL_PORT
        file = OpenDataFileOrDie(SdlSaveGameFileName());
#else
        file = OpenDataFileOrDie("SAVEGAME.WLD");
#endif
        fileOpen = (file >= 0) & 1;
#ifdef SDL_PORT
        if (fileOpen && _filelength(file) < (slot + 1) * (long)sizeof(diskRecord))
            fileOpen = 0;
#endif
        read = ReadDataFileAtOffset(file,
                                    slot * 0x33c, 0x33c,
                                    &diskRecord);
    }
    diskBytes = (unsigned char *)diskRecord.description;
    memcpy(gameRecord->description, diskBytes,
           sizeof(gameRecord->description));
    gameRecord->occupied = ((SaveGameDiskRecord *)diskBytes)->occupied;
    memcpy(gameRecord->pilots, diskRecord.pilots,
           sizeof(gameRecord->pilots));
    gameRecord->campaign.currentPilot =
        (PilotRecord *)(int)diskCampaign->currentPilot;
    gameRecord->campaign.playerShipType =
        (enum ObjectType)diskCampaign->playerShipType;
    diskBytes = diskCampaign->medals;
    for (index = 0; index < 5; index++) {
        gameRecord->campaign.medals[index] = diskBytes[index];
    }

    diskBytes = diskCampaign->badges;
    for (index = 0; index < 12; index++) {
        gameRecord->campaign.badges[index] = diskBytes[index];
    }
    gameRecord->campaign.currentMission =
        diskCampaign->currentMission;
    gameRecord->campaign.currentSeries =
        diskCampaign->currentSeries;
    gameRecord->campaign.seriesHistoryCount =
        diskCampaign->seriesHistoryCount;
    diskBytes = (unsigned char *)diskCampaign->seriesHistory;
    for (index = 0; index < 8; index++) {
        gameRecord->campaign.seriesHistory[index] = diskBytes[index];
    }

    diskDeathMission = diskCampaign->personalityDeathMission;
    gameDeathMission = gameRecord->campaign.personalityDeathMission;
    for (; diskDeathMission <
               diskCampaign->personalityDeathMission + 8;
         diskDeathMission++, gameDeathMission++) {
        *gameDeathMission = *diskDeathMission;
    }
#ifdef SDL_PORT
    for (index = 8; index < SDL_arraysize(gameRecord->campaign.personalityDeathMission); index++)
        gameRecord->campaign.personalityDeathMission[index] = 0;
#endif

    diskBytes = diskCampaign->aceFlags;
    for (index = 0; index < 4; index++) {
        gameRecord->campaign.aceFlags[index] = diskBytes[index];
    }
    gameRecord->campaign.currentDate =
        diskCampaign->currentDate;
    gameRecord->campaign.elapsedDate.day =
        diskCampaign->elapsedDate.day;
    gameRecord->campaign.elapsedDate.year =
        diskCampaign->elapsedDate.year;
    gameRecord->campaign.promotionScore =
        diskCampaign->promotionScore;
    gameRecord->campaign.missionScore =
        diskCampaign->missionScore;
    gameRecord->campaign.seriesScore =
        diskCampaign->seriesScore;
    gameRecord->campaign.campaignIndex =
        diskCampaign->campaignIndex;
#ifdef SDL_PORT
    if (!SdlSwcFlightActive() && gameRecord->campaign.campaignIndex == 2)
        SdlSetSm2Pilots(gameRecord->pilots, 0);
#endif

    diskObjective = diskRecord.objectives;
    gameObjective = gameRecord->objectives;
    for (; diskObjective < diskRecord.objectives + 16;
         diskObjective++, gameObjective++) {
        gameObjective->mapX = diskObjective->mapX;
        gameObjective->mapY = diskObjective->mapY;
        gameObjective->field_4 = diskObjective->field_4;
        gameObjective->type = diskObjective->type;
        gameObjective->index = diskObjective->index;
        gameObjective->flags = diskObjective->flags;
        gameObjective->displayName =
            (const char *)(int)diskObjective->displayName;
        gameObjective->name = (char *)(int)diskObjective->name;
        gameObjective->position = diskObjective->position;
    }

    fileOpen &= read != 0;
#ifdef SDL_PORT
    if (!SdlSwcFlightActive())
#endif
        CloseDataFile(file);
#ifdef SDL_PORT
    if (gameRecord->campaign.campaignIndex < 0 ||
        gameRecord->campaign.campaignIndex >= 3 ||
        (!SdlSwcFlightActive() && gameRecord->campaign.campaignIndex != 0 &&
         !SdlValidateExpansionSave(&gameRecord->campaign)))
        return 0;
#endif
    if (fileOpen != 0 && gameRecord->occupied != 0)
        return 1;
    return 0;
}

/* Function start: 0x41B980 */
void LoadGameFromSlot(short slot, CampaignState *campaign,
                      PilotRecord *pilots,
                      MissionObjective *objectives)
{
    short loaded;
    SaveGameRecord gameRecord;

    LeaveAllocationScope();
    if (ShowModalTextPanel(0, C_("font0", "Loading Game...")) != 0) {
        loaded = LoadGame(slot, &gameRecord);
        if (loaded != 0) {
            memcpy(pilots, gameRecord.pilots,
                   sizeof(gameRecord.pilots));
            *campaign = gameRecord.campaign;
            nCampaignDataSet = campaign->campaignIndex;
            nQueuedCampaignIndex = nCampaignDataSet;
            LoadPacketIntoBuffer(
                asCampaignPilotFiles[nCampaignDataSet], 0,
                pConstellationDefinitionsPtr);
            LoadPacketIntoBuffer(
                asCampaignPilotFiles[
                    nCampaignDataSet],
                1, pMissionCampaignInfo);
            DosMemcpy(objectives, gameRecord.objectives,
                      sizeof(gameRecord.objectives));
            CorrectPointers();
            bCampaignActive = 1;
        }
        ReleaseModalTextPanel();
        if (loaded == 0) {
            ShowModalMessage(_("Error: Game %d not loaded."), slot);
        } else if (nOriginDevUnlock != 0) {
            strcpy(campaign->currentPilot->callsign, "CHEATER");
        }
#ifdef SDL_PORT
        if (loaded != 0) {
            SdlResumeAutosave(slot == SDL_AUTOSAVE_SLOT &&
                memcmp(gameRecord.description, "autosave", sizeof("autosave")) == 0);
            SdlAutosaveCampaign();
        }
#endif
    }
    EnterAllocationScope();
}

/* Function start: 0x41BAD0 */
void SetBunkMenuLabel(short occupied, short side, char **label,
                      short series, short mission, char *description)
{
#ifdef SDL_PORT
    if (nPilotTransferState) {
        char text[84];
        if (occupied)
            snprintf(text, sizeof(text), (nPilotTransferCampaign == 2 ? C_("font0", "Transfer %s to SM2.") :
                     C_("font0", "Transfer %s to SM1.")), description);
        else
            snprintf(text, sizeof(text), "%s", (nPilotTransferCampaign == 2 ? C_("font0", "No WC1 or SM1 pilot here.") :
                     C_("font0", "No WC1 pilot here.")));
        *label = AllocateTaggedMemory(strlen(text) + 1, 0);
        strcpy(*label, text);
        return;
    }
#endif
    if (occupied == 0) {
        *label = (char *)apszSaveCampaignMenuLabels[0];
        return;
    }
    if (side == 0) {
        SetAwakenBarracksMenuLabel(label, series, mission, description);
        return;
    }
    *label = (char *)apszSaveCampaignMenuLabels[1];
}

/* Function start: 0x41BB20 */
void GetBunkInfo(BarracksAnimationState *state)
{
    SaveGameRecord gameRecord;
    short bunk;

    FreeBarracksMenuLabels();
    for (bunk = 0; bunk < 8; bunk++) {
        state->bunks[bunk].occupied =
            LoadGame(bunk, &gameRecord);
#ifdef SDL_PORT
        if (nPilotTransferState && gameRecord.campaign.campaignIndex >= nPilotTransferCampaign)
            state->bunks[bunk].occupied = 0;
#endif
        SetBunkMenuLabel(
            state->bunks[bunk].occupied, 0,
            &apszBarracksMenuLabels[bunk * 2],
            gameRecord.campaign.currentSeries,
            gameRecord.campaign.currentMission,
            gameRecord.description);
        SetBunkMenuLabel(
            state->bunks[bunk].occupied, 1,
            &apszBarracksMenuLabels[bunk * 2 + 1],
            gameRecord.campaign.currentSeries,
            gameRecord.campaign.currentMission,
            gameRecord.description);
#ifdef SDL_PORT
        if (bunk == SDL_AUTOSAVE_SLOT && !nPilotTransferState) {
            /* Both overwritten labels are shared save-action strings, not
             * allocations. FreeBarracksMenuLabels owns the replacements. */
            if (state->bunks[bunk].occupied == 0) {
                apszBarracksMenuLabels[bunk * 2] =
                    AllocateTaggedMemory(strlen(C_("font0", "Autosave (empty)")) + 1, 0);
                strcpy(apszBarracksMenuLabels[bunk * 2], C_("font0", "Autosave (empty)"));
            }
            apszBarracksMenuLabels[bunk * 2 + 1] =
                AllocateTaggedMemory(strlen(C_("font0", "Reserved for autosave")) + 1, 0);
            strcpy(apszBarracksMenuLabels[bunk * 2 + 1], C_("font0", "Reserved for autosave"));
        }
#endif
    }
}

/* Function start: 0x41BBD0 */
void DrawBarracksBunks(Viewport *viewport, struct Shape *shape,
                       BarracksAnimationState *state)
{
    short frame;
    short bunk;

    DrawSpriteDefault(viewport, 0, 0, shape, 0);
    for (bunk = 0; bunk < 8; bunk++) {
        frame = 10;
        if (state->bunks[bunk].occupied != 0) {
            DrawSpriteDefault(
                viewport, aBarracksBunkOrigins[bunk].x,
                aBarracksBunkOrigins[bunk].y,
                shape, (bunk + 1));
            frame = 9;
        }
        DrawSpriteDefault(viewport,
                          ((bunk % 2) * 31 + 143),
                          ((short)(bunk / 2) * 5 + 167),
                          shape, frame);
    }
    CopyViewportContents(&stSceneBuffer, &stRoomScreenViewport);
}

/* Function start: 0x41BC90 */
void DrawBarracksStaticDetails(Viewport *viewport,
                               struct Shape *shape)
{
    DrawSpriteDefault(viewport, 147, 167, shape, 25);
    CheckCursor();
    DrawSpriteDefault(viewport, 304, 144, shape, 36);
    CheckCursor();
}

/* Function start: 0x41BCE0 */
void AnimateBarracks(Viewport *viewport, struct Shape *shape,
                     BarracksAnimationState *state)
{
    BarracksBunkState *bunkState;
    int frameTick;
    int bunkTick;
    short bunk;
    short frame;

    frameTick = nTickCount60Hz / 3;
    for (bunk = 0; bunk < 8; bunk++) {
        frame = 11;
        bunkState = &state->bunks[bunk];
        if (bunkState->occupied != 0) {
            bunkTick = frameTick / 4;
            if (bunkState->animationTick != bunkTick) {
                bunkState->animationTick = bunkTick;
                bunkState->animationFrame++;
                if (bunkState->animationTick %
                        bunkState->animationPeriod == 0)
                    bunkState->animationFrame = 0;
            }
            if (bunkState->animationFrame < 13)
                frame = (24 - bunkState->animationFrame);
            else
                frame = 24;
        }
        DrawSpriteDefault(viewport,
                          ((bunk % 2) * 14 + 148),
                          ((bunk / 2) * 5 + 166),
                          shape, frame);
    }

    if (state->animationTick != frameTick) {
        state->animationTick = frameTick;
        state->fallingDelay--;
        if (state->fallingDelay == 0) {
            state->fallingY = -5;
            state->fallingVelocity = 3;
        }
        if (state->fallingY != -99) {
            state->fallingY += state->fallingVelocity;
            state->fallingVelocity++;
            if (state->fallingY > 115) {
                state->fallingY = -99;
                state->impactFrame = 37;
                state->fallingDelay = 20;
                PlaySfxWaveFileByNumber(SOUND_DRIP, -1, 0);
            }
        }
    }
    if (state->fallingY != -99) {
        DrawSpriteDefault(viewport, 298, state->fallingY,
                          shape,
                          (state->fallingY / 40 + 27));
        DrawSpriteDefault(viewport, 305, 46, shape, 35);
    }
    frame = state->impactFrame;
    if (frame != 49) {
        state->impactFrame++;
        DrawSpriteDefault(viewport, 298, 139, shape, frame);
    }

    if (state->blinkDelay != 0) {
        state->eyesOpen = (state->eyesOpen == 0);
        state->blinkDelay--;
        if (state->blinkDelay == 0 &&
            (unsigned short)RandomInRange(0, 100) < 90)
            state->eyesOpen = 1;
    } else if (RandomInRange(0, 70) == 0) {
        state->blinkDelay = (RandomInRange(0, 15) + 2);
    }
    if (state->eyesOpen != 0)
        DrawSpriteDefault(viewport, 45, 0, shape, 49);
    else
        DrawSpriteDefault(viewport, 45, 0, shape, 26);
    CheckCursor();
    if (state->menuLabel != stCurrentRoomMenu.currentLabel) {
        state->menuLabel = stCurrentRoomMenu.currentLabel;
        DrawSpriteDefault(viewport, 319, 199, shape, 50);
    }
}

/* Function start: 0x41BF10 */
int ConfirmQuitWingCommander(void)
{
    short confirmed;

    LeaveAllocationScope();
    confirmed = 0;
    if (ShowModalTextPanel(0, C_("font0", "Quit Wing Commander? (Y/N)")) != 0) {
        confirmed = ((short)toupper(
            WaitForStreamInputKey()) == 'Y');
        ReleaseModalTextPanel();
    }
    EnterAllocationScope();
    return confirmed;
}

/* Function start: 0x41BF60 */
int ConfirmAwakenAfterBadData(short slot)
{
    SaveGameRecord gameRecord;
    short confirmed;

    confirmed = 0;
    if (LoadGame(slot, &gameRecord) == 0)
        ShowModalMessage(_("Error: data may be bad."));
    LeaveAllocationScope();
    if (ShowModalTextPanel(0, C_("font0", "Awaken %s? (Y/N)"),
                           gameRecord.description) != 0) {
        confirmed = ((short)toupper(
            WaitForStreamInputKey()) == 'Y');
        ReleaseModalTextPanel();
    }
    EnterAllocationScope();
    return confirmed;
}

/* Function start: 0x41BFE0 */
int ConfirmReplaceFaultyData(short slot)
{
    SaveGameRecord gameRecord;
    short confirmed;

    confirmed = 0;
    if (bCampaignActive == 0) {
        WarnLoadGameFirst();
        return 0;
    }
    if (LoadGame(slot, &gameRecord) == 0)
        strcpy(gameRecord.description, C_("font0", "FAULTY DATA"));
    LeaveAllocationScope();
    if (ShowModalTextPanel(0, C_("font0", "Replace %s? (Y/N)"),
                           gameRecord.description) != 0) {
        confirmed = ((short)toupper(
            WaitForStreamInputKey()) == 'Y');
        ReleaseModalTextPanel();
    }
    EnterAllocationScope();
    return confirmed;
}

/* Function start: 0x41C090 */
void HandleBarracksBunkSelection(Viewport *viewport,
                                  struct Shape *shape,
                                  BarracksAnimationState *state,
                                  short region)
{
    LeaveAllocationScope();
#ifdef SDL_PORT
    if (nPilotTransferState) {
        SaveGameRecord source;
        if (LoadGame(region / 2, &source) && source.campaign.campaignIndex < nPilotTransferCampaign &&
            ShowModalTextPanel(0, nPilotTransferCampaign == 2 ?
                              C_("font0", "Transfer %s to SM2? (Y/N)") :
                              C_("font0", "Transfer %s to SM1? (Y/N)"), source.description)) {
            int confirmed = toupper((unsigned char)WaitForStreamInputKey()) == 'Y';
            ReleaseModalTextPanel();
            if (confirmed && SdlTransferPilot(region / 2, nPilotTransferCampaign))
                nPilotTransferState = 2;
        }
        EnterAllocationScope();
        return;
    }
    if (region / 2 == SDL_AUTOSAVE_SLOT &&
        (region % 2 != 0 || state->bunks[SDL_AUTOSAVE_SLOT].occupied == 0)) {
        if (ShowModalTextPanel(1, _("Slot 8 is reserved for autosave.")) != 0) {
            /* Require fresh input, then consume the dismissing click so it
             * cannot also activate a bunk underneath the message. */
            FlushInputEvents();
            WaitForInputKey();
            ReleaseModalTextPanel();
        }
        EnterAllocationScope();
        return;
    }
#endif
    if (state->bunks[region / 2].occupied == 0) {
        SaveGameWithNamePrompt(region / 2, &stCampaignState,
                               aPilotEntriesList, aMissionObjectivesArray);
    } else if (region % 2 == 0) {
        if (ConfirmAwakenAfterBadData(region / 2) != 0)
            LoadGameFromSlot(region / 2, &stCampaignState,
                             aPilotEntriesList, aMissionObjectivesArray);
    } else if (ConfirmReplaceFaultyData(region / 2) != 0) {
        SaveGameWithNamePrompt(region / 2, &stCampaignState,
                               aPilotEntriesList, aMissionObjectivesArray);
    }
    GetBunkInfo(state);
    DrawBarracksBunks(viewport, shape, state);
    EnterAllocationScope();
}

/* Function start: 0x41C140 */
void UpdateBarracksScreen(Viewport *viewport, struct Shape *shape,
                          BarracksAnimationState *state)
{
    DrawBarracksStaticDetails(viewport, shape);
    AnimateBarracks(viewport, shape, state);
    RefreshRoomMenuLabel();
}

/* Function start: 0x41C170 */
short BarracksScreen(void)
{
    InputEventState event;
    BarracksAnimationState animation;
    int lastMedalsTick;
    short clicked;
    short result;
    struct Shape *background;
    short eventType;
    short region;
#ifdef SDL_PORT
    char *savedLabels[4];
    struct Shape *poster;

    /* A session's MIS and SERIES fly on without the barracks. */
    if (SdlNetBarracks())
        return 7;
    /* The poster is SM2.EXE's; the other campaigns and the transfer
       barracks end the table before it. */
    aBarracksMenuRegions[20].frame =
        nLaunchCampaign == 2 && !nPilotTransferState ? 1 : -1;
    if (nPilotTransferState) {
        memcpy(savedLabels, apszBarracksMenuLabels + 16, sizeof(savedLabels));
        for (region = 16; region < 20; region++)
            apszBarracksMenuLabels[region] = (char *)C_("font0", "Back to title");
    }
#endif

    result = 0;
    lastMedalsTick = 0;
    PreloadMusicTrackHook(MUSIC_BARRACKS);
    spacetrack(MUSIC_BARRACKS, 2, 1);
    InitializeRoomViewports();
    background = FetchDiskPacketRetrying(DISK_FILE_RECROOM_VGA, 12, 0);
    InitializeRoomMenu(aBarracksMenuRegions,
                       apszBarracksMenuLabels,
                       &stRoomScreenViewport,
                       szDefaultTxtBuf, 2);
#ifdef SDL_PORT
    if (!nPilotTransferState)
#endif
        EnsureSaveGameFile();
    InitializeBarracksAnimation(&animation);
    GetBunkInfo(&animation);
    DrawBarracksBunks(&stSceneBuffer, background, &animation);
    stMouseCursorState.viewport = &stRoomScreenViewport;
    WarpMouseTo(160, 100);
    EnterAllocationScope();
    SetFrameTimerPeriodDirect(0);
    FlushInputEvents();
    bInputModeState = 1;
    nMenuPointerSpeed = 1;
    nSavedRoomCtrlX =
        nMenuInputRepeatDelay;
    nMenuInputRepeatDelay = 2;

    while (result == 0) {
        if ((short)IsFrameTickElapsed() != 0) {
            UpdateBarracksScreen(&stRoomScreenViewport,
                                 background, &animation);
            SetFrameTimerPeriodDirect(2);
        }
        eventType = PollInputEvent(&event, INPUT_EVENT_FILTER_ALL);
        switch (eventType) {
        case INPUT_EVENT_KEY_DOWN:
        case INPUT_EVENT_KEY_REPEAT:
            clicked = 0;
            ClearInputKeyStatePreservingModifiers();
            switch ((short)event.value) {
#ifdef SDL_PORT
            case SCAN_ESCAPE:
                if (nPilotTransferState)
                    result = 6;
                break;
#endif
            case SCAN_RETURN:
            case SCAN_SPACE:
                clicked = 1;
                break;
            case SCAN_J:
                CalibrateJoystickInteractive();
                break;
            default:
                MoveMenuPointerFromKeyboard(&event);
                break;
            }
            if (clicked == 0)
                break;
            /* Fall through to the shared mouse/keyboard activation. */
        case INPUT_EVENT_BUTTON_DOWN:
        case INPUT_EVENT_LEGACY_ACTIVATE:
            region = FindMenuRegionAtPoint(
                event.x, event.y, aBarracksMenuRegions);
            if (region >= 0 && region < 16) {
                HandleBarracksBunkSelection(
                    &stSceneBuffer, background, &animation, region);
#ifdef SDL_PORT
                if (nPilotTransferState == 2)
                    result = 7;
#endif
            } else {
#ifdef SDL_PORT
                if (nPilotTransferState && region >= 16 && region < 20) {
                    result = 6;
                    break;
                }
#endif
                switch (region) {
                case 16:
                    if (bCampaignActive == 0)
                        WarnLoadGameFirst();
                    else
                        result = 7;
                    break;
                case 17:
                    if (bCampaignActive == 0)
                        WarnLoadGameFirst();
                    else
                        result = 8;
                    break;
                case 18:
                    if (ConfirmQuitWingCommander() != 0) {
                        ShutdownEventManager();
                        exit_squadron(
                            _("You step out of the airlock and into..."));
                    }
                    break;
                case 19:
                    if (bCampaignActive == 0) {
                        WarnLoadGameFirst();
                    } else {
                        LoadMissionData(
                            stCampaignState.currentSeries,
                            stCampaignState.currentMission);
                        FlushInputEvents();
                        if ((nTickCount60Hz - lastMedalsTick) >
                            nInputTickScale) {
                            LeaveAllocationScope();
                            ClearViewport(&stRoomScreenViewport,
                                          cBlackColour);
                            stSceneBuffer.bottom = 127;
                            stScreenView.top = 24;
                            stScreenView.bottom = 151;
                            ViewMedals();
                            lastMedalsTick = nTickCount60Hz;
                            ClearViewport(&stRoomScreenViewport,
                                          cBlackColour);
                            stScreenView.top = 0;
                            stScreenView.bottom = 199;
                            stSceneBuffer.bottom = 199;
                            DrawBarracksBunks(&stSceneBuffer, background,
                                              &animation);
                            EnterAllocationScope();
                            UpdateBarracksScreen(
                                &stRoomScreenViewport,
                                background, &animation);
                        }
                    }
                    break;
#ifdef SDL_PORT
                case 20:
                    /* As DOS SM2.EXE shows it: TITLE1.VGA's second image
                       fills the screen in the room's palette until a key
                       or a click. It shares the medal case's click guard. */
                    FlushInputEvents();
                    if ((nTickCount60Hz - lastMedalsTick) >
                        nInputTickScale) {
                        poster = FetchDiskPacketRetrying(DISK_FILE_TITLE1_VGA, 1, 0);
                        LeaveAllocationScope();
                        ClearViewport(&stRoomScreenViewport, cBlackColour);
                        DrawSpriteDefault(&stRoomScreenViewport, 0, 0,
                                          poster, 0);
                        ReleasePacketHandle(poster);
                        DIBslam();
                        DIBslamReal();
                        WaitForInputKey();
                        ClearViewport(&stRoomScreenViewport, cBlackColour);
                        DrawBarracksBunks(&stSceneBuffer, background,
                                          &animation);
                        EnterAllocationScope();
                        UpdateBarracksScreen(&stRoomScreenViewport,
                                             background, &animation);
                        lastMedalsTick = nTickCount60Hz;
                    }
                    break;
#endif
                }
            }
            break;
        case INPUT_EVENT_MOUSE_MOVE:
            UpdateRoomMenuCursor();
            break;
        }
        ShowMemoryStatusDebug();
        DIBslam();
        DIBslamReal();
    }

    LeaveAllocationScope();
    nMenuPointerSpeed = 2;
    nMenuInputRepeatDelay =
        nSavedRoomCtrlX;
    EventManagerHook(0);
    FreeBarracksMenuLabels();
    ReleasePacketHandle(background);
    ReleaseTextFont(0);
    free_viewport(&stSceneBuffer);
    StopMusicUnlessSuppressed();
    ReleaseMusicTrackHook(MUSIC_BARRACKS);
#ifdef SDL_PORT
    if (nPilotTransferState)
        memcpy(apszBarracksMenuLabels + 16, savedLabels, sizeof(savedLabels));
#endif
    return result;
}
