#!/bin/sh
# Task 5 acceptance battery.
#
# Run from the xv6 root after a clean build with a fresh image:
#     make clean && make kernel/kernel fs.img
#     sh tests/security/run_task5.sh
#
# Note: poc_tamper rewrites the in-image "cat" on purpose, so rebuild fs.img
# afterwards before running anything else.

python3 tests/integration/run_all.py --timeout 240 \
  "echo TASK5_START" \
  "kcheck" \
  "poc_leak fd" \
  "poc_leak zombie" \
  "poc_leak sbrk" \
  "poc_leak limit" \
  "poc_ovf" \
  "poc_vuln" \
  "poc_fmt %lx.%lx.%lx.%lx.%lx" \
  "poc_fmt %s" \
  "poc_fmt --badptr" \
  "poc_fmt %n" \
  "poc_sysdeny" \
  "poc_perm" \
  "setpriv -u 100 poc_perm" \
  "encat -w secret123 secret.txt top secret data" \
  "cat secret.txt" \
  "encat -x secret.txt" \
  "encat -r secret123 secret.txt" \
  "encat -r wrongpass secret.txt" \
  "encat -t secret.txt" \
  "encat -r secret123 secret.txt" \
  "secchan ok" \
  "secchan eavesdrop" \
  "secchan tamper" \
  "secchan replay" \
  "kcorrupt" \
  "kcheck" \
  "poc_tamper" \
  "forktest" \
  "echo TASK5_DONE"
