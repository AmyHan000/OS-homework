#include "tests/syscall/syscall_test.h"

struct cli_case {
  const char *name;
  char *argv[6];
  const char *diagnostic;
};

static void
check_case(struct cli_case *test)
{
  int errors[2];
  if (pipe(errors) < 0)
    fail("cli_test", "create stderr pipe");

  int child = fork();
  if (child < 0)
    fail("cli_test", "fork launcher");
  if (child == 0) {
    close(errors[0]);
    if (errors[1] != 2) {
      close(2);
      if (dup(errors[1]) != 2)
        exit(2);
      close(errors[1]);
    }
    exec(test->argv[0], test->argv);
    exit(2);
  }

  close(errors[1]);
  char output[128];
  int used = 0, count = 0;
  while (used < sizeof(output) &&
         (count = read(errors[0], output + used, sizeof(output) - used)) > 0)
    used += count;
  close(errors[0]);

  int status = -1;
  if (wait(&status) != child || status != 1) {
    fprintf(2, "%s: expected launcher exit 1, got %d\n", test->name, status);
    fail("cli_test", test->name);
  }
  if (count != 0 || used != strlen(test->diagnostic) ||
      memcmp(output, test->diagnostic, used) != 0) {
    fprintf(2, "%s: unexpected stderr\n", test->name);
    write(2, output, used);
    fail("cli_test", test->name);
  }
}

int
main(int argc, char **argv)
{
  // Give an accidentally launched target a distinct exit status.
  if (argc == 2 && strcmp(argv[1], "--launched") == 0)
    exit(42);

  // cli_test is a regular file, so an executable below it cannot exist.
  struct cli_case cases[] = {
    {"trace invalid text", {"/trace", "abc", "/cli_test", "--launched", 0},
     "trace: invalid mask abc\n"},
    {"trace decimal overflow",
     {"/trace", "18446744073709551616", "/cli_test", "--launched", 0},
     "trace: invalid mask 18446744073709551616\n"},
    {"trace exec failure", {"/trace", "0", "/cli_test/missing", 0},
     "trace: cannot exec /cli_test/missing\n"},
    {"sandbox invalid text",
     {"/sandbox", "allow", "xyz", "/cli_test", "--launched", 0},
     "sandbox: invalid mask xyz\n"},
    {"sandbox hexadecimal overflow",
     {"/sandbox", "deny", "0x10000000000000000", "/cli_test", "--launched", 0},
     "sandbox: invalid mask 0x10000000000000000\n"},
    {"sandbox exec failure", {"/sandbox", "deny", "0", "/cli_test/missing", 0},
     "sandbox: cannot exec /cli_test/missing\n"},
  };
  for (int i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
    check_case(&cases[i]);
  printf("cli_test: PASS (6 cases)\n");
  exit(0);
}
