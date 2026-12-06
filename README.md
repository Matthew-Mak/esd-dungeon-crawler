# Turn-based Dungeon Crawler

SOC3050 ARM Edition, final project, Track A (Game).

Team Axiom:

- Makovetskiy Matvey, U2310152
- Kasimov Takhir, U2310135
- Ismailov Damir, U2310104
- Biynazova Malika, U2310058

A very small turn-based dungeon crawler for the STM32 Nucleo-C031C6 app board
(128x64 monochrome OLED, joystick, two buttons, knob, buzzer), simulated in Wokwi.
You fight your way down three floors, drink potions, and try not to die.

## Status

- Working: all three floors, combat, potions, sounds, `$DUNG` telemetry, the station view, host tests.
- Still to record: the Wokwi measurements in the requirements table below (latency, `stats`, fault demo).

## Controls

| Input     | Action                                                     |
| --------- | ---------------------------------------------------------- |
| Joystick  | move one tile; moving into an enemy attacks (push, let go, push again) |
| Button A  | drink a potion                                             |
| Button B  | wait a turn / restart after game over                      |
| Buzzer    | hit, pickup, new floor and death sounds                    |

In the station, click the OLED picture first: arrows = joystick, `a` = A, `b` = B.

## Scope

The screen is 16x7 tiles of 8x8 px under a one-line HUD (HP, floor, potions, kills).

- **MVP (done):** one hand-made floor, move and bump-attack, one chasing enemy type, HP display, game over and restart.
- **Target (done):** three hand-made floors with stairs, potions (carry up to 3, +4 hp each), buzzer sounds, damage rolled from a seeded PRNG, `$DUNG` telemetry.
- **Stretch (not started):** random floors, fog of war, a boss.

## Requirements

| # | Requirement | Limit | Measured | Pass |
| - | ----------- | ----- | -------- | ---- |
| 1 | Input-to-pixel latency, worst case | <= 120 ms | | |
| 2 | Host fuzz, 1 h random input (180,000 steps): escapes from the grid / assertion failures | 0 | | |
| 3 | Determinism: same seed and inputs give an identical `$DUNG` line | identical | | |
| 4 | Every floor has reachable stairs and a bot clears each one | 3 of 3 | | |
| 5 | `stats` after 30 s of play: `over` column; stack usage | 0; <= 75 % | | |

Also reported: I2C bytes per frame (template baseline 1088 B for a full frame).
The display task redraws only when the picture changed (`app_take_dirty()`), so an idle
screen puts no traffic on the bus. A move redraws the whole screen once.

## Layout

```
_build/ _lib/                 build scripts and libraries from the course repo
tools/station/                PC-side station (OLED mirror, charts); views/l19_dungeon.py is ours
pyproject.toml uv.lock        Python environment for the station (uv)
src/game/
  app.c app.h                 the game (our code)
  Main.c shell.c health.c ... platform from the course template; Main.c has one change:
                              the display task redraws only when app_take_dirty() says so
  host/                       host tests (test_app.c) and run.bat
  diagram.json wokwi.toml     Wokwi circuit and firmware path
docs/                         proposal, design review, report (PDF)
evidence/                     stats output, serial logs, screenshots, recording
```

## Build and run

Needs: gcc (host tests), the ARM toolchain in `tools/arm-toolchain` (from the course repo),
[uv](https://docs.astral.sh/uv/) (station), and Wokwi for VS Code (simulator).

Once, from the repository root:

```
uv sync
```

Then:

1. From the root, enter the game folder: `cd src/game`
2. Build the firmware: `./build.bat`
3. Start the simulator: in VS Code press F1 and run **Wokwi: Start Simulator**
   (it uses `wokwi.toml` and the firmware built in step 2).
4. Start the station: `uv run ../../tools/station/station.py`
   It connects to the simulator on `rfc2217://localhost:4000` and shows the OLED large,
   the dungeon panel and the health charts.

Other things you can run:

- Host tests (no board needed): `cd src/game/host`, then `./run.bat` (Git Bash: `./run.sh`).
- Browser instead of VS Code: `./simulate.bat` in `src/game` builds and opens Wokwi in the
  browser (no station).
- Shell commands in the station's console: `stats` (task timing, stacks), `health`,
  `hang display` (fault demo), `reset`, `quiet` / `loud`.

## Fault demo

`hang display` stops the display task's heartbeat. `health` names the task and stops
feeding the watchdog, and the board resets. Wokwi does not implement the IWDG, so the
template's software fallback does the reset there.

## Milestones (tags)

- `v0.4-mvp`: MVP running, host tests passing
- `v1.0-final`: final demo and report

## AI use

- **Tool:** Claude (Anthropic), chat.
- **For what:** drafted `app.c` (game logic, floors, drawing, telemetry, the redraw-only-on-change check), the state types in `app.h`, `host/test_app.c` (movement, combat, items, floors, bot, fuzz, determinism, drawing, telemetry tests) and the station view `views/l19_dungeon.py`, all from the course template; found why the station showed no picture (the display task starved the shell task); helped plan the schedule and draft the proposal and this README.
- **Checked by:** the host tests with the course's `_lib` (gcc `-Wall -Wextra`, also under the address and undefined-behaviour sanitizers), and by running the game in Wokwi with the station.
- **Not yet done:** the latency, `stats` and fault-demo measurements in the table above.
- **What we changed:** <fill in: what you edited, tuned or rewrote yourselves>

## Credits

Platform files, `_lib`, `_build`, the ARM toolchain, the host test harness and the station come from
the SOC3050 ARM course repository (gnoejh/soc3050code).