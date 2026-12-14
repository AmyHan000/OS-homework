//
// File-system system calls.
// Mostly argument checking, since we don't trust
// user code, and calls into file.c and fs.c.
//

#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "stat.h"
#include "spinlock.h"
#include "proc.h"
#include "fs.h"
#include "sleeplock.h"
#include "file.h"
#include "fcntl.h"
#include "crypto.h"

// Fetch the nth word-sized system call argument as a file descriptor
// and return both the descriptor and the corresponding struct file.
static int
argfd(int n, int *pfd, struct file **pf)
{
  int fd;
  struct file *f;

  argint(n, &fd);
  if (fd < 0 || fd >= NOFILE || (f = myproc()->ofile[fd]) == 0)
    return -1;
  if (pfd)
    *pfd = fd;
  if (pf)
    *pf = f;
  return 0;
}

// Allocate a file descriptor for the given file.
// Takes over file reference from caller on success.
static int
fdalloc(struct file *f)
{
  int fd, used = 0;
  struct proc *p = myproc();

  // Task 5: enforce the per-process descriptor limit (default NOFILE).
  for (fd = 0; fd < NOFILE; fd++)
    if (p->ofile[fd])
      used++;
  if (p->maxfd != 0 && used >= (int)p->maxfd)
    return -1;

  for (fd = 0; fd < NOFILE; fd++) {
    if (p->ofile[fd] == 0) {
      p->ofile[fd] = f;
      return fd;
    }
  }
  return -1;
}

uint64
sys_dup(void)
{
  struct file *f;
  int fd;

  if (argfd(0, 0, &f) < 0)
    return -1;
  if ((fd = fdalloc(f)) < 0)
    return -1;
  filedup(f);
  return fd;
}

uint64
sys_read(void)
{
  struct file *f;
  int n;
  uint64 p;

  argaddr(1, &p);
  argint(2, &n);
  if (argfd(0, 0, &f) < 0)
    return -1;
  return fileread(f, p, n);
}

uint64
sys_write(void)
{
  struct file *f;
  int n;
  uint64 p;

  argaddr(1, &p);
  argint(2, &n);
  if (argfd(0, 0, &f) < 0)
    return -1;

  return filewrite(f, p, n);
}

uint64
sys_close(void)
{
  int fd;
  struct file *f;

  if (argfd(0, &fd, &f) < 0)
    return -1;
  myproc()->ofile[fd] = 0;
  fileclose(f);
  return 0;
}

uint64
sys_fstat(void)
{
  struct file *f;
  uint64 st; // user pointer to struct stat

  argaddr(1, &st);
  if (argfd(0, 0, &f) < 0)
    return -1;
  return filestat(f, st);
}

// Create the path new as a link to the same inode as old.
uint64
sys_link(void)
{
  char name[DIRSIZ], new[MAXPATH], old[MAXPATH];
  struct inode *dp, *ip;

  if (argstr(0, old, MAXPATH) < 0 || argstr(1, new, MAXPATH) < 0)
    return -1;

  begin_op();
  if ((ip = namei(old)) == 0) {
    end_op();
    return -1;
  }

  ilock(ip);
  if (ip->type == T_DIR) {
    iunlockput(ip);
    end_op();
    return -1;
  }

  if (ip->nlink >= NLINK_MAX) {
    iunlockput(ip);
    end_op();
    return -1;
  }

  ip->nlink++;
  iupdate(ip);
  iunlock(ip);

  if ((dp = nameiparent(new, name)) == 0)
    goto bad;
  ilock(dp);
  // Task 5 DAC: linking into a directory needs write+search on it.
  if (inodeperm(dp, IACC_W | IACC_X) < 0) {
    iunlockput(dp);
    goto bad;
  }
  // dp may have been unlinked while we resolved it; linking into an
  // orphaned directory leaks ip (itrunc discards the record without
  // dropping ip->nlink).  create() has the same guard.
  if (dp->nlink == 0) {
    iunlockput(dp);
    goto bad;
  }
  if (dp->dev != ip->dev || dirlink(dp, name, ip->inum) < 0) {
    iunlockput(dp);
    goto bad;
  }
  iunlockput(dp);
  iput(ip);

  end_op();

  return 0;

bad:
  ilock(ip);
  ip->nlink--;
  iupdate(ip);
  iunlockput(ip);
  end_op();
  return -1;
}

// Is the directory dp empty except for "." and ".." ?
static int
isdirempty(struct inode *dp)
{
  int off;
  struct dirent de;

  for (off = 2 * sizeof(de); off < dp->size; off += sizeof(de)) {
    if (readi(dp, 0, (uint64)&de, off, sizeof(de)) != sizeof(de))
      panic("isdirempty: readi");
    if (de.inum != 0)
      return 0;
  }
  return 1;
}

uint64
sys_unlink(void)
{
  struct inode *ip, *dp;
  struct dirent de;
  char name[DIRSIZ], path[MAXPATH];
  uint off;

  if (argstr(0, path, MAXPATH) < 0)
    return -1;

  begin_op();
  if ((dp = nameiparent(path, name)) == 0) {
    end_op();
    return -1;
  }

  ilock(dp);

  // Task 5 DAC: removing an entry needs write+search on the parent dir.
  if (inodeperm(dp, IACC_W | IACC_X) < 0)
    goto bad;

  // Cannot unlink "." or "..".
  if (namecmp(name, ".") == 0 || namecmp(name, "..") == 0)
    goto bad;

  if ((ip = dirlookup(dp, name, &off)) == 0)
    goto bad;
  ilock(ip);

  if (ip->nlink < 1)
    panic("unlink: nlink < 1");
  if (ip->type == T_DIR && !isdirempty(ip)) {
    iunlockput(ip);
    goto bad;
  }

  memset(&de, 0, sizeof(de));
  if (writei(dp, 0, (uint64)&de, off, sizeof(de)) != sizeof(de))
    panic("unlink: writei");
  if (ip->type == T_DIR) {
    dp->nlink--;
    iupdate(dp);
  }
  iunlockput(dp);

  ip->nlink--;
  iupdate(ip);
  iunlockput(ip);

  end_op();

  return 0;

bad:
  iunlockput(dp);
  end_op();
  return -1;
}

static struct inode *
create(char *path, short type, short major, short minor)
{
  struct inode *ip, *dp;
  char name[DIRSIZ];

  if ((dp = nameiparent(path, name)) == 0)
    return 0;

  ilock(dp);

  if (dp->nlink == 0) {
    iunlockput(dp);
    return 0;
  }

  // Task 5 DAC: creating an entry needs write+search permission on the
  // parent directory.
  if (inodeperm(dp, IACC_W | IACC_X) < 0) {
    iunlockput(dp);
    return 0;
  }

  // a new directory's ".." would push dp->nlink past its maximum
  if (type == T_DIR && dp->nlink >= NLINK_MAX) {
    iunlockput(dp);
    return 0;
  }

  if ((ip = dirlookup(dp, name, 0)) != 0) {
    iunlockput(dp);
    ilock(ip);
    if (type == T_FILE && (ip->type == T_FILE || ip->type == T_DEVICE))
      return ip;
    iunlockput(ip);
    return 0;
  }

  if ((ip = ialloc(dp->dev, type)) == 0) {
    iunlockput(dp);
    return 0;
  }

  ilock(ip);
  ip->major = major;
  ip->minor = minor;
  ip->nlink = 1;
  ip->uid = myproc()->uid;
  if (type == T_DIR)
    ip->mode = 0777; // new directories are world-writable for the demo
  else if (type == T_DEVICE)
    ip->mode = 0666;
  else if (type == T_SYMLINK)
    ip->mode = 0777;
  else
    ip->mode = 0640; // owner read/write; other users cannot read
  iupdate(ip);

  if (type == T_DIR) { // Create . and .. entries.
    // No ip->nlink++ for ".": avoid cyclic ref count.
    if (dirlink(ip, ".", ip->inum) < 0 || dirlink(ip, "..", dp->inum) < 0)
      goto fail;
  }

  if (dirlink(dp, name, ip->inum) < 0)
    goto fail;

  if (type == T_DIR) {
    // now that success is guaranteed:
    dp->nlink++; // for ".."
    iupdate(dp);
  }

  iunlockput(dp);

  return ip;

fail:
  // something went wrong. de-allocate ip.
  ip->nlink = 0;
  iupdate(ip);
  iunlockput(ip);
  iunlockput(dp);
  return 0;
}

// Create a symbolic link at path whose contents are target.
uint64
sys_symlink(void)
{
  char target[MAXPATH], path[MAXPATH];
  struct inode *ip;
  int n;

  if ((n = argstr(0, target, MAXPATH)) <= 0 || argstr(1, path, MAXPATH) < 0)
    return -1;

  begin_op();
  if ((ip = create(path, T_SYMLINK, 0, 0)) == 0) {
    end_op();
    return -1;
  }
  if (writei(ip, 0, (uint64)target, 0, n) != n) {
    iunlockput(ip);
    end_op();
    return -1;
  }
  iunlockput(ip);
  end_op();
  return 0;
}

// Shared by sys_open and sys_encopen.
static int
do_open(char *path, int omode)
{
  int fd;
  struct file *f;
  struct inode *ip;

  begin_op();

  if (omode & O_CREATE) {
    ip = create(path, T_FILE, 0, 0);
    if (ip == 0) {
      end_op();
      return -1;
    }
  } else {
    if (omode & O_NOFOLLOW)
      ip = namei_nofollow(path);
    else
      ip = namei(path);
    if (ip == 0) {
      end_op();
      return -1;
    }
    ilock(ip);
    if (ip->type == T_DIR && (omode & ~O_NOFOLLOW) != O_RDONLY) {
      iunlockput(ip);
      end_op();
      return -1;
    }
    // Task 5 DAC: check read/write (and search, for directories) access.
    int want = 0;
    if (!(omode & O_WRONLY))
      want |= IACC_R;
    if (omode & (O_WRONLY | O_RDWR))
      want |= IACC_W;
    if (ip->type == T_DIR)
      want |= IACC_X;
    if (inodeperm(ip, want) < 0) {
      iunlockput(ip);
      end_op();
      return -1;
    }
  }

  if (ip->type == T_DEVICE && (ip->major < 0 || ip->major >= NDEV)) {
    iunlockput(ip);
    end_op();
    return -1;
  }

  if ((f = filealloc()) == 0 || (fd = fdalloc(f)) < 0) {
    if (f)
      fileclose(f);
    iunlockput(ip);
    end_op();
    return -1;
  }

  if (ip->type == T_DEVICE) {
    f->type = FD_DEVICE;
    f->major = ip->major;
  } else {
    f->type = FD_INODE;
    f->off = 0;
  }
  f->ip = ip;
  f->readable = !(omode & O_WRONLY);
  f->writable = (omode & O_WRONLY) || (omode & O_RDWR);

  if ((omode & O_TRUNC) && ip->type == T_FILE) {
    itrunc(ip);
  }

  iunlock(ip);
  end_op();

  return fd;
}

uint64
sys_open(void)
{
  char path[MAXPATH];
  int omode;

  argint(1, &omode);
  if (argstr(0, path, MAXPATH) < 0)
    return -1;
  return do_open(path, omode);
}

// ---------------------------------------------------------------------------
// Task 5: encrypted files (v2, authenticated encryption).
//
// encopen(path, omode, password) opens/creates a file and remembers the
// password for this open file description (wiped by fileclose()).  encwrite
// picks a fresh random salt and nonce, derives a 256-bit key with SHA-512 and
// seals the plaintext with XSalsa20-Poly1305 (TweetNaCl).  encread derives the
// key from the password and the salt stored in the file and rejects the file
// if the MAC does not verify, so edits to the ciphertext are detected.
// Plain open/read (cat) only ever sees the ENC2 header and ciphertext.
// ---------------------------------------------------------------------------

static void
put32(uchar *p, uint32 v)
{
  p[0] = v;
  p[1] = v >> 8;
  p[2] = v >> 16;
  p[3] = v >> 24;
}

static uint32
get32(const uchar *p)
{
  return (uint32)p[0] | ((uint32)p[1] << 8) | ((uint32)p[2] << 16) |
         ((uint32)p[3] << 24);
}

uint64
sys_encopen(void)
{
  char path[MAXPATH];
  char pass[64];
  int omode, fd;
  struct file *f;

  argint(1, &omode);
  if (argstr(0, path, MAXPATH) < 0 || argstr(2, pass, sizeof(pass)) < 0)
    return -1;
  if (pass[0] == 0) {
    // An empty password would make every encrypted file trivially readable.
    rust_zeroize((uchar *)pass, sizeof(pass));
    return -1;
  }
  fd = do_open(path, omode);
  if (fd < 0)
    return -1;

  f = myproc()->ofile[fd];
  if (f == 0 || f->type != FD_INODE) {
    fileclose(f);
    myproc()->ofile[fd] = 0;
    return -1;
  }
  safestrcpy(f->encpass, pass, sizeof(f->encpass));
  f->enc = 1;
  rust_zeroize((uchar *)pass, sizeof(pass));
  return fd;
}

// Encrypt and replace the whole file with n plaintext bytes from uaddr.
uint64
sys_encwrite(void)
{
  char *kbuf, *pbuf;
  int fd, n, total, ret;
  uint64 uaddr;
  struct file *f;
  struct inode *ip;
  uchar key[32];

  argint(0, &fd);
  argaddr(1, &uaddr);
  argint(2, &n);
  if (fd < 0 || fd >= NOFILE || n < 0 || n > ENC_MAX)
    return -1;
  f = myproc()->ofile[fd];
  if (f == 0 || f->type != FD_INODE || !f->enc || !f->writable)
    return -1;

  if ((kbuf = kalloc()) == 0)
    return -1;
  if ((pbuf = kalloc()) == 0) {
    kfree(kbuf);
    return -1;
  }
  if (n > 0 &&
      copyin(myproc()->pagetable, myproc()->sz, pbuf + ENC_INNER, uaddr, n) <
          0) {
    rust_zeroize((uchar *)pbuf, PGSIZE);
    kfree(pbuf);
    kfree(kbuf);
    return -1;
  }

  kbuf[0] = 'E';
  kbuf[1] = 'N';
  kbuf[2] = 'C';
  kbuf[3] = '2';
  put32((uchar *)kbuf + 4, 0);         // flags
  put32((uchar *)kbuf + 8, n);         // plaintext length
  put32((uchar *)kbuf + 12, 0);        // reserved
  krandom_bytes(kbuf + 16, ENC_SALT);  // per-file salt
  krandom_bytes(kbuf + 32, ENC_NONCE); // unique message nonce
  // Seal an authenticated copy of the header together with the plaintext, so
  // every header field is covered by the MAC.
  memmove(pbuf, kbuf, ENC_HDR);
  kdf_key(f->encpass, (uchar *)kbuf + 16, key);
  if (aead_seal(key, (uchar *)kbuf + 32, (uchar *)kbuf + ENC_HDR,
                (uchar *)pbuf, ENC_INNER + n) < 0) {
    rust_zeroize(key, sizeof(key));
    rust_zeroize((uchar *)pbuf, PGSIZE);
    kfree(pbuf);
    kfree(kbuf);
    return -1;
  }
  total = ENC_HDR + ENC_TAG + ENC_INNER + n;

  ip = f->ip;
  begin_op();
  ilock(ip);
  itrunc(ip);
  ret = writei(ip, 0, (uint64)kbuf, 0, total);
  iunlock(ip);
  end_op();

  rust_zeroize(key, sizeof(key));
  rust_zeroize((uchar *)pbuf, PGSIZE);
  kfree(pbuf);
  kfree(kbuf);
  return ret == total ? 0 : -1;
}

// Decrypt the whole file, copy at most n plaintext bytes to uaddr,
// and return the plaintext length.
uint64
sys_encread(void)
{
  char *kbuf, *pbuf;
  int fd, n, size, ret = -1;
  uint64 uaddr;
  struct file *f;
  struct inode *ip;
  uint32 plen, len;
  uchar key[32];

  argint(0, &fd);
  argaddr(1, &uaddr);
  argint(2, &n);
  if (fd < 0 || fd >= NOFILE || n < 0)
    return -1;
  f = myproc()->ofile[fd];
  if (f == 0 || f->type != FD_INODE || !f->enc || !f->readable)
    return -1;

  ip = f->ip;
  ilock(ip);
  size = ip->size;
  if (size < ENC_OVERHEAD || size > PGSIZE) {
    iunlock(ip);
    return -1;
  }
  if ((kbuf = kalloc()) == 0) {
    iunlock(ip);
    return -1;
  }
  if (readi(ip, 0, (uint64)kbuf, 0, size) != size) {
    iunlock(ip);
    kfree(kbuf);
    return -1;
  }
  iunlock(ip);

  if (kbuf[0] != 'E' || kbuf[1] != 'N' || kbuf[2] != 'C' || kbuf[3] != '2' ||
      get32((uchar *)kbuf + 4) != 0) // bad magic or unknown flags
    goto done;

  plen = get32((uchar *)kbuf + 8);
  int ptotal = size - ENC_HDR - ENC_TAG; // sealed header + plaintext
  if (plen > ENC_MAX || ptotal < ENC_INNER || ptotal > ENC_INNER + ENC_MAX ||
      plen != (uint32)(ptotal - ENC_INNER))
    goto done; // truncated or corrupted length field

  kdf_key(f->encpass, (uchar *)kbuf + 16, key);
  if ((pbuf = kalloc()) == 0) {
    rust_zeroize(key, sizeof(key));
    goto done;
  }
  if (aead_open(key, (uchar *)kbuf + 32, (uchar *)pbuf,
                (uchar *)kbuf + ENC_HDR, ptotal) < 0) {
    // Wrong password or tampered ciphertext: MAC verification failed.
    rust_zeroize(key, sizeof(key));
    rust_zeroize((uchar *)pbuf, PGSIZE);
    kfree(pbuf);
    goto done;
  }
  rust_zeroize(key, sizeof(key));

  // The outer header is untrusted; compare it with the sealed copy and use
  // only the authenticated length.
  if (memcmp(pbuf, kbuf, ENC_HDR) != 0 ||
      get32((uchar *)pbuf + 8) != (uint32)(ptotal - ENC_INNER)) {
    rust_zeroize((uchar *)pbuf, PGSIZE);
    kfree(pbuf);
    goto done;
  }

  plen = ptotal - ENC_INNER;
  len = plen > (uint32)n ? (uint32)n : plen;
  if (copyout(myproc()->pagetable, myproc()->sz, uaddr, pbuf + ENC_INNER,
              len) == 0)
    ret = plen;
  rust_zeroize((uchar *)pbuf, PGSIZE);
  kfree(pbuf);

done:
  kfree(kbuf);
  return ret;
}

uint64
sys_mkdir(void)
{
  char path[MAXPATH];
  struct inode *ip;

  begin_op();
  if (argstr(0, path, MAXPATH) < 0 || (ip = create(path, T_DIR, 0, 0)) == 0) {
    end_op();
    return -1;
  }
  iunlockput(ip);
  end_op();
  return 0;
}

uint64
sys_mknod(void)
{
  struct inode *ip;
  char path[MAXPATH];
  int major, minor;

  begin_op();
  argint(1, &major);
  argint(2, &minor);
  if ((argstr(0, path, MAXPATH)) < 0 ||
      (ip = create(path, T_DEVICE, major, minor)) == 0) {
    end_op();
    return -1;
  }
  iunlockput(ip);
  end_op();
  return 0;
}

uint64
sys_chdir(void)
{
  char path[MAXPATH];
  struct inode *ip;
  struct proc *p = myproc();

  begin_op();
  if (argstr(0, path, MAXPATH) < 0 || (ip = namei(path)) == 0) {
    end_op();
    return -1;
  }
  ilock(ip);
  if (ip->type != T_DIR) {
    iunlockput(ip);
    end_op();
    return -1;
  }
  // Task 5 DAC: entering a directory needs search permission.
  if (inodeperm(ip, IACC_X) < 0) {
    iunlockput(ip);
    end_op();
    return -1;
  }
  iunlock(ip);
  iput(p->cwd);
  end_op();
  p->cwd = ip;
  return 0;
}

uint64
sys_exec(void)
{
  char path[MAXPATH], *argv[MAXARG];
  int i;
  uint64 uargv, uarg;

  argaddr(1, &uargv);
  if (argstr(0, path, MAXPATH) < 0) {
    return -1;
  }
  memset(argv, 0, sizeof(argv));
  for (i = 0;; i++) {
    if (i >= NELEM(argv)) {
      goto bad;
    }
    if (fetchaddr(uargv + sizeof(uint64) * i, (uint64 *)&uarg) < 0) {
      goto bad;
    }
    if (uarg == 0) {
      argv[i] = 0;
      break;
    }
    argv[i] = kalloc();
    if (argv[i] == 0)
      goto bad;
    if (fetchstr(uarg, argv[i], PGSIZE) < 0)
      goto bad;
  }

  int ret = kexec(path, argv);

  for (i = 0; i < NELEM(argv) && argv[i] != 0; i++)
    kfree(argv[i]);

  return ret;

bad:
  for (i = 0; i < NELEM(argv) && argv[i] != 0; i++)
    kfree(argv[i]);
  return -1;
}

uint64
sys_pipe(void)
{
  uint64 fdarray; // user pointer to array of two integers
  struct file *rf, *wf;
  int fd0, fd1;
  struct proc *p = myproc();

  argaddr(0, &fdarray);
  if (pipealloc(&rf, &wf) < 0)
    return -1;
  fd0 = -1;
  if ((fd0 = fdalloc(rf)) < 0 || (fd1 = fdalloc(wf)) < 0) {
    if (fd0 >= 0)
      p->ofile[fd0] = 0;
    fileclose(rf);
    fileclose(wf);
    return -1;
  }
  if (copyout(p->pagetable, p->sz, fdarray, (char *)&fd0, sizeof(fd0)) < 0 ||
      copyout(p->pagetable, p->sz, fdarray + sizeof(fd0), (char *)&fd1,
              sizeof(fd1)) < 0) {
    p->ofile[fd0] = 0;
    p->ofile[fd1] = 0;
    fileclose(rf);
    fileclose(wf);
    return -1;
  }
  return 0;
}
