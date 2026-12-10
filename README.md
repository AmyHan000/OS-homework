# xv6 OS 期末任务一：集成基线

本仓库是《操作系统设计与实践》期末任务一的小组 OS 工程基线，基于 MIT `xv6-riscv`。用于集成九项任务并完成验收展示。

- 任务一：目录/编译/注释、系统调用测试与管理、内存管理、Trap 工具、COW、多核分配与读写锁、MLFQ、大文件与符号链接（本仓库）。
- 任务二：Tulip 驱动与 UDP 接收；源码放在本地 `D:\OS Finallab\task 2`，**不进入本仓库**。
- 报告：按 `2026期末实验报告模板.docx`；任务一写入 `2.3.5 任务五：OS集成`（测试及结果、分析）；个人任务写入 `2.3.1–2.3.4`。

## 1. 版本基线

- 上游：`https://github.com/mit-pdos/xv6-riscv.git`
- 上游分支：`riscv`
- 上游 commit：`fa2ddcb7ca87a77af579380a6eafd5aff163b44f`（2026-10-30）
- 本仓库 `main`：由上述 commit 初始化，后续只接收集成结果。
- `upstream` remote 仅用于核对，不向上游推送；`origin` 为小组 GitHub 仓库。

## 2. 环境与构建

目标环境：WSL2 + Ubuntu 24.04；QEMU ≥ 7.2；RISC-V GCC。

```bash
sudo apt-get update
sudo apt-get install -y git build-essential gdb-multiarch qemu-system-misc \
  gcc-riscv64-linux-gnu binutils-riscv64-linux-gnu python3 python3-pexpect
qemu-system-riscv64 --version
riscv64-linux-gnu-gcc --version
```

```bash
make clean
make qemu
```

- 退出 QEMU：`Ctrl+A`，再按 `X`。
- 当前状态（2026-12-08）：WSL2 Ubuntu-24.04 下工具链已安装并验证（QEMU 8.2.2、riscv64-linux-gnu-gcc 13.3.0），`make qemu` 可正常启动到 shell。
- 路径可含空格：Makefile 已对 `$(CURDIR)` 加引号（`-ffile-prefix-map='$(CURDIR)'=.`）；即使克隆到含空格目录（如 `D:\OS Finallab`），也可直接 `make qemu`，无需额外参数。
- `Makefile` 已包含 `-fno-omit-frame-pointer`，Backtrace 不需要再改该选项。
- 仓库使用 LF 行尾；`.gitattributes` 固定 `eol=lf`，本地建议 `git config core.autocrlf false`。
- 本仓库不提交构建产物；上游 `.gitignore` 已覆盖 `*.o`、`*.d`、`*.img`、`kernel/kernel`、`user/usys.S` 等。

## 3. 目录结构

```text
OS-homework/
├── kernel/          # xv6 内核
├── user/            # 用户程序与系统调用入口
├── mkfs/            # 文件系统镜像工具
├── tests/           # 各模块测试程序
│   ├── syscall/ memory/ cow/ smp/ scheduler/
│   ├── trap/ filesystem/ integration/
├── records/         # 成员分工、接口约定、集成测试记录
├── results/         # 测试日志与截图（只放必要文件）
├── README.md        # 本项目说明与接口约定（本文件）
├── README           # 上游原始 README，保留
└── Makefile
```

- 新增文件/测试程序由各模块负责人添加；`Makefile` 的 `UPROGS` 由 C 统一合并。
- 不重构上游已有模块；新增代码在必要位置加注释。

## 4. 分支与协作

分支：

```text
main
├── feature/A-syscall
├── feature/B-memory-cow
├── feature/C-smp
└── feature/D-trap-fs
```

规则：

- 每人只在自己的功能分支修改；`main` 只接收集成结果。
- 每完成一个相对独立的功能就提交；提交信息写清模块和内容，例如 `feat(trap): add backtrace`。
- 不提交构建产物、缓存、个人配置、无关大文件。
- 不未经确认改写公共文件；公共文件修改先在 README 登记并通知相关成员。
- 合并前确认自己的修改已提交；不要让所有人直接向 `main` 提交。
- 冲突不要直接选择“保留当前/接受传入”；由涉及成员共同确认，C 完成合并。
- 合并顺序：先合修改范围独立的模块，再逐项处理公共文件冲突；合并后统一编译、启动和全量测试。

## 5. 文件归属与冲突

| 文件/区域 | 归属 | 说明 |
|---|---|---|
| `kernel/syscall.h`、`syscall.c`、`user/usys.pl`、`user/user.h` | A 汇总 | 各模块添加自己的编号/声明/入口；A 核对编号与分发 |
| `kernel/proc.h`、`proc.c` | A/C/D | 新增字段先登记；C 负责 MLFQ；A 负责跟踪/沙箱；D 负责定时器 |
| `kernel/trap.c` | C/D | C 的调度钩子与 D 的定时器钩子；调用顺序见 §8 |
| `kernel/vm.c`、`kalloc.c` | B/C | C 实现物理页分配与引用计数核心接口；B 使用接口实现超级页与查询 |
| `kernel/fs.c`、`fs.h`、`file.h`、`stat.h`、`sysfile.c` | D | 大文件、符号链接 |
| `Makefile` | C | 统一合并新增文件、`UPROGS` 和编译配置 |
| `README.md` | 基线维护者 | 接口变更先改本文件，再改代码 |
| `tests/` | 各模块 | 测试程序按模块放；C 合并 Makefile 条目 |

## 6. 系统调用接口

### 6.1 现有编号

基线系统调用占用 1–22，`SYS_pause = 13`，`SYS_sync = 22`。成员 A 阶段 1 登记 24 和 26，23 保持空闲。

### 6.2 冻结区间

| 编号范围 | 模块 | 用途 |
|---|---|---|
| 23–31 | A | 系统调用跟踪、内核数据结构查询、可配置沙箱 |
| 32–39 | B | 页表映射/属性查询、共享内存查询、超级页配置 |
| 40–47 | C | 调度/分配器相关查询或测试接口（预留） |
| 48–55 | D | Backtrace、定时器、符号链接（48–50 已登记） |
| 56–63 | 保留 | 后续扩展；使用前登记 |

D 已登记入口：`SYS_backtrace`（48）、`SYS_timer`（49）、`SYS_symlink`（50）。A/B/C 的具体名称由各模块在实现前登记；不得占用其他模块区间。

### 6.3 新增登记表

| 编号 | 名称 | 模块 | 参数 | 返回 | 状态 |
|---|---|---|---|---|---|
| 48 | `SYS_backtrace` | D | 无 | 0 | 已实现 |
| 49 | `SYS_timer` | D | op、arg | 0/-1 或剩余 tick | 已实现 |
| 50 | `SYS_symlink` | D | target、path | 0/-1 | 已实现 |
| 51–55 | 预留 | D | — | — | 预留 |
| 23 | — | A | — | — | 空闲 |
| 24 | `SYS_trace` | A | `uint64 mask` | 0/-1 | 已实现 |
| 25 | `SYS_procinfo` | A | pid、&info | 0/-1 | 已实现 |
| 26 | `SYS_sandbox` | A | `int mode, uint64 mask` | 0/-1 | 已实现 |
| 27–31 | — | A | — | — | 预留 |
| 32 | `SYS_vmprint` | B | pid（-1=自身） | 0/-1 | 已实现 |
| 33 | `SYS_pteget` | B | va、&ptinfo | 0/-1 | 已实现 |
| 34 | `SYS_kshare` | B | type | 映射地址/-1 | 已实现 |
| 35 | `SYS_kshareunmap` | B | 无 | 0/-1 | 已实现 |
| 36 | `SYS_superpage` | B | va、npages、op | 0/-1 | 已实现 |
| 37–39 | —— | B | — | — | 预留 |
| 40 | `SYS_setmlfq` | C | level | 0/-1 | 已实现 |
| 41 | `SYS_getcpuid` | C | 无 | cpuid | 已实现 |
| 42 | `SYS_getlevel` | C | 无 | level | 已实现 |
| 43 | `SYS_rwinc` | C | 无 | 0 | 已实现 |
| 44 | `SYS_rwget` | C | 无 | counter | 已实现 |
| 45–47 | 预留 | C | — | — | 预留 |

### 6.4 接入步骤

1. 在 README 登记表补充编号、名称、参数、返回、用户入口和状态。
2. `kernel/syscall.h` 增加 `#define SYS_xxx N`。
3. `kernel/syscall.c` 增加 `extern uint64 sys_xxx(void);` 和 `syscalls[]` 表项。
4. `user/usys.pl` 增加 stub；`user/user.h` 增加用户态声明。
5. 测试程序加入 `Makefile` 的 `UPROGS`（由 C 合并）。
6. 参数通过 `argint`/`argaddr`/`argstr` 获取；用户指针必须用 `copyin`/`copyout`/`copyinstr` 校验；错误返回 `-1`。
7. A 核对编号、声明和分发入口；不得抢占或复用已有编号。

## 7. 物理页管理接口

### 7.1 现有接口

- `kalloc()`：分配 1 个 4KB 页，失败返回 0；当前实现填充 0x05。
- `kfree(void *pa)`：释放 1 个 4KB 页。

### 7.2 新增约定（v1）

C 实现以下接口，B 通过接口实现超级页、查询和 COW，不另行实现物理页分配器：

```c
#define SUPERPAGE_SHIFT 21
#define SUPERPAGE_SIZE  (1UL << SUPERPAGE_SHIFT)  // 2MB

void *kalloc_super(void);   // 2MB 对齐、连续；失败返回 0；内容由调用方初始化
void  kfree_super(void *pa); // 释放 2MB 超级页

int kref_inc(void *pa);     // 返回新的引用计数；非法页返回 -1
int kref_dec(void *pa);     // 返回剩余计数；归零时由 kref_dec 自身回收页面
int kref_get(void *pa);     // 返回当前计数；非法页返回 -1
```

语义：

- `kalloc()` 和 `kalloc_super()` 分配的页初始引用计数为 1。
- `kref_*` 仅用于 `kalloc()` 分配的 4KB 页；超级页生命周期由 B 用 `kalloc_super`/`kfree_super` 管理。
- `kfree(pa)` 与 `kref_dec(pa)` 都表示“释放一个引用”：计数减 1，归零时页面才回到空闲链表。`kref_dec()` 对非法页或下溢返回 -1，由调用方处理；`kfree()` 对非法页或下溢直接 `panic`。
- 共享页应使用 `kref_inc()` 增加引用，用 `kref_dec()` 逐个释放；`kref_dec()` 归零时已自行回收，调用方不要再调用 `kfree()`。
- 分配失败统一返回 0；调用方必须处理并向上返回错误。
- 超级页映射要求物理地址和虚拟地址都 2MB 对齐；B 负责选择合适的用户虚拟地址和 PTE 标志。
- B 如发现接口不足，先在 README 登记变更并与 C 确认，不得私建第二套分配器。

## 8. 进程与 Trap 接口

### 8.1 `struct proc` 新增字段登记

| 模块 | 字段（建议） | 类型 | 用途 | 状态 |
|---|---|---|---|---|
| A | `trace_mask` | `uint64` | 系统调用跟踪掩码 | 已实现 |
| A | `sandbox_deny_mask` | `uint64` | 沙箱拒绝掩码 | 已实现 |
| C | `mlfq_level` | `int` | MLFQ 当前队列（0–2） | 已实现 |
| C | `ticks_used` | `int` | 当前时间片已用 tick | 已实现 |
| C | `in_queue` | `int` | 是否在就绪队列中 | 已实现 |
| C | `pending_level` | `int` | 下次入队目标层级（-1 不变） | 已实现 |
| C | `next` | `struct proc *` | 就绪队列内嵌链表指针 | 已实现 |
| C | `last_cpu` | `int` | 上次运行的 CPU（缓存亲和） | 已实现 |
| D | `timer_interval` | `uint` | 定时器周期/初值 | 已实现 |
| D | `timer_left` | `uint` | 剩余 tick | 已实现 |
| D | `timer_periodic` | `uint` | 单次(0)/周期(1) | 已实现 |
| D | `timer_expirations` | `uint` | 到期次数 | 已实现 |

规则：

- 新字段统一追加到 `struct proc` 末尾；不重排已有字段。
- 修改 `proc.h` 前先更新本表；A/C/D 互相确认，避免覆盖。
- 明确字段的锁保护方式（`p->lock` 或仅当前进程访问）；跨进程访问必须加锁。
- 字段名可按实现微调，但必须在合并前保持本表与实际代码一致。

### 8.2 时钟中断、定时器与调度钩子

当前 `kernel/trap.c`：`clockintr()` 在 CPU0 增加全局 `ticks`；`usertrap()` 和 `kerneltrap()` 在 `which_dev == 2` 时调用 `yield()`。

约定在两条 trap 路径的 `yield()` 之前插入：

```c
if (which_dev == 2) {
    timer_tick(p);   // D 实现，允许 p == 0
    sched_tick(p);   // C 实现，允许 p == 0
    yield();
}
```

- 顺序固定为：定时器 → 调度记账 → `yield`。
- `timer_tick`、`sched_tick` 只做短操作，不得睡眠/阻塞；可更新计数、状态和 `wakeup`。
- `timer_tick` 放在 `timer.c`（D），`sched_tick` 放在 `proc.c`（C）；`trap.c` 只加调用，C/D 共同确认；两个原型加入 `kernel/defs.h`。
- 全局计时使用 `ticks`；每进程计时使用 `p` 的登记字段。
- Backtrace 通过帧指针链回溯；`Makefile` 已开启 `-fno-omit-frame-pointer`，无需新增编译选项。

## 9. 内存共享查询接口

### 9.1 目标与边界

- B 实现“基于内存共享的内核数据结构查询”：内核把只读快照映射到用户地址空间，用户直接读取。
- A 的“内核数据结构查询”走系统调用 `copyout`，不做共享映射；两者功能边界不重叠。

### 9.2 约定（v1）

- syscall（B 区间）返回用户态只读映射地址和长度；具体名称/编号由 B 在登记表登记。
- 首版单页（4096 字节）快照；超出时按页扩展，并提升 `version`。
- 头部格式：

```c
#define KSHARE_MAGIC 0x4B534852UL  // "KSHR"

struct kshare_hdr {
    uint64 magic;    // KSHARE_MAGIC
    uint32 version;  // 1
    uint32 type;     // 查询类型
    uint64 len;      // payload 字节数
    uint64 seq;      // 快照序号
};
```

- payload 紧随头部；具体类型和字段由 B 文档化，长度必须校验。
- 映射 PTE 只允许 `PTE_V | PTE_R | PTE_U`，禁止 `PTE_W`；用户态不能修改内核数据。
- 内核在锁保护下生成一致快照后再映射；不得把用户可写的共享页直接暴露。
- 释放：显式 syscall 解除映射并释放；进程退出时自动清理；避免重复释放。
- 数据格式变更时提升 `version`，并在 README 登记。

## 10. 报告与交付约定

- 报告模板：`2026期末实验报告模板.docx`。
- `2.3.1–2.3.4`：组内个人任务（对应 PPT 任务 2–5，具体顺序组内确认），每节写原理分析、设计与实现、测试及结果、分析。
- `2.3.5 任务五：OS集成`：任务一集成，只写测试及结果、分析；汇总九项任务的测试结果与截图。
- 报告格式：宋体小 4、行距固定 23 磅、字符间距标准；统一术语、图号；描述与代码一致。
- 命名：`x组-操作系统期末实验报告`；以组提交报告和代码。
- 最终交付包按 `Final_Submission/` 结构整理：`source/`、`tests/`、`results/`、`report/`、`records/`、`README.md`。
- 任务二代码在最终包中单列，不推送到本仓库。

## 11. 合并注意事项（C 模块）

> 以下内容由 C（韩蕙羽）在 `feature/C-smp` 实现，合并到 `main` 时请相关成员核对。

1. **B：引用计数接口语义（§7.2）**
   - `kfree(pa)` 与 `kref_dec(pa)` 都表示释放一个引用；计数归零时页面才回到空闲链表。
   - `kref_dec()` 归零时已自行回收页面，**不要再调用 `kfree()`**，否则引用计数下溢（double-free panic）。
   - 共享页用 `kref_inc()` 增加引用，用 `kref_dec()` 逐个释放；`kref_*` 只用于 `kalloc()` 分配的 4KB 页，超级页生命周期用 `kalloc_super/kfree_super` 管理。
2. **D：Trap 钩子顺序（§8.2）**
   - `trap.c` 中的顺序固定为 `timer_tick(p) → sched_tick(p) → yield()`。
   - C 分支已在 `usertrap()`/`kerneltrap()` 接入 `sched_tick()` 并留了注释位置；D 的 `timer_tick()`（`kernel/timer.c`）合并时插在 `sched_tick()` 之前，并在 `kernel/defs.h` 增加原型。
3. **A：系统调用编号（§6.3）**
   - C 使用 40–44：`SYS_setmlfq/SYS_getcpuid/SYS_getlevel/SYS_rwinc/SYS_rwget`，已写入 `kernel/syscall.h`、`kernel/syscall.c`、`user/user.h`、`user/usys.pl`。
   - A 汇总时核对编号不冲突、内核声明与分派入口、用户态桩函数齐全；45–47 仍为 C 预留。
4. **C：Makefile 与测试**
   - `Makefile` 的 `UPROGS` 已加入 `_rwlocktest/_mlfqtest/_cputest/_affinitytest/_schedstress`；测试源码位于 `tests/smp`、`tests/scheduler`，对应编译规则由 C 维护，合并时保留。

## 12. 变更记录

| 日期 | 版本 | 变更 | 负责人 |
|---|---|---|---|
| 2026-12-08 | v1 | 建立基线；冻结系统调用区间、物理页接口、`proc`/Trap 钩子、共享查询格式、文件归属与分支规则 | 基线维护者 |
| 2026-12-08 | v2 | C 模块（韩蕙羽）：登记 `SYS_setmlfq/getcpuid/getlevel/rwinc/rwget`（40–44）；实现 per-CPU 分配器、`kref_*`/`kalloc_super` 超级页接口、读写锁、多核 MLFQ；新增 `tests/smp`、`tests/scheduler` 与测试日志 | 韩蕙羽 |
| 2026-12-08 | v3 | 新增 §11“合并注意事项”：B 的引用计数语义、D 的 Trap 钩子顺序、A 的系统调用编号核对、C 的 Makefile/测试条目 | 韩蕙羽 |
| 2026-12-09 | v4 | B 模块（胡文芳）：登记 `SYS_vmprint/pteget/kshare/kshareunmap/superpage`（32–36）；实现 COW（`PTE_COW`、`uvmcopy` 共享、`cowfault`、`copyout`/`usertrap` 处理）；页表映射图、页表项属性、共享只读内核快照（`kshare_hdr`）、2MB 超级页；新增 `user/cowtest.c`、`user/memquery.c`、`user/ksharet.c`、`user/superpaget.c` | 胡文芳 |
| 2026-12-09 | v5 | B（胡文芳）修复两处：① **C 模块**：`wakeup`/`kkill` 唤醒入队从 `p->last_cpu` 改为 `cpuid()`（`last_cpu` 可能空闲在 `wfi`，被唤醒进程会等下一次定时器中断约 0.1s，导致 `reparent` 孤儿僵尸堆积、进程槽耗尽），**请 C 确认并同步到 `feature/C-smp`**；② `cowfault`/`vmpteget` 增加 `va >= MAXVA` 越界检查，修复 `MAXVAplus` 的 `panic: walk` | 胡文芳 |
| 2026-12-09 | v6 | **集成完成（C）**：依次合并 A（24–26）、D（48–50）、B（32–36）到 `integration` 分支；统一 `syscall.c` 命名分派表（A 形式）与四组编号、`proc.h` 字段、`trap.c` 钩子顺序、Makefile `UPROGS`；`FSSIZE` 2000→8192 以容纳全部 UPROGS 与大文件测试；修复 `bigfile` 测试删除自身可执行文件、`sysproc.c` 合并缺右花括号；新增 `tests/integration/run_all.py` 与集成测试日志。B 的 v5 修复已保留（`wakeup` 用 `cpuid()`） | 韩蕙羽 |

## 13. 集成结果（2026-12-09）

- 集成分支：`integration`（由 `feature/C-smp` 出发，依次 merge A/B/D；确认后合入 `main`）。
- 系统调用最终占用：24–26（A）、32–36（B）、40–44（C）、48–50（D），互不重叠；`syscalls[]` 统一为 A 的“处理函数 + 名称”表项形式。
- `struct proc` 字段：A 跟踪/沙箱掩码、C MLFQ 状态、D 定时器字段全部保留。
- `trap.c`：两条 trap 路径均为 `timer_tick → sched_tick → yield`。
- 构建：WSL2 Ubuntu 24.04，RISC-V GCC 13.3.0，QEMU 8.2.2，`make clean && make kernel/kernel fs.img` 通过；CI 的 `make fmt` 检查通过（clang-format）。
- 模块测试（`tests/integration/run_all.py`，CPUS=3）：`rwlocktest/cputest/affinitytest/schedstress/mlfqtest`、`trace_test/sandbox_test/cli_test/pid_test/procinfo_test`、`cowtest/memquery/ksharet/superpaget`、`backtrace/timer/bigfile/symlink` 全部通过；`usertests -q` 输出 `ALL TESTS PASSED`。
- 日志：`results/integration/2026-12-09-integration.log`、`2026-12-09-usertests.log`；集成过程记录见 `records/集成测试记录.md`。

## 14. 集成修复（2026-12-10）

复核 `main` 后发现并修复以下内核崩溃/越权路径（分支 `fix/integration-hardening`）：

- **超大页伪造 PTE**：`walk()` 不再把 level-1 超级页叶子当成下级页表，`copyin/copyout` 不会跟随用户可写的伪造 PTE；`vmfault`/`uvmunmap` 对超级页区间也改为安全失败/跳过。
- **符号链接父路径**：`namex_at` 跟随中间符号链接时保持 `nameiparent` 语义，经链接目录的 `unlink/link/mkdir` 不再触发 `dirlookup not DIR`。
- **退出/exec 清理**：`proc_freepagetable()` 统一清理 kshare 快照页与超级页，进程退出或 exec 不再触发 `freewalk: leaf`。
- **`vmprint(0)`**：拒绝 0 号 pid 和空页表槽位，返回 -1 而不是解引用空指针。

新增回归：`superpaget`（伪造 PTE、带超级页退出）、`ksharet`（kshare 退出/exec）、`symlink`（经链接目录 unlink/link）、`memquery`（`vmprint(0)`）。

已知限制：

- 由于 `walk()` 拒绝大页叶子，**超级页地址不能直接作为系统调用的用户缓冲区**（如 `read/write`）；超级页仅在用户态直接读写，测试按此设计。
- `KSHARE_VA`（0x30000000）为共享快照保留地址，用户程序不应在该地址建立普通映射。

接口变更流程：先更新本 README 的登记表/约定，再通知 A/B/C；涉及 syscall 由 A 核对，涉及 Makefile 由 C 合并，涉及文件系统由 D 处理。未登记的接口不作为合并依据。
