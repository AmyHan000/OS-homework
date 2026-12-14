// On-disk file system format.
// Both the kernel and user programs use this header file.

#define ROOTINO 1    // root i-number
#define BSIZE   1024 // block size

// Disk layout:
// [ boot block | super block | log | inode blocks |
//                                          free bit map | data blocks]
//
// mkfs computes the super block and builds an initial file system. The
// super block describes the disk layout:
struct superblock {
  uint magic;      // Must be FSMAGIC
  uint size;       // Size of file system image (blocks)
  uint nblocks;    // Number of data blocks
  uint ninodes;    // Number of inodes.
  uint nlog;       // Number of log blocks
  uint logstart;   // Block number of first log block
  uint inodestart; // Block number of first inode block
  uint bmapstart;  // Block number of first free map block
};

#define FSMAGIC 0x10203040

#define NDIRECT   12
#define NINDIRECT (BSIZE / sizeof(uint))
// a file starts with the legacy single-indirect layout; once it grows
// past NINDIRECT indirect blocks it converts to two-level indirect
// addressing (see bmap), so the maximum is NDIRECT + NINDIRECT^2 blocks.
#define MAXFILE   (NDIRECT + NINDIRECT * NINDIRECT)
#define NLINK_MAX 32767 // nlink is a short; refuse links past its maximum

// Task 5 DAC: permission bits (owner/group/other, 3 bits each).
#define IACC_X 1 // execute / search
#define IACC_W 2 // write
#define IACC_R 4 // read

// On-disk inode structure.
// Task 5 DAC adds mode/uid.  The reserved tail pads the record to 128 bytes
// so BSIZE % sizeof(dinode) == 0 (IPB) and so the task-1 bigfile layout flag
// in major/minor is not disturbed.
struct dinode {
  short type;              // File type
  short major;             // Major device number (T_DEVICE only)
  short minor;             // Minor device number (T_DEVICE only) / bigfile flag
  short nlink;             // Number of links to inode in file system
  ushort mode;             // Task 5: permission bits (IACC_*)
  ushort uid;              // Task 5: owner uid
  uint size;               // Size of file (bytes)
  uint addrs[NDIRECT + 1]; // Data block addresses
  uint reserved[15];       // pad struct dinode to 128 bytes
};

// Inodes per block.
#define IPB (BSIZE / sizeof(struct dinode))

// Block containing inode i
#define IBLOCK(i, sb) ((i) / IPB + sb.inodestart)

// Bitmap bits per block
#define BPB (BSIZE * 8)

// Block of free map containing bit for block b
#define BBLOCK(b, sb) ((b) / BPB + sb.bmapstart)

// Directory is a file containing a sequence of dirent structures.
#define DIRSIZ 14

// The name field may have DIRSIZ characters and not end in a NUL
// character.
struct dirent {
  ushort inum;
  char name[DIRSIZ] __attribute__((nonstring));
};
