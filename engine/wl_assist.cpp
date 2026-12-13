// Assist-mode "where have I been" overlays drawn into the 3D view:
//
//   - Footprints: a trail stamped on the floor as the player walks. Each
//     print disappears PRINT_LIFETIME seconds after it was last stepped on.
//   - Door marks: a gold outline around every door the player hasn't yet
//     opened or walked through.
//   - Secret marks: a green outline around every face of a secret push wall
//     that hasn't been pushed.
//
// Each is toggled from the Map pane in web/shell.html. Recording runs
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
#define PRINT_LIFETIME  60                      // seconds of game time a print stays

// When a print last covered each texel (NowStamp), or 0 for never.
static word footprints[PRINT_GRID][PRINT_GRID]; // [y][x]
static uint32_t playTics;                       // time played on this level
static byte doorVisited[MAXDOORS];

static float lastX, lastY;                      // last print position, tiles
static bool haveLast = false;
static int foot = 1;                            // +1 right, -1 left

static int showFootprints = 0;
static int showDoorMarks = 0;
static int showSecretMarks = 0;

// What to outline on each screen column of the frame being rendered, filled in
// by the ray caster: 0 = nothing, MARK_SECRET, or a door number + 1.
#define MAXCOLUMNS 4096
#define MARK_SECRET 0xff                        // above any door number + 1
static byte markCol[MAXCOLUMNS];
static byte markColU[MAXCOLUMNS];               // texture column, left to right as seen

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

extern "C" EMSCRIPTEN_KEEPALIVE int assist_set_secretmarks(int on)
{
    showSecretMarks = on;
    return 1;
}

void assist_marks_reset(void)
{
    memset(footprints, 0, sizeof(footprints));
    memset(doorVisited, 0, sizeof(doorVisited));
    haveLast = false;
    playTics = 0;
}

// Called from PlayLoop only, so prints don't age while paused or in a menu.
void assist_marks_tick(unsigned elapsed)
{
    playTics += elapsed;
}

// Seconds played, starting at 1 so that 0 can mean "no print".
static int NowStamp(void)
{
    return playTics / TickBase + 1;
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
    int now = NowStamp();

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
                footprints[y][x] = now;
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
    memset(markCol, 0, sizeof(markCol));
}

void assist_marks_door_column(int column, int door, int u)
{
    if (column < 0 || column >= MAXCOLUMNS)
        return;
    markCol[column] = door + 1;
    markColU[column] = u;
}

void assist_marks_wall_column(int column, int tx, int ty, int u)
{
    if (column < 0 || column >= MAXCOLUMNS
        || tx < 0 || ty < 0 || tx >= MAPSIZE || ty >= MAPSIZE)
        return;
    // PushWall() clears this as soon as the wall starts moving.
    if (MAPSPOT(tx, ty, 1) != PUSHABLETILE)
        return;
    markCol[column] = MARK_SECRET;
    markColU[column] = u;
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
    int now = NowStamp();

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
            if (tx >= PRINT_GRID || ty >= PRINT_GRID)
                continue;
            int stamped = footprints[ty][tx];
            if (stamped && now - stamped < PRINT_LIFETIME)
                dest[x] = color;
        }
    }
}

// Frames a marked door or wall face: a border OUTLINE texels wide around its
// 64x64 texture, so it scales and foreshortens with the surface.
static void DrawWallMarks(byte *vbuf, unsigned pitch)
{
    const int OUTLINE = 3;

    byte gold = SDL_MapRGB(screenBuffer->format, 255, 200, 0);
    byte green = SDL_MapRGB(screenBuffer->format, 40, 255, 40);
    int half = viewheight / 2;

    for (int x = 0; x < viewwidth && x < MAXCOLUMNS; x++)
    {
        byte color;
        if (markCol[x] == MARK_SECRET)
        {
            if (!showSecretMarks)
                continue;
            color = green;
        }
        else
        {
            if (!markCol[x] || !showDoorMarks || doorVisited[markCol[x] - 1])
                continue;
            color = gold;
        }

        int h = wallheight[x] >> 3;                     // half the wall's height
        if (h <= 0)
            continue;

        // The left and right edges fill the whole column; in between, only
        // the top and bottom edges do.
        bool side = markColU[x] < OUTLINE || markColU[x] >= TEXTURESIZE - OUTLINE;

        int top = half - h;
        int first = top < 0 ? 0 : top;
        int last = half + h - 1;
        if (last >= viewheight) last = viewheight - 1;

        for (int row = first; row <= last; row++)
        {
            int v = (row - top) * TEXTURESIZE / (2 * h);
            if (side || v < OUTLINE || v >= TEXTURESIZE - OUTLINE)
                vbuf[row * pitch + x] = color;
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
    if (showDoorMarks || showSecretMarks)
        DrawWallMarks(vbuf, pitch);
}

#endif
