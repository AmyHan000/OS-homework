// Task 5: encrypted-file tool.
//
//   encat -w <password> <file> <text...>   encrypt text into file
//   encat -r <password> <file>             decrypt file to stdout
//   encat -x <file>                        hex dump what is on disk
//   encat -t <file>                        flip one ciphertext byte (tamper)
//
// Only encopen() carries the password; plain cat/open shows the ENC2 header
// and ciphertext.  The AEAD (XSalsa20-Poly1305) makes any modification of the
// on-disk bytes detectable, so -t makes a later -r fail authentication.

#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/fcntl.h"
#include "user/user.h"

#define BUF 1900
#define FBUF 2048
#define TAMPER_OFF 60 // inside the ciphertext of a non-empty file

static char dbuf[FBUF];

static char
hexc(int v)
{
  return v < 10 ? '0' + v : 'a' + (v - 10);
}

int
main(int argc, char **argv)
{
  char buf[BUF + 1];
  int fd, n, len;

  if (argc >= 2 && strcmp(argv[1], "-w") == 0 && argc >= 5) {
    len = 0;
    for (int i = 4; i < argc && len < BUF; i++) {
      int l = strlen(argv[i]);
      if (i > 4 && len < BUF)
        buf[len++] = ' ';
      for (int j = 0; j < l && len < BUF; j++)
        buf[len++] = argv[i][j];
    }
    fd = encopen(argv[3], O_CREATE | O_RDWR, argv[2]);
    if (fd < 0 || encwrite(fd, buf, len) < 0) {
      printf("encat: encrypt failed\n");
      exit(1);
    }
    close(fd);
    printf("encat: wrote %d plaintext bytes (stored encrypted)\n", len);
    exit(0);
  }

  if (argc >= 4 && strcmp(argv[1], "-r") == 0) {
    fd = encopen(argv[3], O_RDONLY, argv[2]);
    if (fd < 0 || (n = encread(fd, buf, BUF)) < 0) {
      printf("encat: wrong password or corrupted file\n");
      exit(1);
    }
    close(fd);
    buf[n] = 0;
    printf("encat: plaintext: %s\n", buf);
    exit(0);
  }

  if (argc >= 3 && strcmp(argv[1], "-x") == 0) {
    if ((fd = open(argv[2], O_RDONLY)) < 0) {
      printf("encat: open failed\n");
      exit(1);
    }
    n = read(fd, buf, 32);
    close(fd);
    printf("encat: on-disk bytes (%d): ", n);
    for (int i = 0; i < n; i++) {
      printf("%c%c ", hexc((buf[i] >> 4) & 0xf), hexc(buf[i] & 0xf));
    }
    printf("\n");
    exit(0);
  }

  if (argc >= 3 && strcmp(argv[1], "-t") == 0) {
    if ((fd = open(argv[2], O_RDWR)) < 0) {
      printf("encat: open failed\n");
      exit(1);
    }
    n = 0;
    while (n < FBUF && (len = read(fd, dbuf + n, FBUF - n)) > 0)
      n += len;
    close(fd);
    if (n <= TAMPER_OFF) {
      printf("encat: file too short to tamper\n");
      exit(1);
    }
    dbuf[TAMPER_OFF] ^= 0x01;
    unlink(argv[2]);
    if ((fd = open(argv[2], O_CREATE | O_RDWR)) < 0 ||
        write(fd, dbuf, n) != n) {
      printf("encat: rewrite failed\n");
      exit(1);
    }
    close(fd);
    printf("encat: flipped one ciphertext byte; -r should now fail the MAC\n");
    exit(0);
  }

  printf("usage: encat -w <password> <file> <text...>\n");
  printf("       encat -r <password> <file>\n");
  printf("       encat -x <file>\n");
  printf("       encat -t <file>\n");
  exit(1);
}
