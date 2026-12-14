#define SBRK_ERROR ((char *)-1)

#include "kernel/perm.h" // CAP_* and PERM_* (Task 5)

struct stat;
struct procinfo;

// system calls
int fork(void);
int exit(int) __attribute__((noreturn));
int wait(int *);
int pipe(int *);
int write(int, const void *, int);
int read(int, void *, int);
int close(int);
int kill(int);
int exec(const char *, char **);
int open(const char *, int);
int mknod(const char *, short, short);
int unlink(const char *);
int fstat(int fd, struct stat *);
int link(const char *, const char *);
int mkdir(const char *);
int chdir(const char *);
int dup(int);
int getpid(void);
char *sys_sbrk(int, int);
int pause(int);
int uptime(void);
int sync(void);
// A's task-1 interfaces (syscall numbers 24-26).
int trace(uint64);
int procinfo(int pid, struct procinfo *info);
int sandbox(int, uint64);

// Task 1, item 4 (B): memory-management tools (syscall numbers 32-36).
struct pteinfo;
int vmprint(int pid);
int pteget(uint64 va, struct pteinfo *info);
uint64 kshare(int type);
int kshareunmap(void);
int superpage(uint64 va, int npages, int op);
// C's task-1 interfaces (syscall numbers 40-44).
int setmlfq(int level);
int getcpuid(void);
int getlevel(void);
int rwinc(void);
int rwget(void);

// D's task-1 interfaces (syscall numbers 48-50).
int backtrace(void);

// timer op codes
#define TIMER_ONESHOT     0
#define TIMER_PERIODIC    1
#define TIMER_STOP        2
#define TIMER_EXPIRATIONS 3
#define TIMER_REMAINING   4
int timer(int, int);
int symlink(const char *, const char *);

// Task 5 security interfaces.
int kcheck(void);
int kcorrupt(void);
int encopen(const char *, int, const char *);
int encwrite(int, const void *, int);
int encread(int, void *, int);
int isvalid(uint64);
uint64 perm(int, uint64);
int rng(void *, int);

// ulib.c
int stat(const char *, struct stat *);
char *strcpy(char *, const char *);
void *memmove(void *, const void *, int);
char *strchr(const char *, char c);
int strcmp(const char *, const char *);
char *gets(char *, int max);
uint strlen(const char *);
void *memset(void *, int, uint);
int atoi(const char *);
int memcmp(const void *, const void *, uint);
void *memcpy(void *, const void *, uint);
char *sbrk(int);
char *sbrklazy(int);

// printf.c
void fprintf(int, const char *, ...) __attribute__((format(printf, 2, 3)));
void printf(const char *, ...) __attribute__((format(printf, 1, 2)));

// umalloc.c
void *malloc(uint);
void free(void *);
