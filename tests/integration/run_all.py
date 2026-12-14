#!/usr/bin/env python3
"""Boot xv6 in QEMU and run the integration test battery.

Uses a pseudo-terminal so each command starts only after the previous one
has returned to the shell prompt.  Run from the repository root:

    python3 tests/integration/run_all.py [--cpus N] [--timeout S] [cmd ...]

Without explicit commands it runs the full task-1 battery.  Output is
streamed to stdout with a per-command header; a non-zero exit status is
returned if any command times out.
"""

import argparse
import os
import pty
import re
import select
import subprocess
import sys
import time

DEFAULT_CMDS = [
    "echo INTEGRATION_START",
    # C: task 1 item 7/8
    "rwlocktest",
    "cputest",
    "affinitytest",
    "schedstress",
    "mlfqtest",
    # A: task 1 item 2/3
    "trace_test",
    "sandbox_test",
    "cli_test",
    "pid_test",
    "procinfo_test",
    # B: task 1 item 4/6
    "cowtest",
    "memquery",
    "ksharet",
    "superpaget",
    # D: task 1 item 5/9
    "backtrace",
    "timer",
    "bigfile",
    "symlink",
    "echo INTEGRATION_DONE",
]

PROMPT = re.compile(rb"\$ $")

# Commands with a known expected substring.  Waiting for the shell prompt is
# not enough: a POC that prints nonsense and exits still returns to the
# prompt.  Any of the listed substrings satisfies the entry.
EXPECT = {
    "kcheck": ["kernel scheduling invariants OK"],
    "poc_leak fd": ["poc_leak: done"],
    "poc_leak zombie": ["poc_leak: done"],
    "poc_leak sbrk": ["poc_leak: done"],
    "poc_leak limit": ["poc_leak: done"],
    "poc_ovf": ["stack smashing detected"],
    "poc_vuln": ["control flow hijacked"],
    "poc_fmt %lx.%lx.%lx.%lx.%lx": ["process survived"],
    "poc_fmt %s": ["process survived"],
    "poc_fmt --badptr": ["(bad-ptr)"],
    "poc_fmt %n": ["(bad-format:%n)"],
    "poc_sysdeny": ["denied=sandbox", "sandbox denials recorded"],
    "poc_perm": ["poc_perm: PASS"],
    "setpriv -u 100 poc_perm": ["poc_perm: PASS"],
    "encat -w secret123 secret.txt top secret data": ["stored encrypted"],
    "cat secret.txt": ["ENC2"],
    "encat -x secret.txt": ["on-disk bytes"],
    "encat -r wrongpass secret.txt": ["wrong password"],
    "encat -t secret.txt": ["flipped one ciphertext byte"],
    "secchan ok": ["demo complete (mode=ok)"],
    "secchan eavesdrop": ["on-wire frame"],
    "secchan tamper": ["handshake failed (authentication error)"],
    "secchan replay": ["replay/out-of-order frame rejected"],
    "kcorrupt": ["injected queue corruption detected"],
    "poc_tamper": ["integrity check failed"],
    "forktest": ["fork test OK"],
    "usertests -q": ["ALL TESTS PASSED"],
}

# Commands that appear more than once with different expected results, in
# order of occurrence: the first decryption succeeds, the post-tamper one
# must fail the MAC.
EXPECT_QUEUE = {
    "encat -r secret123 secret.txt": [
        ["plaintext: top secret data"],
        ["wrong password"],
    ],
}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cpus", type=int, default=3)
    ap.add_argument("--timeout", type=int, default=180,
                    help="per-command timeout in seconds")
    ap.add_argument("cmds", nargs="*", help="commands to run instead of defaults")
    args = ap.parse_args()
    cmds = args.cmds or DEFAULT_CMDS

    qemu = [
        "qemu-system-riscv64", "-machine", "virt", "-bios", "none",
        "-kernel", "kernel/kernel", "-m", "128M", "-smp", str(args.cpus),
        "-nographic", "-global", "virtio-mmio.force-legacy=false",
        "-drive", "file=fs.img,if=none,format=raw,id=x0",
        "-device", "virtio-blk-device,drive=x0,bus=virtio-mmio-bus.0",
    ]

    master, slave = pty.openpty()
    proc = subprocess.Popen(qemu, stdin=slave, stdout=slave, stderr=slave,
                            close_fds=True)
    os.close(slave)
    buf = b""

    def pump(deadline):
        """Read output until the prompt; return (status, output_chunk)."""
        nonlocal buf
        chunk = b""
        while time.time() < deadline:
            r, _, _ = select.select([master], [], [], 0.2)
            if master in r:
                try:
                    data = os.read(master, 65536)
                except OSError:
                    return None, chunk
                if not data:
                    return None, chunk
                chunk += data
                buf += data
                sys.stdout.buffer.write(data)
                sys.stdout.buffer.flush()
                if PROMPT.search(buf):
                    buf = buf[PROMPT.search(buf).end():]
                    return True, chunk
        return False, chunk

    def send(cmd):
        os.write(master, (cmd + "\n").encode())

    failed = []
    seen = {}
    # wait for first prompt
    ok, boot = pump(time.time() + 30)
    if ok is not True:
        print("\n[driver] boot timeout", file=sys.stderr)
        failed.append("<boot>")
    elif b"kernel integrity OK" not in boot:
        print("\n[driver] boot message did not report integrity OK",
              file=sys.stderr)
        failed.append("<boot> (no integrity OK)")
    else:
        for cmd in cmds:
            print("\n========== %s ==========" % cmd, flush=True)
            send(cmd)
            ok, out = pump(time.time() + args.timeout)
            if ok is not True:
                failed.append(cmd)
                # try to recover: send newline and keep going only if alive
                if ok is None:
                    break
            else:
                expects = None
                if cmd in EXPECT_QUEUE:
                    i = seen.get(cmd, 0)
                    seen[cmd] = i + 1
                    q = EXPECT_QUEUE[cmd]
                    expects = q[i] if i < len(q) else q[-1]
                elif cmd in EXPECT:
                    expects = EXPECT[cmd]
                if expects is not None:
                    text = out.decode("utf-8", "replace")
                    if not any(s in text for s in expects):
                        print("\n[driver] missing expected output for: %s" %
                              cmd, file=sys.stderr)
                        failed.append(cmd + " (expected output)")

    try:
        os.write(master, b"\x01x")  # Ctrl-A x
    except OSError:
        pass
    try:
        proc.wait(timeout=5)
    except subprocess.TimeoutExpired:
        proc.kill()
    os.close(master)

    if failed:
        print("\n[driver] FAILED/TIMEOUTED: %s" % " ".join(failed),
              file=sys.stderr)
        return 1
    print("\n[driver] all commands returned to the shell prompt")
    return 0


if __name__ == "__main__":
    sys.exit(main())
