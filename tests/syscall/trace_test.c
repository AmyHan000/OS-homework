#include "tests/syscall/syscall_test.h"
#include "kernel/syscall.h"

static const char test[] = "trace_test";

static void
control_child(int gate[2])
{
  char token;

  close(gate[1]);
  if (read(gate[0], &token, 1) != 1 || token != 'G' || close(gate[0]) != 0 ||
      getpid() <= 0 || close(-1) != -1)
    exit(1);
  exit(41);
}

static int
run_trace_child(void)
{
  int child = fork();

  if (child == 0) {
    char *args[] = {"trace_test", "--exec-child", 0};

    exec("/trace_test", args);
    exit(1);
  }
  return child;
}

int
main(int argc, char *argv[])
{
  int gate[2], parent, control, inherited;
  int enabled, invalid, identified, badclose, sent, closed;
  int control_status = -1, inherited_status = -1;
  int pid, status;
  const uint64 mask = (1UL << SYS_getpid) | (1UL << SYS_close) |
                      (1UL << SYS_exec) | (1UL << SYS_exit);

  if (argc == 2 && strcmp(argv[1], "--exec-child") == 0)
    exit(getpid() > 0 ? 37 : 1);
  if (argc != 1)
    fail(test, "unexpected arguments");

  parent = getpid();
  if (pipe(gate) < 0)
    fail(test, "create control gate");
  control = fork();
  if (control < 0)
    fail(test, "fork control child");
  if (control == 0)
    control_child(gate);
  close(gate[0]);

  enabled = trace(mask);
  invalid = trace(1UL << 0); // bit 0 is never a valid syscall number
  identified = getpid();
  badclose = close(-1);
  sent = write(gate[1], "G", 1);
  closed = close(gate[1]);
  inherited = run_trace_child();

  while ((pid = wait(&status)) > 0) {
    if (pid == control)
      control_status = status;
    if (pid == inherited)
      inherited_status = status;
  }
  if (trace(0) != 0 || getpid() != parent || close(-1) != -1)
    fail(test, "disable tracing and call getpid/close");
  if (enabled != 0 || invalid != -1 || identified != parent || badclose != -1 ||
      sent != 1 || closed != 0)
    fail(test, "trace configuration or parent system call results");
  if (inherited < 0 || control_status != 41 || inherited_status != 37)
    fail(test, "control and exec child exit status");

  // The host verifies the actual kernel trace lines against these PIDs.
  printf("%s: PASS (traced=%d inherited=%d control=%d)\n",
         test, parent, inherited, control);
  exit(0);
}
