// Task 5 POC: executable tampering vs the load-time integrity check.
//
// 1. Copy this binary to "evil_copy" and try to exec it: unsigned image,
//    refused by exec().
// 2. Flip one text byte of the signed "cat" binary in place, then try to
//    exec it: signed name but changed contents, refused by exec().
//
// Both attempts print the exec return value; no page table is ever built
// for the rejected image.

#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/fcntl.h"
#include "user/user.h"

#define MAXIMG (256 * 1024)

static char *img;

static int
copy_file(const char *from, const char *to, int flip)
{
  int in, out, n, tot = 0;

  if ((in = open(from, O_RDONLY)) < 0)
    return -1;
  if ((out = open(to, O_CREATE | O_RDWR)) < 0) {
    close(in);
    return -1;
  }
  while ((n = read(in, img + tot, MAXIMG - tot)) > 0)
    tot += n;
  close(in);
  if (tot <= 128)
    return -1;
  if (flip)
    img[100] ^= 0xff; // flip one byte inside the loadable text
  if (write(out, img, tot) != tot) {
    close(out);
    return -1;
  }
  close(out);
  return tot;
}

int
main(void)
{
  printf("tamper POC start\n");

  if ((img = malloc(MAXIMG)) == 0) {
    printf("tamper: out of memory\n");
    exit(1);
  }

  printf("1) exec an unsigned copy of this program\n");
  if (copy_file("poc_tamper", "evil_copy", 0) < 0) {
    printf("tamper: copy failed\n");
    exit(1);
  }
  char *args[] = {"evil_copy", 0};
  int r = exec("evil_copy", args);
  printf("   exec(\"evil_copy\") returned %d (expected -1: not trusted)\n", r);

  printf("2) exec a signed binary after modifying one byte\n");
  if (copy_file("cat", "cat", 1) < 0) {
    printf("tamper: rewrite of cat failed\n");
    exit(1);
  }
  char *cargs[] = {"cat", 0};
  r = exec("cat", cargs);
  printf("   exec(\"cat\") returned %d (expected -1: hash mismatch)\n", r);

  printf("tamper POC done (system still running)\n");
  exit(0);
}
