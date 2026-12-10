// Physical memory allocator, for user processes,
// kernel stacks, page-table pages, and pipe buffers.
// Allocates whole 4096-byte pages.
//
// Task 1 (C, item 7): multi-core allocator, reference counts and superpages.
//   * One free list + lock per CPU, a shared "surplus" overflow list, and
//     cross-CPU stealing, so ordinary allocation/free does not contend on a
//     single global lock.
//   * A per-physical-page reference count (atomic add/sub, no global lock) so
//     copy-on-write fork (B) can share physical pages.  A page returns to a
//     free list only when its reference count drops to zero.
//   * kalloc_super()/kfree_super(): 2MB-aligned, physically contiguous pages
//     for the configurable-superpage tool (B).
//
// Interface contract (README.md §7):
//   kalloc()/kalloc_super() return memory with reference count 1, or 0.
//   kref_inc() returns the new count (or -1 for an invalid page).
//   kref_dec() returns the remaining count (or -1 for an invalid page); when
//   it reaches 0 the page is returned to a free list by kref_dec itself, so
//   callers must NOT call kfree() afterwards.
//   kref_get() returns the current count (or -1 for an invalid page).
//   kfree() releases one reference; it frees the page at zero (this keeps all
//   existing xv6 kfree() callers working).

#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "riscv.h"
#include "defs.h"

void freerange(void *pa_start, void *pa_end);

extern char end[]; // first address after kernel.
                   // defined by kernel.ld.

struct run {
  struct run *next;
};

// One free list and one lock per CPU.  A CPU normally allocates from and
// frees to its own list, so different CPUs do not contend on one lock.
struct kmem {
  struct spinlock lock;
  struct run *freelist;
  int count;
} kmem[NCPU];

// When a CPU accumulates a very large number of pages, its per-CPU lock
// becomes so hot that other CPUs starve while trying to steal.  Pages above
// LOCAL_MAX are moved in batches to this shared overflow list, so stealers
// touch a lock the hog visits only once per batch.
struct {
  struct spinlock lock;
  struct run *freelist;
} surplus;

// Per-physical-page reference count, shared by all CPUs.  Updated with atomic
// fetch-add/sub so the common kalloc/kfree paths never serialize on a global
// lock (that would defeat the per-CPU allocator on multi-core).  A page on a
// free list has rc == 0; a page mapped into N page tables has rc == N.
int refs_rc[(PHYSTOP - KERNBASE) / PGSIZE];

// A pool of 2MB-aligned, 2MB-contiguous blocks carved out of physical memory
// at boot and never handed to the ordinary allocator.  kalloc_super()/
// kfree_super() manage it.  The pool sits at the top of RAM so that the
// ordinary page range [end, superpool) stays dense.
#define NSUPERPAGES 8         // 8 * 2MB = 16MB reserved for superpages
static char *superpool;       // base of the reserved region
static uint64 superpool_used; // bitmap: bit i set => block i allocated
static struct spinlock superlock;

// Uncomment (or compile with -DKALLOC_SELFTEST) to run a boot-time check of
// the reference-count and superpage interfaces.
// #define KALLOC_SELFTEST 1

#define LOCAL_MAX    2048
#define MOVE_BATCH   128
#define REFILL_BATCH 32

// Physical page -> reference count index.
static int
refindex(uint64 pa)
{
  return (int)((pa - KERNBASE) / PGSIZE);
}

// True if pa is a 4KB page owned by the ordinary allocator.
static int
valid_page(void *pa)
{
  return (((uint64)pa % PGSIZE) == 0 && (char *)pa >= end &&
          (uint64)pa < (uint64)superpool);
}

void
kinit()
{
  for (int i = 0; i < NCPU; i++)
    initlock(&kmem[i].lock, "kmem");
  initlock(&surplus.lock, "kmem_surplus");
  initlock(&superlock, "kmem_super");

  superpool_used = 0;

  // Reserve the top NSUPERPAGES * 2MB of RAM for kalloc_super().  PHYSTOP and
  // KERNBASE are both 2MB aligned, so this base is 2MB aligned too.
  superpool = (char *)(PHYSTOP - (uint64)NSUPERPAGES * SUPERPAGE_SIZE);
  if ((uint64)superpool <= (uint64)end)
    panic("kinit: no room for superpage pool");

  freerange(end, superpool);

#ifdef KALLOC_SELFTEST
  // Temporary boot-time check of the reference-count and superpage interfaces.
  {
    void *p = kalloc();
    if (p == 0)
      panic("selftest: kalloc");
    int a = kref_inc(p); // 2
    int b = kref_get(p); // 2
    int c = kref_dec(p); // 1
    kfree(p);            // 0 -> returned to free list
    printk("kalloc selftest: refs inc=%d get=%d dec=%d\n", a, b, c);

    void *sp = kalloc_super();
    if (sp == 0 || ((uint64)sp % SUPERPAGE_SIZE) != 0)
      panic("selftest: superpage");
    ((char *)sp)[0] = 0x42;
    ((char *)sp)[SUPERPAGE_SIZE - 1] = 0x24;
    kfree_super(sp);
    printk("kalloc selftest: superpage %p 2MB-aligned rw OK\n", sp);
  }
#endif
}

void
freerange(void *pa_start, void *pa_end)
{
  char *p;
  p = (char *)PGROUNDUP((uint64)pa_start);
  for (; p + PGSIZE <= (char *)pa_end; p += PGSIZE) {
    // Start each page with ref = 1, then release it, so kfree()'s underflow
    // check holds uniformly during boot with no special case.
    refs_rc[refindex((uint64)p)] = 1;
    kfree(p);
  }
}

// Return a page whose reference count just reached zero to this CPU's free
// list, moving a batch to the shared surplus list if this CPU is hoarding.
static void
kfree_page(void *pa)
{
  struct run *r;
  struct run *head = 0, *tail = 0;

  memset(pa, 1, PGSIZE); // fill with junk to catch dangling refs
  r = (struct run *)pa;

  push_off();
  int id = cpuid();

  acquire(&kmem[id].lock);
  r->next = kmem[id].freelist;
  kmem[id].freelist = r;
  kmem[id].count++;

  // If this CPU now hoards a lot of pages, move a batch to the shared list.
  if (kmem[id].count > LOCAL_MAX) {
    head = kmem[id].freelist;
    tail = head;
    int n = 1;
    while (tail && tail->next && n < MOVE_BATCH) {
      tail = tail->next;
      n++;
    }
    if (head) {
      kmem[id].freelist = tail->next;
      tail->next = 0;
      kmem[id].count -= n;
    }
  }
  release(&kmem[id].lock);

  if (head) {
    acquire(&surplus.lock);
    tail->next = surplus.freelist;
    surplus.freelist = head;
    release(&surplus.lock);
  }

  pop_off();
}

// Free one page, decrementing its reference count.  The page only returns
// to a free list when the count reaches zero.
void
kfree(void *pa)
{
  if (!valid_page(pa))
    panic("kfree");

  // Atomic reference-count decrement: the page returns to a free list only
  // when the count reaches zero.  If other page tables still map it, stop.
  int ref = __sync_sub_and_fetch(&refs_rc[refindex((uint64)pa)], 1);
  if (ref < 0)
    panic("kfree: refcount underflow"); // double-free / free of unallocated
  if (ref > 0)
    return;

  kfree_page(pa);
}

// Allocate one 4096-byte page of physical memory.
// Returns 0 if the memory cannot be allocated.
void *
kalloc(void)
{
  struct run *r = 0;
  struct run *head = 0, *tail = 0;

  push_off();
  int id = cpuid();

  // 1) this CPU's own free list.
  acquire(&kmem[id].lock);
  r = kmem[id].freelist;
  if (r) {
    kmem[id].freelist = r->next;
    kmem[id].count--;
  }
  release(&kmem[id].lock);

  // 2) local empty: refill a small batch from the shared overflow list.
  if (r == 0) {
    int n = 0;
    acquire(&surplus.lock);
    head = surplus.freelist;
    if (head) {
      tail = head;
      n = 1;
      while (tail->next && n < REFILL_BATCH) {
        tail = tail->next;
        n++;
      }
      surplus.freelist = tail->next;
      tail->next = 0;
    }
    release(&surplus.lock);

    if (head) {
      r = head;
      if (r->next) {
        acquire(&kmem[id].lock);
        tail->next = kmem[id].freelist;
        kmem[id].freelist = r->next;
        kmem[id].count += n - 1;
        release(&kmem[id].lock);
        r->next = 0;
      }
    }
  }

  // 3) last resort: steal one page from another CPU.  Hold no lock while
  // acquiring the victim's lock, so two CPUs never deadlock.
  if (r == 0) {
    for (int i = 0; i < NCPU; i++) {
      if (i == id)
        continue;
      acquire(&kmem[i].lock);
      r = kmem[i].freelist;
      if (r) {
        kmem[i].freelist = r->next;
        if (kmem[i].count > 0)
          kmem[i].count--;
      }
      release(&kmem[i].lock);
      if (r)
        break;
    }
  }

  pop_off();

  if (r) {
    // A freshly allocated page has exactly one mapping/owner.  The page was
    // removed from a free list under that list's lock, so this store is
    // exclusive to us; no lock is needed.
    refs_rc[refindex((uint64)r)] = 1;
    memset((char *)r, 5, PGSIZE); // fill with junk
  }
  return (void *)r;
}

// Allocate a 2MB-aligned, physically contiguous page (a superpage).
// Returns 0 if none is available.  The contents are zeroed.
void *
kalloc_super(void)
{
  int idx = -1;

  acquire(&superlock);
  for (int i = 0; i < NSUPERPAGES; i++) {
    if ((superpool_used & (1UL << i)) == 0) {
      superpool_used |= (1UL << i);
      idx = i;
      break;
    }
  }
  release(&superlock);

  if (idx < 0)
    return 0;

  char *pa = superpool + (uint64)idx * SUPERPAGE_SIZE;
  memset(pa, 0, SUPERPAGE_SIZE);
  return pa;
}

// Free a superpage previously returned by kalloc_super().
void
kfree_super(void *pa)
{
  if (((uint64)pa % SUPERPAGE_SIZE) != 0 || (char *)pa < superpool ||
      (uint64)pa >= (uint64)superpool + (uint64)NSUPERPAGES * SUPERPAGE_SIZE)
    panic("kfree_super");

  int idx = (int)(((char *)pa - superpool) / SUPERPAGE_SIZE);

  acquire(&superlock);
  if ((superpool_used & (1UL << idx)) == 0)
    panic("kfree_super: not allocated");
  superpool_used &= ~(1UL << idx);
  release(&superlock);
}

// Increment a page's reference count: called when a new PTE starts sharing
// an already-mapped page (COW fork).  Returns the new count, or -1 if pa is
// not a live ordinary page.
int
kref_inc(void *pa)
{
  if (!valid_page(pa))
    return -1;

  // Atomic increment; detect use-after-free (count was 0) and overflow.
  int old = __sync_fetch_and_add(&refs_rc[refindex((uint64)pa)], 1);
  if (old <= 0) {
    // Undo the increment: the page is not allocated (or is already freed).
    __sync_fetch_and_sub(&refs_rc[refindex((uint64)pa)], 1);
    return -1;
  }
  if (old == 0x7fffffff) {
    __sync_fetch_and_sub(&refs_rc[refindex((uint64)pa)], 1);
    return -1;
  }
  return old + 1;
}

// Decrement a page's reference count and return the remaining count.  If the
// count reaches zero, kref_dec() itself returns the page to a free list (do
// not call kfree() afterwards).  Returns -1 for an invalid page.
int
kref_dec(void *pa)
{
  if (!valid_page(pa))
    return -1;

  int new = __sync_sub_and_fetch(&refs_rc[refindex((uint64)pa)], 1);
  if (new < 0) {
    // Underflow: undo and report the misuse to the caller.
    __sync_fetch_and_add(&refs_rc[refindex((uint64)pa)], 1);
    return -1;
  }
  if (new == 0)
    kfree_page(pa);
  return new;
}

// Current reference count of an ordinary page, or -1 if pa is invalid.
int
kref_get(void *pa)
{
  if (!valid_page(pa))
    return -1;

  // Statistics/query only: a lock-free snapshot is acceptable here.
  int n = __sync_fetch_and_add(&refs_rc[refindex((uint64)pa)], 0);
  return n > 0 ? n : -1;
}
