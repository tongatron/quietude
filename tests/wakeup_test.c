/* SPDX-License-Identifier: GPL-3.0-only */
/* The gentle wake-up: when it fires, how it grows, and that it never jumps. */
#include "check.h"
#include "dsp/wakeup.h"

int main(void) {
  wake_t w;
  wake_init(&w);
  CHECK(w.phase == WAKE_OFF && wake_gain_q15(&w) == 32768 && wake_tone_steps(&w) == 0 && wake_left_s(&w) == 0, "a new wake-up is not quiet and off");

  /* off: never fires, never changes the sound */
  wake_start(&w, 0);
  int fired = 0;
  for (int i = 0; i < 200000; i++) {
    fired += wake_tick(&w, 1000);
  }
  CHECK(fired == 0 && w.phase == WAKE_OFF, "the wake-up is off but fired %d times", fired);

  /* every step waits exactly its hours, in 100 ms passes, fires once, then grows and stays */
  for (int i = 1; i < WAKE_STEPS; i++) {
    wake_start(&w, i);
    uint32_t total = (uint32_t)wake_hours[i] * 3600000u, ran = 0, first = 0;
    int shots = 0;
    CHECK(wake_left_s(&w) == (uint32_t)wake_hours[i] * 3600u && w.phase == WAKE_WAIT, "step %d starts with %u s", i, (unsigned)wake_left_s(&w));
    int32_t prev = 0, worst = 0;
    int pt = 0;
    while (ran < total + WAKE_RISE_MS + 60000u) {
      int before = w.phase;
      if (wake_tick(&w, 100)) {
        shots++, first = ran + 100;
      }
      ran += 100;
      if (before == WAKE_WAIT) {
        CHECK(wake_gain_q15(&w) == 32768 || w.phase == WAKE_RISE, "step %d: the gain moved while waiting", i);
      }
      if (w.phase == WAKE_RISE || w.phase == WAKE_ON) {
        int32_t g = wake_gain_q15(&w);
        int t = wake_tone_steps(&w);
        if (w.phase == WAKE_RISE) {
          CHECK(g >= prev, "step %d: the gain went down: %d after %d", i, (int)g, (int)prev);
          if (g - prev > worst) {
            worst = g - prev;
          }
          prev = g;
        }
        CHECK(t >= pt && t <= WAKE_TONE, "step %d: the tone went %d after %d", i, t, pt);
        pt = t;
      }
    }
    CHECK(shots == 1, "step %d fired %d times", i, shots);
    CHECK(first == total, "step %d fired at %u ms, not %u", i, (unsigned)first, (unsigned)total);
    CHECK(w.phase == WAKE_ON && wake_gain_q15(&w) == 32768 && wake_tone_steps(&w) == WAKE_TONE, "step %d did not end at its level: phase %d, gain %d", i, w.phase, (int)wake_gain_q15(&w));
    CHECK(worst < 700, "step %d: the climb has a jump of %d (of 32768) in 100 ms", i, (int)worst);
  }

  /* the climb itself: starts from nothing, is about a quarter at the middle (squared), and is whole at the end */
  wake_start(&w, 1);
  wake_tick(&w, 4u * 3600000u);
  CHECK(w.phase == WAKE_RISE && wake_gain_q15(&w) == 0 && wake_tone_steps(&w) == 0, "the wake-up does not start from nothing: gain %d", (int)wake_gain_q15(&w));
  wake_tick(&w, WAKE_RISE_MS / 2);
  CHECK(wake_gain_q15(&w) > 8000 && wake_gain_q15(&w) < 8400, "half way the gain is %d, not about a quarter", (int)wake_gain_q15(&w));
  CHECK(wake_tone_steps(&w) == WAKE_TONE / 2, "half way the tone is %d steps", wake_tone_steps(&w));

  /* a long pass over the whole wait still fires once and does not overshoot */
  wake_start(&w, 2);
  CHECK(wake_tick(&w, 0xFFFFFFF0u) == 1 && w.phase == WAKE_RISE, "one huge pass did not fire");

  /* cancelling stops everything; starting again counts from the full time; out-of-range steps are held to the ends */
  wake_start(&w, 3);
  wake_tick(&w, 3600000u);
  wake_cancel(&w);
  CHECK(w.phase == WAKE_OFF && wake_tick(&w, 99999999u) == 0 && wake_gain_q15(&w) == 32768, "a cancelled wake-up still ran");
  wake_start(&w, 3);
  CHECK(wake_left_s(&w) == 6u * 3600u, "starting again left %u s", (unsigned)wake_left_s(&w));
  wake_start(&w, 99);
  CHECK(w.idx == WAKE_STEPS - 1, "step 99 became %d", w.idx);
  wake_start(&w, -5);
  CHECK(w.idx == 0 && w.phase == WAKE_OFF, "step -5 became %d", w.idx);

  return checks_report("wakeup_test");
}
