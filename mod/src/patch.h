// BFME2 Smooth - finds the places in the game's code and hooks them.
#pragma once
#include <windows.h>

typedef void (*LogFn)(const char *fmt, ...);

// Looks for every place by its byte pattern and changes the game's memory, never its files.
// Returns false, with nothing changed, unless every core place was found exactly once.
struct Options
{
    bool counter = true, sharpText = true, smoothAnimations = true, smoothEffects = true, dynamicCamera = true, holdMouse = true, quickOrders = true, sharpGround = true, sharpSlopes = true;
    float cameraStrength = 0.15f, cameraSpeed = 4.5f, cameraStill = 0.45f;      // see camera.h
    float hudSize = 1;              // size of the interface during a match, 1 = as in the original
    float hudBar = 0.95f, hudHeroes = 0.9f;     // the build menu on the right, the icons of heroes and builders
    int smoothEdges = 8;            // samples per pixel for smooth edges: 8, 4, 2, or 0 = off
    const wchar_t *steamFile = 0;   // path of Valve's steam_api.dll, null = no playing over Steam
    bool skipIntro = true;          // go to the menu without the films at the start
    float zoomOut = 1;              // how high the player can zoom out, 1 = as in the original
    const wchar_t *uiPack = 0;      // path of the sharp UI pictures, null = leave the pictures alone
    const wchar_t *worldPack = 0;   // the same for units, buildings, trees and effects
};
bool InstallPatches(BYTE *imageBase, double fps, const Options &options, LogFn log);

// Is this the game at all? (The DLL is also loaded by other programs in the folder.)
bool LooksLikeGame(BYTE *imageBase);
