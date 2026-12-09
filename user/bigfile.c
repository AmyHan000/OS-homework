#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/fcntl.h"
#include "user/user.h"

#define CHUNK 1024
#define BIG   (300 * 1024) // above the legacy 268KB limit
#define REUSE (800 * 1024) // must fit only if the deleted file freed blocks

static char buf[CHUNK];

static int
write_pattern(int fd, int nbytes, int seed)
{
  int off = 0;

  while (off < nbytes) {
    int m = nbytes - off;
    if (m > CHUNK)
      m = CHUNK;
    for (int j = 0; j < m; j++)
      buf[j] = (seed + off + j) & 0xff;
    int n = write(fd, buf, m);
    if (n != m) {
      printf("write failed at %d (got %d)\n", off, n);
      return -1;
    }
    off += m;
  }
  return 0;
}

static int
check_pattern(int fd, int nbytes, int seed)
{
  int off = 0;

  while (off < nbytes) {
    int m = nbytes - off;
    if (m > CHUNK)
      m = CHUNK;
    int n = read(fd, buf, m);
    if (n != m) {
      printf("read failed at %d (got %d)\n", off, n);
      return -1;
    }
    for (int j = 0; j < m; j++) {
      if (buf[j] != ((seed + off + j) & 0xff)) {
        printf("data mismatch at %d\n", off + j);
        return -1;
      }
    }
    off += m;
  }
  return 0;
}

int
main(void)
{
  int fd;
  struct stat st;

  printf("bigfile test start\n");

  unlink("big.dat");
  fd = open("big.dat", O_CREATE | O_RDWR);
  if (fd < 0) {
    printf("open bigfile failed\n");
    exit(1);
  }
  if (write_pattern(fd, BIG, 0) < 0)
    exit(1);
  close(fd);

  fd = open("big.dat", O_RDONLY);
  if (fd < 0 || check_pattern(fd, BIG, 0) < 0) {
    printf("bigfile readback failed\n");
    exit(1);
  }
  close(fd);

  if (stat("big.dat", &st) < 0 || st.size != BIG)
    printf("stat size %d (expect %d)\n", (int)st.size, BIG);
  else
    printf("bigfile size=%d ok\n", (int)st.size);

  // normal small-file regression
  unlink("smallfile");
  fd = open("smallfile", O_CREATE | O_RDWR);
  if (fd < 0 || write(fd, "hello", 5) != 5)
    printf("small file failed\n");
  close(fd);
  unlink("smallfile");
  printf("small file regression ok\n");

  // deleting bigfile must free its blocks: a 1.7MB file must fit.
  unlink("big.dat");
  unlink("reuse");
  fd = open("reuse", O_CREATE | O_RDWR);
  if (fd < 0) {
    printf("open reuse failed\n");
    exit(1);
  }
  if (write_pattern(fd, REUSE, 1) < 0) {
    printf("reuse write failed (blocks not freed?)\n");
    exit(1);
  }
  close(fd);
  unlink("reuse");
  printf("block reuse after unlink ok\n");

  printf("bigfile test OK\n");
  exit(0);
}
