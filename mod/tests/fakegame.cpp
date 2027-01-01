// Stands in for the game in the update test: a program called game.dat that loads dinput8.dll like the game does.
#include <windows.h>
#include <stdio.h>
extern "C" HRESULT WINAPI DirectInput8Create(HINSTANCE, DWORD, REFIID, void **, IUnknown *);
int main() { void *volatile keep = (void *)DirectInput8Create; printf("game runs%s\n", keep ? "" : "?"); return 0; }
