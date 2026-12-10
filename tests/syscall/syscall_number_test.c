#include <stdio.h>

#include "kernel/types.h"
#include "kernel/syscall_dispatch.h"

_Static_assert(sizeof(uint64) == 8, "the host test requires a 64-bit uint64");

static uint64
mock_handler(void)
{
  return 0;
}

int
main(void)
{
  // These slots belong only to this synthetic table.
  enum { first_slot = 30, last_slot = 32 };
  const struct syscall_entry table[] = {
    [first_slot] = {mock_handler, "first"},
    [last_slot] = {mock_handler, "last"},
  };
  const uint64 count = sizeof(table) / sizeof(table[0]);
  const struct {
    const char *name;
    uint64 number;
    int expected;
  } cases[] = {
    {"zero", 0, 0},
    {"registered slot", first_slot, 1},
    {"empty slot", first_slot + 1, 0},
    {"last registered slot", last_slot, 1},
    {"table length", count, 0},
    {"high bits in synthetic input", (1ULL << 40) | first_slot, 0},
  };

  for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
    if (syscall_number_valid(cases[i].number, table, count) != cases[i].expected) {
      fprintf(stderr, "syscall_number_test: FAIL (%s)\n", cases[i].name);
      return 1;
    }
  }
  puts("syscall_number_test: PASS (6 cases)");
  return 0;
}
