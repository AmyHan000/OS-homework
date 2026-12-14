// Task 5 POC: resource leaks in xv6.
//
// Three leaks that an untrusted process (or a buggy program) can trigger:
//   1. sbrk without a matching shrink: the process keeps growing until the
//      physical allocator is exhausted;
//   2. open() without close(): the per-process file-descriptor table (NOFILE)
//      fills up and further opens fail;
//   3. fork() children that exit but are never wait()ed: they stay zombies
//      (ZOMBIE) in the process table, and fork eventually fails (NPROC).
// Every mode also shows that exiting/reaping releases the resource, so the
// leak is bounded by the lifetime of the leaking process.

#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/fcntl.h"
#include "kernel/param.h"
#include "kernel/riscv.h"
#include "user/user.h"

#define MAX_SBRK_PAGES 40000

static void
leak_sbrk(void)
{
  int pages = 0;

  while (pages < MAX_SBRK_PAGES) {
    if (sbrk(PGSIZE) == SBRK_ERROR)
      break;
    pages++;
  }
  printf("poc_leak[sbrk]: allocated %d pages (%d KB) without freeing; "
         "next sbrk failed\n",
         pages, pages * 4);
  printf("poc_leak[sbrk]: the pages stay mapped until this process exits\n");
}

static void
leak_fd(void)
{
  int fds[64];
  int n = 0;

  while (n < 64) {
    fds[n] = open("README", O_RDONLY);
    if (fds[n] < 0)
      break;
    n++;
  }
  printf("poc_leak[fd]: opened %d descriptors without closing; next open "
         "failed (NOFILE=%d)\n",
         n, NOFILE);
  for (int i = 0; i < n; i++)
    close(fds[i]);
  int fd = open("README", O_RDONLY);
  printf("poc_leak[fd]: after close() cleanup, open() works again (fd=%d)\n",
         fd);
  if (fd >= 0)
    close(fd);
}

// Show the mitigation: with per-process quotas a leak is bounded.
static void
leak_limit(void)
{
  perm(PERM_SETMEMLIMIT, 1024 * 1024);
  perm(PERM_SETFDLIMIT, 4);
  printf("poc_leak[limit]: quota mem=1 MB, fd=4\n");
  leak_sbrk();
  leak_fd();
}

static void
leak_zombie(void)
{
  int n = 0;
  int reaped = 0;

  while (n < NPROC + 8) {
    int pid = fork();
    if (pid < 0)
      break;
    if (pid == 0)
      exit(0); // child dies, parent never waits: becomes a zombie
    n++;
  }
  // Non-blocking wait would be ideal; xv6 wait() blocks, so the children are
  // already exited.  Reap them and recount.
  while (wait(0) >= 0)
    reaped++;
  printf("poc_leak[zombie]: forked %d children without wait(); fork then "
         "failed (NPROC=%d)\n",
         n, NPROC);
  printf("poc_leak[zombie]: wait() reaped %d zombies; the table has room "
         "again\n",
         reaped);
}

int
main(int argc, char **argv)
{
  if (argc < 2) {
    printf("usage: poc_leak sbrk|fd|zombie|all\n");
    exit(1);
  }
  if (strcmp(argv[1], "sbrk") == 0 || strcmp(argv[1], "all") == 0)
    leak_sbrk();
  if (strcmp(argv[1], "fd") == 0 || strcmp(argv[1], "all") == 0)
    leak_fd();
  if (strcmp(argv[1], "zombie") == 0 || strcmp(argv[1], "all") == 0)
    leak_zombie();
  if (strcmp(argv[1], "limit") == 0)
    leak_limit();
  printf("poc_leak: done\n");
  exit(0);
}
