#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "spinlock.h"
#include "proc.h"
#include "defs.h"
#include "fs.h"
#include "sleeplock.h"
#include "file.h"
#include "elf.h"
#include "trusted.h"
#include "crypto.h"
#include "tweetnacl.h"

static int loadseg(pde_t *, uint64, struct inode *, uint, uint);

// Task 5: static executable-load integrity check.
// Hash the whole on-disk image (caller holds ip->lock) and compare it with
// the build-time table in trusted.h.  Any tampering with a signed binary,
// and any unsigned binary, is refused before a page table is allocated.
// Because ip->lock is held across hash and load, no concurrent writer can
// change the file in between (no TOCTOU).
static int
image_trusted(struct inode *ip, char *path)
{
  char *base = path;
  uchar buf[512];
  uchar h[64];
  sha512_ctx ctx;
  uint off = 0;

  for (char *s = path; *s; s++)
    if (*s == '/')
      base = s + 1;

  // Streaming SHA-512: the file can be much larger than one page, and this
  // collision-resistant digest replaces the old FNV-1a check.
  sha512_init(&ctx);
  while (off < ip->size) {
    uint m = ip->size - off;
    if (m > sizeof(buf))
      m = sizeof(buf);
    if (readi(ip, 0, (uint64)buf, off, m) != m)
      return -1;
    sha512_update(&ctx, buf, m);
    off += m;
  }
  sha512_final(&ctx, h);

  for (int i = 0; i < ntrusted; i++) {
    if (strncmp(base, trusted_imgs[i].name, 64) == 0) {
      // crypto_sign_open copies the whole signed message (signature ||
      // digest) into m, so m must hold 128 bytes, not just the digest.
      uchar m[128];
      unsigned long long mlen;

      // Task 5: constant-time comparison from the Rust component, so the
      // rejection path does not leak how many digest bytes matched.
      if (!rust_ct_eq(h, trusted_imgs[i].hash, 64))
        return -1; // file content differs from the signed digest

      // Ed25519 signature over the table's digest, made with the per-build
      // private key at build time.  Modifying a binary or its table entry
      // without that key cannot produce a valid signature.
      if (crypto_sign_open(m, &mlen, trusted_imgs[i].signed_hash, 128,
                           trusted_pk) != 0 ||
          mlen != 64 || !rust_ct_eq(m, trusted_imgs[i].hash, 64))
        return -1;
      return 0;
    }
  }
  return -1;
}

// map ELF permissions to PTE permission bits.
int
flags2perm(int flags)
{
  int perm = 0;
  if (flags & 0x1)
    perm = PTE_X;
  if (flags & 0x2)
    perm |= PTE_W;
  return perm;
}

//
// the implementation of the exec() system call
//
int
kexec(char *path, char **argv)
{
  char *s, *last;
  int i, off;
  uint64 argc, sz = 0, sp, ustack[MAXARG], stackbase;
  struct elfhdr elf;
  struct inode *ip;
  struct proghdr ph;
  pagetable_t pagetable = 0, oldpagetable;
  struct proc *p = myproc();

  begin_op();

  // Open the executable file.
  if ((ip = namei(path)) == 0) {
    end_op();
    return -1;
  }
  ilock(ip);

  // Read the ELF header.
  if (readi(ip, 0, (uint64)&elf, 0, sizeof(elf)) != sizeof(elf))
    goto bad;

  // Is this really an ELF file?
  if (elf.magic != ELF_MAGIC)
    goto bad;

  // Task 5 DAC: executing requires read+execute permission (root bypasses).
  if (inodeperm(ip, IACC_R | IACC_X) < 0) {
    iunlockput(ip);
    end_op();
    return -1;
  }

  // Task 5: refuse unsigned or tampered executables.
  if (image_trusted(ip, path) < 0) {
    printk("exec: integrity check failed for %s\n", path);
    goto bad;
  }

  if ((pagetable = proc_pagetable(p)) == 0)
    goto bad;

  // Load program into memory.
  for (i = 0, off = elf.phoff; i < elf.phnum; i++, off += sizeof(ph)) {
    if (readi(ip, 0, (uint64)&ph, off, sizeof(ph)) != sizeof(ph))
      goto bad;
    if (ph.type != ELF_PROG_LOAD)
      continue;
    if (ph.memsz < ph.filesz)
      goto bad;
    if (ph.vaddr + ph.memsz < ph.vaddr)
      goto bad;
    if (ph.vaddr % PGSIZE != 0)
      goto bad;
    // Task 5 W^X: refuse a segment that is both writable and executable.
    if ((ph.flags & 0x3) == 0x3)
      goto bad;
    uint64 sz1;
    if ((sz1 = uvmalloc(pagetable, sz, ph.vaddr + ph.memsz,
                        flags2perm(ph.flags))) == 0)
      goto bad;
    sz = sz1;
    if (loadseg(pagetable, ph.vaddr, ip, ph.off, ph.filesz) < 0)
      goto bad;
  }
  iunlockput(ip);
  end_op();
  ip = 0;

  p = myproc();
  uint64 oldsz = p->sz;

  // Allocate some pages at the next page boundary.
  // Make the first inaccessible as a stack guard.
  // Use the rest as the user stack.
  sz = PGROUNDUP(sz);

  // Task 5: randomize the gap between the program image and the stack so the
  // stack address is not predictable (user-space ASLR).
  uchar rnd[8];
  uint64 gap = 0;
  krandom_bytes(rnd, sizeof(rnd));
  for (int i = 0; i < (int)sizeof(rnd); i++)
    gap = (gap << 8) | rnd[i];
  gap = (gap % 32) * PGSIZE;
  sz += gap;

  uint64 sz1;
  if ((sz1 = uvmalloc(pagetable, sz, sz + (USERSTACK + 1) * PGSIZE, PTE_W)) ==
      0)
    goto bad;
  sz = sz1;
  uvmclear(pagetable, sz - (USERSTACK + 1) * PGSIZE);
  sp = sz;
  stackbase = sp - USERSTACK * PGSIZE;

  // Copy argument strings into new stack, remember their
  // addresses in ustack[].
  for (argc = 0; argv[argc]; argc++) {
    sp -= strlen(argv[argc]) + 1;
    sp -= sp % 16; // riscv sp must be 16-byte aligned
    if (sp < stackbase)
      goto bad;
    if (copyout(pagetable, sz, sp, argv[argc], strlen(argv[argc]) + 1) < 0)
      goto bad;
    ustack[argc] = sp;
  }
  ustack[argc] = 0;

  // push a copy of ustack[], the array of argv[] pointers.
  sp -= (argc + 1) * sizeof(uint64);
  sp -= sp % 16;
  if (sp < stackbase)
    goto bad;
  if (copyout(pagetable, sz, sp, (char *)ustack, (argc + 1) * sizeof(uint64)) <
      0)
    goto bad;

  // a0 and a1 contain arguments to user main(argc, argv)
  // argc is returned via the system call return
  // value, which goes in a0.
  p->trapframe->a1 = sp;

  // Save program name for debugging.  The bounds-checked copy comes from the
  // Rust security component (memory-safe replacement for a hand-written
  // string routine).
  for (last = s = path; *s; s++)
    if (*s == '/')
      last = s + 1;
  rust_safe_copy((uchar *)p->name, sizeof(p->name), (const uchar *)last,
                 strlen(last));

  // Commit to the user image.
  oldpagetable = p->pagetable;
  p->pagetable = pagetable;
  p->sz = sz;
  p->trapframe->epc = elf.entry; // initial program counter = ulib.c:start()
  p->trapframe->sp = sp;         // initial stack pointer
  proc_freepagetable(oldpagetable, oldsz);

  return argc; // this ends up in a0, the first argument to main(argc, argv)

bad:
  if (pagetable)
    proc_freepagetable(pagetable, sz);
  if (ip) {
    iunlockput(ip);
    end_op();
  }
  return -1;
}

// Load an ELF program segment into pagetable at virtual address va.
// va must be page-aligned
// and the pages from va to va+sz must already be mapped.
// Returns 0 on success, -1 on failure.
static int
loadseg(pagetable_t pagetable, uint64 va, struct inode *ip, uint offset,
        uint sz)
{
  uint i, n;
  uint64 pa;

  for (i = 0; i < sz; i += PGSIZE) {
    pa = walkaddr(pagetable, va + i);
    if (pa == 0)
      panic("loadseg: address should exist");
    if (sz - i < PGSIZE)
      n = sz - i;
    else
      n = PGSIZE;
    if (readi(ip, 0, (uint64)pa, offset + i, n) != n)
      return -1;
  }

  return 0;
}
