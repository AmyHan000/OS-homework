K=kernel
U=user

OBJS = \
  $K/entry.o \
  $K/start.o \
  $K/console.o \
  $K/printk.o \
  $K/uart.o \
  $K/kalloc.o \
  $K/spinlock.o \
  $K/rwlock.o \
  $K/string.o \
  $K/main.o \
  $K/vm.o \
  $K/proc.o \
  $K/timer.o \
  $K/swtch.o \
  $K/trampoline.o \
  $K/trap.o \
  $K/syscall.o \
  $K/sysproc.o \
  $K/bootcheck.o \
  $K/random.o \
  $K/tweetnacl.o \
  $K/bio.o \
  $K/fs.o \
  $K/crypto.o \
  $K/stackguard.o \
  $K/log.o \
  $K/sleeplock.o \
  $K/file.o \
  $K/pipe.o \
  $K/exec.o \
  $K/sysfile.o \
  $K/kernelvec.o \
  $K/plic.o \
  $K/virtio_disk.o

# riscv64-unknown-elf- or riscv64-linux-gnu-
# perhaps in /opt/riscv/bin
#TOOLPREFIX = 

# Try to infer the correct TOOLPREFIX if not set
ifndef TOOLPREFIX
TOOLPREFIX := $(shell if riscv64-unknown-elf-objdump -i 2>&1 | grep 'elf64-big' >/dev/null 2>&1; \
	then echo 'riscv64-unknown-elf-'; \
	elif riscv64-elf-objdump -i 2>&1 | grep 'elf64-big' >/dev/null 2>&1; \
	then echo 'riscv64-elf-'; \
	elif riscv64-none-elf-objdump -i 2>&1 | grep 'elf64-big' >/dev/null 2>&1; \
	then echo 'riscv64-none-elf-'; \
	elif riscv64-linux-gnu-objdump -i 2>&1 | grep 'elf64-big' >/dev/null 2>&1; \
	then echo 'riscv64-linux-gnu-'; \
	elif riscv64-unknown-linux-gnu-objdump -i 2>&1 | grep 'elf64-big' >/dev/null 2>&1; \
	then echo 'riscv64-unknown-linux-gnu-'; \
	else echo "***" 1>&2; \
	echo "*** Error: Couldn't find a riscv64 version of GCC/binutils." 1>&2; \
	echo "*** To turn off this error, run 'gmake TOOLPREFIX= ...'." 1>&2; \
	echo "***" 1>&2; exit 1; fi)
endif

QEMU = qemu-system-riscv64
MIN_QEMU_VERSION = 7.2

CC = $(TOOLPREFIX)gcc
LD = $(TOOLPREFIX)ld
OBJCOPY = $(TOOLPREFIX)objcopy
OBJDUMP = $(TOOLPREFIX)objdump

# Task 5: Rust security component.  A no_std crate for bare-metal riscv64,
# built as a static library and linked into the kernel.
RUSTC = rustc
RUST_TARGET = riscv64gc-unknown-none-elf
RUSTFLAGS = --target $(RUST_TARGET) --edition 2021 --crate-type staticlib \
	-C panic=abort -C opt-level=2 -C debuginfo=0 \
	-C code-model=medium -C relocation-model=static

# RUST=0 links C fallbacks (kernel/rust_fallback.c) for machines without a
# Rust toolchain; the default build uses the Rust component.
RUST ?= 1
ifeq ($(RUST),1)
SECURITY_OBJ = $K/rustsec.a
else
SECURITY_OBJ = $K/rust_fallback.o
endif

# Deterministic builds.
DETFLAGS = -ffile-prefix-map='$(CURDIR)'=.

CFLAGS = -Wall -Werror -Wno-unknown-attributes -O -fno-omit-frame-pointer -ggdb -gdwarf-2
CFLAGS += $(DETFLAGS)
CFLAGS += -march=rv64gc
CFLAGS += -std=gnu99
CFLAGS += -MD
CFLAGS += -mcmodel=medany
CFLAGS += -ffreestanding
CFLAGS += -fno-common -nostdlib
CFLAGS += -fno-delete-null-pointer-checks
CFLAGS += -fno-builtin-strncpy -fno-builtin-strncmp -fno-builtin-strlen -fno-builtin-memset
CFLAGS += -fno-builtin-memmove -fno-builtin-memcmp -fno-builtin-log -fno-builtin-bzero
CFLAGS += -fno-builtin-strchr -fno-builtin-exit -fno-builtin-malloc -fno-builtin-putc
CFLAGS += -fno-builtin-free
CFLAGS += -fno-builtin-memcpy -Wno-main
CFLAGS += -fno-builtin-printf -fno-builtin-fprintf -fno-builtin-vprintf
CFLAGS += -I.
# Task 5: stack-smashing protection (canary) for kernel and user code.
# __stack_chk_guard/__stack_chk_fail are provided in kernel/stackguard.c
# and user/ulib.c.
CFLAGS += -fstack-protector-strong
# Task 5: probe large stack frames so a stack-clash overflow faults.
CFLAGS += -fstack-clash-protection

# Disable PIE when possible (for Ubuntu 16.10 toolchain)
ifneq ($(shell $(CC) -dumpspecs 2>/dev/null | grep -e '[^f]no-pie'),)
CFLAGS += -fno-pie -no-pie
endif
ifneq ($(shell $(CC) -dumpspecs 2>/dev/null | grep -e '[^f]nopie'),)
CFLAGS += -fno-pie -nopie
endif

LDFLAGS = -z max-page-size=4096

# Task 5: trusted boot.  The expected FNV-1a of the kernel .text must be
# embedded in the image, but it can only be computed after linking, and the
# embedded constant must not change .text.  Two-stage recipe:
#   1. link with a placeholder constant, extract and hash .text;
#   2. recompile the constant (it lives in .rodata), relink, and assert that
#      .text is byte-identical to the measured one.
$K/hash_dummy.c: Makefile
	@echo '#include "types.h"' > $@
	@echo '// generated: placeholder for the two-stage boot-hash link' >> $@
	@echo 'uchar boot_expected_hash[64] __attribute__((section(".data"))) = {' >> $@
	@echo '  0,' >> $@
	@echo '};' >> $@

$K/hash_dummy.o: $K/hash_dummy.c
	$(CC) $(CFLAGS) -c -o $@ $<

$K/rustsec.a: rust/security/src/lib.rs
	$(RUSTC) $(RUSTFLAGS) --crate-name security -o $@ $<

$K/kernel: $(OBJS) $K/kernel.ld $K/hash_dummy.o tools/hashgen $(SECURITY_OBJ)
	$(LD) $(LDFLAGS) -T $K/kernel.ld -o $K/kernel.tmp $(OBJS) \
	  $K/hash_dummy.o $(SECURITY_OBJ)
	$(OBJCOPY) -O binary $K/kernel.tmp $K/kernel.bin
	END=$$($(OBJDUMP) -t $K/kernel.tmp | awk '$$NF=="_measure_end"{print $$1}'); \
	LEN=$$((0x$$END - 0x80000000)); \
	head -c $$LEN $K/kernel.bin > $K/kernel_measure.bin; \
	tools/hashgen -b $K/kernel_measure.bin > $K/kernel_hash.c; \
	$(CC) $(CFLAGS) -c -o $K/hash_const.o $K/kernel_hash.c; \
	$(LD) $(LDFLAGS) -T $K/kernel.ld -o $K/kernel $(OBJS) \
	  $K/hash_const.o $(SECURITY_OBJ); \
	$(OBJCOPY) -O binary $K/kernel $K/kernel.bin; \
	END2=$$($(OBJDUMP) -t $K/kernel | awk '$$NF=="_measure_end"{print $$1}'); \
	LEN2=$$((0x$$END2 - 0x80000000)); \
	head -c $$LEN2 $K/kernel.bin > $K/kernel_measure_final.bin; \
	HASH=$$(tools/hashgen -f $K/kernel_measure.bin); \
	HASH2=$$(tools/hashgen -f $K/kernel_measure_final.bin); \
	if [ "$$HASH" != "$$HASH2" ] || [ $$LEN -ne $$LEN2 ]; then \
	  echo "*** measured kernel range changed after embedding the hash" 1>&2; \
	  rm -f $K/kernel; exit 1; \
	fi
	rm -f $K/kernel.tmp $K/kernel.bin $K/kernel_measure.bin \
	  $K/kernel_measure_final.bin
	$(OBJDUMP) -S $K/kernel > $K/kernel.asm
	$(OBJDUMP) -t $K/kernel | sed '1,/SYMBOL TABLE/d; s/ .* / /; /^$$/d' > $K/kernel.sym

$K/%.o: $K/%.S
	$(CC) -march=rv64gc -g $(DETFLAGS) -c -o $@ $<

tags: $(OBJS)
	etags kernel/*.S kernel/*.c

ULIB = $U/ulib.o $U/usys.o $U/printf.o $U/umalloc.o

_%: %.o $(ULIB) $U/user.ld
	$(LD) $(LDFLAGS) -T $U/user.ld -o $@ $< $(ULIB)
	$(OBJDUMP) -S $@ > $*.asm
	$(OBJDUMP) -t $@ | sed '1,/SYMBOL TABLE/d; s/ .* / /; /^$$/d' > $*.sym

$U/usys.S : $U/usys.pl
	perl $U/usys.pl > $U/usys.S

$U/usys.o : $U/usys.S
	$(CC) $(CFLAGS) -c -o $U/usys.o $U/usys.S

# C's task-1 test programs live under tests/<module>/ (see README.md §3).
# Explicit rules (rather than a cross-directory pattern rule) so that older
# GNU make versions (e.g. macOS's 3.81) resolve them reliably too.
$U/rwlocktest.o: tests/smp/rwlocktest.c
	$(CC) $(CFLAGS) -c -o $@ $<

$U/mlfqtest.o: tests/scheduler/mlfqtest.c
	$(CC) $(CFLAGS) -c -o $@ $<

$U/cputest.o: tests/scheduler/cputest.c
	$(CC) $(CFLAGS) -c -o $@ $<

$U/affinitytest.o: tests/scheduler/affinitytest.c
	$(CC) $(CFLAGS) -c -o $@ $<

$U/schedstress.o: tests/scheduler/schedstress.c
	$(CC) $(CFLAGS) -c -o $@ $<

# Task 5: the vulnerable build keeps the old (canary-free) layout on purpose,
# so the demo can show the overflow hijacking control flow.
$U/poc_vuln.o: user/poc_ovf.c
	$(CC) $(filter-out -fstack-protector-strong,$(CFLAGS)) -fno-stack-protector -c -o $@ $<

$U/_forktest: $U/forktest.o $(ULIB)
	# forktest has less library code linked in - needs to be small
	# in order to be able to max out the proc table.  No -N: Task 5's W^X
	# check in exec() rejects RWX segments.
	$(LD) $(LDFLAGS) -e main -Ttext 0 -o $U/_forktest $U/forktest.o $U/ulib.o $U/usys.o
	$(OBJDUMP) -S $U/_forktest > $U/forktest.asm

# Task 5: generate the trusted-executable digest table from the built UPROGS.
# exec() verifies the ELF image against this table before loading it.  The
# host tool reuses the ported TweetNaCl SHA-512 implementation.
tools/hashgen: tools/hashgen.c $K/tweetnacl.c $K/tweetnacl.h
	gcc -O2 -I. -o $@ tools/hashgen.c $K/tweetnacl.c

$K/exec.o: $K/trusted.h

mkfs/mkfs: mkfs/mkfs.c $K/fs.h $K/param.h
	gcc -Wno-unknown-attributes -I. -o mkfs/mkfs mkfs/mkfs.c

# Prevent deletion of intermediate files, e.g. cat.o, after first build, so
# that disk image changes after first build are persistent until clean.  More
# details:
# http://www.gnu.org/software/make/manual/html_node/Chained-Rules.html
.PRECIOUS: %.o

SYSCALL_TESTS = trace_test sandbox_test cli_test pid_test procinfo_test
SYSCALL_TEST_OBJS = $(addprefix $U/,$(addsuffix .o,$(SYSCALL_TESTS)))

$(SYSCALL_TEST_OBJS): $U/%.o: tests/syscall/%.c
	$(COMPILE.c) $(OUTPUT_OPTION) $<

UPROGS=\
	$U/_cat\
	$U/_echo\
	$U/_forktest\
	$U/_grep\
	$U/_init\
	$U/_kill\
	$U/_ln\
	$U/_ls\
	$U/_mkdir\
	$U/_rm\
	$U/_sh\
	$U/_stressfs\
	$U/_usertests\
	$U/_grind\
	$U/_wc\
	$U/_zombie\
	$U/_logstress\
	$U/_forphan\
	$U/_dorphan\
	$U/_backtrace\
	$U/_timer\
	$U/_bigfile\
	$U/_symlink\
	$U/_sync\
	$U/_rwlocktest\
	$U/_mlfqtest\
	$U/_cputest\
	$U/_affinitytest\
	$U/_schedstress\
	$U/_trace\
	$U/_procinfo\
	$U/_sandbox\
	$(addprefix $U/_,$(SYSCALL_TESTS))\
	$U/_procinfo_wait\
	$U/_cowtest\
	$U/_memquery\
	$U/_ksharet\
	$U/_superpaget\
	$U/_poc_ovf\
	$U/_poc_vuln\
	$U/_poc_fmt\
	$U/_poc_tamper\
	$U/_poc_sysdeny\
	$U/_poc_leak\
	$U/_poc_perm\
	$U/_setpriv\
	$U/_secchan\
	$U/_kcheck\
	$U/_kcorrupt\
	$U/_encat

# Defined after UPROGS so the prerequisite list expands correctly.
$K/trusted.h: $(UPROGS) tools/hashgen
	tools/hashgen $(UPROGS) > $@

# Task 5: the secure-channel demo uses the ported TweetNaCl library too, so
# it needs a user-space copy of tweetnacl.o and the rng()-backed randombytes.
$U/tweetnacl.o: $K/tweetnacl.c $K/tweetnacl.h
	$(CC) $(CFLAGS) -c -o $@ $<

$K/tweetnacl.o: $K/tweetnacl.h

$U/_secchan: $U/secchan.o $U/tweetnacl.o $U/nacl_random.o $(ULIB) $U/user.ld
	$(LD) $(LDFLAGS) -T $U/user.ld -o $@ $U/secchan.o $U/tweetnacl.o \
	  $U/nacl_random.o $(ULIB)
	$(OBJDUMP) -S $@ > $U/secchan.asm
	$(OBJDUMP) -t $@ | sed '1,/SYMBOL TABLE/d; s/ .* / /; /^$$/d' > $U/secchan.sym

fs.img: mkfs/mkfs README $(UPROGS)
	mkfs/mkfs fs.img README $(UPROGS)

-include kernel/*.d user/*.d

clean: 
	rm -f *.tex *.dvi *.idx *.aux *.log *.ind *.ilg \
	*/*.o */*.d */*.asm */*.sym \
	$K/kernel fs.img \
	$K/kernel.tmp $K/kernel.bin $K/kernel_measure.bin \
	$K/kernel_measure_final.bin $K/kernel_hash.c $K/kernel_hash.d \
	$K/hash_dummy.c $K/hash_dummy.o $K/hash_const.o \
	$K/rustsec.a \
	mkfs/mkfs .gdbinit \
        $U/usys.S \
	$(UPROGS)

# try to generate a unique GDB port
GDBPORT = $(shell expr `id -u` % 5000 + 25000)
# QEMU's gdb stub command line changed in 0.11
QEMUGDB = $(shell if $(QEMU) -help | grep -q '^-gdb'; \
	then echo "-gdb tcp::$(GDBPORT)"; \
	else echo "-s -p $(GDBPORT)"; fi)
ifndef CPUS
CPUS := 3
endif

QEMUOPTS = -machine virt -bios none -kernel $K/kernel -m 128M -smp $(CPUS) -nographic
QEMUOPTS += -global virtio-mmio.force-legacy=false
QEMUOPTS += -drive file=fs.img,if=none,format=raw,id=x0
QEMUOPTS += -device virtio-blk-device,drive=x0,bus=virtio-mmio-bus.0

qemu: check-qemu-version $K/kernel fs.img
	$(QEMU) $(QEMUOPTS)

.gdbinit: .gdbinit.tmpl-riscv
	sed "s/:1234/:$(GDBPORT)/" < $^ > $@

qemu-gdb: $K/kernel .gdbinit fs.img
	@echo "*** Now run 'gdb' in another window." 1>&2
	$(QEMU) $(QEMUOPTS) -S $(QEMUGDB)

print-gdbport:
	@echo $(GDBPORT)

QEMU_VERSION := $(shell $(QEMU) --version | head -n 1 | sed -E 's/^QEMU emulator version ([0-9]+\.[0-9]+)\..*/\1/')
check-qemu-version:
	@if [ "$(shell echo "$(QEMU_VERSION) >= $(MIN_QEMU_VERSION)" | bc)" -eq 0 ]; then \
		echo "ERROR: Need qemu version >= $(MIN_QEMU_VERSION)"; \
		exit 1; \
	fi

.PHONY: fmt
fmt:
	clang-format -i $(wildcard kernel/*.[ch] user/*.[ch] mkfs/*.c)
