/* Autosave and mission retry (autosave.c). */
#ifndef SDL_PORT_AUTOSAVE_H
#define SDL_PORT_AUTOSAVE_H

#ifdef __cplusplus
extern "C" {
#endif

/* Slot 8 is always reserved in the SDL barracks, even with autosave off. */
#define SDL_AUTOSAVE_SLOT 7
void SdlConfigureAutosave(int enabled);
void SdlResetAutosave(void);
void SdlResumeAutosave(int resumeAutosave);
void SdlAutosaveCampaign(void);
void SdlCaptureMissionCheckpoint(void);
void SdlRestoreMissionCheckpoint(void);
/* An autopilot arrival: the checkpoint the retry prompt can return to. */
void SdlCaptureFlightCheckpoint(void);
/* After init_mission on a return to that checkpoint: the mission and the
   ships flying with the player as they were there, starting at its nav
   point. */
void SdlResumeFlightCheckpoint(void);
int SdlRetryMission(void);

#ifdef __cplusplus
}
#endif

#endif /* SDL_PORT_AUTOSAVE_H */
