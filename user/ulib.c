#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/fcntl.h"
#include "kernel/riscv.h"
#include "kernel/vm.h"
#include "user/user.h"

// Task 5: stack-smashing protection for user programs.
uint64 __stack_chk_guard = 0x9e3779b97f4a7c15UL;

void
__stack_chk_fail(void)
{
  // write() rather than printf(): ulib also links into programs (forktest)
  // that do not pull in printf.o.
  static const char msg[] =
    "stack smashing detected (canary corrupted), process aborted\n";
  write(1, msg, sizeof(msg) - 1);
  exit(-1);
}

//
// wrapper so that it's OK if main() does not call exit().
// Task 5: randomize the user stack canary per exec before main() runs.  start
// itself is compiled without a canary, so changing the guard here is safe.
//
// U-mode cycle/time counters; scounteren/mcounteren are enabled by the kernel.
static inline uint64
urdcycle(void)
{
  uint64 x;
  asm volatile("csrr %0, 0xc00" : "=r"(x));
  return x;
}

static inline uint64
urdtime(void)
{
  uint64 x;
  asm volatile("csrr %0, 0xc01" : "=r"(x));
  return x;
}

__attribute__((no_stack_protector)) void
start(int argc, char **argv)
{
  int r;
  uint64 seed = urdcycle() ^ (urdtime() << 17) ^ ((uint64)&r << 7) ^
                ((uint64)argc << 3) ^ (uint64)argv;
  extern int main(int argc, char **argv);

  // Task 5: seed the canary without a syscall, so "trace all" does not see
  // an ordering-disturbing rng call before main().
  seed ^= seed >> 33;
  seed *= 0xff51afd7ed558ccdUL;
  seed ^= seed >> 33;
  __stack_chk_guard = seed | 1;

  r = main(argc, argv);
  exit(r);
}

char *
strcpy(char *s, const char *t)
{
  char *os;

  os = s;
  while ((*s++ = *t++) != 0)
    ;
  return os;
}

int
strcmp(const char *p, const char *q)
{
  while (*p && *p == *q)
    p++, q++;
  return (uchar)*p - (uchar)*q;
}

uint
strlen(const char *s)
{
  int n;

  for (n = 0; s[n]; n++)
    ;
  return n;
}

void *
memset(void *dst, int c, uint n)
{
  char *cdst = (char *)dst;
  int i;
  for (i = 0; i < n; i++) {
    cdst[i] = c;
  }
  return dst;
}

char *
strchr(const char *s, char c)
{
  for (; *s; s++)
    if (*s == c)
      return (char *)s;
  return 0;
}

char *
gets(char *buf, int max)
{
  int i, cc;
  char c;

  for (i = 0; i + 1 < max;) {
    cc = read(0, &c, 1);
    if (cc < 1)
      break;
    buf[i++] = c;
    if (c == '\n' || c == '\r')
      break;
  }
  buf[i] = '\0';
  return buf;
}

int
stat(const char *n, struct stat *st)
{
  int fd;
  int r;

  fd = open(n, O_RDONLY);
  if (fd < 0)
    return -1;
  r = fstat(fd, st);
  close(fd);
  return r;
}

int
atoi(const char *s)
{
  int n;

  n = 0;
  while ('0' <= *s && *s <= '9')
    n = n * 10 + *s++ - '0';
  return n;
}

void *
memmove(void *vdst, const void *vsrc, int n)
{
  char *dst;
  const char *src;

  dst = vdst;
  src = vsrc;
  if (src > dst) {
    while (n-- > 0)
      *dst++ = *src++;
  } else {
    dst += n;
    src += n;
    while (n-- > 0)
      *--dst = *--src;
  }
  return vdst;
}

int
memcmp(const void *s1, const void *s2, uint n)
{
  const char *p1 = s1, *p2 = s2;
  while (n-- > 0) {
    if (*p1 != *p2) {
      return *p1 - *p2;
    }
    p1++;
    p2++;
  }
  return 0;
}

void *
memcpy(void *dst, const void *src, uint n)
{
  return memmove(dst, src, n);
}

char *
sbrk(int n)
{
  return sys_sbrk(n, SBRK_EAGER);
}

char *
sbrklazy(int n)
{
  return sys_sbrk(n, SBRK_LAZY);
}
