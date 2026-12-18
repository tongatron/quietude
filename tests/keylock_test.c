/* SPDX-License-Identifier: GPL-3.0-only */
/* Key lock: REC held 2 s toggles it once per hold, a short press does nothing, and it survives the
 * millisecond counter wrapping. */
#include "check.h"
#include "ui/keylock.h"

int main(void) {
  keylock_t k;
  keylock_init(&k);
  CHECK(!k.on, "the lock starts on");

  for (uint32_t t = 1000; t < 1000 + KEYLOCK_HOLD_MS - 10; t += 10) {
    CHECK(!keylock_update(&k, 1, t), "toggled after %u ms", (unsigned)(t - 1000));
  }
  keylock_update(&k, 0, 4000);
  CHECK(!k.on, "a short press locked");

  int toggles = 0;
  uint32_t t0 = 10000, at = 0;
  for (uint32_t t = t0; t < t0 + 9000; t += 10) {
    if (keylock_update(&k, 1, t)) {
      toggles++;
      at = t - t0;
    }
  }
  CHECK(toggles == 1, "a long hold toggled %d times", toggles);
  CHECK(at >= KEYLOCK_HOLD_MS && at < KEYLOCK_HOLD_MS + 20, "the lock came after %u ms", (unsigned)at);
  CHECK(k.on, "the lock is not on");
  keylock_update(&k, 0, t0 + 9010);

  toggles = 0;
  for (uint32_t t = 30000; t < 33000; t += 10) toggles += keylock_update(&k, 1, t);
  keylock_update(&k, 0, 33010);
  CHECK(toggles == 1 && !k.on, "the second hold left it on=%d after %d toggles", k.on, toggles);

  keylock_init(&k);
  toggles = 0;
  uint32_t w0 = 0xFFFFFFFFu - 700u;
  for (uint32_t d = 0; d < 4000; d += 10) toggles += keylock_update(&k, 1, w0 + d);
  CHECK(toggles == 1 && k.on, "a hold across the wrap toggled %d times", toggles);
  /* any hold time: GLO held 1 s for max bright */
  keylock_init(&k);
  toggles = 0, at = 0;
  for (uint32_t t = 5000; t < 8000; t += 10) {
    if (keylock_update_ms(&k, 1, t, 1000u)) {
      toggles++, at = t - 5000;
    }
  }
  CHECK(toggles == 1 && k.on && at >= 1000 && at < 1020, "a 1 s hold: %d toggles after %u ms", toggles, (unsigned)at);
  keylock_update_ms(&k, 0, 8010, 1000u);
  toggles = 0;
  for (uint32_t t = 9000; t < 9900; t += 10) toggles += keylock_update_ms(&k, 1, t, 1000u);
  CHECK(toggles == 0 && k.on, "a 0.9 s hold toggled");
  return checks_report("keylock_test");
}
