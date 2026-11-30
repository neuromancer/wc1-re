/* Smooth spaceflight's in-between frames (interpolation.c). */
#ifndef SDL_PORT_INTERPOLATION_H
#define SDL_PORT_INTERPOLATION_H

#ifdef __cplusplus
extern "C" {
#endif

/* Spaceflight frame interpolation (src/port/graphics/interpolation.c). */
void SdlSetFrameInterpolation(int enabled);
int SdlFrameInterpolationEnabled(void);
void SdlResetFrameInterpolation(void);
void SdlCaptureFlightPoses(void);
void SdlSnapshotFlightTransform(void);
void SdlSnapshotFlightChildren(void);
/* After a step is drawn: the view it showed. In-between frames cut, rather
   than move the eye, across a change of view. */
void SdlRecordDrawnFlightView(void);
/* An in-between frame alpha/256 of the way from the previous step to the
   one drawn last: what drawing it may write is saved and each object put
   part of the way back. 0 when Smooth spaceflight is off; otherwise
   SdlEndInterpolatedFlightFrame puts everything back after the drawing
   (outside such a frame, it does nothing). */
int SdlBeginInterpolatedFlightFrame(int alpha);
void SdlEndInterpolatedFlightFrame(void);
struct FixedVector;
/* In such a frame, an object's view position from the eye's axes before
   they were rounded, so that a slow turn moves the view evenly. */
void SdlRefineViewPosition(const struct FixedVector *direction, struct FixedVector *view);
void SdlCaptureFlightView(void);
void SdlDeferFlightFrame(int flightLoop);
void SdlSetViewOverlaySubtitle(short colour, const char *text);
void SdlSetViewOverlayLogo(short fromDistance, short toDistance, short y);
void SdlSetViewOverlayZoomText(const char *text, short x, short y,
                               short fromScale, short toScale);
struct Shape;
void SdlSetViewOverlaySprite(int id, struct Shape *shape, short frame,
                             short flip, short x, short y, short scale);
void SdlSetFlightStepPresents(int presents);
void SdlClearViewOverlay(void);
int SdlFlightFrameDeferred(void);
int SdlDrawingInterpolatedFrame(void);
void SdlDrawInterpolatedFlightFrame(int alpha);
void SdlPresentInterpolatedFlightFrames(long deadline, long interval);

#ifdef __cplusplus
}
#endif

#endif /* SDL_PORT_INTERPOLATION_H */
