// BFME2 Smooth - swaps in sharper pictures while the game loads them: the UI, and the textures of the world.
#pragma once
#include "patch.h"

// which: 0 = UI, 1 = world. The pack is made by tools/make_pack.py. Returns false if it isn't there or is damaged.
bool SharpOpen(int which, const wchar_t *pack, LogFn log);
// Goes in place of the game's "make a texture from this file" function.
struct TextureLoad;
extern void (__fastcall *g_createTexture)(TextureLoad *load);
void __fastcall OnCreateTexture(TextureLoad *load);
void SharpStats(LogFn log);
