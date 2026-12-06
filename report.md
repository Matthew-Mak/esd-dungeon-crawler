<!--
HOW TO FINISH (delete this whole comment block before exporting to PDF)
Search for "TODO" - each item below maps to one or more TODO(user) marks in the text.

Blocking (the report is incomplete without them; all need Wokwi + the station):
 1. stats after >= 60 s of play: build, start Wokwi + station, play 60-90 s
    (move, fight, change floor), type `stats` in the station console.
    Paste the output into Appendix A; fill section 4 (resp/cpu%), section 5
    (stack used/size) and rows R5 + "frame rate" in section 2.
 2. R1 latency: screen-record Wokwi (OBS or Win+Alt+R, note the fps), press
    the stick 10 times, count frames from the key press (station key highlight
    or the joystick widget moving) to the hero moving. Worst case x (1000/fps) ms.
 3. hang display: in the station console type `hang display`, save the serial
    log (health line naming display, the "no IWDG reset" line, the new banner)
    to evidence/hang-display.txt; note whether LD4 stopped blinking.
 4. Screenshots: save the two station screenshots you already have as
    evidence/station-before.png (idle 0.0 %) and evidence/station-after.png
    (idle 88.6 %). The summary uses station-after.png.
 5. $SYS series: with the station connected 60 s, copy a few $SYS lines (or the
    idle chart) to evidence/sys-after.txt; fill the idle per mille in section 4.

Non-blocking:
 6. Section 3: rewrite the priority argument in your own words.
 7. Section 6: confirm the floor-3 balance tuning story (enemy hp 4 -> 3).
    It is not in git history (hp was already 3 in the first commit, e245af2).
 8. Section 6: stick directions in Wokwi (right = +x, up = up on screen?).
 9. Section 10: "What we changed" - list only what you edited yourselves.
10. Fill the date and the tag commit hash on the title line.
-->

# Turn-based Dungeon Crawler: final report

SOC3050 ARM Edition, final project, Track A (Game). INHA University in Tashkent.

Team Axiom: Makovetskiy Matvey (U2310152), Kasimov Takhir (U2310135), Ismailov Damir (U2310104), Biynazova Malika (U2310058).

Repository: <https://github.com/Matthew-Mak/esd-dungeon-crawler>, tag `final` (TODO(user): commit hash and date after tagging).

In this report, **measured** means read from a run (host test, build output, or the station in Wokwi). **Estimate** means computed and not yet measured.

---

## 1. Summary

The game is a turn-based dungeon crawler for the STM32 Nucleo-C031C6 app board, simulated in Wokwi. The hero walks a 16 x 7 tile map on the 128 x 64 SSD1306 OLED and fights enemies by walking into them. Potions heal, and stairs lead down through three hand-made floors. Damage is rolled from a seeded xorshift32 generator, so the same seed and inputs replay the same game. The game is one pure-C file (`src/game/app.c`) plugged into the course's six-task template. We changed one thing in the platform: the display task now redraws only when the picture has changed.

![Station with the game running after the redraw fix](evidence/station-after.png)

*TODO(user): save the station screenshot as `evidence/station-after.png`.*

Headline numbers:

| What | Value | Kind |
|---|---|---|
| Host tests | 43 checks, 0 failed (gcc `-Wall -Wextra`, 0 warnings) | measured |
| Fuzz, 1 h of random input (180,000 steps) | 0 rule violations | measured, host |
| Bot clears floors 1 / 2 / 3 | 100 / 96 / 100 of 100 games (limit 90) | measured, host |
| Firmware build | 0 warnings; flash 20,200 B (61.7 %); RAM 10,736 B (87.4 %) | measured |
| I2C bytes per frame | 1,088 B full frame; 0 B when nothing changed | measured, host |
| CPU idle in Wokwi, before / after the redraw fix | 0.0 % / 88.6 % | measured, station |
| Input-to-pixel latency | TODO(user), estimate 105-115 ms | estimate |

---

## 2. Requirements and results

| # | Requirement | Limit | Measured | Method | Pass |
|---|---|---|---|---|---|
| R1 | Button or stick press to visible change, worst case | <= 120 ms | TODO(user): from the screen recording. Estimate: 105 ms stick, 115 ms button (section 4) | Wokwi screen recording at a known fps | TODO |
| R2 | Host fuzz, 1 h of random input (180,000 steps): grid escapes and invariant failures | 0 | 0 in 180,000 steps (6 deaths, 4 wins, 10 restarts) | host test [6] | yes |
| R3 | Same seed and same inputs give an identical `$DUNG` line | identical | `DUNG,307060,10,1,6,3,8,0,0` in both runs | host test [7] | yes |
| R4 | Stairs reachable on every floor, and a bot clears each floor | 3 of 3 | Reachable on 3 of 3 (17, 21, 16 steps). Bot cleared floor 1 in 100, floor 2 in 96, floor 3 in 100 of 100 games (limit 90 each) | host tests [4], [5] | yes |
| R5 | `stats` after play: `over` column; stack use | 0; every stack <= 75 % | TODO(user): from `stats` after >= 60 s of play | `stats` in the station console | TODO |
| A1 | I2C bytes per frame | (report) | 1,088 B per full frame (24.5 ms at 400 kHz, estimate). 0 B for 100 passes on an unchanged screen | host tests [8], [8b], through the real `oled.c` | n/a |
| A2 | Frame rate | (report) | The display task wakes at 20 Hz (50 ms) and flushes only on change. `runs/s` and `resp max`: TODO(user) from `stats` | `stats` | n/a |

The proposal's R5 said 30 s of play. The handbook asks for `stats` after at least 60 s of use, so we measure after 60 s.

---

## 3. Architecture

![Task architecture](evidence/architecture.png)

*Source: `evidence/architecture.svg`. Solid arrows: data. Dashed arrows: requests and heartbeats. Each arrow is labelled with the lock or method that protects it.*

**Tasks** (from the table at the top of `src/game/Main.c`; the template's values, unchanged):

| Task | Period | Prio | Work | Beats health? |
|---|---|---|---|---|
| `input` | 10 ms | 5 | `pad_read()`, the station's keys (`kbd_apply`), sound mailbox, `beep_poll()` | yes |
| `app` | 20 ms | 4 | `app_step(20, &pad)` (our game) | yes |
| `telem` | 100 ms | 3 | `$DUNG` every run, `$SYS` every 10th run | yes |
| `display` | 50 ms | 2 | `app_take_dirty()`; if dirty, `oled_clear()` + `app_draw()`; `oled_flush()` (sends dirty pages only); OLED mirror `$FB` frames | yes |
| `health` | 250 ms | 1 | `health_check()`, IWDG refresh, LD4 toggle | no (it is the monitor) |
| `shell` | on input | 1 | blocks in `uart_getc()`; `$KEY`, `$MIRROR`, commands | no |

**Shared data:**

| Shared thing | Writer(s) | Reader(s) | Protection |
|---|---|---|---|
| controls `pad_t shared_pad` | input | app | critical section (`__disable_irq`), sticky edges: edges are OR-ed until app takes them |
| sound request `snd_hz/ms/req` | app (`app_sound`) | input | one-slot mailbox, flag written last; input is TIM3's only owner |
| game state `s` (`app_state_t`, 152 B) | app (`app_step`) | display (`app_draw`), telem (`app_telemetry`) | `app_lock` mutex |
| redraw signature `drawn_sig`, `have_sig` (ours) | display (`app_take_dirty`), app (`app_init` on restart clears `have_sig`) | display | `app_lock`: `app_step` and `app_take_dirty` both run inside it (`Main.c` lines 220-222 and 243-248) |
| `rng`, `held` (ours) | app | app | single task, no lock needed |
| I2C1 | display, shell (`scan`) | n/a | `bus_lock` mutex |
| UART TX | every task | n/a | `print_lock`, whole lines (`say()`, `send_raw()`) |
| station keys `kbd` | shell, input | input | `kbd_lock` mutex |
| OLED mirror state | shell (`$MIRROR`), display (`$FB`) | display | `mirror_lock` mutex |
| heartbeats | each task, one counter each | health | single writer, no lock |
| `prof[]` timing | each task | shell | single writer plus a clear request |

The game code itself takes no locks and calls no `os_*()` function. `app.h` states that all four app functions are called only under `app_lock`. We checked that this also holds for the new `app_take_dirty()`.

**Priority argument.** TODO(user): rewrite this paragraph in your own words. Priorities encode what may wait. Input (5) and app (4) are highest so that a button press is never missed and a turn is processed within one app period. Display (2) sits below telem (3) although its period is shorter, because a frame that is a few milliseconds late harms nothing on a turn-based screen, while a telemetry timestamp is better on time. Health (1) is lowest on purpose: if any task above it runs away, health starves too, the refreshes stop, and the watchdog resets the chip. The shell is also at 1 because it only serves a person typing.

**What we learned about the display task.** Being low priority is not enough. The display task must also not use all the time that is left, because the shell and health live below it. On our first Wokwi run with the station, the display task never slept (section 4), and the two priority-1 tasks never ran. Our change makes the display task's work proportional to how often the picture changes. A turn-based game changes only when someone moves.

**The one change in `Main.c`** (commit `4bc1ea2`):

```c
os_mutex_lock(&app_lock);
if (app_take_dirty()) {          /* redraw only when the picture changed */
    oled_clear();
    app_draw();
}
os_mutex_unlock(&app_lock);
```

`app_take_dirty()` computes an FNV-1a hash of everything `app_draw()` shows: hero position, hp, potions, floor, status, kills, every enemy's position and hp, and all 112 tiles. It returns 1 when the hash differs from the last drawn picture, on the first call, and after a restart. `oled_flush()` is still called every pass, but `oled.c` sends only dirty pages, so an unchanged screen sends nothing.

---

## 4. Timing budget

| Item | Estimate (design) | Measured | Notes |
|---|---|---|---|
| OLED full-frame flush | 1,088 B x 22.5 us = 24.5 ms per frame; at 20 Hz, 49 % of the CPU (polled I2C) | Before the fix: 5,934 B/s on the bus at 0.0 % idle. After the fix: 0 B/s on a still screen, bursts up to about 3.1 kB/s when something moves | bytes measured on the host; B/s measured in Wokwi (`$SYS`, station chart) |
| `$DUNG` frame | 27 B body + 5 B framing = 32 B at 10 Hz = 2.8 % of 115,200 baud | body length 27 B max (host test [9]) | wire share is an estimate |
| `$SYS` frame | about 40 B per second, under 0.4 % of the UART | not measured | estimate |
| `pad_read()` | 3 ADC conversions, about 21 us, 100 Hz, about 0.2 % CPU | TODO(user): `stats`, `input` resp avg/max | estimate |
| `app_step()` | integer only, under 1 % CPU | TODO(user): `stats`, `app` resp avg/max and cpu% | estimate |
| `app_take_dirty()` | about 150 hash steps per call, a few microseconds, 20 Hz | not measured separately (inside `display` resp) | estimate |
| Display task response | at most 24.5 ms when it redraws, far less when it does not | TODO(user): `stats`, `display` resp avg/max | |
| Context switches | a few us each | 284 /s before the fix; after: TODO(user) | `$SYS` |
| CPU idle | about 50 % with full redraws (template estimate) | **0.0 % before the fix, 88.6 % after** | station `$SYS` |
| Input-to-pixel latency (R1) | stick: 10 (input) + 20 (app) + 50 (display) + 24.5 (flush) = 105 ms. Button: + 10 ms for the 2-sample debounce in `pad.c` = 115 ms. Preemption can add a few ms | TODO(user): recording | estimate, limit 120 ms |

**Differences bigger than 2x, explained.**

1. **CPU idle: about 50 % estimated, 0.0 % measured before the fix.** If every frame cost 24.5 ms, redrawing at 20 Hz would use about half the CPU. In Wokwi the bus moved 5,934 B/s, which is 5.45 full frames per second instead of 20. Meanwhile idle was 0.0 % and the watchdog was fed 0 times. So each flush took far longer in Wokwi than our 400 kHz estimate: up to about 1000 / 5.45 = 183 ms, or 7.5x, if the display task had all the remaining CPU. This figure is an inference from two `$SYS` numbers, not a direct measurement. We did not measure the I2C clock in Wokwi or the display task's `resp` before the fix (section 9). Because the task could never finish within its period, it never slept, and health and the shell (priority 1) never ran. The station's `$MIRROR,1` request was never read, so the mirror stayed black, and `stats`/`reset` typed in the console got no answer. On silicon, the IWDG would have reset the chip within 1.0 s. In Wokwi there is no IWDG, and the software fallback runs inside the starved health task, so nothing reset the board. This is the "spin" row of the course's fault table (slide 17): software cannot rescue software that has stopped running.
2. **OLED traffic: 21,760 B/s (20 full frames) for the unchanged template, 0 B/s after the fix on a still screen.** This is the purpose of the change. Host test [8b] shows that 100 display passes on an unchanged screen put 0 bytes on the bus. In Wokwi the station's chart shows 0 B/s at rest and bursts when the hero or an enemy moves.
3. **After the fix:** idle 88.6 %, watchdog 4.0 feeds/s (927 feeds at the time of the screenshot, which is about 230 s of uptime), I2C errors 0. The OLED picture appears in the station, and shell commands answer.

Evidence: `evidence/station-before.png`, `evidence/station-after.png` (TODO(user): add both files).

---

## 5. Memory budget

Measured from `build.bat` (`arm-none-eabi-size`, `--print-memory-usage`) and `arm-none-eabi-nm --size-sort Main.elf`:

| Item | Bytes | Note |
|---|---|---|
| **Flash** | **20,200 of 32,768 (61.7 %)** | template's steer demo: 18,800 B, so the game adds about 1,400 B |
| `.text` / `.rodata` / `.data` | 16,880 / 2,924 / 208 | `FLOORS` strings 84 B in `.rodata` |
| **RAM** | **10,736 of 12,288 (87.4 %)** | steer demo: 10,608 B; **1,552 B free** (handbook minimum 1 KB) |
| `.bss` / heap + main stack | 8,988 / 1,540 | heap + main stack is `link.ld`'s reservation |
| game state `s` (`app_state_t`) | 152 | ours |
| `rng`, `drawn_sig`, `held`, `have_sig` | 4 + 4 + 1 + 1 | ours |
| OLED framebuffer `fb` | 1,032 | 8 x (1 + 128), template |
| six task stacks | 6,016 | template sizes, unchanged |

**Stacks** (sizes from `Main.c`; high-water marks only from `stats`):

| Task | Size (words / bytes) | Used (high-water) | Used % | <= 75 % ? |
|---|---|---|---|---|
| input | 160 / 640 | TODO(user) | | |
| app | 256 / 1,024 | TODO(user) | | |
| telem | 288 / 1,152 | TODO(user) | | |
| display | 224 / 896 | TODO(user) | | |
| health | 256 / 1,024 | TODO(user) | | |
| shell | 320 / 1,280 | TODO(user) | | |
| idle | 256 B (kernel) | n/a | | |

`app_draw()` uses `oled_printf()` (printf-family formatting) on the display stack, and `app_telemetry()` uses `snprintf()` on the telem stack. These two stacks are the ones to watch in `stats`.

---

## 6. Testing

### Host tests

`src/game/host/test_app.c` compiles the exact `app.c`, the template's `health.c` and the real `_lib/oled.c` with the PC's gcc (`-std=c11 -O2 -Wall -Wextra`: 0 warnings). Stubs count `app_sound()` calls and the bytes sent through `i2c_write_read()`. Run with `src/game/host/run.bat` (Git Bash: `./run.sh`). The full output is in Appendix B and `evidence/host-tests-43.txt`.

| Test | What it checks | Result (measured) |
|---|---|---|
| [1] movement | one push = one step; a wall bump costs no turn; a held stick moves once; stick down = screen down | 6/6 pass |
| [2] combat | bump attack kills or wounds (damage 1 or 2); the enemy hits back; death at 0 hp; the dead do not act; B restarts | 6/6 pass |
| [3] items | potion pickup capped at 3; drink +4 capped at 10 hp; no potion = no turn | 5/5 pass |
| [4] floors | stairs go down; last stairs win; stairs reachable by breadth-first search | 3/3 pass; 17, 21, 16 steps |
| [5] bot | 100 seeded games per floor, and 100 whole games | 100, 96, 100 of 100 (limit 90); whole game 77 of 100 (limit 30); slowest clears 41, 118, 60 steps |
| [6] fuzz | 180,000 random steps (1 h of play). Invariants: hero in the map and not in a wall; hp <= 10; potions <= 3; floor valid; live enemies in the map, not in walls, not on the hero or on each other | 0 violations (6 deaths, 4 wins, 10 restarts) |
| [7] determinism | same seed + same inputs, two runs | identical `DUNG,307060,10,1,6,3,8,0,0` |
| [8] drawing | hero, wall, empty floor and HUD pixels; the death screen; bytes per frame | 1,088 B per frame; a still frame redrawn re-sends 1,088 B |
| [8b] redraw on change | `app_take_dirty()` on start, idle, move, wall bump, move back; 100 passes on an unchanged screen | 8/8 pass; 0 B on the bus for 100 passes |
| [9] telemetry | longest `$DUNG` body in 50,000 random steps fits the 80 B buffer | 27 B |
| [10] health | the template's watchdog logic: feed, missing bitmap, starve and force times | display hang at 1,000 ms; first starved check 1,250 ms; forced reset 2,500 ms = 1,500 ms after the last feed |

Result: **43 checks, 0 failed**, re-run on 2026-12-06 for this report.

We also built the tests with the undefined-behaviour sanitizer (`-fsanitize=undefined -fsanitize-undefined-trap-on-error`, MinGW gcc 16.2): 43 checks, 0 failed, no trap. The address sanitizer is not available in the MinGW toolchain on our machine, so we did not run it for this report.

One display detail: test [9] prints the *last* frame next to the *longest* length. The quoted string is 25 characters, while 27 B is the maximum seen.

**Balance tuning (stated openly).** TODO(user): confirm. On the first bot run, floor 3 was cleared in 81 of 100 games, below the limit of 90. We lowered floor-3 enemy hp from 4 to 3, the same as floor 2, and kept the limit. No limit was changed after seeing results. This change is not visible in git, because enemy hp was already 2/3 in the first commit that contains `app.c` (`e245af2`). The tests found no other bug in the game that needed a code change.

### Long run

The fuzz test [6] is the long run on the host: 180,000 steps of 20 ms (3,600 s of game time). In Wokwi, the station screenshot after the fix shows 927 watchdog feeds at 4/s, which means about 230 s of uptime with no reset. A `stats` output after at least 60 s of play is TODO(user) (Appendix A).

### Wokwi observation log

| Did | Expected | Saw |
|---|---|---|
| Built (`build.bat`), started Wokwi, read the boot banner | reset cause, `SSD1306 at 0x3C`, `buttons + ADC ready` | `=== SOC3050 lesson 19 - Final Project template, app "dungeon" ===`; `reset : none recorded - a simulator, most likely (CSR2 0x00000000)`; `pad : buttons + ADC ready`; `oled : SSD1306 at 0x3C`; `watchdog : IWDG 1000 ms, fed by health every 250 ms if all 4 tasks beat` |
| Connected the station (first version, full redraw every pass) | OLED mirror, `$SYS` around 50 % idle, shell answers | idle 0.0 %, 0 watchdog feeds, OLED 5,934 B/s, 284 switches/s, I2C errors 0; mirror black (0 `$FB`, 11 frames/s = 10 `$DUNG` + 1 `$SYS`); `reset` and `stats` got no answer |
| Same, with redraw-on-change | mirror works, shell answers, idle high | idle 88.6 %, 4.0 feeds/s, OLED 0 B/s at rest and bursts on moves, I2C errors 0, picture in the station, shell answers |
| Played: moved, fought, picked up potions, used the stairs | the game as on the host | game works on the OLED and in the station's dungeon panel. Screen recording: TODO(user) |
| Stick directions | right = +x, up = up the screen | TODO(user) |
| `stats` after >= 60 s of play | `over` 0, stacks <= 75 %, resp max < period | TODO(user) (Appendix A) |
| `hang display` | `health:` names display, LD4 stops, software reset about 1.5 s after the last feed, banner again | TODO(user) (`evidence/hang-display.txt`) |

---

## 7. Faults

| Fault | Defined behaviour | Evidence |
|---|---|---|
| **`hang display`** (the demo fault) | display's heartbeat stops; `health` prints `NOT feeding the watchdog - missing: display`; LD4 stops; no IWDG in Wokwi, so 1.5 s after the last feed `health` prints `no IWDG reset after 1500 ms` and calls `NVIC_SystemReset()`; the board reboots and the game restarts on floor 1 | host test [10] (timing of the logic: 1,250 ms first starved check, 2,500 ms forced reset). In Wokwi: TODO(user), serial log |
| Display task starves the low-priority tasks (found, not injected) | must not happen: the display task does work only when the picture changes | before/after `$SYS` numbers in section 4; host test [8b] |
| Hero dies | input ignored except B; end screen "YOU DIED"; B restarts with full hp on floor 1 | host test [2] |
| Random or extreme input | game state stays valid (all invariants of test [6]) | host test [6]: 0 violations in 180,000 steps |
| Held key or held stick | counts as one step; the stick must return to centre (\|x\|, \|y\| < 50) before the next step | host test [1] |
| OLED absent or I2C error (template) | banner says so; display skips the flush; errors counted in `$SYS`; the page stays dirty, so the next flush retries it | not tested by us; I2C errors were 0 in both Wokwi runs |

---

## 8. Facts checked

**Registers.** Our code (`app.c`, `app.h`) includes only `stdio.h`, `oled.h` and `app.h`. It includes no `stm32c031xx.h` and names no register or bit (checked with a search). Our one edit to `Main.c` uses no register either. The template code on the paths we rely on uses these names, which we grepped in the repository's CMSIS headers:

| Name | Used in | Found in |
|---|---|---|
| `GPIOA`, `GPIO_TypeDef::ODR` | `task_health` (LD4 toggle) | `tools/cmsis/Device/ST/STM32C0xx/Include/stm32c031xx.h` lines 607, 268 |
| `NVIC_SystemReset` | `task_health` (software fallback reset) | `tools/cmsis/Core/Include/core_cm0plus.h` lines 720, 1003 |
| `__disable_irq` / `__enable_irq` | `task_input`, `task_app` (sticky edges) | `tools/cmsis/Core/Include/cmsis_gcc.h` line 813 |

**Wokwi parts** (from `src/game/diagram.json`; every page opened, HTTP 200, on 2026-12-06):

| Part | Docs page |
|---|---|
| `board-st-nucleo-c031c6` | <https://docs.wokwi.com/parts/board-st-nucleo-c031c6> (lists IWDG as not implemented) |
| `board-ssd1306` | <https://docs.wokwi.com/parts/board-ssd1306> (0x3C confirmed by the boot banner) |
| `wokwi-analog-joystick` | <https://docs.wokwi.com/parts/wokwi-analog-joystick> |
| `wokwi-pushbutton` (x2) | <https://docs.wokwi.com/parts/wokwi-pushbutton> |
| `wokwi-buzzer` | <https://docs.wokwi.com/parts/wokwi-buzzer> |
| `wokwi-potentiometer` | <https://docs.wokwi.com/parts/wokwi-potentiometer> |

The station connects to the simulator over `rfc2217://localhost:4000` (`wokwi.toml`). It is a viewing and input aid, not part of the graded system.

---

## 9. What was not verified

- **No real board.** Everything on the target ran in Wokwi only.
- **The IWDG.** Wokwi does not implement it, so the hardware reset within 1.0 s was never observed. Only the template's software fallback (1.5 s) can be seen there.
- **The cause of the slow flush in Wokwi.** We did not measure the I2C clock in Wokwi or the display task's `resp` before the fix. The 183 ms per frame figure in section 4 is an inference from two `$SYS` numbers.
- **Whether the unchanged template (steer demo) starves the same way in Wokwi.** We did not run it. The course deck (slide 27) lists the template as not yet watched in Wokwi.
- **Latency (R1).** Only estimated so far. A screen recording measures it to within about one video frame (33 ms at 30 fps), and station key presses add serial delay that a real button would not have.
- **"Frame rate" for Track A.** This is the display task's wake rate (20 Hz). The screen is redrawn only on change, so the real redraw rate depends on play.
- **Stack high-water marks, CPU % and response times.** These come only from `stats` (TODO). Until then, the stack sizes are the template's static estimates.
- **OLED-absent and I2C-error behaviour.** Template code; not tested by us.
- **Address sanitizer.** Not run for this report (section 6).

---

## 10. AI use

- **Tool:** Claude (Anthropic), in chat, and Claude Code for writing this report.
- **For what:** drafted `app.c` (game logic, floors, drawing, telemetry, the redraw-on-change check), the state types in `app.h`, `host/test_app.c`, the station view `tools/station/views/l19_dungeon.py`, the README, the proposal and a draft of this report. It also diagnosed why the station showed no picture (section 4).
- **Checked by:** the host tests with the course's `_lib` (gcc `-Wall -Wextra`, the undefined-behaviour sanitizer), and by running the game in Wokwi with the station.
- **Files outside `app.c`/`app.h` that differ from the template** (from `git log`): `Main.c` (the display condition), `sys.h` (`KEYS_HELP` text for our controls), `tools/station/views/l19_final.py` (title and help text).
- **What we changed:** TODO(user): list only what you yourselves edited, tuned or rewrote.

---

## Appendix A. `stats` after a long run

TODO(user): paste the output of `stats` typed after at least 60 s of play, and state how long you played.

```
(paste here)
```

## Appendix B. Host test output

`src/game/host/run.sh`, 2026-12-06, MinGW-W64 gcc 16.2.0 (also in `evidence/host-tests-43.txt`):

```
host tests for app "dungeon" and the health monitor

[1] movement: one push = one step, walls cost nothing, a held stick is one step
  PASS  start on floor 1 at (1,1)
  PASS  walking into a wall: still (1,1), 0 turns used
  PASS  one push right: (2,1), 1 turn
  PASS  stick held for 10 steps (200 ms): moved once, x = 3
  PASS  up into the top wall: y = 1
  PASS  one push down (stick down = screen down): y = 2

[2] combat: bump to attack, enemies hit back, death and restart
  PASS  1-hp enemy killed by one bump: kills 1, player stayed at x=1, hp 10
  PASS  9-hp enemy after one hit: hp 7 (a hit does 1 or 2)
  PASS  it hit back: player hp 8 of 10
  PASS  hero at 1 hp waits next to an enemy: status 1, hp 0
  PASS  the dead do not move: turns still 1
  PASS  B restarts: hp 10, floor 1

[3] items: potions are picked up (max 3), drunk (+4, max 10 hp)
  PASS  stepped on the potion: 1 carried, tile now '.'
  PASS  bag full: potion stays on the floor
  PASS  drink at 5 hp: hp 9, 1 potion left, 1 turn
  PASS  drink at 9 hp: capped at 10, hp 10
  PASS  no potion, no turn used

[4] floors: stairs lead down, the last ones win, every stairs tile is reachable
  PASS  stairs on floor 1: now floor 2 with 3 enemies
  PASS  stairs on the last floor: status 2 (2 = won)
        floor 1: stairs 17 steps from the start
        floor 2: stairs 21 steps from the start
        floor 3: stairs 16 steps from the start
  PASS  stairs reachable from the start on 3 of 3 floors

[5] the bot: can a sensible player clear each floor?  (100 seeded games per floor)
  PASS  floor 1 cleared in 100 of 100 games (limit 90), slowest 41 steps = 820 ms
  PASS  floor 2 cleared in 96 of 100 games (limit 90), slowest 118 steps = 2360 ms
  PASS  floor 3 cleared in 100 of 100 games (limit 90), slowest 60 steps = 1200 ms
  PASS  whole game, floor 1 to the exit: bot won 77 of 100 games (limit 30)

[6] fuzz: one hour of random controls - does the state ever go wrong?
  PASS  180000 steps (3600 s of play): 0 rule violations (6 deaths, 4 wins, 10 restarts)

[7] determinism: same seed + same inputs = same game?
  PASS  run 1 "DUNG,307060,10,1,6,3,8,0,0"  run 2 "DUNG,307060,10,1,6,3,8,0,0"

[8] drawing: is everything where the state says, and what does a frame cost?
  PASS  hero tile lit 1, wall lit 1, empty floor lit 0, 152 HUD pixels lit
  PASS  death screen: box edge lit 1, dead hero not drawn (lit 0)
  PASS  first frame 1088 bytes on the bus = 24480 us at 400 kHz
        a still frame re-sends 1088 bytes = 24480 us (every page that had pixels is re-sent)

[8b] redraw only on change: an unchanged screen must cost no I2C traffic
  PASS  first call after init: draw
  PASS  nothing changed: no redraw
  PASS  two idle steps: still no redraw
  PASS  after a move: redraw
  PASS  and then quiet again
  PASS  moving back: redraw
  PASS  a bump into a wall changes nothing: no redraw
  PASS  100 display passes on an unchanged screen: 0 bytes on the bus

[9] telemetry: does the longest frame fit the 80-byte buffer?
  PASS  longest $DUNG body 27 bytes: "DUNG,287880,3,1,1,2,5,0,0"

[10] health: does the watchdog logic feed, starve and force at the right times?
  PASS  all beating: verdict 0, 4 feeds in 1 s
  PASS  missing bitmap 0x04 (expected 0x04: display)
  PASS  first starved check at 1250 ms (hang at 1000 ms)
  PASS  software reset forced at 2500 ms = 1500 ms after the last feed (limit 1500)
  PASS  one beat each in a window is enough to feed

43 checks, 0 failed
```

Firmware build (`src/game/build.bat`, 2026-12-06), complete compiler output (no warnings):

```
Building game  [target c031c6] ...
Memory region         Used Size  Region Size  %age Used
           FLASH:       20200 B        32 KB     61.65%
             RAM:       10736 B        12 KB     87.37%
Build OK: Main.elf, Main.hex and Main.bin created
```
