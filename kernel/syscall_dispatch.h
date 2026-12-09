#ifndef XV6_SYSCALL_DISPATCH_H
#define XV6_SYSCALL_DISPATCH_H

struct syscall_entry {
  uint64 (*handler)(void);
  const char *name;
};

static inline int
syscall_number_valid(uint64 num, const struct syscall_entry *table,
                     uint64 count)
{
  return num > 0 && num < count && table[num].handler != 0;
}

#endif
