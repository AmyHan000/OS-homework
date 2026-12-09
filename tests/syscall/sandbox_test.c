#include "tests/syscall/syscall_test.h"
#include "kernel/fcntl.h"
#include "kernel/sandbox.h"
#include "kernel/syscall.h"

#define CALL_BIT(name) (1UL << SYS_##name)

enum { PATH_SIZE = 13 + sizeof("/created") - 1 };

struct paths {
  char keep[PATH_SIZE];
  char created[PATH_SIZE];
  char allowed[PATH_SIZE];
  char sibling[PATH_SIZE];
};

static const char test[] = "sandbox_test";
static const char sentinel[] = "sandbox sentinel bytes";
static const char allowed_data[] = "sandbox allowed write";

static void
setpath(char path[PATH_SIZE], const char *dir, const char *suffix)
{
  strcpy(path, dir);
  strcpy(path + strlen(dir), suffix);
}

static int
file_equals(const char *path, const char *expected)
{
  char buffer[64];
  int fd = open(path, O_RDONLY);
  int length = strlen(expected);
  int count;

  if (fd < 0)
    return 0;
  count = read(fd, buffer, sizeof(buffer));
  close(fd);
  return count == length && memcmp(buffer, expected, length) == 0;
}

static int
file_missing(const char *path)
{
  int fd = open(path, O_RDONLY);

  if (fd < 0)
    return 1;
  close(fd);
  return 0;
}

static int
write_file(const char *path, const char *data)
{
  int fd = open(path, O_CREATE | O_WRONLY);
  int length = strlen(data);
  int count;

  if (fd < 0)
    return -1;
  count = write(fd, data, length);
  close(fd);
  return count == length ? 0 : -1;
}

static int
denied(const char *keep, const char *created)
{
  return unlink(keep) == -1 && open(created, O_CREATE | O_WRONLY) == -1;
}

static void
check_inheritance(struct paths *paths)
{
  int child = fork();
  int status;

  if (child < 0)
    fail(test, "fork under sandbox");
  if (child == 0) {
    char *args[] = {"sandbox_test", "--exec-child", paths->keep,
                    paths->created, 0};

    if (!denied(paths->keep, paths->created))
      fail(test, "fork did not inherit restrictions");
    exec("/sandbox_test", args);
    fail(test, "exec under sandbox");
  }
  if (wait(&status) != child || status != 37)
    fail(test, "sandbox after fork and exec");
}

static void
restricted_worker(struct paths *paths, int ready, int ack)
{
  const uint64 allowed = CALL_BIT(getpid) | CALL_BIT(read) | CALL_BIT(write) |
                         CALL_BIT(close) | CALL_BIT(fork) | CALL_BIT(exec) |
                         CALL_BIT(wait) | CALL_BIT(sandbox) | CALL_BIT(unlink);
  const uint64 pid_bit = CALL_BIT(getpid);
  int pid = getpid();
  char token;

  if (sandbox(0, pid_bit) != -1 ||
      sandbox(SANDBOX_DENY, pid_bit | (1UL << 63)) != -1 ||
      sandbox(SANDBOX_DENY, pid_bit | CALL_BIT(exit)) != -1 ||
      getpid() != pid)
    fail(test, "invalid rules changed the initial policy");
  if (sandbox(SANDBOX_DENY, 0) != 0 ||
      sandbox(SANDBOX_DENY, CALL_BIT(unlink)) != 0)
    fail(test, "configure deny rules");
  if (unlink(paths->keep) != -1 || !file_equals(paths->keep, sentinel) ||
      write_file(paths->allowed, allowed_data) < 0)
    fail(test, "denied unlink or allowed file I/O");

  if (sandbox(SANDBOX_ALLOW, allowed) != 0 || getpid() != pid ||
      !denied(paths->keep, paths->created))
    fail(test, "allow list and existing deny rule");
  if (sandbox(SANDBOX_DENY, 0) != 0 ||
      sandbox(SANDBOX_ALLOW, allowed | CALL_BIT(open)) != 0 ||
      !denied(paths->keep, paths->created))
    fail(test, "reconfiguration relaxed existing restrictions");

  // Keep the restricted worker alive while its sibling performs file I/O.
  if (write(ready, "R", 1) != 1 || read(ack, &token, 1) != 1 || token != 'A')
    fail(test, "overlapping unrestricted sibling operation");
  close(ready);
  close(ack);

  check_inheritance(paths);
  exit(31);
}

static void
unrestricted_worker(struct paths *paths, int ready, int ack)
{
  char token;

  if (read(ready, &token, 1) != 1 || token != 'R')
    fail(test, "restricted sibling did not reach the configured state");
  if (write_file(paths->sibling, sentinel) < 0 ||
      !file_equals(paths->sibling, sentinel) ||
      unlink(paths->sibling) != 0 || !file_missing(paths->sibling))
    fail(test, "sibling could not create, read and unlink its own file");
  if (write(ack, "A", 1) != 1)
    fail(test, "acknowledge unrestricted sibling operation");
  exit(32);
}

static int
run_workers(struct paths *paths)
{
  int ready[2], ack[2], restricted, sibling = -1, status, pid;
  int restricted_status = -1, sibling_status = -1;

  if (pipe(ready) < 0)
    return -1;
  if (pipe(ack) < 0) {
    close(ready[0]);
    close(ready[1]);
    return -1;
  }
  restricted = fork();
  if (restricted == 0) {
    close(ready[0]);
    close(ack[1]);
    restricted_worker(paths, ready[1], ack[0]);
  }
  if (restricted > 0) {
    sibling = fork();
    if (sibling == 0) {
      close(ready[1]);
      close(ack[0]);
      unrestricted_worker(paths, ready[0], ack[1]);
    }
  }
  close(ready[0]);
  close(ready[1]);
  close(ack[0]);
  close(ack[1]);

  while ((pid = wait(&status)) > 0) {
    if (pid == restricted)
      restricted_status = status;
    if (pid == sibling)
      sibling_status = status;
  }
  return restricted_status == 31 && sibling_status == 32 ? 0 : -1;
}

static void
empty_allow_list(void)
{
  int child = fork();
  int status;

  if (child < 0)
    fail(test, "fork for empty allow list");
  if (child == 0) {
    if (sandbox(SANDBOX_ALLOW, 0) != 0 || getpid() != -1)
      exit(1);
    exit(39);
  }
  if (wait(&status) != child || status != 39)
    fail(test, "empty allow list must block getpid and permit exit");
}

int
main(int argc, char *argv[])
{
  struct paths paths;
  char dir[13];
  const char *error = 0;

  if (argc == 4 && strcmp(argv[1], "--exec-child") == 0)
    exit(denied(argv[2], argv[3]) ? 37 : 1);
  if (argc != 1)
    fail(test, "unexpected arguments");

  empty_allow_list();
  testpath(dir, "sb");
  if (mkdir(dir) < 0)
    fail(test, "create working directory");
  setpath(paths.keep, dir, "/keep");
  setpath(paths.created, dir, "/created");
  setpath(paths.allowed, dir, "/allowed");
  setpath(paths.sibling, dir, "/sibling");

  if (write_file(paths.keep, sentinel) < 0)
    error = "create sentinel file";
  else if (run_workers(&paths) < 0)
    error = "restricted or unrestricted worker failed";
  else if (!file_equals(paths.keep, sentinel) ||
           !file_equals(paths.allowed, allowed_data) ||
           !file_missing(paths.created) || !file_missing(paths.sibling))
    error = "unexpected final file data or directory entries";

  unlink(paths.keep);
  unlink(paths.created);
  unlink(paths.allowed);
  unlink(paths.sibling);
  if (unlink(dir) < 0)
    fail(test, "remove working directory");
  if (error)
    fail(test, error);
  printf("%s: PASS (rules, file effects, inheritance and isolation)\n", test);
  exit(0);
}
