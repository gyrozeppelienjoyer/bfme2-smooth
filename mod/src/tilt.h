// BFME2 Smooth - lean and sway of units (horses on slopes, trolls, siege engines).
// The game works this out once per game frame and applies it only to that one picture. We draw several pictures
// per game frame, so we remember the result and lead every picture smoothly from the last lean to the new one.
// No game or Windows code in here, so it can be tested on its own.
#pragma once
#include <string.h>

struct TiltMemory
{
    static const int kSlots = 4096, kTries = 8;
    struct Slot { const void *unit; unsigned phase; float from[4], to[4], shown[4]; };
    Slot slots[kSlots];                             // zero at start: static memory

    Slot *Find(const void *unit, bool make)
    {
        unsigned h = ((unsigned)(size_t)unit >> 4) * 2654435761u >> 20;
        Slot *old = 0;
        for (int i = 0; i < kTries; i++)
        {
            Slot *s = &slots[(h + i) % kSlots];
            if (s->unit == unit) return s;
            if (!old || !s->unit || (old->unit && s->phase < old->phase)) old = s;
        }
        if (!make) return 0;
        old->unit = unit; old->phase = 0;
        return old;
    }

    // phase: number of the current game frame, from 1. frac: how far we are into it, 0..1.
    // fresh: the game has just worked out a new lean, it is in v. Returns whether v holds a lean to apply.
    bool Apply(const void *unit, unsigned phase, float frac, bool fresh, float v[4])
    {
        Slot *s = Find(unit, fresh);
        if (!s) return false;
        if (fresh)
        {
            bool follows = s->phase && phase - s->phase <= 2;       // was on screen just before
            memcpy(s->from, follows ? s->shown : v, sizeof s->from);
            memcpy(s->to, v, sizeof s->to);
            s->phase = phase;
        }
        else if (s->phase != phase) return false;
        for (int i = 0; i < 4; i++) v[i] = s->shown[i] = frac >= 1 ? s->to[i] : s->from[i] + (s->to[i] - s->from[i]) * frac;
        return true;
    }
};
