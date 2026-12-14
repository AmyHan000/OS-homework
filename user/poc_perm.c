// Task 5 POC: permissions, DAC, and resource limits.
//
// Covers:
//   - CAP_ADMIN gates kernel audit surfaces (kcheck, backtrace, setmlfq,
//     mknod) and cannot be regained after DROPCAP;
//   - kill is limited to the same uid unless the caller has CAP_ADMIN;
//   - DAC: inode mode/uid is enforced by open/create/unlink/exec;
//   - rng and encrypted files are user services (no capability required);
//   - memory/fd limits (perm SETMEMLIMIT / SETFDLIMIT).
// Run directly (root) or via `setpriv -u 100 poc_perm`.

#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/fcntl.h"
#include "kernel/param.h"
#include "kernel/riscv.h"
#include "user/user.h"

static int fails;

static void
check(const char *what, int cond, int expect)
{
  if (cond != expect) {
    printf("  FAIL %s: got %d, expected %d\n", what, cond, expect);
    fails++;
  } else {
    printf("  ok   %s = %d\n", what, cond);
  }
}

int
main(void)
{
  uchar buf[16];
  uint64 uid = perm(PERM_GETUID, 0);
  uint64 caps = perm(PERM_GETCAPS, 0);
  int fd;

  printf("poc_perm: uid=%d caps=0x%lx\n", (int)uid, caps);

  if (caps == CAP_ALL) {
    printf("poc_perm: privileged start\n");
    check("kcheck with CAP_ADMIN", kcheck(), 0);
    fd = encopen("perm.dat", O_CREATE | O_RDWR, "pw");
    check("encopen as root", fd >= 0 ? 0 : -1, 0);
    if (fd >= 0)
      close(fd);
    check("rng is unprivileged", rng(buf, sizeof(buf)), (int)sizeof(buf));
    check("backtrace with CAP_ADMIN", backtrace(), 0);
    check("setmlfq with CAP_ADMIN", setmlfq(0), 0);
    int dv = mknod("permdev", 1, 0);
    check("mknod with CAP_ADMIN", dv, 0);
    if (dv == 0)
      unlink("permdev");

    // Cross-uid kill: the child drops CAP_ADMIN, lowers its uid, then tries
    // to kill this root parent; kkill must refuse.
    int ppid = getpid();
    int kp = fork();
    if (kp == 0) {
      perm(PERM_DROPCAP, CAP_ALL);
      perm(PERM_SETUID, 100);
      int r = kill(ppid);
      printf("  child(uid 100): kill(root parent) = %d\n", r);
      exit(r == -1 ? 0 : 1);
    }
    int kst = -1;
    wait(&kst);
    check("cross-uid kill denied", kst, 0);

    // Root-private file for the DAC tests (mode 0640, owner root).
    fd = open("dacsecret", O_CREATE | O_RDWR);
    if (fd >= 0) {
      write(fd, "root-only", 9);
      close(fd);
    }

    check("setuid(100) as root", (int)perm(PERM_SETUID, 100), 100);
    check("setuid(0) after drop", (int)perm(PERM_SETUID, 0), -1);
  } else {
    printf("poc_perm: unprivileged start\n");
    check("kcheck without CAP_ADMIN", kcheck(), -1);
    check("backtrace without CAP_ADMIN", backtrace(), -1);
    check("setmlfq without CAP_ADMIN", setmlfq(0), -1);
    check("mknod without CAP_ADMIN", mknod("permdev", 1, 0), -1);
    check("setuid(0) from non-root", (int)perm(PERM_SETUID, 0), -1);
  }

  check("drop CAP_ALL", (int)perm(PERM_DROPCAP, CAP_ALL), 0);
  check("caps after drop", (int)perm(PERM_GETCAPS, 0), 0);
  check("kcheck after cap drop", kcheck(), -1);
  check("backtrace after cap drop", backtrace(), -1);
  check("setmlfq after cap drop", setmlfq(0), -1);
  check("mknod after cap drop", mknod("permdev2", 1, 0), -1);

  // rng and encrypted files are user services, not capabilities.
  check("rng after drop", rng(buf, sizeof(buf)), (int)sizeof(buf));

  // DAC: root's 0640 file is neither readable nor writable by uid 100.
  check("read root-private file", open("dacsecret", O_RDONLY), -1);
  check("write root-private file", open("dacsecret", O_WRONLY), -1);
  check("create in / (no write)", open("denied", O_CREATE | O_RDWR), -1);
  check("unlink root file (no write)", unlink("dacsecret"), -1);

  // /tmp is 0777: an unprivileged process may create and use its own files.
  fd = open("/tmp/plain", O_CREATE | O_RDWR);
  check("create own file in /tmp", fd >= 0 ? 0 : -1, 0);
  if (fd >= 0) {
    write(fd, "hello", 5);
    close(fd);
    fd = open("/tmp/plain", O_RDONLY);
    check("read own file in /tmp", fd >= 0 ? 0 : -1, 0);
    if (fd >= 0)
      close(fd);
    check("unlink own file in /tmp", unlink("/tmp/plain"), 0);
  }

  fd = encopen("/tmp/enc-perm", O_CREATE | O_RDWR, "pw");
  check("encopen own /tmp file", fd >= 0 ? 0 : -1, 0);
  if (fd >= 0) {
    check("encwrite own file", encwrite(fd, "secret", 6), 0);
    int n = encread(fd, buf, sizeof(buf));
    check("encread own file length", n, 6);
    close(fd);
  }

  // Resource limits.
  check("setmemlimit", (int)perm(PERM_SETMEMLIMIT, 1024 * 1024), 0);
  check("setfdlimit", (int)perm(PERM_SETFDLIMIT, 4), 4);
  int pages = 0;
  while (pages < 10000 && sbrk(PGSIZE) != SBRK_ERROR)
    pages++;
  check("memory limit stops sbrk", pages < 10000, 1);
  printf("  sbrk stopped after %d pages under the 1 MB limit\n", pages);
  check("reset memlimit", (int)perm(PERM_SETMEMLIMIT, 0), 0);
  check("reset fdlimit", (int)perm(PERM_SETFDLIMIT, 0), 16);

  // fork() inherits the reduced credentials.
  int pid = fork();
  if (pid == 0) {
    int c = perm(PERM_GETCAPS, 0) == 0 && kcheck() == -1;
    printf("  child: inherited caps=0x%lx, kcheck=%d\n",
           (uint64)(uint)perm(PERM_GETCAPS, 0), kcheck());
    exit(c ? 0 : 1);
  }
  int st = -1;
  wait(&st);
  check("child inherited no caps", st, 0);

  printf("poc_perm: %s (%d check(s) failed)\n", fails ? "FAILED" : "PASS",
         fails);
  exit(fails ? 1 : 0);
}
