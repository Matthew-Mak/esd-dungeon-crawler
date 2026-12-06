/*
 * host/test_app.c - the host tests for DUNGEON (a turn-based dungeon crawler).
 *
 * It compiles the project's pure-C files - app.c, health.c, and _lib/oled.c's
 * drawing code - with the PC's gcc, drives them with scripted controls and a
 * fake clock, and checks numbers.  No board, no simulator, no RTOS: a test
 * run takes milliseconds, so it can play an hour of game time, every time.
 *
 * The pattern, for your own tests:
 *   1. a fake platform:  stubs for anything the app calls OUT to
 *                        (app_sound, i2c_write_read) that record calls;
 *   2. scripted inputs:  a pad_t you fill in per step - or a "bot" that
 *                        computes one from the state, as a player would;
 *   3. CHECK(cond, ...): prints PASS/FAIL with the measured numbers;
 *   4. exit status:      non-zero if anything failed, so a script can tell.
 *
 * Build and run:  run.bat  (Windows)   or   ./run.sh  (Git Bash, Linux, macOS)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app.h"
#include "health.h"
#include "oled.h"
#include "i2c.h"

/* ============================================================================
 *  1. The fake platform
 * ============================================================================ */
static uint32_t sounds, sound_hz_last;
void app_sound(uint32_t hz, uint32_t ms) { (void)ms; sounds++; sound_hz_last = hz; }

/* oled.c's only hardware call.  Count the bytes so a test can see what a
 * flush would have cost on the real bus. */
static uint32_t i2c_bytes;
int i2c_write_read(uint8_t addr, const uint8_t *w, size_t wn, uint8_t *r, size_t rn)
{
    (void)addr; (void)w; (void)r; (void)rn;
    i2c_bytes += (uint32_t)wn;
    return I2C_OK;
}

/* ============================================================================
 *  3. CHECK
 * ============================================================================ */
static int failures, checks;
/* `cond` is evaluated ONCE - it may call the code under test.  (The first
 * version evaluated it twice, and a check that called health_check() failed
 * on the second call: a test harness has bugs too.) */
#define CHECK(cond, ...) do {                                         \
        int ok_ = (cond);                                             \
        checks++;                                                     \
        printf("  %s  ", ok_ ? "PASS" : "FAIL");                      \
        printf(__VA_ARGS__);                                          \
        printf("\n");                                                 \
        if (!ok_) { failures++; }                                     \
    } while (0)

/* ============================================================================
 *  2. Scripted inputs
 * ============================================================================ */
static pad_t pad_idle(void)
{
    pad_t p;
    memset(&p, 0, sizeof p);
    p.knob = 500;
    p.adc_ok = 1;
    return p;
}

static uint32_t rng = 12345u;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }

/* Random controls.  When the hero is dead, B comes often: a fuzz run should
 * spend its hour playing, not lying on the floor. */
static pad_t pad_random(void)
{
    pad_t p = pad_idle();
    p.x = (int16_t)((int32_t)(rnd() % 201u) - 100);
    p.y = (int16_t)((int32_t)(rnd() % 201u) - 100);
    p.knob = (int16_t)(rnd() % 1001u);
    if (rnd() % 50u == 0u) { p.pressed |= PAD_A; }
    if (rnd() % (app_state()->status == ST_PLAY ? 400u : 20u) == 0u) { p.pressed |= PAD_B; }
    return p;
}

/* The tests may poke the state to set up a scene; the game code never does. */
static app_state_t *W(void) { return (app_state_t *)app_state(); }

static void idle_step(void) { pad_t p = pad_idle(); app_step(APP_PERIOD_MS, &p); }

/* One joystick push (dx, dy in tiles, dy < 0 = up), then back to centre. */
static void push(int dx, int dy)
{
    pad_t p = pad_idle();
    p.x = (int16_t)(dx * 100);
    p.y = (int16_t)(-dy * 100);
    app_step(APP_PERIOD_MS, &p);
    idle_step();
}

static void press(uint8_t button)
{
    pad_t p = pad_idle();
    p.pressed = button;
    app_step(APP_PERIOD_MS, &p);
}

static void no_enemies(void)
{
    for (uint8_t i = 0; i < MAX_ENEMIES; i++) { W()->enemy[i].hp = 0; }
}

/* ---- breadth-first search over the current floor ----------------------- */
/* First step (dx, dy) of a shortest path to the nearest tile showing `goal`;
 * enemies do not block (walking into one is an attack).  Returns the path
 * length, or -1 if there is none. */
static int bfs(const app_state_t *s, char goal, int *dx, int *dy)
{
    int dist[MAP_H][MAP_W], fx[MAP_H][MAP_W], fy[MAP_H][MAP_W];
    int qx[MAP_H * MAP_W], qy[MAP_H * MAP_W], head = 0, tail = 0;
    for (int y = 0; y < (int)MAP_H; y++) { for (int x = 0; x < (int)MAP_W; x++) { dist[y][x] = -1; } }
    dist[s->py][s->px] = 0;
    qx[tail] = s->px;  qy[tail] = s->py;  tail++;
    const int DX[4] = { 1, -1, 0, 0 }, DY[4] = { 0, 0, 1, -1 };
    while (head < tail) {
        int x = qx[head], y = qy[head];  head++;
        if (dist[y][x] > 0 && s->tiles[y][x] == goal) {
            *dx = fx[y][x];  *dy = fy[y][x];
            return dist[y][x];
        }
        for (int k = 0; k < 4; k++) {
            int nx = x + DX[k], ny = y + DY[k];
            if (nx < 0 || ny < 0 || nx >= (int)MAP_W || ny >= (int)MAP_H) { continue; }
            if (s->tiles[ny][nx] == '#' || dist[ny][nx] >= 0) { continue; }
            dist[ny][nx] = dist[y][x] + 1;
            fx[ny][nx] = dist[y][x] == 0 ? DX[k] : fx[y][x];
            fy[ny][nx] = dist[y][x] == 0 ? DY[k] : fy[y][x];
            qx[tail] = nx;  qy[tail] = ny;  tail++;
        }
    }
    return -1;
}

/* A sensible player: fight what is next to it, drink when low, fetch a potion
 * when hurt, otherwise walk to the stairs.  One push, then let go. */
static pad_t bot(const app_state_t *s, int just_pushed)
{
    pad_t p = pad_idle();
    if (just_pushed) { return p; }                       /* release the stick  */
    static const int DX[4] = { 1, -1, 0, 0 }, DY[4] = { 0, 0, 1, -1 };
    for (int k = 0; k < 4; k++) {                        /* an enemy beside us */
        for (uint8_t i = 0; i < s->n_enemies; i++) {
            if (s->enemy[i].hp && s->enemy[i].x == s->px + DX[k] && s->enemy[i].y == s->py + DY[k]) {
                p.x = (int16_t)(DX[k] * 100);  p.y = (int16_t)(-DY[k] * 100);
                return p;
            }
        }
    }
    if (s->hp <= 4u && s->potions > 0u) { p.pressed = PAD_A; return p; }
    int dx = 0, dy = 0, found = -1;
    if (s->hp <= 7u && s->potions < POTION_MAX) { found = bfs(s, 'p', &dx, &dy); }
    if (found <= 0) { found = bfs(s, '>', &dx, &dy); }
    if (found <= 0) { return p; }
    p.x = (int16_t)(dx * 100);  p.y = (int16_t)(-dy * 100);
    return p;
}

/* ============================================================================
 *  The tests
 * ============================================================================ */
static void test_movement(void)
{
    printf("\n[1] movement: one push = one step, walls cost nothing, a held stick is one step\n");
    app_init(1);
    const app_state_t *s = app_state();
    CHECK(s->px == 1 && s->py == 1 && s->floor == 0, "start on floor 1 at (%u,%u)", s->px, s->py);

    push(-1, 0);                                          /* wall on the left   */
    CHECK(s->px == 1 && s->turns == 0u, "walking into a wall: still (%u,%u), %lu turns used",
          s->px, s->py, (unsigned long)s->turns);
    push(1, 0);
    CHECK(s->px == 2 && s->py == 1 && s->turns == 1u, "one push right: (%u,%u), %lu turn",
          s->px, s->py, (unsigned long)s->turns);

    pad_t held = pad_idle();                              /* stick held 10 steps */
    held.x = 100;
    for (int i = 0; i < 10; i++) { app_step(APP_PERIOD_MS, &held); }
    CHECK(s->px == 3, "stick held for 10 steps (200 ms): moved once, x = %u", s->px);
    idle_step();

    push(0, -1);                                          /* up: row 0 is wall  */
    CHECK(s->py == 1, "up into the top wall: y = %u", s->py);
    push(0, 1);
    CHECK(s->py == 2, "one push down (stick down = screen down): y = %u", s->py);
}

static void test_combat(void)
{
    printf("\n[2] combat: bump to attack, enemies hit back, death and restart\n");
    app_init(5);
    app_state_t *w = W();
    no_enemies();
    w->enemy[0].x = (uint8_t)(w->px + 1);  w->enemy[0].y = w->py;  w->enemy[0].hp = 1;
    push(1, 0);
    CHECK(w->enemy[0].hp == 0 && w->kills == 1u && w->px == 1 && w->hp == HP_MAX,
          "1-hp enemy killed by one bump: kills %lu, player stayed at x=%u, hp %u",
          (unsigned long)w->kills, w->px, w->hp);

    app_init(5);
    no_enemies();
    w->enemy[0].x = (uint8_t)(w->px + 1);  w->enemy[0].y = w->py;  w->enemy[0].hp = 9;
    push(1, 0);
    CHECK(w->enemy[0].hp == 7 || w->enemy[0].hp == 8,
          "9-hp enemy after one hit: hp %u (a hit does 1 or 2)", w->enemy[0].hp);
    CHECK(w->hp == HP_MAX - 1u || w->hp == HP_MAX - 2u,
          "it hit back: player hp %u of %u", w->hp, (unsigned)HP_MAX);

    app_init(5);
    no_enemies();
    w->hp = 1;
    w->enemy[0].x = (uint8_t)(w->px + 1);  w->enemy[0].y = w->py;  w->enemy[0].hp = 9;
    press(PAD_B);                                         /* wait: it attacks   */
    CHECK(w->status == ST_DEAD && w->hp == 0, "hero at 1 hp waits next to an enemy: status %u, hp %u",
          w->status, w->hp);
    uint32_t t = w->turns;
    push(1, 0);
    CHECK(w->turns == t && w->status == ST_DEAD, "the dead do not move: turns still %lu", (unsigned long)w->turns);
    press(PAD_B);
    CHECK(w->status == ST_PLAY && w->hp == HP_MAX && w->floor == 0, "B restarts: hp %u, floor %u",
          w->hp, w->floor + 1u);
}

static void test_items(void)
{
    printf("\n[3] items: potions are picked up (max %u), drunk (+4, max %u hp)\n",
           (unsigned)POTION_MAX, (unsigned)HP_MAX);
    app_init(2);
    app_state_t *w = W();
    no_enemies();
    w->px = 5;  w->py = 3;                                /* floor 1's potion is at (6,3) */
    push(1, 0);
    CHECK(w->potions == 1u && w->tiles[3][6] == '.', "stepped on the potion: %u carried, tile now '%c'",
          w->potions, w->tiles[3][6]);

    app_init(2);
    no_enemies();
    w->potions = POTION_MAX;
    w->px = 5;  w->py = 3;
    push(1, 0);
    CHECK(w->potions == POTION_MAX && w->tiles[3][6] == 'p', "bag full: potion stays on the floor");

    app_init(2);
    no_enemies();
    w->hp = 5;  w->potions = 2;
    press(PAD_A);
    CHECK(w->hp == 9 && w->potions == 1u && w->turns == 1u, "drink at 5 hp: hp %u, %u potion left, 1 turn", w->hp, w->potions);
    press(PAD_A);
    CHECK(w->hp == HP_MAX && w->potions == 0u, "drink at 9 hp: capped at %u, hp %u", (unsigned)HP_MAX, w->hp);
    uint32_t t = w->turns;
    press(PAD_A);
    CHECK(w->turns == t, "no potion, no turn used");
}

static void test_floors(void)
{
    printf("\n[4] floors: stairs lead down, the last ones win, every stairs tile is reachable\n");
    app_init(3);
    app_state_t *w = W();
    no_enemies();
    w->px = 13;  w->py = 1;                               /* stairs at (14,1)   */
    push(1, 0);
    CHECK(w->floor == 1 && w->status == ST_PLAY && w->n_enemies == 3u,
          "stairs on floor 1: now floor %u with %u enemies", w->floor + 1u, w->n_enemies);

    app_goto_floor(2);
    no_enemies();
    w->px = 12;  w->py = 5;                               /* stairs at (13,5)   */
    push(1, 0);
    CHECK(w->status == ST_WON, "stairs on the last floor: status %u (2 = won)", w->status);

    int reach = 0;
    for (uint8_t f = 0; f < N_FLOORS; f++) {
        app_init(1);
        app_goto_floor(f);
        int dx, dy;
        int n = bfs(app_state(), '>', &dx, &dy);
        printf("        floor %u: stairs %d steps from the start\n", f + 1u, n);
        if (n > 0) { reach++; }
    }
    CHECK(reach == (int)N_FLOORS, "stairs reachable from the start on %d of %u floors", reach, (unsigned)N_FLOORS);
}

/* Play from the current state until the floor changes, the hero dies, or the
 * step budget runs out.  Returns 1 if the floor was cleared (or the game won). */
static int bot_clears(uint8_t from_floor, uint32_t max_steps, uint32_t *steps_used)
{
    int just_pushed = 0;
    const app_state_t *s = app_state();
    uint32_t i;
    for (i = 0; i < max_steps; i++) {
        pad_t p = bot(s, just_pushed);
        just_pushed = (p.x != 0 || p.y != 0);
        app_step(APP_PERIOD_MS, &p);
        if (s->status == ST_DEAD) { break; }
        if (s->status == ST_WON || s->floor != from_floor) { *steps_used = i; return 1; }
    }
    *steps_used = i;
    return 0;
}

static void test_bot(void)
{
    printf("\n[5] the bot: can a sensible player clear each floor?  (100 seeded games per floor)\n");
    const int N = 100;
    int clears[N_FLOORS] = { 0 };
    uint32_t worst[N_FLOORS] = { 0 };
    for (uint8_t f = 0; f < N_FLOORS; f++) {
        for (int seed = 1; seed <= N; seed++) {
            app_init((uint32_t)seed * 2654435761u);
            app_goto_floor(f);                            /* full hp, no potions */
            uint32_t used = 0;
            if (bot_clears(f, 4000u, &used)) {
                clears[f]++;
                if (used > worst[f]) { worst[f] = used; }
            }
        }
        CHECK(clears[f] >= 90, "floor %u cleared in %d of %d games (limit 90), slowest %lu steps = %lu ms",
              f + 1u, clears[f], N, (unsigned long)worst[f], (unsigned long)(worst[f] * APP_PERIOD_MS));
    }

    int wins = 0;
    for (int seed = 1; seed <= N; seed++) {
        app_init((uint32_t)seed * 40503u);
        int just_pushed = 0;
        const app_state_t *s = app_state();
        for (uint32_t i = 0; i < 20000u && s->status == ST_PLAY; i++) {
            pad_t p = bot(s, just_pushed);
            just_pushed = (p.x != 0 || p.y != 0);
            app_step(APP_PERIOD_MS, &p);
        }
        if (s->status == ST_WON) { wins++; }
    }
    CHECK(wins >= 30, "whole game, floor 1 to the exit: bot won %d of %d games (limit 30)", wins, N);
}

/* Everything that must always be true of the state. */
static int violations(const app_state_t *s)
{
    int bad = 0;
    if (s->px >= MAP_W || s->py >= MAP_H || s->tiles[s->py][s->px] == '#') { bad++; }
    if (s->hp > HP_MAX || s->potions > POTION_MAX || s->floor >= N_FLOORS || s->status > ST_WON) { bad++; }
    if (s->n_enemies > MAX_ENEMIES) { return bad + 1; }
    for (uint8_t i = 0; i < s->n_enemies; i++) {
        const enemy_t *e = &s->enemy[i];
        if (e->hp == 0u) { continue; }
        if (e->x >= MAP_W || e->y >= MAP_H || s->tiles[e->y][e->x] == '#') { bad++; continue; }
        if (e->x == s->px && e->y == s->py) { bad++; }
        for (uint8_t j = (uint8_t)(i + 1u); j < s->n_enemies; j++) {
            if (s->enemy[j].hp && s->enemy[j].x == e->x && s->enemy[j].y == e->y) { bad++; }
        }
    }
    return bad;
}

static void test_fuzz(void)
{
    printf("\n[6] fuzz: one hour of random controls - does the state ever go wrong?\n");
    app_init(7);
    rng = 12345u;
    const uint32_t n = 3600u * 1000u / APP_PERIOD_MS;     /* 180 000 steps */
    uint32_t bad = 0, deaths = 0, wins = 0, restarts = 0;
    uint8_t last = ST_PLAY;
    for (uint32_t i = 0; i < n; i++) {
        pad_t p = pad_random();
        app_step(APP_PERIOD_MS, &p);
        const app_state_t *s = app_state();
        bad += (uint32_t)violations(s);
        if (s->status == ST_DEAD && last != ST_DEAD) { deaths++; }
        if (s->status == ST_WON && last != ST_WON) { wins++; }
        if (s->status == ST_PLAY && last != ST_PLAY) { restarts++; }
        last = s->status;
    }
    CHECK(bad == 0u, "%lu steps (%lu s of play): %lu rule violations (%lu deaths, %lu wins, %lu restarts)",
          (unsigned long)n, (unsigned long)(n * APP_PERIOD_MS / 1000u), (unsigned long)bad,
          (unsigned long)deaths, (unsigned long)wins, (unsigned long)restarts);
}

static void test_determinism(void)
{
    printf("\n[7] determinism: same seed + same inputs = same game?\n");
    char a[80], b[80];
    for (int run = 0; run < 2; run++) {
        app_init(99);
        rng = 2024u;
        for (int i = 0; i < 20000; i++) { pad_t p = pad_random(); app_step(APP_PERIOD_MS, &p); }
        app_telemetry(run ? b : a, sizeof a);
    }
    CHECK(strcmp(a, b) == 0, "run 1 \"%s\"  run 2 \"%s\"", a, b);
}

static void test_draw(void)
{
    printf("\n[8] drawing: is everything where the state says, and what does a frame cost?\n");
    app_init(3);
    const app_state_t *s = app_state();
    oled_clear();
    app_draw();
    int hero = oled_get(s->px * 8 + 4, 8 + s->py * 8 + 4);
    int wall = oled_get(4, 8 + 4);
    int floor_px = oled_get(2 * 8 + 4, 8 + 2 * 8 + 4);     /* (2,2) is empty floor */
    int hud = 0;
    for (int y = 0; y < 8; y++) { for (int x = 0; x < OLED_W; x++) { hud += oled_get(x, y); } }
    CHECK(hero == 1 && wall == 1 && floor_px == 0 && hud > 0,
          "hero tile lit %d, wall lit %d, empty floor lit %d, %d HUD pixels lit", hero, wall, floor_px, hud);

    W()->status = ST_DEAD;
    oled_clear();
    app_draw();
    int box = oled_get(16, 22);
    int ghost = oled_get(s->px * 8 + 4, 8 + s->py * 8 + 4);
    CHECK(box == 1 && ghost == 0, "death screen: box edge lit %d, dead hero not drawn (lit %d)", box, ghost);
    W()->status = ST_PLAY;

    i2c_bytes = 0;
    oled_flush();                                         /* first: everything new */
    uint32_t first = i2c_bytes;
    i2c_bytes = 0;
    oled_clear(); app_draw(); oled_flush();               /* nothing moved        */
    uint32_t still = i2c_bytes;
    /* 400 kHz I2C, 9 clocks per byte: 22.5 us per byte on the wire. */
    CHECK(first <= 8u * 129u + 64u, "first frame %lu bytes on the bus = %lu us at 400 kHz",
          (unsigned long)first, (unsigned long)(first * 45u / 2u));
    printf("        a still frame re-sends %lu bytes = %lu us (every page that had pixels is re-sent)\n",
           (unsigned long)still, (unsigned long)(still * 45u / 2u));
}

static void test_dirty(void)
{
    printf("\n[8b] redraw only on change: an unchanged screen must cost no I2C traffic\n");
    app_init(3);
    CHECK(app_take_dirty() == 1, "first call after init: draw");
    CHECK(app_take_dirty() == 0, "nothing changed: no redraw");
    idle_step(); idle_step();
    CHECK(app_take_dirty() == 0, "two idle steps: still no redraw");
    push(1, 0);
    CHECK(app_take_dirty() == 1, "after a move: redraw");
    CHECK(app_take_dirty() == 0, "and then quiet again");
    push(-1, 0);                                          /* back to (1,1)       */
    CHECK(app_take_dirty() == 1, "moving back: redraw");
    push(-1, 0);                                          /* (0,1) is wall: nothing changes */
    CHECK(app_take_dirty() == 0, "a bump into a wall changes nothing: no redraw");

    /* what the display task does: redraw only when asked, then flush */
    app_init(3);
    oled_clear(); app_draw(); oled_flush();
    (void)app_take_dirty();
    i2c_bytes = 0;
    for (int i = 0; i < 100; i++) {
        idle_step();
        if (app_take_dirty()) { oled_clear(); app_draw(); }
        oled_flush();
    }
    CHECK(i2c_bytes == 0u, "100 display passes on an unchanged screen: %lu bytes on the bus",
          (unsigned long)i2c_bytes);
}

static void test_telemetry(void)
{
    printf("\n[9] telemetry: does the longest frame fit the 80-byte buffer?\n");
    char body[80];
    app_init(5);
    int longest = 0;
    rng = 99u;
    for (int i = 0; i < 50000; i++) {
        pad_t p = pad_random();
        app_step(APP_PERIOD_MS, &p);
        int n = app_telemetry(body, sizeof body);
        if (n > longest) { longest = n; }
    }
    CHECK(longest < (int)sizeof body, "longest $DUNG body %d bytes: \"%s\"", longest, body);
}

static void test_health(void)
{
    printf("\n[10] health: does the watchdog logic feed, starve and force at the right times?\n");
    health_t h;
    health_init(&h, 4, 1500, 0);
    uint32_t now = 0;
    int v = -1;
    /* 1 s, everyone beating every 10..100 ms; checked every 250 ms */
    for (now = 10; now <= 1000; now += 10) {
        health_beat(&h, 0);
        if (now % 20 == 0)  { health_beat(&h, 1); }
        if (now % 50 == 0)  { health_beat(&h, 2); }
        if (now % 100 == 0) { health_beat(&h, 3); }
        if (now % 250 == 0) { v = health_check(&h, now); }
    }
    CHECK(v == HEALTH_FEED && h.feeds == 4u, "all beating: verdict %d, %lu feeds in 1 s",
          v, (unsigned long)h.feeds);

    /* the display task (index 2) hangs at t = 1000 */
    uint32_t first_starve = 0, force_at = 0;
    for (; now <= 4000 && !force_at; now += 10) {
        health_beat(&h, 0);
        if (now % 20 == 0)  { health_beat(&h, 1); }
        if (now % 100 == 0) { health_beat(&h, 3); }
        if (now % 250 == 0) {
            v = health_check(&h, now);
            if (v == HEALTH_STARVE && !first_starve) { first_starve = now; }
            if (v == HEALTH_FORCE) { force_at = now; }
        }
    }
    CHECK(h.missing == (1u << 2), "missing bitmap 0x%02lX (expected 0x04: display)",
          (unsigned long)h.missing);
    CHECK(first_starve == 1250u, "first starved check at %lu ms (hang at 1000 ms)",
          (unsigned long)first_starve);
    CHECK(force_at == 2500u, "software reset forced at %lu ms = %lu ms after the last feed (limit 1500)",
          (unsigned long)force_at, (unsigned long)(force_at - 1000u));

    /* one write lost to a race would look like this: a task that beat ONCE
     * in the window is still alive.  Counters cannot lose a beat. */
    health_init(&h, 2, 1500, 0);
    health_beat(&h, 0); health_beat(&h, 1);
    CHECK(health_check(&h, 250) == HEALTH_FEED, "one beat each in a window is enough to feed");
}

int main(void)
{
    printf("host tests for app \"%s\" and the health monitor\n", APP_NAME);
    test_movement();
    test_combat();
    test_items();
    test_floors();
    test_bot();
    test_fuzz();
    test_determinism();
    test_draw();
    test_dirty();
    test_telemetry();
    test_health();
    printf("\n%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}