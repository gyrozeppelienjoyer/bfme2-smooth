// Runs the timing logic against a small copy of the game's loop, with a made-up clock.
// The loop follows the real code: draw, then maybe run one phase, then the frame limiter.
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <functional>
#include "../src/timing.h"

static int g_failed;
static void Check(bool ok, const char *what) { printf("    %s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) g_failed++; }
static double Rand(double a, double b) { return a + (b - a) * rand() / RAND_MAX; }

struct Game
{
    Timing t;
    double now = 1000;
    int phase = 6, limit = 30;
    bool advanced = false, limiterOn = true, network = false, frozen = false;
    float netFactor = 1;
    unsigned logicTick = 0, stockFrames = 0, drawn = 0, clockMs = 0, maxPhase = 0;
    unsigned seenFrames = 0;
    std::function<double()> drawCost = [] { return Rand(1, 4); };
    std::function<bool(unsigned, double)> ready = [](unsigned, double) { return true; };   // may this tick start now?
    std::function<void(float)> onDraw = [](float) {};
    std::function<void()> mainLoop = [] {};

    void Pass()
    {
        if (advanced) stockFrames++;
        float blend = t.BeginFrame(now, advanced, phase, limiterOn, limit, &netFactor);
        clockMs += t.AnimationStep(stockFrames - seenFrames, 33);
        seenFrames = stockFrames;
        onDraw(blend);
        drawn++;
        now += drawCost();
        bool reset = false, due = false;
        if (frozen) { t.Frozen(); }
        else { due = t.Due(now, phase, limiterOn, network, &reset); if (reset) phase = 6; }
        advanced = false;
        if (due)
        {
            advanced = true;
            phase++;
            if (phase > 6)
            {
                if (ready(logicTick + 1, now)) { phase = 1; logicTick++; }
                else advanced = false;              // held back; phase stays above 6 like in the game
            }
            if ((unsigned)phase > maxPhase) maxPhase = phase;
        }
        mainLoop();
        if (limiterOn) { double d = t.FrameDeadline(); if (now < d) now = d + Rand(0, 0.15); t.FrameDone(now); }
    }
    void Run(double ms) { double end = now + ms; while (now < end) Pass(); }
};

static void Steady(double fps, double lo, double hi, double wantTicks, double maxJitter)
{
    Game g;
    g.t.targetMs = 1000 / fps;
    g.drawCost = [=] { return Rand(lo, hi); };
    g.Run(2000);
    // A unit that moves steadily: where is it on screen, and where should it be?
    double base = 0, worst = 0, last = -1, backwards = 0, sum = 0; unsigned n = 0, tick0 = g.logicTick, clock0 = g.clockMs, frames0 = g.stockFrames, d0 = g.drawn;
    double t0 = g.now;
    g.onDraw = [&](float blend) {
        double shown = (g.logicTick + blend) * 198.0, err = shown - g.now;
        if (n++ == 0) base = err;
        sum += err - base;
        if (fabs(err - base) > worst) worst = fabs(err - base);
        if (shown < last - 1e-3) backwards++;
        last = shown;
    };
    g.Run(60000);
    double s = (g.now - t0) / 1000, ticks = (g.logicTick - tick0) / s;
    printf("  %3.0f fps, drawing takes %.0f-%.0f ms: %.1f fps, %.3f ticks/s, unit position off by %.1f ms at most\n", fps, lo, hi, (g.drawn - d0) / s, ticks, worst);
    Check(fabs(ticks - wantTicks) < 0.03, "tick rate");
    Check(backwards == 0, "units never move backwards");
    if (maxJitter > 0) Check(worst < maxJitter, "units move evenly");
    Check(abs((int)(g.clockMs - clock0) - (int)(g.stockFrames - frames0) * 33) <= 66, "animation clock adds up to the stock total");
}

int main()
{
    srand(1);
    printf("steady play\n");
    for (double fps : {60.0, 75.0, 90.0, 120.0, 144.0, 165.0, 240.0, 360.0}) Steady(fps, 0.5, 2.5, 1000 / 198.0, 3);
    printf("PC reaches 40-60 fps of 120\n");
    Steady(120, 16, 25, 1000 / 198.0, 0);
    printf("PC reaches only 20 fps: slower, as in the stock game\n");
    Steady(60, 50, 50, 1000 / 300.0, 0);

    printf("single hitches of 400 ms\n");
    {
        Game g; g.t.targetMs = 1000 / 60.0; int i = 0;
        g.drawCost = [&] { return ++i % 300 == 0 ? 400.0 : 2.0; };
        g.Run(2000);
        unsigned fast = 0; double last = 0; unsigned lastTick = g.logicTick;
        g.mainLoop = [&] { if (g.logicTick != lastTick) { if (last && g.now - last < 150) fast++; last = g.now; lastTick = g.logicTick; } };
        g.Run(60000);
        Check(fast == 0, "no rushing after a hitch");
    }

    printf("network game: the other PC runs the stock game, data arrives with 0-25 ms jitter\n");
    for (double fps : {60.0, 120.0})
    {
        Game g; g.t.targetMs = 1000 / fps; g.network = true;
        double t0 = g.now; unsigned maxHeldPhase = 0;
        static double jitter; static unsigned jtick; jtick = 0;
        g.ready = [&](unsigned tick, double now) { if (tick != jtick) { jtick = tick; jitter = Rand(0, 25); } return now >= t0 + tick * 199.0 + jitter; };
        double worstStep = 0, last = -1, lastNow = 0;
        g.onDraw = [&](float b) { double p = (g.logicTick + b) * 198.0; if (last >= 0 && p - last - (g.now - lastNow) > worstStep) worstStep = p - last - (g.now - lastNow); last = p; lastNow = g.now; };
        g.Run(60000);
        double rate = g.logicTick / 60.0;
        printf("  %3.0f fps: %.3f ticks/s (the other side: %.3f), held %u times, biggest jump ahead %.1f ms\n", fps, rate, 1000 / 199.0, g.t.holds, worstStep);
        Check(fabs(rate - 1000 / 199.0) < 0.03, "keeps the pace of the other side");
        Check(g.maxPhase == 7, "engine sees the same phase number on every retry");
        Check(worstStep < 12, "units do not jump");
    }

    printf("network game slowed down by the game itself (factor 0.7)\n");
    {
        Game g; g.t.targetMs = 1000 / 120.0; g.network = true;
        g.mainLoop = [&] { if (g.phase == 1) g.netFactor = (g.netFactor + 0.7f) * 0.5f; };
        g.Run(3000); unsigned a = g.logicTick; double t0 = g.now; g.Run(30000);
        double rate = (g.logicTick - a) / ((g.now - t0) / 1000), want = 1000 / (6 * floor(1000 / (30 * 0.7)));
        printf("  %.3f ticks/s, stock would run %.3f\n", rate, want);
        Check(fabs(rate - want) < 0.03, "same slowdown as stock");

        Game h; h.t.targetMs = 1000 / 120.0; h.network = true; int steps = 0; float seen = 0;
        h.mainLoop = [&] { if (h.phase == 1) h.netFactor = (h.netFactor + 0.7f) * 0.5f; };
        unsigned tick = h.logicTick;
        while (steps < 1) { h.Pass(); if (h.logicTick == tick + 2) { steps++; seen = h.t.factor; } }
        Check(fabs(seen - 0.85f) < 0.01f, "factor is averaged once per tick, not once per drawn frame");
    }

    printf("catching up: the game switches its limiter off\n");
    {
        Game g; g.t.targetMs = 1000 / 60.0; g.drawCost = [] { return 1.0; };
        g.Run(1000); g.limiterOn = false; unsigned p = g.stockFrames, d = g.drawn; g.Run(500);
        Check(g.drawn - d <= g.stockFrames - p + 1, "one phase on every pass");
        g.limiterOn = true; unsigned a = g.logicTick; double t0 = g.now; g.Run(20000);
        Check(fabs((g.logicTick - a) / ((g.now - t0) / 1000) - 5.05) < 0.06, "normal speed again afterwards");
    }

    printf("pause and go on\n");
    {
        Game g; g.t.targetMs = 1000 / 120.0; g.Run(2000); g.frozen = true; g.Pass(); g.Pass();
        unsigned c = g.clockMs, k = g.logicTick; g.Run(5000);
        Check(g.clockMs - c <= 33 && g.logicTick == k, "nothing moves while paused");
        g.frozen = false; unsigned a = g.logicTick; double t0 = g.now; g.Run(20000);
        Check(fabs((g.logicTick - a) / ((g.now - t0) / 1000) - 5.05) < 0.06, "normal speed again afterwards");
    }
    printf(g_failed ? "\n%d FAILED\n" : "\nall ok\n", g_failed);
    return g_failed != 0;
}
