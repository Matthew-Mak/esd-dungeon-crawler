"""
l19_dungeon.py - the station's view for our Turn-based Dungeon Crawler.

It is views/l19_final.py with the left half rewritten: the right half (the
$SYS health charts) is inherited unchanged, so there is one copy of that code.

The board sends (src/app.c, app_telemetry), 10 Hz:

    $DUNG,<ms>,<x>,<y>,<hp>,<floor>,<kills>,<potions>,<status>
           status: 0 playing, 1 dead, 2 won;   floor is 1..3, x/y are tiles

The OLED above this panel already shows the dungeon itself, so the left half
shows what the little screen cannot: the floor, a big HP bar, the potions, the
counters, an event log made from the changes between two frames, and HP over
the last minute.  Nothing here is sent to the board; the view only reads.

The frame is called DUNG, not APP, so that only this view claims it
(views/__init__.py picks the view by the frame that arrives first).
"""

import time
from collections import deque

from . import l19_final as _final
from .base import COLOURS, DIM, FG, GRID, Strip

BAD, GOOD = _final.BAD, _final.GOOD
AMBER, TEAL = COLOURS[1], COLOURS[6]
HP_MAX = 10                      # app.h
POTION_MAX = 3
N_FLOORS = 3
ST_PLAY, ST_DEAD, ST_WON = 0, 1, 2
EVENT_KEEP = 60                  # events remembered; as many as fit are drawn
EMPTY = "#05080b"


class Dungeon(_final.Final):
    name = "dungeon"
    title = "Turn-based Dungeon Crawler"
    frames = ("DUNG", "SYS")
    help = ("arrows = move / attack, a = drink potion, b = wait (restart after game over);"
            "  shell: stats, health, quiet, loud")

    def __init__(self, canvas, station):
        super().__init__(canvas, station)
        self.d = None                          # [ms, x, y, hp, floor, kills, potions, status]
        self.d_t = None                        # when it arrived (monotonic)
        self.events = deque(maxlen=EVENT_KEEP)  # (game ms, text, colour), oldest first
        self.deaths = 0
        self.hp_hist = Strip(["hp"], span=60, lo=0, hi=HP_MAX)

    # ---- frames ------------------------------------------------------------
    def frame(self, name, f, t):
        if name == "DUNG":
            self._dung(f, t)
        else:
            super().frame(name, f, t)          # $SYS: the health half

    def _dung(self, f, t):
        v = _final.ints(f, 8)
        if v is None:
            self.bad += 1                      # shown on the right as "bad frames"
            return
        p = self.d
        if p is not None and v[0] < p[0]:      # the board's clock went back: B after
            self.restarts += 1                 # a death, or a reset
            self._log(v[0], "new game", DIM)
            p = None
        if p is not None:
            self._changes(p, v)
        self.d, self.d_t = v, t
        self.hp_hist.add(t, hp=v[3])

    def _log(self, ms, text, colour):
        self.events.append((ms, text, colour))

    def _changes(self, p, v):
        """Events: what differs between two frames 100 ms apart."""
        ms, _, _, hp, floor, kills, pots, st = v
        if st == ST_DEAD and p[7] != ST_DEAD:
            self.deaths += 1
            self._log(ms, "YOU DIED", BAD)
        elif hp < p[3]:
            self._log(ms, f"hit: -{p[3] - hp} hp", BAD)
        elif hp > p[3]:
            self._log(ms, f"potion: +{hp - p[3]} hp", GOOD)
        if kills > p[5]:
            self._log(ms, f"enemy defeated  (kills {kills})", AMBER)
        if pots > p[6]:
            self._log(ms, "picked up a potion", TEAL)
        if floor != p[4]:
            self._log(ms, f"stairs: floor {floor}", COLOURS[0])
        if st == ST_WON and p[7] != ST_WON:
            self._log(ms, "ESCAPED - the game is won", GOOD)

    # ---- drawing: the left half ---------------------------------------------
    def _draw_app(self, x0, y0, w, h):
        c = self.c
        d = self.d
        if d is None:
            c.create_text(x0 + w / 2, y0 + h / 2, fill=DIM, font=self.fnt(14, True),
                          text="waiting for $DUNG ...  (quiet?  type loud)")
            return
        ms, px, py, hp, floor, kills, pots, st = d
        big, mid, small = self.fnt(26, True), self.fnt(16, True), self.fnt(11)

        def lh(font, k=1.7):                   # a line of this font, in pixels
            return int(font[1] * k)

        # -- header: where, and for how long ---------------------------------
        c.create_text(x0, y0, anchor="nw", fill=FG, font=big, text=f"FLOOR {floor} / {N_FLOORS}")
        c.create_text(x0 + w, y0 + 6, anchor="ne", fill=DIM, font=mid, text=f"{ms / 1000:7.1f} s")
        y = y0 + lh(big, 1.9)

        # -- one line that is always there: how it is going --------------------
        stale = time.monotonic() - self.d_t > 1.0
        if stale:
            msg, col = f"no $DUNG for {time.monotonic() - self.d_t:.0f} s - quiet, or a task hung?", BAD
        elif st == ST_DEAD:
            msg, col = "YOU DIED  -  press B to restart", BAD
        elif st == ST_WON:
            msg, col = "ESCAPED!  the game is won  -  press B to play again", GOOD
        else:
            msg, col = "playing", DIM
        c.create_text(x0, y, anchor="nw", fill=col, font=mid if col != DIM else small, text=msg)
        y += lh(mid, 1.6)

        # -- HP: ten segments --------------------------------------------------
        hp_col = BAD if hp <= 3 else AMBER if hp <= 6 else GOOD
        c.create_text(x0, y, anchor="nw", fill=FG, font=mid, text=f"HP  {hp} / {HP_MAX}")
        y += lh(mid)
        gap = 4
        seg = (w - (HP_MAX - 1) * gap) / HP_MAX
        bh = max(22, int(h * 0.06))
        for i in range(HP_MAX):
            sx = x0 + i * (seg + gap)
            c.create_rectangle(sx, y, sx + seg, y + bh, outline=hp_col if i < hp else GRID,
                               fill=hp_col if i < hp else EMPTY)
        y += bh + 14

        # -- potions: three flasks ---------------------------------------------
        c.create_text(x0, y + 2, anchor="nw", fill=FG, font=mid, text=f"POTIONS  {pots} / {POTION_MAX}")
        fx = x0 + int(w * 0.5)
        fh = max(22, int(h * 0.06))
        fw = int(fh * 0.8)
        for i in range(POTION_MAX):
            bx = fx + i * (fw + 14)
            full = i < pots
            col = TEAL if full else GRID
            c.create_rectangle(bx + fw * 0.3, y, bx + fw * 0.7, y + fh * 0.3, outline=col, fill=col if full else EMPTY)
            c.create_rectangle(bx, y + fh * 0.3, bx + fw, y + fh, outline=col, fill=col if full else EMPTY)
        y += fh + 16

        # -- three counters ----------------------------------------------------
        for i, (label, value) in enumerate((("KILLS", str(kills)), ("DEATHS", str(self.deaths)),
                                            ("TILE", f"({px},{py})"))):
            cx = x0 + i * w / 3
            c.create_text(cx, y, anchor="nw", fill=DIM, font=small, text=label)
            c.create_text(cx, y + lh(small, 1.4), anchor="nw", fill=FG, font=big, text=value)
        y += lh(small, 1.4) + lh(big, 1.5)

        # -- the event log, newest first; the chart takes what is left under it ---
        left = y0 + h - y
        chart_h = 110 if left > 330 else 0
        rows = int((left - chart_h - lh(small, 1.6)) / lh(small, 1.45))
        c.create_text(x0, y, anchor="nw", fill=DIM, font=small, text="events")
        y += lh(small, 1.6)
        for ms_e, text, col in list(self.events)[::-1][:max(rows, 0)]:
            c.create_text(x0, y, anchor="nw", fill=DIM, font=small, text=f"{ms_e / 1000:7.1f} s")
            c.create_text(x0 + int(small[1] * 8), y, anchor="nw", fill=col, font=small, text=text)
            y += lh(small, 1.45)
        if not self.events:
            c.create_text(x0, y, anchor="nw", fill=DIM, font=small, text="(nothing has happened yet)")
        if chart_h:
            self.hp_hist.draw(c, x0, y0 + h - chart_h, w, chart_h, "HP, last 60 s")