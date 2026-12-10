// Memory-tools test: shared read-only kernel-data snapshot (kshare). Task 1,
// item 4 (B). The kernel maps a one-page snapshot of system counters and the
// process table into this process; we read it directly and verify it is
// mapped read-only.
#include "kernel/types.h"
#include "kernel/memtool.h"
#include "user/user.h"

int
main(void)
{
  uint64 va = kshare(KSHARE_TYPE_SYSINFO);
  if (va != (uint64)KSHARE_VA) {
    printf("ksharet: kshare returned 0x%lx, expected 0x%lx\n", va,
           (uint64)KSHARE_VA);
    exit(1);
  }

  struct kshare_hdr *hdr = (struct kshare_hdr *)va;
  if (hdr->magic != KSHARE_MAGIC || hdr->version != KSHARE_VERSION ||
      hdr->type != KSHARE_TYPE_SYSINFO) {
    printf("ksharet: bad header (magic=0x%lx ver=%u type=%u)\n", hdr->magic,
           hdr->version, hdr->type);
    exit(1);
  }

  struct kshare_sysinfo *info = (struct kshare_sysinfo *)(va + sizeof(*hdr));
  printf("ksharet: ncpu=%lu nproc=%lu ticks=%lu seq=%lu\n", info->ncpu,
         info->nproc, info->ticks, hdr->seq);
  for (int i = 0; i < (int)info->nproc; i++) {
    printf("  proc[%d]: pid=%d state=%d sz=0x%lx name=%s\n", i,
           info->procs[i].pid, info->procs[i].state, info->procs[i].sz,
           info->procs[i].name);
  }

  if (info->nproc == 0) {
    printf("ksharet: snapshot is empty\n");
    exit(1);
  }

  // Verify via pteget that the snapshot is user-readable but not writable
  // (the kernel shares a read-only copy, so user space cannot corrupt it).
  struct pteinfo pi;
  if (pteget(va, &pi) < 0 || !pi.valid || !pi.user || pi.writable) {
    printf("ksharet: snapshot page is not read-only (valid=%d w=%d)\n",
           pi.valid, pi.writable);
    exit(1);
  }
  printf("ksharet: snapshot pte valid=%d w=%d u=%d (read-only, expected)\n",
         pi.valid, pi.writable, pi.user);

  if (kshareunmap() < 0) {
    printf("ksharet: kshareunmap failed\n");
    exit(1);
  }

  // A mapped kshare page must also be dropped on process exit and on exec,
  // before the old page table is freed.
  int pid = fork();
  if (pid < 0) {
    printf("ksharet: fork failed\n");
    exit(1);
  }
  if (pid == 0) {
    if (kshare(KSHARE_TYPE_SYSINFO) != (uint64)KSHARE_VA)
      exit(1);
    exit(0); // exit with the snapshot still mapped
  }
  int status;
  if (wait(&status) != pid || status != 0) {
    printf("ksharet: exit cleanup failed\n");
    exit(1);
  }
  printf("ksharet: exit cleanup ok\n");

  pid = fork();
  if (pid < 0) {
    printf("ksharet: fork failed\n");
    exit(1);
  }
  if (pid == 0) {
    if (kshare(KSHARE_TYPE_SYSINFO) != (uint64)KSHARE_VA)
      exit(1);
    char *argv[] = {"echo", "ksharet: kshare+exec ok", 0};
    exec("/echo", argv);
    exit(1);
  }
  if (wait(&status) != pid || status != 0) {
    printf("ksharet: kshare+exec cleanup failed\n");
    exit(1);
  }
  printf("ksharet: kshare+exec cleanup ok\n");

  printf("ksharet: all tests passed\n");
  exit(0);
}
