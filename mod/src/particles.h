// BFME2 Smooth - smoke, fire, magic. The game moves its particles once per game frame, 30 times a second.
// We remember where each one was before, and draw it on the way from there to its new place.
// No game or Windows code in here, so it can be tested on its own.
#pragma once
#include <string.h>

struct ParticleMemory
{
    static const int kSlots = 16384, kTries = 8;
    struct Slot { const void *particle; unsigned born, number, phase; float from[3], to[3]; };
    Slot slots[kSlots];                             // zero at start: static memory

    // born, number: tell a new particle from an old one at the same address. phase: current game frame, from 1.
    // frac: how far we are into it, 0..1. pos: where the game has it. Returns whether out differs from pos.
    bool Blend(const void *particle, unsigned born, unsigned number, unsigned phase, float frac, const float pos[3], float out[3])
    {
        unsigned h = ((unsigned)(size_t)particle >> 4) * 2654435761u >> 18;
        Slot *s = 0, *old = 0;
        for (int i = 0; i < kTries; i++)
        {
            Slot *c = &slots[(h + i) % kSlots];
            if (c->particle == particle) { s = c; break; }
            if (!old || (old->particle && (!c->particle || c->phase < old->phase))) old = c;
        }
        bool known = s && s->born == born && s->number == number && phase - s->phase <= 1;
        if (!s) s = old;
        if (!known)
        {
            s->particle = particle; s->born = born; s->number = number;
            memcpy(s->from, pos, sizeof s->from);
            memcpy(s->to, pos, sizeof s->to);
        }
        else if (s->phase != phase)
        {
            memcpy(s->from, s->to, sizeof s->from);
            memcpy(s->to, pos, sizeof s->to);
            float d = 0;
            for (int i = 0; i < 3; i++) d += (s->to[i] - s->from[i]) * (s->to[i] - s->from[i]);
            if (!(d < 200.0f * 200.0f)) memcpy(s->from, pos, sizeof s->from);       // it was put somewhere else
        }
        s->phase = phase;
        bool differs = false;
        for (int i = 0; i < 3; i++)
        {
            out[i] = frac >= 1 ? pos[i] : s->from[i] + (pos[i] - s->from[i]) * frac;
            differs |= out[i] != pos[i];
        }
        return differs;
    }
};
