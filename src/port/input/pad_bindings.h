/* Gamepad and joystick bindings for WC1's Custom joystick mode, shared by
 * joystick.c and the launcher: "control=function" lines in [pad]. Buttons
 * and hats take a flight action, "cycle-views" or "roll-and-speed"; axes
 * take "pitch", "yaw", "roll", "speed" or "throttle", and "-" reverses
 * one. Right, up and a pressed trigger are positive. */
#ifndef SDL_PORT_PAD_BINDINGS_H
#define SDL_PORT_PAD_BINDINGS_H

#include "sdl2-re/pad_controls.h"

#define SDL_PAD_AXIS_FUNCTIONS 5
static const char *const g_apszSdlPadAxisFunctions[SDL_PAD_AXIS_FUNCTIONS] = {
    "pitch", "yaw", "roll", "speed", "throttle"
};

static inline int SdlPadControlTakesAxis(int control)
{
    return (control >= SDL_PAD_BUTTONS && control < SDL_PAD_GAMEPAD_CONTROLS) ||
        control == SDL_PAD_LEFT_TRIGGER || control == SDL_PAD_RIGHT_TRIGGER ||
        (control >= SDL_PAD_STICK_AXIS && control < SDL_PAD_CONTROLS);
}

/* Buttons, triggers and hat directions. */
static inline int SdlPadControlTakesButton(int control)
{
    return (control >= 0 && control < SDL_PAD_BUTTONS) ||
        (control >= SDL_PAD_STICK_BUTTON && control < SDL_PAD_STICK_AXIS);
}

/* The Steam Deck preset (wc1-re#32, wc2-re#66), kept apart from [pad]. */
static inline const char *SdlSteamDeckPadFunction(int control)
{
    static const char *const functions[SDL_PAD_GAMEPAD_CONTROLS] = {
        "", "", "", "cycle-views", "next-missile", "next-gun",
        "fire-missile", "fire-guns", "autopilot", "pause",
        "afterburner", "next-target", "navigation", "damage-display",
        "communications", "lock-target", "roll", "speed", "yaw", "pitch"
    };

    return control >= 0 && control < SDL_PAD_GAMEPAD_CONTROLS ? functions[control] : "";
}

/* The Steam Deck's and the Steam Controller's sources share the Deck's
 * preset. SDL reports no click of the Steam Controller's right pad, so its
 * A also cycles the targets. */
static inline const char *SdlPresetPadFunction(int source, int control)
{
    if (source == SDL_PAD_SOURCE_STEAM_CONTROLLER && control == 0)
        return "next-target";
    return SdlSteamDeckPadFunction(control);
}

/* The Custom mode's default bindings: the WCAT four-button, four-axis
 * layout, with the axes the axis layout sets. */
static inline const char *SdlDefaultPadFunction(int control, int axes)
{
    static const char *const buttons[SDL_PAD_BUTTONS] = {
        "fire-guns", "fire-missile", "afterburner", "next-target",
        "next-gun", "next-missile", "fire-missile", "fire-guns",
        "cycle-views", "pause", "navigation", "autopilot",
        "full-speed", "stop", "communications", "lock-target"
    };
    /* Twin-stick and HOTAS yaw, and rudder yaw, roll with the left stick. */
    const int leftRolls = axes == 1 || axes == 2 || axes == 5;

    if (control >= 0 && control < SDL_PAD_BUTTONS)
        return buttons[control];
    if (control >= SDL_PAD_STICK_BUTTON && control < SDL_PAD_STICK_BUTTON + SDL_PAD_BUTTONS) {
        control -= SDL_PAD_STICK_BUTTON;
        if (control == SDL_PAD_LEFT_TRIGGER)
            return "navigation";
        if (control == SDL_PAD_RIGHT_TRIGGER)
            return "autopilot";
        return buttons[control];
    }
    if (control >= SDL_PAD_STICK_HAT && control < SDL_PAD_STICK_HAT + 4)
        return buttons[SDL_PAD_DPAD_UP + control - SDL_PAD_STICK_HAT];
    if (control >= SDL_PAD_STICK_AXIS && control < SDL_PAD_STICK_AXIS + 4)
        control += SDL_PAD_LEFT_STICK_X - SDL_PAD_STICK_AXIS;
    switch (control) {
    case SDL_PAD_LEFT_STICK_X:
        return leftRolls ? "roll" : "yaw";
    case SDL_PAD_LEFT_STICK_Y:
        return "pitch";
    case SDL_PAD_RIGHT_STICK_X:
        return axes == 4 ? "" : leftRolls ? "yaw" : "roll";
    case SDL_PAD_RIGHT_STICK_Y:
        return axes <= 1 ? "speed" : axes <= 4 ? "throttle" : "";
    default:
        return "";
    }
}

#endif
