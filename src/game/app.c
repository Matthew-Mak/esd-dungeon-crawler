/*
 * app.c - DUNGEON: a very small turn-based dungeon crawler.
 *
 * You are the '@' on a 16 x 7 tile floor.  Push the joystick to take one step;
 * walk into an enemy to hit it; A drinks a potion; B waits a turn (and
 * restarts after you die or win).  Every action that takes a turn is followed
 * by every enemy's move.  Reach the stairs '>' on all three floors to win.
 *
 * The shape every project here should have (see Slide.md, slide 14):
 *
 *   state      one static struct, `s` - printable and testable
 *   step       integer logic on that state, driven only by dt_ms and the pad
 *   draw       reads the state, writes pixels, changes nothing
 *   telemetry  one $APP line
 *
 * Turn-based, so the joystick is read as an EVENT: a push is one step, and
 * the stick has to return to centre before the next push counts.  A held key
 * from the station (or a stick held over) therefore cannot walk the player
 * across the floor in a few frames.
 *
 * Pure C: host/test_app.c compiles this exact file with the PC's gcc.
 */
#include <stdio.h>
#include "oled.h"
#include "app.h"

#define TILE        8                    /* px per tile                      */
#define MAP_Y       8                    /* the map starts under the HUD row */
#define STICK_ON    50                   /* |stick| (0..100) that counts      */
#define SIGHT       7                    /* enemies chase within this many tiles */
#define POTION_HEAL 4u

/* ---- the three hand-made floors ------------------------------------------
 * '#' wall  '.' floor  '@' player start  '>' stairs  'p' potion  'e' enemy
 * Each floor is checked on the host: stairs reachable, a bot can clear it.   */
static const char *const FLOORS[N_FLOORS][MAP_H] = {
    {
        "################",
        "#@...#.....#..>#",
        "#....#..e..#...#",
        "#.....p........#",
        "#....#.....#.e.#",
        "#....#.....#...#",
        "################",
    },
    {
        "################",
        "#@.....#...e..>#",
        "#.####.#.#####.#",
        "#.#p...#.#.....#",
        "#.#.####.#.###.#",
        "#...e..p...e...#",
        "################",
    },
    {
        "################",
        "#@.....#.......#",
        "#..e...#..e....#",
        "#.###..#..###..#",
        "#..p...e....p..#",
        "#......#.....>.#",
        "################",
    },
};

static app_state_t s;
static uint32_t    rng;                  /* xorshift32 state - never 0       */
static uint8_t     held;                 /* stick direction already used     */
static uint32_t    drawn_sig;            /* hash of the picture last drawn   */
static uint8_t     have_sig;             /* drawn_sig is valid               */

static uint32_t rand32(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}

/* 1 or 2, evenly: the damage of every hit. */
static uint8_t roll_damage(void) { return (uint8_t)(1u + (rand32() & 1u)); }

const app_state_t *app_state(void) { return &s; }

/* ---- floors ------------------------------------------------------------- */
static void load_floor(uint8_t f)
{
    s.floor = f;
    s.n_enemies = 0;
    for (uint8_t i = 0; i < MAX_ENEMIES; i++) { s.enemy[i].hp = 0; }
    for (uint8_t y = 0; y < MAP_H; y++) {
        for (uint8_t x = 0; x < MAP_W; x++) {
            char c = FLOORS[f][y][x];
            if (c == '@') {
                s.px = x;  s.py = y;
                c = '.';
            } else if (c == 'e') {
                if (s.n_enemies < MAX_ENEMIES) {
                    enemy_t *e = &s.enemy[s.n_enemies++];
                    e->x = x;  e->y = y;
                    e->hp = (uint8_t)(f == 0u ? 2u : 3u);   /* floors 2 and 3 are tougher */
                }
                c = '.';
            }
            s.tiles[y][x] = c;
        }
    }
}

void app_goto_floor(uint8_t floor)
{
    if (floor < N_FLOORS) { load_floor(floor); s.status = ST_PLAY; }
}

void app_init(uint32_t seed)
{
    rng = seed ? seed : 0x1234567u;
    s.hp = HP_MAX;
    s.potions = 0;
    s.status = ST_PLAY;
    s.kills = s.turns = s.time_ms = 0;
    held = 0;
    have_sig = 0;                         /* repaint after a restart       */
    load_floor(0);
}

/* ---- helpers ------------------------------------------------------------ */
static int enemy_at(int x, int y)        /* index of a live enemy there, or -1 */
{
    for (uint8_t i = 0; i < s.n_enemies; i++) {
        if (s.enemy[i].hp != 0u && s.enemy[i].x == x && s.enemy[i].y == y) { return i; }
    }
    return -1;
}

static int is_free(int x, int y)         /* may an enemy step onto this tile?  */
{
    if (x < 0 || y < 0 || x >= (int)MAP_W || y >= (int)MAP_H) { return 0; }
    if (s.tiles[y][x] == '#') { return 0; }
    if (x == s.px && y == s.py) { return 0; }
    return enemy_at(x, y) < 0;
}

static int iabs(int v) { return v < 0 ? -v : v; }

/* ---- the player's turn -------------------------------------------------- */
static void hurt_player(uint8_t dmg)
{
    if (dmg >= s.hp) {
        s.hp = 0;
        s.status = ST_DEAD;
        app_sound(110, 300);
    } else {
        s.hp = (uint8_t)(s.hp - dmg);
        app_sound(220, 15);
    }
}

static int player_move(int dx, int dy)   /* 1 if it used up a turn            */
{
    int nx = (int)s.px + dx, ny = (int)s.py + dy;
    if (nx < 0 || ny < 0 || nx >= (int)MAP_W || ny >= (int)MAP_H) { return 0; }
    if (s.tiles[ny][nx] == '#') { return 0; }          /* bump the wall: free  */

    int e = enemy_at(nx, ny);
    if (e >= 0) {                                      /* bump an enemy: hit   */
        uint8_t dmg = roll_damage();
        enemy_t *en = &s.enemy[e];
        if (dmg >= en->hp) {
            en->hp = 0;
            s.kills++;
            app_sound(660, 60);
        } else {
            en->hp = (uint8_t)(en->hp - dmg);
            app_sound(330, 20);
        }
        return 1;
    }

    s.px = (uint8_t)nx;  s.py = (uint8_t)ny;
    char t = s.tiles[ny][nx];
    if (t == 'p' && s.potions < POTION_MAX) {          /* pick up              */
        s.potions++;
        s.tiles[ny][nx] = '.';
        app_sound(880, 40);
    } else if (t == '>') {                             /* down the stairs      */
        if (s.floor + 1u >= N_FLOORS) {
            s.status = ST_WON;
            app_sound(1320, 200);
        } else {
            load_floor((uint8_t)(s.floor + 1u));
            app_sound(1000, 80);
        }
        return 0;                                      /* arrive before they act */
    }
    return 1;
}

static int player_drink(void)
{
    if (s.potions == 0u || s.hp >= HP_MAX) { return 0; }
    s.potions--;
    s.hp = (uint8_t)(s.hp + POTION_HEAL > HP_MAX ? HP_MAX : s.hp + POTION_HEAL);
    app_sound(1100, 60);
    return 1;
}

/* ---- the enemies' turn -------------------------------------------------- */
static void enemy_turn(enemy_t *e)
{
    int dx = (int)s.px - e->x, dy = (int)s.py - e->y;
    int dist = iabs(dx) + iabs(dy);

    if (dist == 1) { hurt_player(roll_damage()); return; }
    if (dist > SIGHT) { return; }

    /* One step towards the player along the longer axis; if that is blocked,
     * along the other one. */
    int sx = dx > 0 ? 1 : dx < 0 ? -1 : 0;
    int sy = dy > 0 ? 1 : dy < 0 ? -1 : 0;
    int x_first = iabs(dx) >= iabs(dy);
    for (int pass = 0; pass < 2; pass++) {
        int horizontal = (pass == 0) == (x_first != 0);
        int nx = e->x + (horizontal ? sx : 0);
        int ny = e->y + (horizontal ? 0 : sy);
        if ((nx != e->x || ny != e->y) && is_free(nx, ny)) {
            e->x = (uint8_t)nx;  e->y = (uint8_t)ny;
            return;
        }
    }
}

static void enemies_act(void)
{
    for (uint8_t i = 0; i < s.n_enemies && s.status == ST_PLAY; i++) {
        if (s.enemy[i].hp != 0u) { enemy_turn(&s.enemy[i]); }
    }
}

/* ---- one app step ------------------------------------------------------- */
/* Stick -> 0 (centred) or 1..4 = right, left, down, up; dx/dy get the move.  */
static uint8_t read_dir(const pad_t *pad, int *dx, int *dy)
{
    int x = pad->x, y = pad->y;
    *dx = *dy = 0;
    if (iabs(x) < STICK_ON && iabs(y) < STICK_ON) { return 0; }
    if (iabs(x) >= iabs(y)) {
        *dx = x > 0 ? 1 : -1;
        return (uint8_t)(x > 0 ? 1 : 2);
    }
    *dy = y > 0 ? -1 : 1;                      /* stick up = up the screen    */
    return (uint8_t)(y > 0 ? 4 : 3);
}

void app_step(uint32_t dt_ms, const pad_t *pad)
{
    int dx, dy;
    uint8_t dir = read_dir(pad, &dx, &dy);
    int push = (dir != 0u && held == 0u);      /* a fresh push, not a held one */
    held = dir;

    if (s.status != ST_PLAY) {                 /* dead or won: B starts over   */
        if (pad->pressed & PAD_B) { app_init(rand32()); app_sound(440, 80); }
        return;
    }
    s.time_ms += dt_ms;

    int acted = 0;
    if (pad->pressed & PAD_A)      { acted = player_drink(); }
    else if (pad->pressed & PAD_B) { acted = 1; }                  /* wait    */
    else if (push)                 { acted = player_move(dx, dy); }

    if (acted) {
        s.turns++;
        if (s.status == ST_PLAY) { enemies_act(); }
    }
}

/* ---- "did the picture change?" -------------------------------------------
 * The display task asks this before it clears and redraws.  oled_clear()
 * marks every page that holds pixels as dirty, so redrawing an unchanged
 * screen resends the whole 1 KB frame over I2C - twenty times a second, for a
 * game that changes only when somebody moves.  That is far more bus time than
 * the display task has, and the shell and health tasks below it never run.
 * So: hash everything app_draw() shows, and redraw only when the hash moves. */
static uint32_t picture_signature(void)
{
    uint32_t h = 2166136261u;                       /* FNV-1a over what is shown */
#define MIX(v) (h = (h ^ (uint32_t)(v)) * 16777619u)
    MIX(s.px); MIX(s.py); MIX(s.hp); MIX(s.potions); MIX(s.floor); MIX(s.status);
    MIX(s.kills); MIX(s.n_enemies);
    for (uint8_t i = 0; i < s.n_enemies; i++) { MIX(s.enemy[i].x); MIX(s.enemy[i].y); MIX(s.enemy[i].hp); }
    for (uint8_t y = 0; y < MAP_H; y++) { for (uint8_t x = 0; x < MAP_W; x++) { MIX(s.tiles[y][x]); } }
#undef MIX
    return h;
}

int app_take_dirty(void)
{
    uint32_t sig = picture_signature();
    if (have_sig && sig == drawn_sig) { return 0; }
    drawn_sig = sig;
    have_sig = 1;
    return 1;
}

/* ---- drawing: a read-only view ------------------------------------------ */
static void draw_tile(int col, int row, char t)
{
    int x = col * TILE, y = MAP_Y + row * TILE;
    if (t == '>') {                                  /* stairs: a box and a step */
        oled_rect(x + 1, y + 1, 6, 6, OLED_ON);
        oled_fill_rect(x + 3, y + 3, 2, 2, OLED_ON);
    } else if (t == 'p') {                           /* potion: a little flask   */
        oled_fill_rect(x + 3, y + 1, 2, 2, OLED_ON);
        oled_fill_rect(x + 2, y + 3, 4, 4, OLED_ON);
    }
}

void app_draw(void)
{
    oled_printf(0, 0, "HP%lu F%lu P%lu K%lu", (unsigned long)s.hp,
                (unsigned long)s.floor + 1ul, (unsigned long)s.potions,
                (unsigned long)s.kills);

    /* Walls: one rectangle per horizontal run, not one per tile. */
    for (int row = 0; row < (int)MAP_H; row++) {
        int col = 0;
        while (col < (int)MAP_W) {
            char t = s.tiles[row][col];
            if (t == '#') {
                int run = 1;
                while (col + run < (int)MAP_W && s.tiles[row][col + run] == '#') { run++; }
                oled_fill_rect(col * TILE, MAP_Y + row * TILE, run * TILE, TILE, OLED_ON);
                col += run;
            } else {
                draw_tile(col, row, t);
                col++;
            }
        }
    }

    for (uint8_t i = 0; i < s.n_enemies; i++) {      /* enemies: a box, two eyes */
        if (s.enemy[i].hp == 0u) { continue; }
        int x = s.enemy[i].x * TILE, y = MAP_Y + s.enemy[i].y * TILE;
        oled_rect(x + 1, y + 1, 6, 6, OLED_ON);
        oled_fill_rect(x + 2, y + 3, 1, 1, OLED_ON);
        oled_fill_rect(x + 5, y + 3, 1, 1, OLED_ON);
    }

    if (s.status != ST_DEAD) {                       /* the player: a dot        */
        oled_fill_circle(s.px * TILE + 4, MAP_Y + s.py * TILE + 4, 3, OLED_ON);
    }

    if (s.status != ST_PLAY) {                       /* end screen               */
        oled_fill_rect(16, 22, 96, 20, OLED_OFF);
        oled_rect(16, 22, 96, 20, OLED_ON);
        oled_printf(28, 25, s.status == ST_DEAD ? "YOU DIED" : "YOU ESCAPED!");
        oled_printf(28, 33, "B = again");
    }
}

int app_telemetry(char *body, size_t n)
{
    /* DUNG,<ms>,<x>,<y>,<hp>,<floor>,<kills>,<potions>,<status>
     * status: 0 playing, 1 dead, 2 won.  The station's views/l19_dungeon.py
     * reads exactly this; its own frame name keeps the lesson-19 steer view
     * from claiming it. */
    return snprintf(body, n, "DUNG,%lu,%u,%u,%u,%u,%lu,%u,%u",
                    (unsigned long)s.time_ms, (unsigned)s.px, (unsigned)s.py,
                    (unsigned)s.hp, (unsigned)s.floor + 1u, (unsigned long)s.kills,
                    (unsigned)s.potions, (unsigned)s.status);
}