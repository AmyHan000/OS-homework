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
        """Read available output until prompt seen or deadline passes."""
        nonlocal buf
        while time.time() < deadline:
            r, _, _ = select.select([master], [], [], 0.2)
            if master in r:
                try:
                    data = os.read(master, 65536)
                except OSError:
                    return None
                if not data:
                    return None
                buf += data
                sys.stdout.buffer.write(data)
                sys.stdout.buffer.flush()
                if PROMPT.search(buf):
                    buf = buf[PROMPT.search(buf).end():]
                    return True
        return False

    def send(cmd):
        os.write(master, (cmd + "\n").encode())

    failed = []
    # wait for first prompt
    if not pump(time.time() + 30):
        print("\n[driver] boot timeout", file=sys.stderr)
        failed.append("<boot>")
    else:
        for cmd in cmds:
            print("\n========== %s ==========" % cmd, flush=True)
            send(cmd)
            ok = pump(time.time() + args.timeout)
            if ok is not True:
                failed.append(cmd)
                # try to recover: send newline and keep going only if alive
                if ok is None:
                    break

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
