#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/fcntl.h"
#include "user/user.h"

static void
cleanup(void)
{
  unlink("link");
  unlink("abs");
  unlink("dangling");
  unlink("loop1");
  unlink("loop2");
  unlink("rootlink");
  unlink("d/link");
  unlink("d/f");
  unlink("d");
  unlink("target");
}

static int
read5(const char *path, const char *want)
{
  char buf[8];
  int fd = open(path, O_RDONLY);
  if (fd < 0)
    return -1;
  int n = read(fd, buf, 5);
  close(fd);
  if (n != 5 || memcmp(buf, want, 5) != 0)
    return -1;
  return 0;
}

int
main(void)
{
  int fd;

  printf("symlink test start\n");
  cleanup();

  fd = open("target", O_CREATE | O_RDWR);
  if (fd < 0 || write(fd, "hello", 5) != 5) {
    printf("create target failed\n");
    exit(1);
  }
  close(fd);

  if (symlink("target", "link") < 0)
    printf("symlink relative failed\n");
  if (read5("link", "hello") < 0)
    printf("open via relative link failed\n");
  else
    printf("relative link ok\n");

  if (symlink("/target", "abs") < 0)
    printf("symlink absolute failed\n");
  if (read5("abs", "hello") < 0)
    printf("open via absolute link failed\n");
  else
    printf("absolute link ok\n");

  fd = open("link", O_RDONLY | O_NOFOLLOW);
  if (fd >= 0) {
    printf("O_NOFOLLOW followed link (bad)\n");
    close(fd);
  } else {
    printf("O_NOFOLLOW on link ok\n");
  }

  fd = open("target", O_RDONLY | O_NOFOLLOW);
  if (fd < 0) {
    printf("O_NOFOLLOW on regular file failed\n");
  } else {
    close(fd);
    printf("O_NOFOLLOW on regular file ok\n");
  }

  // relative links resolve from the link's parent directory
  mkdir("d");
  fd = open("d/f", O_CREATE | O_RDWR);
  if (fd < 0 || write(fd, "subxx", 5) != 5)
    printf("create d/f failed\n");
  close(fd);
  if (symlink("f", "d/link") < 0)
    printf("symlink in dir failed\n");
  if (read5("d/link", "subxx") < 0)
    printf("relative-to-parent link failed\n");
  else
    printf("relative-to-parent link ok\n");

  // intermediate symlink to a directory
  if (symlink("/", "rootlink") < 0)
    printf("root link failed\n");
  if (read5("rootlink/target", "hello") < 0)
    printf("intermediate link failed\n");
  else
    printf("intermediate link ok\n");

  // dangling link
  if (symlink("nope", "dangling") < 0)
    printf("dangling symlink failed\n");
  fd = open("dangling", O_RDONLY);
  if (fd >= 0) {
    printf("dangling link opened (bad)\n");
    close(fd);
  } else {
    printf("dangling link rejected ok\n");
  }

  // looping links
  if (symlink("loop2", "loop1") < 0 || symlink("loop1", "loop2") < 0)
    printf("loop symlink failed\n");
  fd = open("loop1", O_RDONLY);
  if (fd >= 0) {
    printf("loop link opened (bad)\n");
    close(fd);
  } else {
    printf("loop link rejected ok\n");
  }

  if (read5("target", "hello") < 0)
    printf("normal path regression failed\n");
  else
    printf("normal path regression ok\n");

  cleanup();
  printf("symlink test OK\n");
  exit(0);
}
