#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

static int
wait_exp(int target, int limit)
{
  int start = uptime();
  while (timer(TIMER_EXPIRATIONS, 0) < target) {
    if (uptime() - start > limit)
      return -1;
  }
  return 0;
}

int
main(void)
{
  int c, c2, pid;

  printf("timer test start\n");

  if (timer(TIMER_ONESHOT, 5) < 0)
    printf("one-shot: start failed\n");
  if (wait_exp(1, 40) < 0)
    printf("one-shot: timeout\n");
  else
    printf("one-shot: expired, count=%d\n", timer(TIMER_EXPIRATIONS, 0));
  pause(2);
  printf("one-shot after pause: count=%d (expect 1)\n",
         timer(TIMER_EXPIRATIONS, 0));

  if (timer(TIMER_PERIODIC, 3) < 0)
    printf("periodic: start failed\n");
  if (wait_exp(3, 60) < 0)
    printf("periodic: timeout\n");
  else
    printf("periodic: count=%d\n", timer(TIMER_EXPIRATIONS, 0));
  timer(TIMER_STOP, 0);
  c = timer(TIMER_EXPIRATIONS, 0);
  pause(2);
  c2 = timer(TIMER_EXPIRATIONS, 0);
  printf("periodic after stop: %d -> %d (expect equal)\n", c, c2);

  pid = fork();
  if (pid < 0) {
    printf("fork failed\n");
  } else if (pid == 0) {
    timer(TIMER_PERIODIC, 2);
    if (wait_exp(2, 60) < 0)
      printf("child: timeout\n");
    else
      printf("child: periodic count=%d\n", timer(TIMER_EXPIRATIONS, 0));
    exit(0);
  } else {
    wait(0);
  }

  printf("timer test done\n");
  exit(0);
}
