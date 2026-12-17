/* SPDX-License-Identifier: GPL-3.0-only */
/* The sleep timer: the time it runs, when it fires, and the shape of its last-minute fade. */
#include "check.h"
#include "dsp/sleeptimer.h"

int main(void) {
  sleeptimer_t t;

  /* off: never fires, never lowers the sound */
  sleeptimer_arm(&t, 0);
  int fired = 0;
  for (int i = 0; i < 100000; i++) {
    fired += sleeptimer_tick(&t, 1000);
  }
  CHECK(fired == 0, "the timer is off but fired %d times", fired);
  CHECK(sleeptimer_gain_q15(&t) == 32768, "the timer is off but the gain is %d", (int)sleeptimer_gain_q15(&t));
  CHECK(sleeptimer_left_s(&t) == 0, "the timer is off but shows %u s", (unsigned)sleeptimer_left_s(&t));

  /* every step runs exactly its minutes, in 10 ms passes, and fires once */
  for (int i = 1; i < SLEEP_STEPS; i++) {
    sleeptimer_arm(&t, i);
    uint32_t total = (uint32_t)sleep_minutes[i] * 60000u, ran = 0;
    int shots = 0, first = 0;
    CHECK(sleeptimer_left_s(&t) == (uint32_t)sleep_minutes[i] * 60u, "step %d shows %u s", i, (unsigned)sleeptimer_left_s(&t));
    while (ran < total + 5000) {
      if (sleeptimer_tick(&t, 10)) {
        shots++;
        if (!first) {
          first = (int)(ran + 10);
        }
      }
      ran += 10;
    }
    CHECK(shots == 1, "step %d fired %d times", i, shots);
    CHECK((uint32_t)first == total, "step %d fired at %d ms, not %u", i, first, (unsigned)total);
    CHECK(sleeptimer_gain_q15(&t) == 0, "step %d ends with gain %d", i, (int)sleeptimer_gain_q15(&t));
  }

  /* the fade: flat until the last minute, then steadily down to 0, with no jump */
  sleeptimer_arm(&t, 1);
  int32_t prev = 32768, worst_step = 0;
  uint32_t first_down = 0, ran = 0;
  while (t.left_ms > 0) {
    int32_t g = sleeptimer_gain_q15(&t);
    CHECK(g <= prev, "the gain went up: %d after %d at %u ms", (int)g, (int)prev, (unsigned)ran);
    if (g < 32768 && !first_down) {
      first_down = ran;
    }
    if (prev - g > worst_step) {
      worst_step = prev - g;
    }
    prev = g;
    sleeptimer_tick(&t, 10);
    ran += 10;
  }
  CHECK(first_down == 15 * 60000u - SLEEP_FADE_MS + 10, "the fade began at %u ms", (unsigned)first_down);
  CHECK(worst_step < 400, "the fade has a jump of %d (of 32768) in 10 ms", (int)worst_step);

  /* choosing a step again starts it over; out-of-range steps are held to the ends */
  sleeptimer_arm(&t, 2);
  sleeptimer_tick(&t, 600000u);
  sleeptimer_arm(&t, 2);
  CHECK(t.left_ms == 30u * 60000u, "re-arming left %u ms", (unsigned)t.left_ms);
  sleeptimer_arm(&t, 99);
  CHECK(t.idx == SLEEP_STEPS - 1, "step 99 became %d", t.idx);
  sleeptimer_arm(&t, -5);
  CHECK(t.idx == 0, "step -5 became %d", t.idx);

  return checks_report("sleeptimer_test");
}
