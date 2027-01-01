// BFME2 Smooth - dynamic camera, in the style of League of Legends: moving the mouse cursor toward the edge of the
// screen takes the view along. It stays there: bringing the cursor back to the middle doesn't move it back.
// It never goes to a unit by itself: the user doesn't want that.
// No game or Windows code in here, so it can be tested on its own.
#pragma once
#include <math.h>

// One direction of the screen, e.g. the right half. Only moving outward counts.
struct Outward
{
    float far_ = 0;                                 // how far out the cursor has been, 1 = at the edge

    // n: where the cursor is now. Returns whether it went further out than before, and from where. Coming back has some
    // play, so a hand that isn't quite still doesn't push the view along bit by bit.
    bool Step(float n, float *from)
    {
        const float play = 0.06f;
        *from = far_;
        if (n > far_) { far_ = n; return true; }
        if (far_ > n + play) far_ = n + play;
        return false;
    }
};

struct DynamicCamera
{
    // settings
    float strength = 0.15f;                         // from the middle to the edge, as a part of half the visible width
    float speed = 4.5f;                             // how quickly the view comes along, 1/s
    float still = 0.45f;                            // quiet area around the middle, as a part of the way to the edge

    Outward right, left, up, down;
    float x = 0, y = 0, vx = 0, vy = 0;             // still to go, and how fast that changes. 1 = middle to edge
    float calm = 0;                                 // time left after an order, ms
    int backX = 0, backY = 0;                       // the direction that leads back from there

    // Cursor, 0..1 from the middle to one edge. Nothing happens in the quiet area, it starts gently behind it, and near
    // the edge it levels off, so the world stands still while you aim at buttons or scroll at the edge.
    float Target(float n) const
    {
        float t = (n - still) / (1 - still);
        if (!(t > 0)) return 0;
        if (t > 1) t = 1;
        return t * t * (3 - 2 * t);
    }

    // quiet: a larger quiet area for this direction.
    float Further(Outward &o, float n, float quiet) const
    {
        float from;
        if (!o.Step(n, &from)) return 0;
        return Target(n > quiet ? n : quiet) - Target(from > quiet ? from : quiet);
    }

    // The player sent a unit to the place under the cursor. The hand goes back to the unit now, and that must not take
    // the view back with it: for a while, only going almost to the edge moves it in that direction.
    void Order(float nx, float ny)
    {
        backX = nx > 0.1f ? -1 : nx < -0.1f ? 1 : 0;
        backY = ny > 0.1f ? -1 : ny < -0.1f ? 1 : 0;
        calm = 3000;
    }

    // A spring that never overshoots and gives the same path at any frame rate.
    static void Spring(float &p, float &v, float w, float s)
    {
        float c = v + w * p, e = expf(-w * s);
        p = (p + c * s) * e;
        v = (v - w * c * s) * e;
    }

    // One drawn frame. player: the player is in control. nx, ny: cursor, -1..1 from the middle, y up.
    // buttons: the cursor is over the game's own buttons or the minimap: reaching for those isn't looking around.
    // mouse: a mouse button is down: stop. The game also takes a click for a drag if the view moves too far meanwhile.
    // mx, my: how far the view moves now. Returns whether it moves.
    bool Step(float ms, bool player, float nx, float ny, bool buttons, bool mouse, float *mx, float *my)
    {
        float s = ms / 1000, ox = x, oy = y;
        *mx = *my = 0;
        calm = calm > ms ? calm - ms : 0;
        auto quiet = [&](int back, int way) { return calm > 0 && back == way ? 0.85f : 0.0f; };
        float dx = Further(right, nx, quiet(backX, 1)) - Further(left, -nx, quiet(backX, -1));
        float dy = Further(up, ny, quiet(backY, 1)) - Further(down, -ny, quiet(backY, -1));
        if (!player) { x = y = vx = vy = 0; return false; }
        if (buttons || mouse)
        {
            const float brake = 30;                 // come to a stop, forget the rest
            float k = (1 - expf(-brake * s)) / brake;
            *mx = -vx * k; *my = -vy * k;
            vx *= 1 - brake * k; vy *= 1 - brake * k;
            x = -vx / brake; y = -vy / brake;
        }
        else
        {
            x += dx; y += dy; ox += dx; oy += dy;
            Spring(x, vx, speed, s);
            Spring(y, vy, speed, s);
            *mx = ox - x; *my = oy - y;
        }
        if (fabsf(x) < 2e-4f && fabsf(vx) < 2e-3f) x = vx = 0;
        if (fabsf(y) < 2e-4f && fabsf(vy) < 2e-3f) y = vy = 0;
        return *mx != 0 || *my != 0;
    }

    // The same on the ground, in world units. m: the camera's 3x4 matrix (right, up, back, place). px, py: what it looks at.
    bool OnGround(const float *m, float px, float py, float fov, float mx, float my, float *ox, float *oy) const
    {
        *ox = *oy = 0;
        float n = sqrtf(m[0] * m[0] + m[4] * m[4]);
        if (!(n > 0.1f)) return false;
        float rx = m[0] / n, ry = m[4] / n;                         // to the right; up the screen is (-ry, rx)
        float flat = sqrtf(m[2] * m[2] + m[6] * m[6]), away = sqrtf((m[3] - px) * (m[3] - px) + (m[7] - py) * (m[7] - py));
        float distance = flat > 0.05f ? away / flat : 400;
        if (!(distance > 100)) distance = 100;
        if (distance > 2000) distance = 2000;
        if (!(fov > 0.2f && fov < 2.0f)) fov = 0.87f;
        float reach = strength * distance * tanf(fov / 2), a = mx * reach, b = my * reach * 0.8f;
        *ox = rx * a - ry * b;
        *oy = ry * a + rx * b;
        return true;
    }
};
