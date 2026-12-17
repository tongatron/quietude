/* SPDX-License-Identifier: GPL-3.0-only */
/* Night mode: holding HOME toggles it once per hold, a touch lights the screen for 5 s, and it survives the
 * millisecond counter wrapping. */
#include "check.h"
#include "ui/night.h"

int main(void) {
  night_t n;
  night_init(&n);
  CHECK(night_lit(&n, 100), "the screen must be lit outside night mode");

  /* a short press of HOME does nothing */
  for (uint32_t t = 1000; t < 1000 + NIGHT_HOLD_MS - 10; t += 10) {
    CHECK(!night_home(&n, 1, t), "HOME toggled after %u ms", (unsigned)(t - 1000));
  }
  night_home(&n, 0, 3000);
  CHECK(!n.on, "a short press turned night mode on");

  /* a hold toggles exactly once, however long it lasts, and the screen goes dark at once */
  int toggles = 0;
  uint32_t t0 = 5000, at = 0;
  for (uint32_t t = t0; t < t0 + 6000; t += 10) {
    if (night_home(&n, 1, t)) {
      toggles++;
      at = t - t0;
    }
  }
  CHECK(toggles == 1, "a long hold toggled %d times", toggles);
  CHECK(at >= NIGHT_HOLD_MS && at < NIGHT_HOLD_MS + 20, "the toggle came after %u ms", (unsigned)at);
  CHECK(n.on, "night mode is not on after the hold");
  CHECK(!night_lit(&n, t0 + 6000), "the screen is lit in night mode with no touch");
  night_home(&n, 0, t0 + 6010);

  /* a touch lights it for exactly NIGHT_WAKE_MS */
  uint32_t t1 = 20000;
  night_touch(&n, t1);
  CHECK(night_lit(&n, t1), "a touch did not light the screen");
  CHECK(night_lit(&n, t1 + NIGHT_WAKE_MS - 1), "the screen went dark early");
  CHECK(!night_lit(&n, t1 + NIGHT_WAKE_MS), "the screen stayed lit");
  night_touch(&n, t1 + 3000); /* touching again extends it */
  CHECK(night_lit(&n, t1 + 3000 + NIGHT_WAKE_MS - 1), "a second touch did not extend the light");

  /* a second hold turns it off, and a touch outside night mode changes nothing */
  toggles = 0;
  for (uint32_t t = 40000; t < 43000; t += 10) {
    toggles += night_home(&n, 1, t);
  }
  night_home(&n, 0, 43010);
  CHECK(toggles == 1 && !n.on, "the second hold left night mode on=%d after %d toggles", n.on, toggles);
  CHECK(night_lit(&n, 50000), "the screen is dark outside night mode");
  night_touch(&n, 50000);
  CHECK(n.awake_until == 40000 + NIGHT_HOLD_MS, "a touch outside night mode moved the wake time");

  /* the millisecond counter wrapping in the middle of a hold and of a wake */
  night_init(&n);
  toggles = 0;
  uint32_t w0 = 0xFFFFFFFFu - 500u;
  for (uint32_t k = 0; k < 3000; k += 10) {
    toggles += night_home(&n, 1, w0 + k);
  }
  night_home(&n, 0, w0 + 3010);
  CHECK(toggles == 1 && n.on, "a hold across the wrap toggled %d times", toggles);
  night_touch(&n, 0xFFFFFFFFu - 100u);
  CHECK(night_lit(&n, 3000), "the wake did not survive the wrap");
  CHECK(!night_lit(&n, NIGHT_WAKE_MS), "the wake outlasted its time across the wrap");

  return checks_report("night_test");
}
