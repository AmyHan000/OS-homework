# C（韩蕙羽）实验报告素材

> 用途：供 D 统稿。按 `README.md` §10，任务一写入 `2.3.5 任务五：OS集成`
> （测试及结果、分析）；C 个人任务写入 `2.3.1–2.3.4` 中任务五（安全增强），
> 安全增强素材见独立目录 `task5-security/report/任务五-素材.md`。
> 本文件额外保留 ⑦⑧ 的设计说明，便于答辩时展开或报告篇幅允许时引用。

## 一、任务一 ⑦：多核内存分配器与读写锁

### 1. 功能目标

- 多核下申请/释放物理页不因单一全局锁而串行化；
- 提供统一的 4KB 页引用计数接口，供 B 的 COW/共享页使用；
- 提供 2MB 超级页的分配/释放接口；
- 实现读写锁：读者可并发、写者互斥，并避免写者饥饿。

### 2. 关键设计

**分配器（`kernel/kalloc.c`）**

- **per-CPU 空闲链表**：每个 CPU 一条链表 + 一把锁，常规分配/释放只碰本地
  锁，消除全局 `kmem.lock` 争用。
- **shared surplus 溢出链表**：本地链表页数超过阈值时成批转移到共享链表，
  避免“囤页 CPU 的锁”被其他 CPU 的 steal 操作打热。
- **跨 CPU 窃取（steal）**：本地为空时从其他 CPU 链表取页，保持各核负载均衡。
- **原子引用计数**：`refs_rc[]` 每物理页一个计数，用原子指令增减，不引入
  全局锁；页在计数归零时才回到空闲链表。
- **超级页池**：启动时从物理内存顶端划出 2MB 对齐、连续的块，`kalloc_super/
  kfree_super` 单独管理，普通分配器永不触碰，保证超级页的连续性要求。

接口语义（README §7.2）：`kalloc/kalloc_super` 返回引用计数 1；
`kref_dec()` 归零时**自行回收**，调用方不得再 `kfree()`；非法页返回 -1；
分配失败返回 0。B 的 COW 通过 `kref_inc/dec` 共享页，避免了 double-free
与泄漏。

**读写锁（`kernel/rwlock.c`）**

- `struct rwlock { spinlock lk; int readers, writer, wwaiting; }`。
- 读锁：无写者且无等待写者时进入；写锁等待数 `wwaiting` 抑制新读者，
  防止写者饥饿。
- 自旋等待期间释放内部锁并允许中断，避免单核上持锁者无法被调度导致死锁。
- 演示接口：`SYS_rwinc`（写者加 1）、`SYS_rwget`（读者读取），由
  `rwlocktest` 用 6 个写者 × 2000 次 + 3 个读者并发验证。

### 3. 测试结果

- `rwlocktest`：`OK: 6 writers x 2000 = 12000, 3 readers, 2 ticks`，
  无丢更新，读值单调。
- `kalloc` 自测（`KALLOC_SELFTEST`）通过：并发分配/释放、`kref_*` 与超级页
  接口正常（见 `results/smp/`）。
- `cowtest`（B，依赖本接口）：普通隔离与压力隔离均通过，页面正确释放。

## 二、任务一 ⑧：多核 MLFQ 调度

### 1. 功能目标

- 每 CPU 三级反馈队列（Q0 最高、Q2 最低），时间片 2/4/8 tick；
- 时间片耗尽降级，休眠唤醒/降级后从新时间片开始；
- 周期提升（boost）防止低优先级饥饿；
- 多核下就绪队列各自加锁，工作窃取均衡负载。

### 2. 关键设计（`kernel/proc.c`、`kernel/proc.h`、`kernel/trap.c`）

- 每个 CPU 有 `struct mlfq_queue mlfq[3]`（头/尾/锁），进程用内嵌 `next`
  指针串成侵入式链表；`struct proc` 新增 `mlfq_level/ticks_used/in_queue/
  pending_level/next/last_cpu`。
- `enqueue/dequeue_local/dequeue_tail/steal`：本地优先，空则从其他 CPU 的
  Q2 尾部窃取（优先搬走长任务，保留高优先级短任务）。
- `sched_tick(p)`：tick 记账；达到 2/4/8 时间片时设置 `pending_level`
  降级目标（最低 Q2）。
- `yield()`：应用 `pending_level` 并入队到当前 CPU，`sched()` 切换。
- `boost_all()`：每 100 全局 tick 把本 CPU 的 Q1/Q2 全部升回 Q0，重置时间片。
- `wakeup()`：唤醒的进程以原层级入当前 CPU 队列（B 复核后由 `last_cpu`
  改为 `cpuid()`，避免被唤醒进程进空闲核的 wfi 等待）。
- `trap.c`：两条 trap 路径统一为 `timer_tick → sched_tick → yield`。

### 3. 测试结果

- `mlfqtest`：进程按 `setmlfq` 进入指定队列；时间片耗尽降级、100 tick
  boost、`getlevel` 观察层级均符合设计。
- `cputest`：9 个 CPU 密集子进程在 3 核上的采样总计 923/974/979，
  三核均分担负载。
- `affinitytest`：40 次唤醒均在单一 CPU 上完成，缓存亲和生效。
- `schedstress`：混合 I/O 与 CPU 负载全部完成，无死锁/丢进程。

## 三、任务一 集成（2.3.5 测试及结果、分析）

### 1. 集成过程

- 以 `feature/C-smp` 为集成分支起点，依次合并 A（24–26）、D（48–50）、
  B（32–36），主系统调用区间完整为 24–26 / 32–36 / 40–44 / 48–50。
- 公共文件冲突逐项合并而非“取一边”：
  - `syscall.c` 统一采用 A 的 `{handler, name}` 命名分派表，再加入 B/C/D 表项；
  - `proc.h` 同时保留 A 的跟踪/沙箱掩码、C 的 MLFQ 字段、D 的定时器字段；
  - `trap.c` 固定 `timer_tick → sched_tick → yield`；
  - `Makefile` 汇总四人 UPROGS 与测试编译规则（C 负责）。
- 集成期修复：
  1. `FSSIZE` 2000 → 8192：容纳全部 UPROGS 后大文件测试才能通过；
  2. `bigfile` 测试数据文件改名 `big.dat`：原名会删除程序自身，导致二次执行失败；
  3. `sysproc.c` 合并缺右花括号导致的编译错误；
  4. 全量 clang-format，符合 CI `make fmt` 检查。

### 2. 测试方法与环境

- WSL2 Ubuntu 24.04；riscv64-linux-gnu-gcc 13.3.0；QEMU 8.2.2；`-smp 3`。
- 测试驱动 `tests/integration/run_all.py`：pty 等待 shell 提示符，逐条执行，
  避免 pexpect 依赖。
- 日志：`results/integration/2026-12-09-integration.log`、
  `2026-12-09-usertests.log`；过程记录 `records/集成测试记录.md`。

### 3. 测试结果

| 任务 | 测试 | 结果 |
|---|---|---|
| ②③ 系统调用测试/管理 | trace_test、sandbox_test、cli_test、pid_test、procinfo_test | 全部 PASS |
| ④ 内存工具 | memquery、ksharet | 通过 |
| ④ 超级页 | superpaget | 2MB 读写通过 |
| ⑤ Trap 工具 | backtrace、timer | 通过 |
| ⑥ COW | cowtest | 简单/压力隔离通过 |
| ⑦ 分配器/读写锁 | rwlocktest | 12000 次写、读数正确 |
| ⑧ MLFQ | mlfqtest、cputest、affinitytest、schedstress | 通过，三核均衡 |
| ⑨ 大文件/符号链接 | bigfile、symlink | 通过（300KB 读写、链接各种边界） |
| 回归 | usertests -q | `ALL TESTS PASSED` |

### 4. 分析

- **接口冻结有效**：四人编号区间与字段登记避免了编号冲突；两处跨模块
  语义问题（B 的唤醒 CPU 选择、D 的 timer 钩子顺序）在合并前已在 README
  约定，合并时直接按约定落地。
- **容量参数是集成风险点**：单模块测试时磁盘够用，合并全部 UPROGS 后
  大文件测试才会暴露 `FSSIZE` 不足；集成测试必须用完整镜像。
- **测试可重复性**：测试用例与程序同名会互相破坏（bigfile），集成阶段
  统一检查了测试命名与清理逻辑。
- **安全增强未破坏功能**：个人任务五在集成版上开启栈保护、可执行校验、
  printf 加固后，`usertests -q` 与全部模块测试仍通过。

## 四、答辩要点（C）

1. 为什么 per-CPU 空闲链表要加 surplus 共享链表？（避免 steal 打热单锁）
2. `kref_dec` 归零自行回收与 `kfree` 的语义区别，B 的 COW 如何避免 double-free？
3. MLFQ 时间片为何 2/4/8？降级与 boost 的触发点在哪里？唤醒为何进当前 CPU？
4. 工作窃取为什么优先 Q2 尾部？
5. 集成冲突处理：命名分派表、proc 字段、trap 顺序、Makefile UPROGS。
6. 测试证据：rwlocktest 丢更新检测、cputest 三核分布、usertests 全过。
