/* SPDX-License-Identifier: GPL-3.0-only */
/* A tiny test harness: CHECK counts, prints what failed, and the test's main returns non-zero. */
#ifndef QUIETUDE_CHECK_H
#define QUIETUDE_CHECK_H
#include <stdio.h>

static int checks_run, checks_failed;

#define CHECK(cond, ...)   \
  do {                     \
    checks_run++;          \
    if (!(cond)) {         \
      checks_failed++;     \
      printf("  FAIL  ");  \
      printf(__VA_ARGS__); \
      printf("\n");        \
    }                      \
  } while (0)

static int checks_report(const char *name) {
  printf("%s: %d checks, %d failed\n", name, checks_run, checks_failed);
  return checks_failed ? 1 : 0;
}

#endif
