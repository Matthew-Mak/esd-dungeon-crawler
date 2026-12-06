/*
 * app.h - THE PLUG-IN INTERFACE.  Your project lives behind these functions.
 *
 * The template (Main.c) owns the hardware, the tasks, the locks and the
 * watchdog.  Your application owns its own state and nothing else.  It is
 * called from exactly three places, always under the template's app_lock, so
 * none of these functions ever runs at the same time as another:
 *
 *   app_init()        once, before the scheduler starts
 *   app_step()        from the APP task, every APP_PERIOD_MS, with the latest
 *                     controls.  Game logic, physics, state machines: here.
 *   app_draw()        from the DISPLAY task, ~20 times a second.  Draw into
 *                     the OLED's RAM framebuffer with oled_*() and return;
 *                     the template sends it over I2C afterwards.  Do NOT
 *                     change game state here - drawing is a read-only view.
 *   app_telemetry()   from the TELEMETRY task, 10 times a second.  Write one
 *                     frame body ("APP,...") for host.py; return its length.
 *
 * RULES that keep the app portable to the host test harness (host/):
 *   - include no "stm32c031xx.h", touch no register, call no os_*() function;
 *   - no floats unless you have measured their cost (lesson 10);
 *   - every bit of state in static variables in app.c - no malloc;
 *   - time comes ONLY from dt_ms.  Never read a clock: then the same inputs
 *     give the same game, on the board and on the PC, and a test can replay it.
 *
 * Sound goes OUT through app_sound(), which the platform provides: Main.c
 * turns it into a buzzer tone; the host harness just counts the calls.
 */
#ifndef APP_H
#define APP_H

#include <stddef.h>
#include <stdint.h>
#include "pad.h"

#define APP_NAME       "dungeon"   /* printed in the banner and $APP frames  */
#define APP_PERIOD_MS  20u         /* app_step() rate: 50 Hz                 */

void app_init(uint32_t seed);
void app_step(uint32_t dt_ms, const pad_t *pad);
void app_draw(void);
int  app_telemetry(char *body, size_t n);

/* ---- provided BY THE PLATFORM, called by the app ------------------------ */
void app_sound(uint32_t hz, uint32_t ms);     /* a tone; returns at once     */

/* ---- the game's numbers, shared with app.c, the tests and the HUD ------- */
#define MAP_W        16u       /* 16 x 7 tiles of 8 x 8 px = 128 x 56 px     */
#define MAP_H        7u        /* the top 8 px row is the HUD                */
#define N_FLOORS     3u
#define MAX_ENEMIES  6u
#define HP_MAX       10u
#define POTION_MAX   3u

enum { ST_PLAY = 0, ST_DEAD = 1, ST_WON = 2 };

typedef struct { uint8_t x, y, hp; } enemy_t;       /* hp 0 = dead           */

/* ---- read-only views for tests and the shell ---------------------------- */
typedef struct {
    char     tiles[MAP_H][MAP_W];   /* '#' wall, '.' floor, '>' stairs, 'p' potion */
    enemy_t  enemy[MAX_ENEMIES];
    uint8_t  n_enemies;
    uint8_t  px, py;                /* player tile                           */
    uint8_t  hp, potions, floor;    /* floor 0..N_FLOORS-1                   */
    uint8_t  status;                /* ST_PLAY, ST_DEAD or ST_WON            */
    uint32_t kills, turns, time_ms;
} app_state_t;

const app_state_t *app_state(void);

/* 1 if what app_draw() would show differs from the last time this returned 1
 * (and the first time).  The display task redraws only then, so a screen that
 * has not changed costs no I2C traffic.  Call it under app_lock. */
int app_take_dirty(void);

/* Jump to a floor with the player's current hp.  The stairs use it; the host
 * tests use it to play each floor on its own. */
void app_goto_floor(uint8_t floor);

#endif