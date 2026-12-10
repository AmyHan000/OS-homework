# 任务一 B 模块实现说明（④ 内存管理工具 + ⑥ COW）

完成人：胡文芳　分支：`feature/B-memory-cow`

---

## 一、功能总览

| 任务 | 功能 | 系统调用 | 测试程序 |
|---|---|---|---|
| ⑥ COW | 写时复制（父子共享物理页，写时复制） | — | `cowtest` |
| ④-1 | 页表映射关系图 | `vmprint`(32) | `memquery` |
| ④-2 | 页表项属性集查询 | `pteget`(33) | `memquery` |
| ④-3 | 基于内存共享的内核数据查询 | `kshare`(34) / `kshareunmap`(35) | `ksharet` |
| ④-4 | 可配置超级页（2MB 大页） | `superpage`(36) | `superpaget` |

全部通过全量 `usertests`（`ALL TESTS PASSED`），无回归。

---

## 二、系统调用接口（编号 32–36，已在 README §6.3 登记）

| 编号 | 名称 | 参数 | 返回 | 说明 |
|---|---|---|---|---|
| 32 | `vmprint` | pid（-1 = 自身） | 0/-1 | 打印目标进程三级页表（va→pa→权限） |
| 33 | `pteget` | va、&ptinfo | 0/-1 | 查询某 va 的 V/R/W/X/U/COW 属性 |
| 34 | `kshare` | type（0=系统信息） | 映射地址/-1 | 内核把只读快照映射到用户地址空间 |
| 35 | `kshareunmap` | 无 | 0/-1 | 解除快照映射并释放 |
| 36 | `superpage` | va、npages、op | 0/-1 | op=0 映射 / op=1 解除 2MB 超级页 |

`struct pteinfo`、`struct kshare_hdr` 等共享结构定义在 `kernel/memtool.h`。

---

## 三、代码修改位置

| 文件 | 改动 |
|---|---|
| `kernel/riscv.h` | 增加 `PTE_COW (1L << 8)`（Sv39 RSW 位） |
| `kernel/vm.c` | `uvmcopy` 共享只读页；新增 `cowfault`；`copyout` 处理 COW；新增 `vmprint`/`vmpteget`/`walk_super`/`superpage_map`/`superpage_unmap` |
| `kernel/trap.c` | `usertrap` 缺页处理：先 `vmfault`（lazy）再 `cowfault`（COW） |
| `kernel/defs.h` | 声明 `cowfault`/`vmprint`/`vmpteget`/`superpage_*`/`kshare_cleanup` |
| `kernel/proc.c` | `freeproc` 调 `kshare_cleanup`（进程退出回收快照）；`wakeup`/`kkill` 唤醒入队改 `cpuid()`（见 §六） |
| `kernel/proc.h` | 增加 `extern struct proc proc[NPROC];` |
| `kernel/syscall.h`/`syscall.c` | 登记 32–36 编号、声明与分派 |
| `kernel/sysproc.c` | `sys_vmprint`/`sys_pteget`/`sys_kshare`/`sys_kshareunmap`/`sys_superpage` + `kshare_map`/`kshare_cleanup` |
| `kernel/memtool.h` | 新增：`ptinfo`、`kshare_hdr`、`kshare_sysinfo` 等共享结构 |
| `user/user.h`、`user/usys.pl` | 用户态声明与 syscall 入口 |
| `user/cowtest.c`、`memquery.c`、`ksharet.c`、`superpaget.c` | 测试程序 |
| `Makefile` | `UPROGS` 加入 `_cowtest/_memquery/_ksharet/_superpaget` |
| `README.md` | §6.3 登记、§12 变更记录 |

---

## 四、COW 实现要点

1. **`uvmcopy`（fork 复制）**：不再拷贝物理页，而是把父子双方都映射到同一物理页，清 `PTE_W`、置 `PTE_COW`，并 `kref_inc(pa)` 引用 +1；对 lazy sbrk 尚未分配的页仍 `continue` 跳过。
2. **`cowfault`（写时复制）**：写只读 COW 页触发。若 `kref_get(pa)==1`（无人共享）直接恢复 `PTE_W`；否则 `kalloc` 新页、`memmove` 拷贝、改 PTE、`kref_dec(旧页)`。
3. **`trap.c`**：缺页时先试 lazy 分配 `vmfault`，再对 store 故障试 `cowfault`，都失败才 `setkilled`。
4. **`copyout`**：内核往用户内存写结果前，若目标是 COW 页先 `cowfault`。
5. **引用计数**：完全复用 C 提供的 `kref_inc/kref_dec/kref_get`（`kref_dec` 归零自动回收，勿再 `kfree`）。`exit`/`exec`/`uvmfree` 无需改动，因为 C 的 `kfree` 已是"引用 -1、归零才释放"。
6. 越界保护：`cowfault`/`vmpteget` 先判 `va >= MAXVA` 返回失败，避免 `walk` panic。

---

## 五、内存工具实现要点

- **页表映射图 `vmprint`**：递归遍历 Sv39 三级页表，打印每层 `L0/L1/L2` 索引、物理地址、叶子页的 `va` 与 `rwx-u-C` 权限位。
- **页表项属性 `pteget`**：`walk` 到目标 PTE，解析有效位/读写/执行/用户/COW 位，`copyout` 给用户。
- **共享快照 `kshare`**：内核在锁保护下生成系统信息 + 进程表快照（`kshare_hdr` + `kshare_sysinfo`），以 `PTE_R|PTE_U`（只读，无 W）映射到固定地址 `KSHARE_VA`；用户直接读，无法改内核数据。进程退出时 `kshare_cleanup` 自动回收。
- **超级页 `superpage`**：`kalloc_super()` 取 2MB 对齐物理页，在 Sv39 第 1 级创建 2MB 叶子 PTE；`superpage_unmap` 清除并 `kfree_super`。

---

## 六、注意事项（给集成负责人 C）

1. **依赖 C 的物理页接口**：`kref_inc/kref_dec/kref_get`、`kalloc_super/kfree_super`、`SUPERPAGE_SIZE`（来自 `feature/C-smp`，已合并进本分支）。
2. **改了 C 的调度器代码（请确认）**：`proc.c` 的 `wakeup`/`kkill` 唤醒入队从 `p->last_cpu` 改为 `cpuid()`。原因：`last_cpu` 可能空闲在 `wfi`，被唤醒进程要等下一次定时器中断约 0.1s，导致 `reparent` 孤儿僵尸堆积、进程槽耗尽（`allocproc: no free proc slot`）。改后全量 `usertests` 通过。**建议 C 同步到 `feature/C-smp`**。
3. **`proc.h` 新增 `extern struct proc proc[NPROC];`**，供 `sysproc.c` 访问进程表。

---

## 七、测试方法

```bash
make clean && make qemu

$ cowtest       # COW：父子隔离 + 压测
$ memquery      # 页表映射图 + 页表项属性（含 COW 位变化）
$ ksharet       # 共享只读内核快照
$ superpaget    # 2MB 超级页 map/读写/unmap
$ usertests     # 全量回归（应 ALL TESTS PASSED）
```

截图与日志见 `results/cow/`、`results/memory/`、`results/integration/`。

---

## 八、发现的他人模块问题（跨模块记录）

本模块开发与集成测试中，发现并处理了以下其他成员模块的问题，记录在此供 C 合并、全组最终报告参考。

### 1. C（韩蕙羽）：MLFQ 调度器唤醒入队 CPU 选择不当（已修复）

- **现象**：全量 `usertests` 中 `reparent` 失败，进程槽耗尽（`allocproc: no free proc slot`），僵尸进程堆积（`zombie=59`）。
- **根因**：`proc.c` 的 `wakeup`/`kkill` 把被唤醒进程入队到 `p->last_cpu`（该进程上次运行的 CPU）。该 CPU 可能空闲在 `wfi`，而 xv6 没有跨核唤醒机制，进程只能等下一次定时器中断（约 0.1s）才被调度。COW 让 fork 变快后，孤儿（孙进程）产生速度超过 `init` 每 0.1s 回收一个的速度。
- **修复**：唤醒入队改为 `cpuid()`（当前正在运行、马上会让出的 CPU）。
- **状态**：已在本分支修复，全量 `usertests` 通过；**需 C 确认并同步到 `feature/C-smp`**。

### 2. D：README 的 `proc` 字段登记与实际实现不一致（需 D 更新）

- **现象**：README 的 `struct proc` 字段登记表（§8.1）登记 D 的定时器字段为 `timer_ticks`/`timer_interval`/`timer_flags`，但 D 在 `feature/D-trap-fs` 实际实现用的是 `timer_interval`/`timer_left`/`timer_periodic`/`timer_expirations`。
- **影响**：仅是登记表未同步，代码本身无冲突。
- **建议**：D 合并时更新 README §8.1，使登记字段与实际 `proc.h` 字段一致。

