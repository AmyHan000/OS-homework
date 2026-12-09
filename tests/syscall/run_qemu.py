#!/usr/bin/env python3
"""Run xv6 syscall tests with a disposable QEMU disk snapshot."""

import argparse
from contextlib import ExitStack
import os
from pathlib import Path
import re
import select
import signal
import subprocess
import sys
import tempfile
import time


ROOT = Path(__file__).resolve().parents[2]
PROMPT = re.compile(rb"(?m)^\$ ")
PANIC = re.compile(rb"(?m)^panic:")
TRACE_RECORD = re.compile(r"\[TRACE\] pid=(\d+) syscall=(\w+) number=(\d+)"
                          r" return=(-?\d+|noreturn)$", re.MULTILINE)

# The xv6 shell discards its child's exit status. Use a guest parent that waits
# for the test and reports the status it actually reaped.
PROCINFO_WAIT_SOURCE = r'''
#include "kernel/types.h"
#include "user/user.h"

int
main(void)
{
  char *argv[] = {"/procinfo_test", 0};
  int status;
  int pid = fork();

  if (pid < 0) {
    fprintf(2, "procinfo_wait: fork failed\n");
    exit(1);
  }
  if (pid == 0) {
    exec(argv[0], argv);
    fprintf(2, "procinfo_wait: exec failed\n");
    exit(1);
  }
  if (wait(&status) != pid) {
    fprintf(2, "procinfo_wait: wait failed\n");
    exit(1);
  }
  printf("procinfo_wait: pid=%d status=%d\n", pid, status);
  exit(status);
}
'''

PROCINFO_QEMU_RULE = """\
.PHONY: qemu-procinfo
qemu-procinfo: check-qemu-version kernel/kernel fs.img
	$(COMPILE.c) -o "$(PROCINFO_TMP)/procinfo_wait.o" "$(PROCINFO_TMP)/procinfo_wait.c"
	$(LD) $(LDFLAGS) -T $(U)/user.ld -o "$(PROCINFO_TMP)/_procinfo_wait" "$(PROCINFO_TMP)/procinfo_wait.o" $(ULIB)
	ln -s "$(CURDIR)/$(U)" "$(CURDIR)/README" "$(PROCINFO_TMP)/"
	cd "$(PROCINFO_TMP)" && "$(CURDIR)/mkfs/mkfs" fs.img README $(UPROGS) _procinfo_wait
	$(QEMU) $(subst file=fs.img,file=$(PROCINFO_TMP)/fs.img,$(QEMUOPTS))
"""


class TestFailure(Exception):
    pass


def require_line(output, pattern):
    match = re.search(rf"^{pattern}$", output, re.MULTILINE)
    if match is None:
        raise TestFailure(f"missing expected console line: {pattern}")
    return match


class Guest:
    def __init__(self, process):
        self.process = process

    def wait_for_prompt(self, timeout):
        output = bytearray()
        deadline = time.monotonic() + timeout
        fd = self.process.stdout.fileno()
        while True:
            remaining = deadline - time.monotonic()
            if remaining <= 0 or not select.select([fd], [], [], remaining)[0]:
                raise TestFailure(f"shell prompt timed out after {timeout} seconds")
            chunk = os.read(fd, 4096)
            if not chunk:
                raise TestFailure("QEMU exited before returning to the shell")
            chunk = chunk.replace(b"\r", b"")
            output.extend(chunk)
            sys.stdout.buffer.write(chunk)
            sys.stdout.flush()

            if PANIC.search(output):
                raise TestFailure("xv6 kernel panic")
            if PROMPT.search(output):
                return output.decode("utf-8", errors="replace")

    def run(self, command, timeout=45):
        print(f"\n[host] {command}", flush=True)
        self.process.stdin.write(command.encode("ascii") + b"\n")
        self.process.stdin.flush()
        return self.wait_for_prompt(timeout)


def trace_tests(guest):
    output = guest.run("trace_test")
    report = require_line(output, r"trace_test: PASS \(traced=(\d+) inherited=(\d+) control=(\d+)\)")
    traced, inherited, control = report.groups()
    if len({traced, inherited, control}) != 3 or "0" in report.groups():
        raise TestFailure("trace test did not report three distinct process IDs")
    expected = [
        (traced, "getpid", "11", traced),
        (traced, "close", "21", "-1"),
        (traced, "close", "21", "0"),
        (inherited, "exec", "7", "2"),
        (inherited, "getpid", "11", inherited),
        (inherited, "exit", "2", "noreturn"),
    ]
    actual = []
    for line in output.splitlines():
        if "[TRACE]" not in line:
            continue
        record = TRACE_RECORD.fullmatch(line)
        if record is None:
            raise TestFailure(f"malformed trace record: {line}")
        actual.append(record.groups())
    if actual != expected:
        raise TestFailure(f"trace records {actual} did not match {expected}")

    enabled = guest.run("trace 0x80 echo traced-cli")
    require_line(enabled, r"\[TRACE\] pid=[1-9]\d* syscall=exec number=7 return=2")
    require_line(enabled, "traced-cli")
    all_calls = guest.run("trace all echo trace-all-cli")
    records = TRACE_RECORD.findall(all_calls)
    if not records or not re.search(r"^trace-all-cli(?:\[TRACE\]|$)", all_calls, re.MULTILINE):
        raise TestFailure("trace all did not report records and payload")
    pid = records[0][0]
    expected = [(pid, "exec", "7", "2"), (pid, "write", "16", "13"),
                (pid, "write", "16", "1"), (pid, "exit", "2", "noreturn")]
    if records != expected:
        raise TestFailure(f"trace all records {records} did not match {expected}")

    disabled = guest.run("trace 0 echo trace-off-cli")
    require_line(disabled, "trace-off-cli")
    if "[TRACE]" in disabled:
        raise TestFailure("trace launcher emitted records with mask 0")
    invalid = guest.run("trace 0x8000000000000000 echo trace-invalid-cli")
    require_line(invalid, "trace: mask selects an unknown syscall")
    if "trace-invalid-cli" in invalid.splitlines():
        raise TestFailure("trace launcher executed the command after rejecting its mask")


def sandbox_tests(guest):
    require_line(guest.run("sandbox_test"),
                 r"sandbox_test: PASS \(rules, file effects, inheritance and isolation\)")

    require_line(guest.run("sandbox allow 0x10080 echo sandbox-cli"), "sandbox-cli")
    guest.run("echo sandbox-kept > /sbx_cli")
    denied = guest.run("trace 0x40000 sandbox deny 0x40000 rm /sbx_cli")
    require_line(denied, r"\[TRACE\] pid=[1-9]\d* syscall=unlink number=18 return=-1 denied=1")
    require_line(denied, r"rm: /sbx_cli failed to delete")
    require_line(guest.run("cat /sbx_cli"), "sandbox-kept")
    guest.run("rm /sbx_cli")
    require_line(guest.run("cat /sbx_cli"), r"cat: cannot open /sbx_cli")

    invalid = guest.run("sandbox deny 0x8000000000000000 echo sandbox-invalid-cli")
    require_line(invalid, "sandbox: invalid rule or configuration denied")
    if "sandbox-invalid-cli" in invalid.splitlines():
        raise TestFailure("sandbox launcher executed the command after rejecting its mask")


def cli_tests(guest):
    require_line(guest.run("cli_test"), r"cli_test: PASS \(6 cases\)")


def pid_tests(guest):
    require_line(guest.run("pid_test"), "pid_test: PASS")


def procinfo_tests(guest):
    output = guest.run("procinfo_wait")
    waited = require_line(output, r"procinfo_wait: pid=([1-9]\d*) status=(-?\d+)")
    test_pid, status = map(int, waited.groups())
    if status != 0:
        raise TestFailure(f"procinfo_test (pid {test_pid}) exited with status {status}")

    require_line(output, r"procinfo_test: bounds \(normal=0 last=0 end=-1 partial=-1"
                 r" cross=0 readonly=-1 guard=-1 unmapped=-1 high=-1\)")
    child = r"pid=([1-9]\d*) parent_pid=([1-9]\d*) mlfq_level=-1"
    records = (
        require_line(output, rf"procinfo_test: runnable {child} killed=0 xstate=0 reaped"),
        require_line(output, rf"procinfo_test: zombie {child} killed=0 xstate=37 reaped"),
        require_line(output, rf"procinfo_test: zombie {child} killed=1 xstate=-1 reaped"),
    )
    children = set()
    for record in records:
        pid, parent_pid = map(int, record.groups())
        if parent_pid != test_pid or pid == test_pid or pid in children:
            raise TestFailure("procinfo snapshots did not identify three distinct test children")
        children.add(pid)

    passed = require_line(output, "procinfo_test: PASS")
    if passed.start() > waited.start():
        raise TestFailure("procinfo_test reported PASS after it was reaped")


def stop(process):
    try:
        os.killpg(process.pid, signal.SIGTERM)
    except ProcessLookupError:
        return
    try:
        process.wait(timeout=5)
    except subprocess.TimeoutExpired:
        os.killpg(process.pid, signal.SIGKILL)
        process.wait()


def main():
    suites = {"trace": trace_tests, "sandbox": sandbox_tests, "cli": cli_tests,
              "pid": pid_tests, "procinfo": procinfo_tests}
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--suite", choices=suites, required=True)
    parser.add_argument("--cpus", type=int, choices=range(1, 9), default=3)
    parser.add_argument("--no-build", action="store_true", help="boot the existing kernel and image")
    args = parser.parse_args()

    command = ["make", "-s"]
    if args.no_build:
        command.extend(["-o", "kernel/kernel", "-o", "fs.img"])
    command.extend([f"CPUS={args.cpus}", "QEMU=qemu-system-riscv64 -snapshot"])
    try:
        with ExitStack() as stack:
            if args.suite == "procinfo":
                workspace = Path(stack.enter_context(
                    tempfile.TemporaryDirectory(prefix="xv6-procinfo-", dir="/tmp")))
                (workspace / "procinfo_wait.c").write_text(PROCINFO_WAIT_SOURCE, encoding="ascii")
                rules = workspace / "qemu.mk"
                rules.write_text(PROCINFO_QEMU_RULE, encoding="ascii")
                command.extend(["-f", "Makefile", "-f", str(rules),
                                f"PROCINFO_TMP={workspace}", "qemu-procinfo"])
            else:
                command.append("qemu")
            process = stack.enter_context(subprocess.Popen(
                command, cwd=ROOT, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT, start_new_session=True))
            try:
                guest = Guest(process)
                boot = guest.wait_for_prompt(90)
                require_line(boot, "xv6 kernel is booting")
                for hart in range(1, args.cpus):
                    require_line(boot, f"hart {hart} starting")
                suites[args.suite](guest)
                require_line(guest.run("echo shell-alive"), "shell-alive")
            finally:
                stop(process)
    except (OSError, TestFailure) as error:
        print(f"\n[host] FAIL: {error}", file=sys.stderr)
        return 1
    print(f"\n[host] PASS: {args.suite}, CPUS={args.cpus}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
