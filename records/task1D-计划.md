# 任务一 D 进入计划（Backtrace、定时器、大文件、符号链接）

分支：`feature/D-trap-fs`（基线 `8635e3c`）。先登记接口，再按“Backtrace → 定时器 → 大文件 → 符号链接”顺序实现，每步编译、测试、提交。

## 0. 先统一接口（第一步）

1. 在 README 系统调用登记表登记 D 的编号：
   - 48 `SYS_backtrace`（无参数或可选深度）
   - 49 `SYS_timer`（op、周期/目标）
   - 50 `SYS_symlink`（target、path）
2. 与 A 确认系统调用声明/分发/`usys.pl`/`user.h`；与 C 确认 `trap.c` 调用顺序：`timer_tick(p)` → `sched_tick(p)` → `yield()`（README §8.2）。
3. `proc.h` 新增字段按 README 登记表追加到末尾，不重排已有字段。
4. `Makefile`/`UPROGS` 由 C 统一合并；本地测试条目先提交，合并时由 C 处理。

## 1. Backtrace

- 实现 `void backtrace(void)`：从当前帧指针（s0）沿栈帧链回溯，按内层→外层打印返回地址。
- 做边界检查：帧指针对齐、地址递增、到达内核栈顶/栈底即停，避免越界。
- 提供系统调用 48；用户态 `backtrace()` 入口。
- 测试：多层函数调用、不同深度、系统调用路径；确认顺序正确、系统继续运行。
- Makefile 已含 `-fno-omit-frame-pointer`，无需改编译选项。

## 2. 定时器

- 新增 `kernel/timer.c`：`void timer_tick(struct proc *p)`，只做计数/状态更新，禁止睡眠。
- `proc.h` 字段（按 README 登记）：`timer_interval`、`timer_left`、`timer_periodic`、`timer_expired`。
- 系统调用 49 `timer(op, arg)`：
  - `START_ONESHOT`、`START_PERIODIC`、`STOP`、`GET`（剩余/到期次数）；
  - 返回 0/-1 或剩余 tick。
- 接入 `trap.c` 的 `usertrap()`/`kerneltrap()`：`which_dev == 2` 时在 `yield()` 前调用 `timer_tick(p)`（允许 `p == 0`），顺序与 C 确认。
- 测试：单次/周期、多进程互不影响、空闲场景；触发后系统继续运行。

## 3. 大文件

- 现状：`MAXFILE = NDIRECT(12) + NINDIRECT(256)`，约 268KB；`dinode.addrs[NDIRECT]` 为一级间接。
- 方案：改为二级间接，保持 `struct dinode` 布局不变：
  - 用 `dinode.minor` 作寻址模式标志（0=传统一级间接，1=二级间接），仅对普通文件使用；
  - 首次写入超过原上限时转换：分配二级根块和一级间接块，复制原一级间接块指针，释放旧块，置标志；
  - `bmap`/`itrunc` 按标志分支；容量达到 12 + 256 + 256×256 块。
- 兼容性：旧文件保持传统模式；inode 磁盘布局不变；mkfs 不变。
- 测试：写入/读回超过 268KB、跨边界、截断后块释放、普通文件回归、无泄漏/重复释放。
- 待确认：目标上限与“minor 作标志”方案需与老师/组确认；若要求其他寻址方式再调整。

## 4. 符号链接

- `stat.h` 增加 `T_SYMLINK`；系统调用 50 `symlink(target, path)`。
- 链接 inode 的数据区保存目标路径字符串（`writei`），长度上限按 `MAXPATH` 控制。
- `namei/namex` 跟随：
  - 中间路径遇到 `T_SYMLINK` 时读取目标并重新解析；
  - 最大跟随深度（如 10），处理悬空、循环、非链接、超长目标；
  - `nameiparent`/创建路径不跟随最后一级（避免创建到目标上）。
- 是否要求 `O_NOFOLLOW`：先确认；若要求，增加标志（如 `0x800`）并让 `open` 最后一级不跟随。
- 测试：创建、经链接访问、悬空、循环、非链接、超长目标、普通路径回归；链接 inode 块分配/释放。

## 5. 测试与素材

- 测试程序：`tests/trap/backtrace.c`、`tests/trap/timer.c`、`tests/filesystem/bigfile.c`、`tests/filesystem/symlink.c`。
- 日志/截图：`results/trap/`、`results/filesystem/`。
- 每步记录：命令、输出、截图、问题与解决。

## 6. 待确认事项

1. 大文件目标上限与二级间接 + `minor` 标志方案。
2. 符号链接是否需要 `O_NOFOLLOW`。
3. 定时器系统调用语义与 C 的 `sched_tick` 合并顺序。
4. `trap.c` 由 C/D 共同修改，需协调提交顺序。
