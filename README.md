# Turn-based Dungeon Crawler
SOC3050 ARM Edition, final project, Track A (Game).
Team Axiom: 
MAKOVTESKIY MATVEY, U2310152;
KASIMOV TAKHIR, U2310135;
ISMAILOV DAMIR, U2310104;
BIYNAZOVA MALIKA, U2310058;

A very small turn-based dungeon crawler for the STM32 Nucleo-C031C6 app board
(128x64 monochrome OLED, joystick, two buttons, knob, buzzer), simulated in Wokwi.
You fight your way down three floors, drink potions, and try not to die.

## Controls

| Input     | Action                                        |
| --------- | --------------------------------------------- |
| Joystick  | move one tile; moving into an enemy attacks   |
| Button A  | drink a potion                                |
| Button B  | wait a turn / restart after game over         |
| Buzzer    | hit, pickup, new floor and death sounds       |

## Scope

- **MVP:** one hand-made 16x8 floor, move and bump-attack, one chasing enemy type, HP display, game over and restart.
- **Target:** three hand-made floors with stairs, potions, buzzer sounds, `$APP` telemetry.
- **Stretch:** random floors, fog of war, a boss.

## Requirements

| # | Requirement | Limit | Measured | Pass |
| - | ----------- | ----- | -------- | ---- |
| 1 | Input-to-pixel latency, worst case | <= 120 ms | | |
| 2 | Host fuzz, 1 h random input (180,000 steps): escapes from the grid / assertion failures | 0 | | |
| 3 | Determinism: same seed and inputs give an identical `$APP` line | identical | | |
| 4 | Every floor has reachable stairs and a bot clears each one | 3 of 3 | | |
| 5 | `stats` after 30 s of play: `over` column; stack usage | 0; <= 75 % | | |

Also reported: I2C bytes per frame (template baseline 1088 B).

## Layout

```
Main.c shell.c health.c wdog.c prof.c   platform from the course template (unchanged)
app.c app.h                             the game (my code)
host/                                   host tests (test_app.c) and run.bat
diagram.json                            Wokwi circuit
docs/                                   proposal, design review, report (PDF)
evidence/                               stats output, serial logs, screenshots, recording
```

## Build and run

- Host tests: run `host/run.bat` (compiles the pure-C game core with the PC's gcc and runs the tests).
- On the board (Wokwi): run `simulate.bat` from the template folder, then play on the simulated board.
- Shell commands on the serial monitor: `stats` (task timing, stacks), `hang display` (fault demo).

## Fault demo

`hang display` stops the display task's heartbeat. `health` names the task and stops
feeding the watchdog, and the board resets. Wokwi does not implement the IWDG, so the
template's software fallback does the reset there.

## Milestones (tags)

- `v0.4-mvp`: MVP running, host tests passing
- `v1.0-final`: final demo and report

## AI use

<Fill in as you go: which tool, for what, and what you changed.>

## Credits

Platform files and host test harness come from the SOC3050 ARM course template.
