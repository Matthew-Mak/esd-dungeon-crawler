# Slide deck brief: Turn-based Dungeon Crawler (SOC3050 final project)

This file has two parts:

- **Part A** is for Claude (claude.ai chat): build a PDF slide deck from it.
- **Part B** is for the four presenters: the slide assignments and what each person says. Part B never appears on the slides.

---

## Part A: instructions for Claude

### Task

Build a **PDF slide deck** of 12 slides from the content below and give me the PDF file to download.

- Format: 16:9, one slide per PDF page (for example 1280 x 720 px pages from HTML/CSS printed to PDF, or reportlab). Use your code tool to produce a real `.pdf` file.
- The deck supports a **10-minute talk by four people, slides only (no live demo)**. Slides carry key points, numbers and pictures; the speakers say the rest. Keep each slide short: a title, at most 5 bullets or one table, and at most one picture.
- **Do not invent anything.** Use only the facts and numbers given here, with the same values and units. Do not round differently, add claims or soften results. Two requirements failed or are unverified, and the slides must show that plainly.
- Put the speaker's name in small text in the bottom-left corner of each slide (given per slide), and the slide number bottom-right.
- After building, check every page: no text overflows its box, tables fit, and pictures are not distorted. Fix anything that does before sending.

### Look

- Dark background (near-black navy, e.g. `#0d1117`), white body text, one accent colour: light cyan `#9fe6ff`, the colour of the simulated OLED in the screenshots. Use green `#7bd88f` for "pass", red `#ff6b6b` for "fail", and amber `#ffcc66` for "not verified".
- Sans-serif for text (Inter, Helvetica or Arial); monospace for code and identifiers such as `app_lock` or `hang display`.
- Title 36-44 pt, body at least 20 pt, tables at least 16 pt. It must be readable on a classroom projector.
- No stock photos, clip art or emoji. The only pictures are the uploaded files below.

### Uploaded pictures (I attach these four files)

| File | What it is | Where it goes |
|---|---|---|
| `architecture.png` | task diagram: tasks, shared data, the lock on every arrow | slide 4 |
| `station-before.png` | PC "station" window, first run: CPU idle 0.0 %, OLED mirror black | slide 7, left |
| `station-after.png` | the same window after our fix: idle 88.6 %, game picture visible | slide 7, right |
| `station-long-run.png` | station after a complete game won (event log ends in "ESCAPED - the game is won"), about 1,350 s uptime | slide 2 |

If a picture would be too small to read, crop it to the relevant part (for slide 7, the OLED picture and the "health ($SYS)" numbers) rather than shrinking the whole window.

### Slide content

**Slide 1: title** (speaker: Matvey)

- Title: **Turn-based Dungeon Crawler**
- Subtitle: SOC3050 ARM Edition, final project, Track A (Game)
- Team Axiom: Makovetskiy Matvey, Kasimov Takhir, Ismailov Damir, Biynazova Malika
- Small line: STM32 Nucleo-C031C6 app board (Cortex-M0+, 32 KB flash, 12 KB RAM), simulated in Wokwi. INHA University in Tashkent.

**Slide 2: the game** (speaker: Matvey). Picture: `station-long-run.png`.

- 16 x 7 tile map on the 128 x 64 OLED, with a HUD line: HP, floor, potions, kills
- Joystick: one step per push; walk into an enemy to attack
- A: drink a potion (+4 HP, max 10; carry up to 3). B: wait a turn, or restart after the game ends
- Every turn: each enemy attacks if adjacent, or steps toward you within 7 tiles
- Damage 1 or 2 from a seeded random generator: same seed + same inputs = same game
- 3 hand-made floors; the stairs on floor 3 win

**Slide 3: how it is built** (speaker: Matvey)

Two columns.

- Left, "Course template": 6 tasks and a scheduler, drivers (OLED, I2C, UART, ADC, buzzer), watchdog and health monitor, shell, PC "station" (screen mirror, charts)
- Right, "Ours": `app.c`, `app.h` (the game); `host/test_app.c` (43 host tests); station view `l19_dungeon.py`; **one change in `Main.c`** (the display task)
- Bottom strip, "The plug-in interface": `app_init()`, `app_step(dt_ms, pad)`, `app_draw()`, `app_telemetry()`. No registers, no clock: time comes only from `dt_ms` = 20 ms, so the same `app.c` compiles and is tested on the PC.

**Slide 4: architecture** (speaker: Takhir). Picture: `architecture.png`, as large as possible.

A small task table beside or under it:

| Task | Period | Priority |
|---|---|---|
| input | 10 ms | 5 |
| app (our game) | 20 ms | 4 |
| telem | 100 ms | 3 |
| display | 50 ms | 2 |
| health, shell | 250 ms / on input | 1 |

**Slide 5: shared data and priorities** (speaker: Takhir)

Table:

| Shared thing | Writer -> reader | Protection |
|---|---|---|
| game state | app -> display, telem | `app_lock` mutex |
| controls | input -> app | critical section, sticky edges |
| I2C bus / UART | display, shell / every task | `bus_lock` / `print_lock` |
| heartbeats | each task -> health | one counter per task: single writer, no lock |

Below it, "Priorities = how long a task may wait":

- input, app: a press must never be lost
- display below telem: a late frame is invisible in a turn-based game
- health lowest on purpose: a runaway task starves it, so the watchdog fires

**Slide 6: watchdog and the demo fault** (speaker: Takhir)

- Every task beats a heartbeat; `health` feeds the watchdog only if all of them beat
- Demo fault: shell command `hang display`
- Show this serial log in a monospace box:

```
health: NOT feeding the watchdog - missing: display
health: no IWDG reset after 1500 ms - no hardware watchdog here? NVIC_SystemReset()
=== SOC3050 lesson 19 - Final Project template, app "dungeon" ===
  reset    : none recorded - a simulator, most likely (CSR2 0x00000000)
```

- Green mark: detected, named, watchdog not fed, reset forced after 1.5 s (Wokwi has no hardware watchdog; on silicon: 1.0 s)
- Red mark: after the software reset, Wokwi's boot stopped after the `reset :` line. The game did not come back (cause not found)

**Slide 7: what we found: the display starved the system** (speaker: Damir). Pictures: `station-before.png` left, `station-after.png` right.

Under the left picture, "Before":

- idle 0.0 %, watchdog fed 0 times, OLED 5,934 B/s
- station mirror black, shell did not answer

Under the right picture, "After":

- idle 88.6 %, watchdog 4.0 feeds/s
- 0 B/s on I2C while nothing moves

Strip across the bottom:

- **Cause:** every 50 ms the display redrew an unchanged screen = 1,088 B over I2C. In Wokwi it never finished in time and never slept, so `health` and the shell (priority 1) never ran
- **Fix:** hash everything the screen shows; redraw only when the hash changes: `if (app_take_dirty()) { oled_clear(); app_draw(); }`

**Slide 8: measured budgets** (speaker: Damir)

Left, memory (measured from the build, 0 warnings):

- Flash 20,200 B of 32,768 (61.7 %)
- RAM 10,736 B of 12,288 (87.4 %), 1,552 B free (minimum 1 KB)
- Largest stack: display, 74.1 % (limit 75 %)

Right, timing, estimate vs measured:

| Item | Estimate | Measured (Wokwi, `stats`) |
|---|---|---|
| input task | 21 us | 229 us avg |
| CPU idle, screen still | ~50 % before the fix | 89.0 % |
| CPU idle, active play | n/a | 66.6 % |
| app deadline misses, play | 0 | **41 in 30.7 s (2.7 %)** |
| display deadline misses, play | 0 | **23 in 30.7 s** |

Footnote: the misses happen when the screen redraws. Likely cause: `app` waits on `app_lock` while `display` draws. Not fixed yet.

**Slide 9: testing** (speaker: Malika)

Big number at the top: **43 host checks, 0 failed** (gcc `-Wall -Wextra`, 0 warnings)

- Fuzz: 1 h of random input (180,000 steps), 0 rule violations
- Bot: floors cleared 100 / 96 / 100 of 100 seeded games (limit 90); stairs reachable on 3 of 3 floors
- Determinism: same seed + inputs, identical `$DUNG` line twice
- Redraw fix: 100 passes on an unchanged screen, 0 bytes on I2C
- Tuning stated openly: floor 3 first cleared in 81/100, so enemy HP was lowered 4 to 3; the limit was not changed

**Slide 10: requirements and results** (speaker: Malika)

| # | Requirement | Limit | Result | Verdict |
|---|---|---|---|---|
| R1 | press to visible change | <= 120 ms | not measured; worst-case sum 105 ms (design) to ~145 ms (measured display max) | not verified (amber) |
| R2 | fuzz, 1 h random input | 0 violations | 0 | pass (green) |
| R3 | same seed + inputs = same game | identical | identical | pass (green) |
| R4 | stairs reachable, bot clears each floor | 3 of 3 | 3 of 3 | pass (green) |
| R5 | `stats`: deadline overruns; stacks | 0; <= 75 % | 41 + 23 overruns; stacks max 74.1 % | **fail** (red) on overruns |

**Slide 11: limits, next steps, AI use** (speaker: Malika)

- Not verified: no real board (hardware watchdog never seen); cause of the overruns; reboot after a software reset in Wokwi; latency end to end
- Next: draw from a copy of the state outside `app_lock`; measure latency end to end
- AI use: Claude (Anthropic) drafted the game code, tests, station view and report drafts; we checked them with the host tests and in Wokwi

**Slide 12: closing** (no speaker text)

- "Thank you. Questions?"
- `github.com/Matthew-Mak/esd-dungeon-crawler`, tag `final`

---

## Part B: speaker plan and scripts (for the team, not for the slides)

About 130 words per minute; each person speaks for about 2.5 minutes. The scripts are written to be said aloud. Say them in your own words; the numbers must stay exactly as written.

| Speaker | Slides | Topic | Time |
|---|---|---|---|
| Makovetskiy Matvey | 1-3 | introduction, the game, how it is built | ~2:30 |
| Kasimov Takhir | 4-6 | tasks, shared data, priorities, watchdog and fault | ~2:30 |
| Ismailov Damir | 7-8 | the display finding, measured budgets | ~2:05 |
| Biynazova Malika | 9-11 | testing, requirements, limits and AI use | ~2:20 |
| | | **total** (about 9:30 of speech, plus handovers) | **~10:00** |

### Matvey: slides 1-3

**Slide 1.** Hello, we are Team Axiom: Matvey, Takhir, Damir and Malika. Our final project is a turn-based dungeon crawler, Track A. It runs on the STM32 Nucleo-C031C6 app board, a Cortex-M0+ with 32 kilobytes of flash and 12 kilobytes of RAM, simulated in Wokwi. It is a small, complete game on the course's real-time template. Every claim we make about it comes from a test or a measurement, including the two requirements we did not meet.

**Slide 2.** You are the round hero on a 16 by 7 tile map, under a status line with hit points, floor, potions and kills. Push the joystick to take one step; walk into an enemy to attack it. Button A drinks a potion, which heals 4 of your 10 hit points, and you can carry three. Button B waits a turn, and restarts the game after you die or win. Every action that takes a turn is followed by the enemies: an enemy next to you attacks, and one within seven tiles steps toward you. Every hit does 1 or 2 damage from a seeded random generator, so the same seed and the same inputs replay exactly the same game. There are three hand-made floors; the stairs on the last one win. This screenshot is a complete game won.

**Slide 3.** The course gives a template: six tasks, the drivers, a watchdog, a shell, and a PC program called the station that mirrors the screen and draws charts. Our game plugs in behind four functions: init, step, draw and telemetry. The game touches no registers and reads no clock; time comes in only as 20 milliseconds per step. That is why the same `app.c` compiles on the PC, where we test it with gcc. Our files are the game, the host tests and a station view. We changed exactly one thing in the template, the display task, and Damir will show why that mattered. Takhir, the architecture.

### Takhir: slides 4-6

**Slide 4.** Six tasks share the CPU, and the higher priority always runs first. Input runs every 10 milliseconds at the top, priority 5: it reads the buttons and the joystick and owns the buzzer. App, priority 4, every 20 milliseconds, runs our game step. Telemetry, priority 3, sends our game line ten times a second and a system line once a second. Display, priority 2, every 50 milliseconds, draws the picture and sends it over I2C to the OLED. At the bottom, priority 1, are health, which feeds the watchdog, and the shell, which answers commands. Every arrow in the diagram says what protects that data.

**Slide 5.** The game state is written by app and read by display and telemetry, so all three use it only under one mutex, `app_lock`. Controls go from input to app in a short critical section with sticky edges: a button press is kept until the app takes it, so no press is lost. The I2C bus and the UART each have their own lock. Heartbeats need no lock, because every task writes only its own counter. Each priority answers one question: how long can this task wait? Input and app cannot wait. Display sits below telemetry, because a late frame is invisible in a turn-based game. Health is lowest on purpose, which brings me to faults.

**Slide 6.** Every task beats a heartbeat. Four times a second, health feeds the watchdog, but only if all tasks beat. Our demo fault is the shell command `hang display`. In Wokwi, health printed "missing: display", the screen froze, and after 1.5 seconds it forced a reset. It's 1.5 and not 1.0 because Wokwi has no hardware watchdog, so the template resets in software; a real chip would reset within one second. One part did not work: after that software reset, Wokwi stopped halfway through the boot text, and the game did not come back. We have not found why, and the report says so. Damir.

### Damir: slides 7-8

**Slide 7.** This is the most interesting thing we found. On our first run with the station, the CPU was zero percent idle, the watchdog was fed zero times, the station's screen stayed black, and the shell ignored us. The display task cleared and redrew the screen every 50 milliseconds, even when nothing changed, and every redraw re-sends all 1,088 bytes over I2C. In Wokwi that took longer than 50 milliseconds, so the display task never slept, and health and the shell below it never ran. A real chip's watchdog would have reset it. Wokwi has none, and the software fallback lives in the starved health task: software cannot rescue software that has stopped running. Our fix hashes what the screen shows and redraws only when the hash changes. After it: 88.6 percent idle, four watchdog feeds a second, and zero bytes on the bus while nothing moves.

**Slide 8.** The build has zero warnings. Flash is 20,200 bytes, 62 percent; RAM leaves 1,552 bytes free, above the one-kilobyte minimum. Every stack stays under 75 percent; the tightest is display at 74.1. Timing: the input task takes 229 microseconds against our 21-microsecond estimate, because the estimate counted only the ADC reads. With a still screen the CPU is 89 percent idle. But during active play idle drops to 67 percent. The app task missed its 20-millisecond deadline 41 times in 30 seconds, about 3 percent of its runs, and display missed 23 times. It happens when the screen redraws. We think app waits on `app_lock` while display draws. We have not fixed it yet. Malika.

### Malika: slides 9-11

**Slide 9.** Because the game is pure C, we test it on the PC: 43 checks, zero failed, with all warnings on. They cover movement, combat, potions and the floors. A search proves the stairs are reachable on all three floors. A bot played 100 seeded games per floor and cleared them 100, 96 and 100 times. A fuzz test drove one hour of random input, 180,000 steps, with zero rule violations. The same seed and inputs gave an identical telemetry line twice. One test checks our fix: 100 display passes on an unchanged screen put zero bytes on the bus. The bot first cleared floor 3 in only 81 of 100 games, so we lowered the enemies' health and kept the limit.

**Slide 10.** Three requirements pass: the fuzz test, determinism, and reachable stairs with the bot. Stack use passes too. Two do not. We required zero deadline overruns and measured overruns during play, so that is a fail. For latency, 120 milliseconds from a press to the screen, we did not measure it end to end. The worst-case sum is 105 milliseconds with design values, but about 145 with the slowest display response we measured, so we report it as not verified.

**Slide 11.** What we did not verify: we never had a real board, so we never saw the hardware watchdog; we have not found the cause of the overruns; and the reboot after a software reset fails in Wokwi. Next we would draw from a copy of the state outside the lock, and measure the latency end to end. On AI: we used Claude to draft the game code, the tests and the report, and we checked everything with the host tests and in Wokwi. Thank you, we are happy to take questions.

### Before the talk

- Rehearse once with a timer. If you run long, shorten slide 2 and slide 4; keep the numbers on slides 7, 8 and 10.
- Everyone should be able to explain the slide-7 fix (`app_take_dirty()` in `app.c`) and the slide-8 overruns. The examiner may ask anyone about any line of `app.c`.
