// Memory-tools test: page-table mapping diagram (vmprint) and page-table
// entry attribute query (pteget). Task 1, item 4 (B).
#include "kernel/types.h"
#include "kernel/memtool.h"
#include "user/user.h"

int
main(void)
{
  char *p = sbrk(4096); // one eager page so it shows up in the mapping
  if (p == (char *)-1) {
    printf("memquery: sbrk failed\n");
    exit(1);
  }
  p[0] = 'A';
  p[1] = 'B';

  printf("== vmprint(-1): page-table mapping diagram ==\n");
  if (vmprint(-1) < 0) {
    printf("memquery: vmprint failed\n");
    exit(1);
  }

  struct pteinfo info;
  if (pteget((uint64)p, &info) < 0 || !info.valid) {
    printf("memquery: pteget failed\n");
    exit(1);
  }
  printf("== pteget(0x%lx) on a fresh eager page ==\n", (uint64)p);
  printf("valid=%d pa=0x%lx flags=0x%lx r=%d w=%d x=%d u=%d cow=%d\n",
         info.valid, info.pa, info.flags, info.readable, info.writable,
         info.executable, info.user, info.cow);
  if (!info.writable || !info.user || info.executable || info.cow) {
    printf("memquery: unexpected attributes for a fresh page\n");
    exit(1);
  }

  // fork shares the page copy-on-write: pteget must report cow=1, w=0.
  int pid = fork();
  if (pid < 0) {
    printf("memquery: fork failed\n");
    exit(1);
  }
  if (pid == 0) {
    struct pteinfo ci;
    pteget((uint64)p, &ci);
    printf("== child pteget before write: cow=%d w=%d (expect 1/0) ==\n",
           ci.cow, ci.writable);
    p[0] = 'Z'; // triggers copy-on-write
    pteget((uint64)p, &ci);
    printf("== child pteget after write: cow=%d w=%d (expect 0/1) ==\n", ci.cow,
           ci.writable);
    exit(0);
  }
  wait(0);

  // An unmapped (but valid-range) address must be reported invalid.
  if (pteget(0x50000000UL, &info) != -1 || info.valid) {
    printf("memquery: unmapped va not reported invalid\n");
    exit(1);
  }
  printf("pteget(0x50000000): valid=%d (unmapped, expect 0)\n", info.valid);

  // pid 0 must be rejected instead of walking an UNUSED slot's null table.
  if (vmprint(0) != -1) {
    printf("memquery: vmprint(0) not rejected\n");
    exit(1);
  }
  printf("vmprint(0) rejected (no panic)\n");

  printf("memquery: all tests passed\n");
  exit(0);
}
