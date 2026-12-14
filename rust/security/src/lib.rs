// Task 5: Rust security component for xv6-riscv.
//
// Built for the bare-metal `riscv64gc-unknown-none-elf` target with
// `--crate-type staticlib` (no std, panic = abort) and linked into the kernel
// as kernel/rustsec.a.  The C kernel calls these functions across the C ABI:
//   - rust_syscall_allowed: the syscall dispatcher's capability + sandbox
//     policy decision (safe Rust, no unsafe);
//   - rust_ct_eq:            constant-time byte comparison used by the
//     executable-integrity check;
//   - rust_zeroize:          volatile wipe of keys/passwords before free;
//   - rust_safe_copy:        bounds-checked NUL-terminating copy used in exec.
//
// The crate contains no `unsafe` code except the pointer loops below, each
// of which is length-bounded by the caller-supplied capacity.

#![no_std]

use core::panic::PanicInfo;

// Provided by the C kernel (kernel/bootcheck.c); never returns.
extern "C" {
    fn rust_panic_hook() -> !;
}

#[panic_handler]
fn panic(_info: &PanicInfo) -> ! {
    // A security component must never unwind silently: fail closed.
    unsafe { rust_panic_hook() }
}

/// Constant-time equality.  Returns 1 if the `n` bytes are equal, else 0.
/// Both pointers must be valid for `n` bytes.
#[no_mangle]
pub extern "C" fn rust_ct_eq(a: *const u8, b: *const u8, n: u64) -> u32 {
    if a.is_null() || b.is_null() {
        return 0;
    }
    let n = n as usize;
    let mut diff: u8 = 0;
    let mut i = 0usize;
    while i < n {
        unsafe {
            diff |= *a.add(i) ^ *b.add(i);
        }
        i += 1;
    }
    if diff == 0 {
        1
    } else {
        0
    }
}

/// Overwrite `n` bytes at `p` with zero using volatile writes so the
/// compiler cannot optimize the wipe away.
#[no_mangle]
pub extern "C" fn rust_zeroize(p: *mut u8, n: u64) {
    if p.is_null() {
        return;
    }
    let n = n as usize;
    let mut i = 0usize;
    while i < n {
        unsafe {
            core::ptr::write_volatile(p.add(i), 0);
        }
        i += 1;
    }
}

/// Bounds-checked, always-NUL-terminated copy.  Copies at most `dstcap - 1`
/// bytes from `src` (truncating `srclen`) and returns the byte count copied.
#[no_mangle]
pub extern "C" fn rust_safe_copy(
    dst: *mut u8,
    dstcap: u64,
    src: *const u8,
    srclen: u64,
) -> u64 {
    if dst.is_null() || dstcap == 0 {
        return 0;
    }
    let cap = dstcap as usize;
    let mut len = srclen as usize;
    if src.is_null() {
        len = 0;
    }
    if len >= cap {
        len = cap - 1;
    }
    let mut i = 0usize;
    while i < len {
        unsafe {
            *dst.add(i) = *src.add(i);
        }
        i += 1;
    }
    unsafe {
        *dst.add(len) = 0;
    }
    len as u64
}

/// One syscall policy decision: the caller must hold every capability in
/// `required`, and the syscall number must not be in the sandbox deny mask.
/// Returns 1 to allow, 0 to deny.  No pointer arithmetic, no unsafe.
#[no_mangle]
pub extern "C" fn rust_syscall_allowed(
    caps: u64,
    required: u64,
    deny_mask: u64,
    num: u64,
) -> u32 {
    if num >= 64 {
        return 0;
    }
    if required != 0 && (caps & required) != required {
        return 0;
    }
    if (deny_mask & (1u64 << num)) != 0 {
        return 0;
    }
    1
}
