#ifndef XV6_PERM_H
#define XV6_PERM_H

// Task 5: per-process resource-access permissions (capabilities + uid).
//
// Capabilities are inherited across fork and preserved across exec, and the
// only operation available to user space is to DROP bits.  There is no API
// that adds capabilities back, so a process that gives up a privilege can
// never regain it (no privilege escalation).
//
// Randomness and encrypted-file syscalls are deliberately NOT capability
// gated: they are services any process may use, subject to file DAC.  CAP_*
// is reserved for privileged kernel-audit surfaces.
#define CAP_ADMIN (1UL << 0) // kernel audit tools (kcheck, procinfo, ...)
#define CAP_ALL   (CAP_ADMIN)

#define ROOT_UID 0

// perm(op, arg) operation codes.
#define PERM_GETUID      0 // return the caller's uid
#define PERM_GETCAPS     1 // return the caller's capability mask
#define PERM_DROPCAP     2 // arg: bits to clear; returns the new mask (one-way)
#define PERM_SETUID      3 // arg: new non-zero uid; only root may drop its uid
#define PERM_GETDENY     4 // number of sandbox denials seen so far
#define PERM_SETMEMLIMIT 5 // arg: bytes (0 = unlimited); enforced by sbrk
#define PERM_SETFDLIMIT  6 // arg: fd count (0/too large = NOFILE)

#endif
