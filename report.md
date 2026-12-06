# Turn-based Dungeon Crawler: final report

SOC3050 ARM Edition, final project, Track A (Game). INHA University in Tashkent.

Team Axiom: Makovetskiy Matvey (U2310152), Kasimov Takhir (U2310135), Ismailov Damir (U2310104), Biynazova Malika (U2310058).

Repository: <https://github.com/Matthew-Mak/esd-dungeon-crawler>, tag `final` (2026-12-07).

In this report, **measured** means read from a run (host test, build output, or the station in Wokwi). **Estimate** means computed and not yet measured.

---

## 1. Summary

The game is a turn-based dungeon crawler for the STM32 Nucleo-C031C6 app board, simulated in Wokwi. The hero walks a 16 x 7 tile map on the 128 x 64 SSD1306 OLED and fights enemies by walking into them. Potions heal, and stairs lead down through three hand-made floors. Damage is rolled from a seeded xorshift32 generator, so the same seed and inputs replay the same game. The game is one pure-C file (`src/game/app.c`) plugged into the course's six-task template. We changed one thing in the platform: the display task now redraws only when the picture has changed.

![Station with the game running after the redraw fix](evidence/station-after.png)

Headline numbers:

| What | Value | Kind |
|---|---|---|
| Host tests | 43 checks, 0 failed (gcc `-Wall -Wextra`, 0 warnings) | measured |
| Fuzz, 1 h of random input (180,000 steps) | 0 rule violations | measured, host |
| Bot clears floors 1 / 2 / 3 | 100 / 96 / 100 of 100 games (limit 90) | measured, host |
| Firmware build | 0 warnings; flash 20,200 B (61.7 %); RAM 10,736 B (87.4 %) | measured |
| I2C bytes per frame | 1,088 B full frame; 0 B when nothing changed | measured, host |
| CPU idle in Wokwi, before / after the redraw fix | 0.0 % / 88.6 % (`$SYS`); 89.0 % over 301 s (`stats`) | measured, Wokwi |
| `stats` deadline overruns | mostly idle, 301 s: 1 in `app`, 0 elsewhere. **Active play, 30.7 s: 41 in `app` (2.7 % of runs), 23 in `display` (3.7 %)**, idle 66.6 %. Largest stack 74.1 % (display) | measured, Wokwi |
| Input-to-pixel latency (R1) | not measured; worst-case sum 105-115 ms with the design flush time, about 145-155 ms with the worst measured display response | estimate |

---

## 2. Requirements and results

| # | Requirement | Limit | Measured | Method | Pass |
|---|---|---|---|---|---|
| R1 | Button or stick press to visible change, worst case | <= 120 ms | **Not measured.** Worst-case sum: 105 ms (stick) and 115 ms (button) with the design flush time; about 145 ms and 155 ms with the worst display response measured by `stats` during play (section 4) | estimate from task periods and `stats` response times | not verified |
| R2 | Host fuzz, 1 h of random input (180,000 steps): grid escapes and invariant failures | 0 | 0 in 180,000 steps (6 deaths, 4 wins, 10 restarts) | host test [6] | yes |
| R3 | Same seed and same inputs give an identical `$DUNG` line | identical | `DUNG,307060,10,1,6,3,8,0,0` in both runs | host test [7] | yes |
| R4 | Stairs reachable on every floor, and a bot clears each floor | 3 of 3 | Reachable on 3 of 3 (17, 21, 16 steps). Bot cleared floor 1 in 100, floor 2 in 96, floor 3 in 100 of 100 games (limit 90 each) | host tests [4], [5] | yes |
| R5 | `stats` after play: `over` column; stack use | 0; every stack <= 75 % | Active play, 30.7 s (A.3): **`app` 41 overruns (max 51.9 ms), `display` 23 (max 62.0 ms)**, input and telem 0. Mostly idle, 301 s from boot (A.1): `app` 1, others 0. Stacks: largest 74.1 % (display), all <= 75 % | `stats` in the station console | stacks yes; `over` **no** |
| A1 | I2C bytes per frame | (report) | 1,088 B per full frame (24.5 ms at 400 kHz, estimate). 0 B for 100 passes on an unchanged screen | host tests [8], [8b], through the real `oled.c` | n/a |
| A2 | Frame rate | (report) | The display task wakes at 20 Hz (6,028 times in 301 s) and redraws only on change. During play: 739 flushes and 45,408 B in 30.7 s, about 1.4 full frames per second; response avg 7.6 ms, max 62.0 ms against its 50 ms period, 23 overruns | `stats` | n/a |

The proposal's R5 said 30 s of play, and the active-play window (A.3) is 30.7 s; the handbook asks for at least 60 s. In the 301 s run the game was mostly idle: only 2,064 OLED bytes were sent, about two full frames. Comparing the two shows that the overruns come with play, when the screen redraws (section 4, item 5).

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

**Priority argument.**
Each priority answers one question: how long can this task wait? Input (5) and app (4) rank highest because they must never lose a button press, and a turn has to be resolved within one 20 ms app period. Display (2) ranks below telem (3) even though it runs more often. A frame that arrives a few milliseconds late is invisible in a turn-based game, but a telemetry line is more useful when its timestamp is accurate. Health (1) is at the bottom deliberately. If a higher task spins and never yields, health never gets the CPU, so it stops refreshing the watchdog and the chip resets. The shell shares priority 1 because it only responds when someone types a command.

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
| `input` task (`pad_read()` and the rest) | 3 ADC conversions, about 21 us, 100 Hz, about 0.2 % CPU | resp 229 us avg, 248 us max (2.3 % of its period); cpu% 0.0 | `stats`, 301 s; difference explained below |
| `app` task (`app_step()`) | integer only, under 1 % CPU | idle: resp 141 us avg, max 39.0 ms, 1 overrun in 301 s. Play: 1,243 us avg, **max 51.9 ms, 41 overruns in 30.7 s** | `stats` A.1 / A.3; explained below |
| `telem` task | not estimated separately | resp 2,628 us avg, 5,147 us max; cpu 2.3 % | `stats`, 301 s |
| `app_take_dirty()` | about 150 hash steps per call, a few microseconds, 20 Hz | not measured separately (inside `display` resp) | estimate |
| `display` task | at most 24.5 ms when it redraws, far less when it does not | idle: 4.9 ms avg, 44.5 ms max, 0 overruns, cpu 8.6 %. Play: 7.6 ms avg, **62.0 ms max, 23 overruns**, cpu 31.6 %, woke up to 164 ms late | `stats` A.1 / A.3 |
| Context switches | a few us each | 284 /s before the fix; 1,965 /s after (592,268 in 301 s) | `$SYS`, `stats` |
| CPU idle | about 50 % with full redraws (template estimate) | **0.0 % before the fix; 88.6 % after (`$SYS`), 89.0 % over 301 s mostly idle, 66.6 % during play (`stats`)** | station `$SYS`, `stats` |
| Input-to-pixel latency (R1) | stick: 10 (input) + 20 (app) + 50 (display) + 24.5 (flush) = 105 ms. Button: + 10 ms for the 2-sample debounce in `pad.c` = 115 ms. Preemption can add a few ms | not measured end to end. The same sum with response times measured during play: 10 + 0.5 (input max) + 20 + 1.2 (app avg) + 50 + 62.0 (display max) = about 145 ms stick, 155 ms button | estimate, limit 120 ms; see below |

**Differences bigger than 2x, explained.**

1. **CPU idle: about 50 % estimated, 0.0 % measured before the fix.** If every frame cost 24.5 ms, redrawing at 20 Hz would use about half the CPU. In Wokwi the bus moved 5,934 B/s, which is 5.45 full frames per second instead of 20. Meanwhile idle was 0.0 % and the watchdog was fed 0 times. So each flush took far longer in Wokwi than our 400 kHz estimate: up to about 1000 / 5.45 = 183 ms, or 7.5x, if the display task had all the remaining CPU. This figure is an inference from two `$SYS` numbers, not a direct measurement. We did not measure the I2C clock in Wokwi or the display task's `resp` before the fix (section 9). Because the task could never finish within its period, it never slept, and health and the shell (priority 1) never ran. The station's `$MIRROR,1` request was never read, so the mirror stayed black, and `stats`/`reset` typed in the console got no answer. On silicon, the IWDG would have reset the chip within 1.0 s. In Wokwi there is no IWDG, and the software fallback runs inside the starved health task, so nothing reset the board. This is the "spin" row of the course's fault table (slide 17): software cannot rescue software that has stopped running.
2. **OLED traffic: 21,760 B/s (20 full frames) for the unchanged template, 0 B/s after the fix on a still screen.** This is the purpose of the change. Host test [8b] shows that 100 display passes on an unchanged screen put 0 bytes on the bus. In Wokwi the station's chart shows 0 B/s at rest and bursts when the hero or an enemy moves.
3. **After the fix:** idle 88.6 %, watchdog 4.0 feeds/s (927 feeds at the time of the screenshot, which is about 230 s of uptime), I2C errors 0. The OLED picture appears in the station, and shell commands answer. Context switches rose from 284 /s to 1,965 /s, because every task now wakes and sleeps on time instead of one task never sleeping.
4. **`input` task: 21 us estimated, 229 us measured (11x).** The estimate covered only the three ADC conversions in `pad_read()`. The measured response covers the whole loop: the debouncer, `kbd_apply()` under `kbd_lock`, the critical section, the sound mailbox, `beep_poll()` and the profiling calls. We did not time these parts separately, and we did not check the ADC conversion time in Wokwi. The task still uses only 2.3 % of its 10 ms period.
5. **`app` task: under 1 ms estimated; during play up to 51.9 ms, with 41 deadline overruns in 30.7 s.** On an idle screen the average (141 us) matches the estimate, and there was 1 overrun in 301 s. During active play (A.3) the average rose to 1.2 ms, and 2.7 % of runs missed the 20 ms deadline. We first read the overruns in A.1 and A.2 as a start-up event, because both windows started at boot and showed the same worst case. The A.3 window starts after boot and shows many overruns during play, so that reading was wrong. The overruns come with play, when the screen redraws. We have not isolated the cause. `app_step()` itself is short, and the only thing that can hold `app` back is `app_lock`, which `display` holds while it hashes, clears and draws the frame. With priority inheritance, `display` runs at priority 4 while `app` waits. So a slow draw in Wokwi would delay `app` directly. Item 1 already shows display work in Wokwi costing much more than our estimates. A fix to try is to draw outside `app_lock` from a copy of the state; we have not done it.
6. **`display` task: 23 overruns during play, worst response 62.0 ms, woke up to 164 ms late, against a 50 ms period.** A turn-based screen tolerates a late frame, but this is a missed requirement (R5) and it adds to the latency (item 8). `resp` is measured with the 16-bit TIM14 at 1 MHz, which is exact only for spans up to 65 ms. A longer single run would read short, so the 62.0 ms maximum is a lower bound.
7. **`cpu%` reads 0.0 for `input` and `app`, although their responses (229 us every 10 ms, 141 us every 20 ms) amount to about 3 % of the CPU.** `cpu%` is sampled by the 1 kHz kernel tick. A task that wakes on a tick and finishes well before the next one is never the running task when a sample is taken. So `cpu%` misses short tick-aligned tasks, and the 89.0 % idle reading is slightly high. From the response times, idle is about 86 % (estimate).
8. **Latency (R1): 105 ms from design values, about 145 ms using the display maximum measured during play.** The design sum assumes a redraw costs one 24.5 ms flush. During play `stats` measured a worst display response of 62.0 ms, and with that value the worst-case sum exceeds the 120 ms limit (about 145 ms stick, 155 ms button). The sum assumes the worst case at every step at once: the press lands just after `input` sampled, `app` has just run, and `display` has just started a pass that then takes its longest time. We did not measure latency end to end, so R1 is reported as not verified. In the worst case, the sum shows it fails.

Evidence: `evidence/station-after.png`, `evidence/station-long-run.png`, `evidence/stats-301s.txt`, `evidence/stats-9s.txt`.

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

**Stacks** (sizes from `Main.c`; high-water marks measured with `stats`, the largest value of the three runs in Appendix A):

| Task | Size (words / bytes) | Used (words / bytes) | Used % | <= 75 % ? |
|---|---|---|---|---|
| input | 160 / 640 | 32 / 128 | 20.0 % | yes |
| app | 256 / 1,024 | 34 / 136 | 13.3 % | yes |
| telem | 288 / 1,152 | 164 / 656 | 56.9 % | yes |
| display | 224 / 896 | 166 / 664 | **74.1 %** | yes, 1 % margin |
| health | 256 / 1,024 | 48 / 192 | 18.8 % | yes |
| shell | 320 / 1,280 | 170 / 680 | 53.1 % | yes |
| idle | 64 / 256 (kernel) | 16 / 64 | 25.0 % | yes |

The display stack is the tight one. It runs `app_draw()`, which formats text with `oled_printf()`, and it builds the station's `$FB` frames. The death and win screens make two more `oled_printf()` calls. We have not checked that these runs reached them, which is why the confirming `stats` run in section 2 includes a death. If the display stack ever exceeds 75 %, raising `W_DISP` from 224 to 256 words costs 128 B of the 1,552 B free. `app` uses only 12.5 %: the game needs very little stack, because all its state is static.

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

**Balance tuning (stated openly).** On the first bot run, floor 3 was cleared in 81 of 100 games, below the limit of 90. We lowered floor-3 enemy hp from 4 to 3, the same as floor 2, and kept the limit. No limit was changed after seeing results. This change is not visible in git, because enemy hp was already 2/3 in the first commit that contains `app.c` (`e245af2`). The tests found no other bug in the game that needed a code change.

### Long run

The fuzz test [6] is the long run on the host: 180,000 steps of 20 ms (3,600 s of game time). In Wokwi, the station screenshot after the fix shows 927 watchdog feeds at 4/s, which means about 230 s of uptime with no reset. A later session ran 301 s from boot (`stats`, Appendix A.1). Another station screenshot (`evidence/station-long-run.png`) shows about 1,350 s of uptime and a complete game won at 437.5 s, at 87.7 % idle, 0 I2C errors and 4.0 watchdog feeds/s.

### Wokwi observation log

| Did | Expected | Saw |
|---|---|---|
| Built (`build.bat`), started Wokwi, read the boot banner | reset cause, `SSD1306 at 0x3C`, `buttons + ADC ready` | `=== SOC3050 lesson 19 - Final Project template, app "dungeon" ===`; `reset : none recorded - a simulator, most likely (CSR2 0x00000000)`; `pad : buttons + ADC ready`; `oled : SSD1306 at 0x3C`; `watchdog : IWDG 1000 ms, fed by health every 250 ms if all 4 tasks beat` |
| Connected the station (first version, full redraw every pass) | OLED mirror, `$SYS` around 50 % idle, shell answers | idle 0.0 %, 0 watchdog feeds, OLED 5,934 B/s, 284 switches/s, I2C errors 0; mirror black (0 `$FB`, 11 frames/s = 10 `$DUNG` + 1 `$SYS`); `reset` and `stats` got no answer |
| Same, with redraw-on-change | mirror works, shell answers, idle high | idle 88.6 %, 4.0 feeds/s, OLED 0 B/s at rest and bursts on moves, I2C errors 0, picture in the station, shell answers |
| Played: moved, fought, picked up potions, used the stairs | the game as on the host | game works on the OLED and in the station's dungeon panel; a complete game won (`evidence/station-long-run.png`) |
| Stick directions | right = +x, up = up the screen | all four directions correct with the Wokwi joystick part: right x+1, left x-1, up y-1 (up the screen), down y+1 |
| `stats` three times: 301 s mostly idle and 9.5 s, each from boot; 30.7 s of active play | `over` 0, stacks <= 75 %, resp max < period | stacks all <= 75 % (display 74.1 %). Idle: `app` 1 overrun. Play: `app` 41 (max 51.9 ms), `display` 23 (max 62.0 ms), idle 66.6 % (Appendix A) |
| `hang display` | `health:` names display, LD4 stops, software reset about 1.5 s after the last feed, banner again | `health: NOT feeding the watchdog - missing: display`, then `no IWDG reset after 1500 ms ... NVIC_SystemReset()`; the OLED froze; `$DUNG` and watchdog feeds stopped. The new banner printed its first two lines (`reset : none recorded ... CSR2 0x00000000`), then stopped. The game did not come back in 3 min (`evidence/hang-display.txt`) |

---

## 7. Faults

| Fault | Defined behaviour | Evidence |
|---|---|---|
| **`hang display`** (the demo fault) | display's heartbeat stops; `health` prints `NOT feeding the watchdog - missing: display`; LD4 stops; no IWDG in Wokwi, so 1.5 s after the last feed `health` prints `no IWDG reset after 1500 ms` and calls `NVIC_SystemReset()`; the board reboots and the game restarts on floor 1 | host test [10] (timing of the logic: 1,250 ms first starved check, 2,500 ms forced reset). In Wokwi (`evidence/hang-display.txt`): detection, naming, stopped feeding and the forced reset all happened as defined. **The reboot did not complete:** the banner stopped after its `reset :` line and the game did not restart. So this fault is demonstrated up to the reset, not through the restart |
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
- **Booting after a software reset in Wokwi.** After `NVIC_SystemReset()` the boot stopped after the banner's `reset :` line, before `pad :` (`evidence/hang-display.txt`). We have not found where it stops. The waits in `pad_init()`/`adc_init()` and in the I2C start-up are bounded, as far as we read them. Wokwi's RCC is only partly implemented, and it also reported no reset flag (`CSR2 0x00000000`) after a software reset, so the simulator may not reset every peripheral the way silicon does. This is unverified. A fresh simulator start boots normally every time.
- **The cause of the slow flush in Wokwi.** We did not measure the I2C clock in Wokwi or the display task's `resp` before the fix. The 183 ms per frame figure in section 4 is an inference from two `$SYS` numbers.
- **Whether the unchanged template (steer demo) starves the same way in Wokwi.** We did not run it. The course deck (slide 27) lists the template as not yet watched in Wokwi.
- **Latency (R1).** Not measured end to end; we did not record the screen. Only the worst-case sum in section 4 (item 8) exists, and with the measured display maximum it exceeds the 120 ms limit.
- **"Frame rate" for Track A.** This is the display task's wake rate (20 Hz). The screen is redrawn only on change, so the real redraw rate depends on play.
- **The cause of the deadline overruns during play** (`app` 41, `display` 23 in 30.7 s). They come with screen redraws, but we have not isolated the cause (section 4, items 5-6).
- **A `stats` window of 60 s of play.** Our active-play window is 30.7 s, which meets the proposal's 30 s but not the handbook's 60 s.
- **`cpu%` for short tasks.** It is sampled at 1 kHz and reads 0.0 for `input` and `app` (section 4, item 7).
- **OLED-absent and I2C-error behaviour.** Template code; not tested by us.
- **Address sanitizer.** Not run for this report (section 6).

---

## 10. AI use

- **Tool:** Claude (Anthropic), in chat, and Claude Code for writing this report.
- **For what:** drafted `app.c` (game logic, floors, drawing, telemetry, the redraw-on-change check), the state types in `app.h`, `host/test_app.c`, the station view `tools/station/views/l19_dungeon.py`, the README, the proposal and a draft of this report. It also diagnosed why the station showed no picture (section 4).
- **Checked by:** the host tests with the course's `_lib` (gcc `-Wall -Wextra`, the undefined-behaviour sanitizer), and by running the game in Wokwi with the station.
- **Files outside `app.c`/`app.h` that differ from the template** (from `git log`): `Main.c` (the display condition), `sys.h` (`KEYS_HELP` text for our controls), `tools/station/views/l19_final.py` (title and help text).
- **What we changed:** We reorganised the template into our repository layout (`src/game`, `_lib`, `_build`, `tools/station`) and adjusted paths so the build and station run from it. We applied the AI-suggested change to the display task in `Main.c` ourselves and checked it in Wokwi. We ran the host tests, the Wokwi simulation and the station, and took the measurements ourselves. The game logic in `app.c`, `app.h`.

---

## Appendix A. `stats` output

A.1 and A.2 are each the first `stats` after a boot, so their windows start at boot. A.3 is the second `stats` after a boot, so it covers only the play in between. A.1 and A.2 are also in `evidence/stats-301s.txt` and `evidence/stats-9s.txt`.

### A.1 Long run: 301 s from boot, mostly idle

```
over the last 301421 ms:
task     pri  cpu%   stack used/size   period  runs  resp avg/max us  late  over
input      5   0.0    32/160   words   10 ms 30142    229/248       0 ms    0
app        4   0.0    32/256   words   20 ms 15071    141/38965    19 ms    1
telem      3   2.3   164/288   words  100 ms  3014   2628/5147      0 ms    0
display    2   8.6   166/224   words   50 ms  6028   4859/44507   123 ms    0
health     1   0.0    46/256   words
shell      1   0.0   156/320   words
idle       0  89.0    16/64    words
switches 592268, i2c errors 0, oled 2064 bytes in 6029 flushes, uart tx waits 1567, rx dropped 0
```

### A.2 Short run: 9.5 s from boot, with play

```
over the last 9536 ms:
task     pri  cpu%   stack used/size   period  runs  resp avg/max us  late  over
input      5   0.0    32/160   words   10 ms   953    229/248       0 ms    0
app        4   0.0    32/256   words   20 ms   477    483/38966    19 ms    5
telem      3   1.3   162/288   words  100 ms    95   2258/4668      0 ms    0
display    2  16.5   166/224   words   50 ms   191   5146/46969   128 ms    0
health     1   0.0    48/256   words
shell      1   0.2   170/320   words
idle       0  82.1    16/64    words
switches 17533, i2c errors 0, oled 6192 bytes in 192 flushes, uart tx waits 1569, rx dropped 0
```

### A.3 Active play: second `stats` after a boot, 30.7 s window

```
over the last 30741 ms:
task     pri  cpu%   stack used/size   period  runs  resp avg/max us  late  over
input      5   0.0    32/160   words   10 ms  3071    230/461       0 ms    0
app        4   0.0    34/256   words   20 ms  1535   1243/51938    53 ms   41
telem      3   1.4   164/288   words  100 ms   307   2473/5005     12 ms    0
display    2  31.6   166/224   words   50 ms   614   7556/62044   164 ms   23
health     1   0.0    48/256   words
shell      1   0.2   170/320   words
idle       0  66.6    16/64    words
switches 59616, i2c errors 0, oled 45408 bytes in 739 flushes, uart tx waits 1578, rx dropped 0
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
