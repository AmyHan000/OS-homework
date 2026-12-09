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

## 3. 大文件（完成）

- 方案：保持 `struct dinode` 布局不变，用 `dinode.minor` 记录寻址模式（0=传统一级间接，1=二级间接）；文件首次增长到原上限（12+256 块）以上时，在 `bmap` 中分配二级根块和一级间接块，复制原指针后转换。
- `bmap`/`itrunc` 按模式分支；`MAXFILE` 改为 `NDIRECT + NINDIRECT²`（理论约 64MB，实际受 `fs.img` 2000 块限制）。
- 测试（`user/bigfile.c`）：写入/读回 300KB（超过原 268KB 上限）并校验、`stat` 大小；小文件回归；删除后创建 800KB 文件成功（证明块已释放）。
- 日志：`results/filesystem/bigfile.log`。

## 4. 符号链接与 O_NOFOLLOW（完成）

- 类型 `T_SYMLINK=4`；系统调用 50 `symlink(target, path)`；目标字符串存入链接 inode 的数据区，长度受 `MAXPATH` 限制。
- `namex` 重写为 `namex_at(base, path, ..., follow, depth)`：
  - 中间/最终链接均跟随；相对目标以链接所在目录为基准；
  - 深度上限 8（避免内核栈溢出，曾用 10 时环路测试栈溢出 panic）；
  - 悬空/循环/超长目标返回失败；
  - `follow=0` 时最终组件为链接则拒绝，实现 `O_NOFOLLOW`。
- `sys_open` 在带 `O_NOFOLLOW` 时使用 `namei_nofollow()`。
- 测试（`user/symlink.c`）：相对链接、绝对链接、相对父目录解析、中间目录链接、悬空、环路、`O_NOFOLLOW`（链接失败/普通文件成功）、普通路径回归，全部通过。
- 日志：`results/filesystem/symlink.log`。

## 5. 状态与待办

- 截图已归档：`results/trap/backtrace.png`、`timer.png`、`results/filesystem/bigfile.png`、`symlink.png`。
- D 分支已推送（`fe9eb8c`）；待 C 合并并跑全量编译/`usertests`。
- 报告 D 部分已生成：`Final_Submission/report/D负责部分-实验报告.docx`（13 页、9 图）。
