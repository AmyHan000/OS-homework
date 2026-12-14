// System call numbers
#define SYS_fork      1
#define SYS_exit      2
#define SYS_wait      3
#define SYS_pipe      4
#define SYS_read      5
#define SYS_kill      6
#define SYS_exec      7
#define SYS_fstat     8
#define SYS_chdir     9
#define SYS_dup       10
#define SYS_getpid    11
#define SYS_sbrk      12
#define SYS_pause     13
#define SYS_uptime    14
#define SYS_open      15
#define SYS_write     16
#define SYS_mknod     17
#define SYS_unlink    18
#define SYS_link      19
#define SYS_mkdir     20
#define SYS_close     21
#define SYS_sync      22

// A's frozen range: 23-31 (syscall tracing, kernel data query, sandbox).
#define SYS_trace     24
#define SYS_procinfo  25
#define SYS_sandbox   26

// B's frozen range: 32-39 (page-table query, shared query, superpage).
#define SYS_vmprint     32 // dump page-table mapping diagram (pid, -1=self)
#define SYS_pteget      33 // query page-table-entry attributes (va, &info)
#define SYS_kshare      34 // map read-only kernel-data snapshot (type)
#define SYS_kshareunmap 35 // unmap the snapshot
#define SYS_superpage   36 // map/unmap a 2MB superpage (va, npages, op)

// C's frozen range: 40-47 (scheduling / allocator related).
#define SYS_setmlfq   40 // set caller's MLFQ level (testing aid)
#define SYS_getcpuid  41 // id of the CPU currently running the caller
#define SYS_getlevel  42 // caller's current MLFQ level
#define SYS_rwinc     43 // reader-writer lock demo: writer-side increment
#define SYS_rwget     44 // reader-writer lock demo: reader-side read

// D's frozen range: 48-55 (backtrace, timer, symlink).
#define SYS_backtrace 48 // print current kernel call stack
#define SYS_timer     49 // per-process timer tool
#define SYS_symlink   50 // create a symbolic link

// Task 5 (security) range: 56-63.
#define SYS_kcheck    56 // run kernel scheduling-data invariant check
#define SYS_kcorrupt  57 // inject a fault so kcheck can be demonstrated
#define SYS_encopen   58 // open a file with an encryption key (password)
#define SYS_encwrite  59 // encrypt and replace a file's contents
#define SYS_encread   60 // decrypt a file into a user buffer
#define SYS_isvalid   61 // 1 if a user virtual address is mapped
#define SYS_perm      62 // query/drop uid and capability bits (one-way)
#define SYS_rng       63 // fill a user buffer with kernel random bytes
