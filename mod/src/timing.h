// BFME2 Smooth - timing logic. No game or Windows code in here, so it can be tested on its own.
//
// The game runs 5 ticks a second. Each tick has 6 phases, and the stock game runs one phase per drawn
// frame and then waits 33 ms. We draw more often, and let a phase through only when its 33 ms are up.
// In between, the engine is told "time did not advance". It already knows that state from network games
// that wait for data: it redraws, but does not move its frame counter, particles, fades and so on.
#pragma once
#include <math.h>

struct Timing
{
    static constexpr double kStockFrameMs = 33.0;   // 1000 / 30, cut to whole ms like the game does

    // settings
    double targetMs = 1000.0 / 60.0;                // length of one drawn frame

    // the phase that is on screen now: it started at `start` and lasts `length` ms
    double start = 0, length = kStockFrameMs;
    double frac = 1;                                // how far we are into it, 0..1

    bool started = false;
    bool attempted = false;                         // last pass let the engine try a phase
    bool gated = false;                             // last pass told the engine to wait
    bool held = false;                              // engine tried to start a tick, but it was held back
    double attemptAt = 0;
    double frameEnd = 0;                            // when the frame limiter last let go
    double prevDraw = 0, dt = kStockFrameMs, prevDt = kStockFrameMs;
    double owed = 0;                                // animation time the engine counted but we have not shown yet
    float factor = 1.0f;                            // the game's network speed factor, as the stock game would see it

    // counters for the log
    unsigned draws = 0, phases = 0, ticks = 0, holds = 0, resyncs = 0;

    // Stock frame length in ms: whole ms of 1000 / (30 * network factor)
    static double PhaseMs(int limit, float netFactor)
    {
        double rate = (limit > 0 ? limit : 30) * (double)(netFactor > 0.05f ? netFactor : 1.0f);
        double ms = floor(1000.0 / rate);
        return ms < 1 ? 1 : ms > 1000 ? 1000 : ms;
    }

    // Before the engine draws. `advanced` is the engine's own flag: did the last pass run a phase?
    // Returns the blend fraction to draw with.
    float BeginFrame(double now, bool advanced, int phase, bool limiterOn, int limit, float *netFactor)
    {
        // The game averages its network factor once per pass while phase 1 is current. That was once per tick.
        // We have several passes in phase 1, so undo the extra ones.
        if (gated) *netFactor = factor; else factor = *netFactor;

        if (!started) { started = true; start = now; frameEnd = now; prevDraw = now - targetMs; }
        prevDt = dt;
        dt = now - prevDraw;
        if (dt < 0) dt = 0;
        prevDraw = now;
        draws++;

        double before = frac;
        if (advanced)
        {
            double next = start + length;
            bool late = now - next > length, early = next - now > length;
            if (late || early) resyncs++;
            if (!limiterOn || held || !attempted || late || early) next = now;
            start = next;
            length = PhaseMs(limit, factor);
            held = false;
            before = 0;
            phases++;
            if (phase == 1) ticks++;
        }
        else if (attempted) { if (!held) holds++; held = true; }

        frac = (now - start) / length;
        if (frac < before) frac = before;           // never move backwards inside a phase
        if (frac > 1 || !limiterOn || (dt >= length && prevDt >= length)) frac = 1;
        if (frac < 0) frac = 0;

        int k = phase < 1 ? 1 : phase > 6 ? 6 : phase;
        return (float)((k - 1 + frac) / 6.0);
    }

    // Animation clock, called while drawing. The engine counted `frames` stock frames of `frameMs` each.
    // Returns how many whole ms to move the clock: the same total as stock, but spread over our frames.
    int AnimationStep(unsigned frames, int frameMs)
    {
        if (frameMs < 1 || frameMs > 1000) frameMs = (int)kStockFrameMs;
        if (frames > 1000) frames = 1000;
        owed += (double)frames * frameMs;
        double keep = frameMs * (1 - frac);
        int step = (int)floor(owed - keep + 1e-6);
        if (step < 0) step = 0;
        owed -= step;
        return step;
    }

    // After drawing: may the engine run its next phase now? *resetPhase is set when a held-back network tick
    // is tried again, so that the engine sees the same phase number each time.
    bool Due(double now, int phase, bool limiterOn, bool network, bool *resetPhase)
    {
        *resetPhase = false;
        attempted = gated = false;
        double nextDraw = frameEnd + targetMs;      // the phase will be seen then, not now
        if (nextDraw < now) nextDraw = now;
        const double slack = 1.0;

        bool due;
        if (!limiterOn) due = true;                 // the game wants to run flat out (catching up, skipping)
        else if (held) due = network || nextDraw + slack >= attemptAt + length;
        else due = nextDraw + slack >= start + length;

        if (due)
        {
            attempted = true;
            attemptAt = nextDraw;
            if (held && network && phase > 6) *resetPhase = true;
        }
        else gated = true;
        return due;
    }

    // Time frozen by a script or a menu: the engine handles that itself.
    void Frozen() { attempted = gated = false; }

    // Frame limiter: when may the next frame start?
    double FrameDeadline() const { return frameEnd + targetMs; }
    void FrameDone(double now)
    {
        double deadline = FrameDeadline();
        frameEnd = now - deadline > targetMs ? now : deadline;   // after a hitch, don't rush to make up for it
        if (frameEnd > now) frameEnd = now;
    }

    // For things the game moves by a fixed step per drawn frame (camera).
    double StepScale() const { double s = dt / kStockFrameMs; return s > 2 ? 2 : s; }
};
