// Assist-mode "where have I been" overlays drawn into the 3D view:
//
//   - Footprints: a trail stamped on the floor as the player walks.
//   - Door marks: a "?" chalked on every door the player hasn't yet opened
//     or walked through.
//
// Both are toggled from the Map pane in web/shell.html. Recording runs
// whether or not they're shown, so turning one on mid-level shows the
// whole history. Cleared on each new level and on loading a saved game
// (assist_marks_reset, via SetupGameLevel) -- neither is stored in saves.

#ifdef __EMSCRIPTEN__

#include <math.h>
#include <emscripten.h>
#include "wl_def.h"
#include "wl_assist.h"

// Footprints are rasterized into a floor-plan bitmap as they're made, so
// drawing them is one array lookup per floor pixel however long the trail.
#define PRINT_RES       32                      // floor texels per tile
#define PRINT_GRID      (MAPSIZE * PRINT_RES)
#define STRIDE          0.45f                   // tiles between prints
#define FOOT_OFFSET     0.13f                   // tiles left/right of center

static byte footprints[PRINT_GRID][PRINT_GRID]; // [y][x]
static byte doorVisited[MAXDOORS];

static float lastX, lastY;                      // last print position, tiles
static bool haveLast = false;
static int foot = 1;                            // +1 right, -1 left

static int showFootprints = 0;
static int showDoorMarks = 0;

// Door column info for the frame being rendered, filled by the ray caster.
#define MAXCOLUMNS 4096
static byte doorColNum[MAXCOLUMNS];             // door number + 1, 0 = not a door
static byte doorColU[MAXCOLUMNS];               // texture column, left to right as seen

extern "C" EMSCRIPTEN_KEEPALIVE int assist_set_footprints(int on)
{
    showFootprints = on;
    return 1;                                   // lets JS confirm it landed
}

extern "C" EMSCRIPTEN_KEEPALIVE int assist_set_doormarks(int on)
{
    showDoorMarks = on;
    return 1;
}

void assist_marks_reset(void)
{
    memset(footprints, 0, sizeof(footprints));
    memset(doorVisited, 0, sizeof(doorVisited));
    haveLast = false;
}

void assist_door_visited(int door)
{
    if (door >= 0 && door < MAXDOORS)
        doorVisited[door] = 1;
}

// One boot print: a sole and a smaller heel, pointing along (dx, dy).
static void StampPrint(float cx, float cy, float dx, float dy)
{
    int x0 = (int) ((cx - 0.2f) * PRINT_RES), x1 = (int) ((cx + 0.2f) * PRINT_RES);
    int y0 = (int) ((cy - 0.2f) * PRINT_RES), y1 = (int) ((cy + 0.2f) * PRINT_RES);

    for (int y = y0; y <= y1; y++)
    {
        for (int x = x0; x <= x1; x++)
        {
            if (x < 0 || y < 0 || x >= PRINT_GRID || y >= PRINT_GRID)
                continue;
            float rx = (x + 0.5f) / PRINT_RES - cx;
            float ry = (y + 0.5f) / PRINT_RES - cy;
            float along = rx * dx + ry * dy;
            float across = ry * dx - rx * dy;

            float sa = (along - 0.035f) / 0.085f, sw = across / 0.060f;
            float ha = (along + 0.090f) / 0.040f, hw = across / 0.048f;
            if (sa * sa + sw * sw <= 1 || ha * ha + hw * hw <= 1)
                footprints[y][x] = 1;
        }
    }
}

// Called once per rendered frame.
void assist_marks_record(void)
{
    if (demoplayback || !player)
        return;

    byte tile = tilemap[player->tilex][player->tiley];
    if (tile & 0x80)
        assist_door_visited(tile & 0x7f);

    float x = player->x / (float) TILEGLOBAL;
    float y = player->y / (float) TILEGLOBAL;
    float dx = x - lastX, dy = y - lastY;
    float dist = sqrtf(dx * dx + dy * dy);

    if (!haveLast || dist > 1.5f)               // level start or warp
    {
        lastX = x;
        lastY = y;
        haveLast = true;
        return;
    }
    if (dist < STRIDE)
        return;

    dx /= dist;
    dy /= dist;
    foot = -foot;
    StampPrint(x - dy * FOOT_OFFSET * foot, y + dx * FOOT_OFFSET * foot, dx, dy);
    lastX = x;
    lastY = y;
}

void assist_marks_begin_frame(void)
{
    memset(doorColNum, 0, sizeof(doorColNum));
}

void assist_marks_door_column(int column, int door, int u, bool mirrored)
{
    if (column < 0 || column >= MAXCOLUMNS)
        return;
    doorColNum[column] = door + 1;
    doorColU[column] = mirrored ? TEXTURESIZE - 1 - u : u;
}

static void DrawFootprints(byte *vbuf, unsigned pitch)
{
    byte color = SDL_MapRGB(screenBuffer->format, 56, 36, 20);  // muddy brown

    float facedist = (float) (focallength + MINDIST);
    float lateralPerColumn = (float) TILEGLOBAL / viewwidth / facedist;
    float cosv = viewcos / (float) TILEGLOBAL;
    float sinv = viewsin / (float) TILEGLOBAL;
    float texelsPerUnit = (float) PRINT_RES / TILEGLOBAL;
    int half = viewheight / 2;

    for (int row = half + 1; row < viewheight; row++)
    {
        // Depth of the floor seen on this row: the distance at which a
        // wall's bottom edge would land here (see CalcHeight/ScalePost).
        int below = row - half;
        float depth = heightnumerator * 32.0f / (below + 0.5f);
        float lateral = depth * lateralPerColumn;       // world units per column
        float leftmost = lateral * (0.5f - viewwidth / 2);

        float u = (viewx + depth * cosv + leftmost * sinv) * texelsPerUnit;
        float v = (viewy - depth * sinv + leftmost * cosv) * texelsPerUnit;
        float du = lateral * sinv * texelsPerUnit;
        float dv = lateral * cosv * texelsPerUnit;

        byte *dest = vbuf + row * pitch;
        for (int x = 0; x < viewwidth; x++, u += du, v += dv)
        {
            if ((wallheight[x] >> 3) > below)           // wall covers this pixel
                continue;
            unsigned tx = (unsigned) (int) u, ty = (unsigned) (int) v;
            if (tx < PRINT_GRID && ty < PRINT_GRID && footprints[ty][tx])
                dest[x] = color;
        }
    }
}

static void DrawDoorMarks(byte *vbuf, unsigned pitch)
{
    // 5x7 "?", one bit per cell, drawn at 3 texels per cell on the 64x64 door.
    static const byte glyph[7] = { 0x0e, 0x11, 0x01, 0x02, 0x04, 0x00, 0x04 };
    const int CELL = 3, LEFT = 25, TOP = 10;

    byte chalk = SDL_MapRGB(screenBuffer->format, 255, 236, 80);
    byte edge = SDL_MapRGB(screenBuffer->format, 0, 0, 0);
    int half = viewheight / 2;

    for (int x = 0; x < viewwidth && x < MAXCOLUMNS; x++)
    {
        int door = doorColNum[x] - 1;
        if (door < 0 || doorVisited[door])
            continue;

        int u = doorColU[x] - LEFT;
        int h = wallheight[x] >> 3;                     // half the wall's height
        if (h <= 0 || u < -1 || u > 5 * CELL)
            continue;

        int top = half - h;
        int first = top + (TOP - 1) * 2 * h / TEXTURESIZE;
        int last = top + (TOP + 7 * CELL + 1) * 2 * h / TEXTURESIZE;
        if (first < 0) first = 0;
        if (last >= viewheight) last = viewheight - 1;

        for (int row = first; row <= last; row++)
        {
            int v = (row - top) * TEXTURESIZE / (2 * h) - TOP;

            // Lit if this texel is in the glyph; outlined if a neighbor is.
            int hit = 0;
            for (int oy = -1; oy <= 1 && hit != 2; oy++)
            {
                for (int ox = -1; ox <= 1; ox++)
                {
                    int gu = u + ox, gv = v + oy;
                    if (gu < 0 || gv < 0 || gu >= 5 * CELL || gv >= 7 * CELL)
                        continue;
                    if (!(glyph[gv / CELL] & (0x10 >> (gu / CELL))))
                        continue;
                    if (!ox && !oy)
                    {
                        hit = 2;
                        break;
                    }
                    hit = 1;
                }
            }
            if (hit)
                vbuf[row * pitch + x] = hit == 2 ? chalk : edge;
        }
    }
}

// Runs after the walls are drawn and before sprites, so enemies and items
// cover the marks the way they would cover real paint.
void assist_marks_draw(byte *vbuf, unsigned pitch)
{
    if (gamestate.victoryflag)
        return;
    if (showFootprints)
        DrawFootprints(vbuf, pitch);
    if (showDoorMarks)
        DrawDoorMarks(vbuf, pitch);
}

#endif
