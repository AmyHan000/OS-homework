# 任务一 D 实现记录（进行中）

## 1. Backtrace（完成）

- 接口：`SYS_backtrace = 48`，用户态 `int backtrace(void)`。
- 实现：`kernel/trap.c` 中 `backtrace()` 从 `s0` 帧指针链回溯，`fp-8` 为返回地址、`fp-16` 为上一帧；检查 16 字节对齐、内核栈范围、帧指针递增，最多 32 层。Makefile 已含 `-fno-omit-frame-pointer`。
- 测试：`user/backtrace.c`（`tests/trap/backtrace.c`），从嵌套用户函数与直接路径各调用一次。
- 结果：两次输出相同的内核调用链，`addr2line` 符号化确认顺序为
  `sys_backtrace → syscall → usertrap`（内层→外层），符合实际调用关系。
- 日志：`results/trap/backtrace.log`、`results/trap/backtrace-symbols.txt`。
- 说明：本工具回溯内核栈；用户态函数层级不进入内核栈，因此输出为内核调用链。

## 2. 定时器（完成）

- 接口：`SYS_timer = 49`，`int timer(op, arg)`：
  - `TIMER_ONESHOT(0)`：arg tick 后到期一次；
  - `TIMER_PERIODIC(1)`：每 arg tick 到期；
  - `TIMER_STOP(2)`：停止；
  - `TIMER_EXPIRATIONS(3)`：累计到期次数；
  - `TIMER_REMAINING(4)`：剩余 tick。
- 计时基准：进程运行期间收到的时钟中断 tick（纯睡眠不计时）。
- 字段：`proc.timer_interval/timer_left/timer_periodic/timer_expirations`（已登记 README §8.1；进程私有，无锁）。
- 接入：`trap.c` 的 `usertrap()`/`kerneltrap()` 在 `which_dev == 2` 时调用 `timer_tick(p)`，顺序为 `timer_tick → [sched_tick] → yield`，并留出 C 的 `sched_tick` 合并点；`p` 允许为 0。
- 测试：`user/timer.c`（`tests/trap/timer.c`）：
  - 单次：count=1；暂停后仍为 1；
  - 周期 3 tick：count=3；停止后不变（3→3）；
  - 子进程周期性定时器独立计数（count=2）。
- 日志：`results/trap/timer.log`。

## 3. 待办

- Trap 阶段截图待补拍。
- 大文件与符号链接（下一步）。
