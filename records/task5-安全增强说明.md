# 任务五：探索并增强 OS 安全性

本分支 `feature/task5-security` 是 C（韩蕙羽）的个人任务五（报告编号任务四）
安全增强代码，基于任务一集成版 xv6（`main`，含 `fix/integration-hardening`
修复提交 `08fe3cd`）。代码树即完整可构建的 xv6，本说明对应 `records/` 下的文档，
运行日志见 `results/2026-12-11-task5*.log`。

PPT 任务五列出的“探索”与“增强”项均实现并演示：

- 探索（漏洞 + 攻击 POC）：内存泄露、缓冲区溢出、格式化字符串、
  可执行文件篡改（以及非法系统调用沙箱绕过尝试）。
- 增强：可信机制（开机启动 + 静态可执行文件加载时检查）、系统调用沙箱、
  文件系统加密数据防泄露、缓冲区溢出防护、内核关键数据运行时检查、
  进程访问资源权限、安全网络协议、移植系统级密码库、Rust 安全组件。

## 1. 内容概览

| 类别 | 内容 | 位置 |
|---|---|---|
| 攻击 POC | 内存泄露：sbrk 耗尽内存 / fd 耗尽 / 僵尸进程耗尽进程表 | `user/poc_leak.c` |
| 攻击 POC | 栈缓冲区溢出（劫持控制流 / canary 拦截） | `user/poc_ovf.c` |
| 攻击 POC | 格式化字符串（栈泄露、伪造 `%s`、`%n` 尝试） | `user/poc_fmt.c` |
| 攻击 POC | 可执行文件篡改（未签名/改动字节） | `user/poc_tamper.c` |
| 攻击 POC | 非法系统调用（沙箱拒绝 open/unlink） | `user/poc_sysdeny.c` |
| 增强 | 内核 + 用户态栈保护（`-fstack-protector-strong` + canary） | `kernel/stackguard.c`、`user/ulib.c` |
| 增强 | printf 加固：`%s` 页表有效性检查、显式拒绝 `%n` | `user/printf.c`、`kernel/sysproc.c`（`isvalid`） |
| 增强 | **可信启动：内核 `.text+.rodata` SHA-512 启动自校验** | `kernel/bootcheck.c`、`kernel/kernel.ld`、`Makefile` |
| 增强 | 静态可执行文件加载时检查（SHA-512 + **Ed25519 签名**） | `kernel/exec.c`、`tools/hashgen.c`、`kernel/trusted.h`（生成） |
| 增强 | **移植系统级密码库 TweetNaCl（X25519/XSalsa20-Poly1305/SHA-512）** | `kernel/tweetnacl.{c,h}`、`user/tweetnacl.o` |
| 增强 | **文件加密升级为 AEAD**（随机 salt+nonce，SHA-512 KDF，防篡改） | `kernel/crypto.c`、`kernel/sysfile.c`、`user/encat.c` |
| 增强 | 内核调度数据运行时检查（周期 + 按需） | `kernel/proc.c`（`sched_check`）、`kernel/trap.c` |
| 增强 | **进程资源访问权限：uid + 能力位，单向降权、fork 继承、不可提权** | `kernel/perm.h`、`kernel/proc.h`、`kernel/syscall.c`、`user/setpriv.c` |
| 增强 | **文件 DAC：inode uid/mode，open/create/unlink/link/chdir/exec 检查** | `kernel/fs.{h,c}`、`kernel/sysfile.c`、`kernel/exec.c`、`mkfs/mkfs.c` |
| 增强 | **资源限制与沙箱审计：内存/fd 配额、拒绝计数、trace 门控** | `kernel/proc.c`、`kernel/sysproc.c`、`kernel/syscall.c` |
| 增强 | **纵深防御：用户栈 ASLR、W^X、stack-clash、进程表不变量** | `kernel/exec.c`、`kernel/proc.c`、`Makefile` |
| 增强 | **安全网络协议 SCP/1：X25519 临时密钥 + PSK 认证 + AEAD + 防重放** | `user/secchan.c` |
| 增强 | **Rust 安全组件**：常数时间比较、安全清零、有界拷贝、系统调用策略 | `rust/security/src/lib.rs`（链接进内核） |
| 增强 | 可配置系统调用沙箱（复用任务一 A 模块，策略由 Rust 组件判定） | `kernel/syscall.c` |
| 工具 | 带口令的加密文件工具（含篡改检测演示 `-t`） | `user/encat.c` |
| 工具 | 降权执行工具 `setpriv [-u uid] program ...` | `user/setpriv.c` |

系统调用（任务五区间 56–63）：

| 编号 | 名称 | 用途 |
|---|---|---|
| 56 | `SYS_kcheck` | 按需检查内核调度数据结构，0 正常 / -1 发现异常 |
| 57 | `SYS_kcorrupt` | 故障注入（演示检查器反应，不破坏真实数据） |
| 58 | `SYS_encopen` | 带口令打开文件（口令仅保存在本次打开描述符中） |
| 59 | `SYS_encwrite` | 随机 salt/nonce + AEAD 加密后整体写回文件 |
| 60 | `SYS_encread` | 解密读取并校验 MAC，失败即拒绝 |
| 61 | `SYS_isvalid` | 查询用户虚拟地址是否已映射（供加固后的 printf 使用） |
| 62 | `SYS_perm` | uid/能力查询、DROPCAP、SETUID、沙箱计数、内存/fd 配额 |
| 63 | `SYS_rng` | 内核 RNG 填充用户缓冲区（普通进程可用） |

能力位只剩 `CAP_ADMIN`（kcheck/kcorrupt/procinfo/vmprint/kshare、
mknod/setmlfq/backtrace/trace），缺省 init/sh 拥有；`setpriv` 可一次性
全部丢弃，之后 fork/exec 均继承且无法恢复。`kill` 额外要求同 uid 或
CAP_ADMIN。`rng`/`enc*` 是普通进程服务，受文件 DAC 约束而非能力门控。

## 2. 构建与运行

环境与任务一相同（WSL2 Ubuntu 24.04、riscv64-linux-gnu-gcc、QEMU ≥ 7.2），
另外需要一个 Rust 裸机目标（用于 Rust 安全组件）：

```bash
rustup target add riscv64gc-unknown-none-elf   # rustc ≥ 1.75 均可
```

构建（`rustc` 需在 PATH 中；若验收机器没有 Rust 工具链，可用
`make RUST=0` 链接 `kernel/rust_fallback.c` 的等价 C 实现，默认构建仍使用
Rust 组件）：

```bash
cd xv6
make clean && make kernel/kernel fs.img
sh tests/security/run_task5.sh          # 完整任务五演示 + POC
```

等价的手工命令：

```bash
python3 tests/integration/run_all.py --timeout 240 \
  "kcheck" "poc_leak fd" "poc_leak zombie" "poc_leak sbrk" "poc_leak limit" \
  "poc_ovf" "poc_vuln" \
  "poc_fmt %lx.%lx.%lx.%lx" "poc_fmt %s" "poc_fmt --badptr" "poc_fmt %n" \
  "poc_sysdeny" "poc_perm" "setpriv -u 100 poc_perm" \
  "encat -w secret123 secret.txt top secret data" "cat secret.txt" \
  "encat -x secret.txt" "encat -r secret123 secret.txt" \
  "encat -r wrongpass secret.txt" "encat -t secret.txt" \
  "encat -r secret123 secret.txt" \
  "secchan ok" "secchan eavesdrop" "secchan tamper" "secchan replay" \
  "kcorrupt" "kcheck" "poc_tamper"
```

`run_all.py` 用标准库 pty 驱动 QEMU，逐条命令等待 shell 提示符，不需要 pexpect。
注意：`poc_tamper` 会真的修改镜像里的 `cat`，演示后建议
`make clean && make kernel/kernel fs.img` 重建镜像。

### 可信启动的额外演示

内核在启动时测量自身 `.text` 并和构建时嵌入的 FNV-1a 比较。构造一个被篡改
的内核镜像（修改 `.text` 任意一个字节）后启动会直接 panic：

```bash
riscv64-linux-gnu-objcopy --dump-section .text=/tmp/t.bin kernel/kernel
python3 -c 'd=bytearray(open("/tmp/t.bin","rb").read()); d[-1]^=1; open("/tmp/t2.bin","wb").write(d)'
cp kernel/kernel /tmp/kernel_bad
riscv64-linux-gnu-objcopy --update-section .text=/tmp/t2.bin /tmp/kernel_bad
qemu-system-riscv64 -machine virt -bios none -kernel /tmp/kernel_bad -m 128M \
  -smp 3 -nographic -global virtio-mmio.force-legacy=false \
  -drive file=fs.img,if=none,format=raw,id=x0 \
  -device virtio-blk-device,drive=x0,bus=virtio-mmio-bus.0
# boot: kernel text integrity FAILED ...
# panic: kernel image has been modified
```

## 3. 结果

完整运行日志（2026-12-11，重新构建后）：

- `results/2026-12-11-task5.log`：任务五全部 POC / 演示；
- `results/2026-12-11-task5-bootcheck.log`：篡改内核镜像被启动检查拒绝；
- `results/2026-12-11-task5-usertests.log`：`usertests -q` → `ALL TESTS PASSED`；
- `results/2026-12-11-task5-usertests-full.log`：`test-xv6.py usertests` 全量；
- `results/2026-12-11-task5-modules.log`：任务一各模块测试全部通过；
- `results/2026-12-11-task5-crash.log`：`test-xv6.py crash`（日志恢复/孤儿恢复）通过；
- `results/2026-12-11-task5-runqemu.log`：A 的 trace/sandbox/cli/pid/procinfo 五个 suite 全 PASS；
- `results/2026-12-11-task5-syscall-number.log`：宿主端 `syscall_number_test` PASS。

要点摘录：

- 启动：`boot: kernel integrity OK (71864 bytes, sha512=0x...)`；测量范围是
  `.text + .rodata`（含可信哈希表）。**负向测试（预期通过）**：篡改
  `.text` 或 `.rodata` 任一字节后启动，输出 `integrity FAILED` 并
  `panic: kernel image has been modified`——被篡改的内核被拒绝启动，这正是
  可信启动应有的行为；原始镜像可正常启动。
- `poc_leak sbrk`：分配 28335 页（113340 KB）后 `sbrk` 失败；`fd`：
  打开 13 个描述符后失败；`zombie`：61 个僵尸后 `fork` 失败，`wait` 回收后恢复。
- `poc_ovf`（启用 canary）：`stack smashing detected ... process aborted`；
  `poc_vuln`（`-fno-stack-protector`）：`control flow hijacked -> win() executed`。
- `poc_fmt %lx...`：打印栈内容（信息泄露）；`poc_fmt %s` 用栈上值当指针；
  `poc_fmt --badptr` 确定性地传入未映射指针 → 加固后的 printf 输出
  `(bad-ptr)` 且进程存活；`%n`：`(bad-format:%n)`。
- `poc_sysdeny`：先 `trace(open|unlink)` 开启监控，再沙箱拒绝；
  每次被拒调用打印 `[TRACE] ... denied=sandbox`，`open/unlink` 返回 -1，
  `uptime` 正常。
- `poc_perm`：特权启动时 `kcheck=0`、`encopen/rng` 成功；降权后管理类调用
  -1、`setuid(0)` -1、子进程继承 0 能力；`setpriv -u 100 poc_perm` 同样 PASS。
  权限门控覆盖 `kill`（同 uid / CAP_ADMIN）、`mknod`、`setmlfq`、
  `backtrace`（内核地址泄露），以及 DAC：uid 100 不能读写 root 的 0640 文件、
  不能在 `/` 创建，但在 `/tmp`（0777）可创建并使用加密文件。
- `poc_leak limit`：设置 1 MB 内存 / 4 fd 配额后，sbrk 在第 251 页停止、
  第 4 个 fd 后 open 失败，说明配额可缓解泄露。
- `poc_ovf` 连续两次运行栈地址不同（ASLR）；`forktest` 在去掉 `-N`（RWX）
  后仍通过 W^X 检查并正常执行。
- `encat -w` 后 `cat secret.txt` 只有 ENC2 头 + 密文；`-r` 正确口令得明文；
  错误口令失败；`-t` 翻转一个密文字节后，正确口令也因 MAC 校验失败被拒绝。
- `secchan ok`：双方握手成功、两条消息验证通过、正常关闭；
  `eavesdrop`：中间人只能看到十六进制密文；
  `tamper`：握手标签被改一比特 → 服务端认证失败；
  `replay`：重放第一帧 → `replay/out-of-order frame rejected (expected seq 2)`。
- `kcorrupt` 后 `kcheck=-1`，再次检查恢复 0。
- `poc_tamper`：未签名副本与改动过 `cat` 均被 `exec: integrity check failed` 拒绝。

## 4. 设计说明与局限

详细原理、关键代码和威胁模型见实验报告任务四安全增强部分。

- **密码学**：文件加密使用 TweetNaCl 的 XSalsa20-Poly1305（AEAD）+ 2048 轮
  SHA-512 KDF + 每次写入随机 16 字节 salt、24 字节 nonce；头部字段被密封
  在 AEAD 负载内并校验，空口令被拒绝。KDF 仍不是 Argon2/scrypt 这类慢哈希，
  属教学级防暴力破解强度。内核 RNG 为软件 CSPRNG（rdcycle/rdtime 播种 +
  xorshift64*），非硬件 RNG。
- **可信启动与加载**：启动测量 `.text + .rodata`，期望值放 `.data`；可执行
  文件表用 **SHA-512 + Ed25519 签名**，构建时生成一次性密钥，**私钥不写入
  镜像**，改动二进制/表项无法重新签名。启动校验的信任根仍在镜像内（能整体
  替换内核的人可换公钥/摘要），生产系统应使用 ROM/引导器验证的公钥签名
  启动（如 U-Boot FIT/TPM 度量）。Ed25519 验签调用链较深，内核栈由 1 页
  扩为 2 页（`KSTACKPAGES=2`，带 guard）。
- **权限模型**：已有 uid + 能力位 + 文件 DAC（inode mode/uid，open/create/
  unlink/link/chdir/exec 检查），但没有 chmod/chown/用户组，也没有对路径
  中间目录逐级检查 search 权限；`/` 为 0755、新建目录为 0777 是为了演示。
- **安全网络协议**：本树无网卡驱动，SCP/1 的传输层是管道 + 中间人进程，
  但握手、密钥派生、认证与防重放逻辑与真实网络一致；未实现重协商/前向安全
  更新、流量填充与抗 DoS。
- **Rust 组件**：以 `no_std` 静态库链接进内核，在 exec 完整性比较、加密清零、
  exec 名称拷贝、系统调用策略四处使用；一次性安全组件而非替换整个内核。
- 栈保护依赖编译器插桩，canary 在每次启动/exec 时由内核 RNG 派生，不再使用
  固定常量；POC 中保留了关闭保护的对照片段以便对照演示。
- 测试驱动 `tests/integration/run_all.py` 已对任务五命令加入 expected 断言
  （POC 打印错误不再被当作通过）。

## 5. 2026-12-11 二次加固（已实现并回归）

针对自查发现的问题做了以下修改，详见报告 §6.9：

- 权限：`kill` 要求同 uid 或 `CAP_ADMIN`；`mknod`/`setmlfq`/`backtrace`
  纳入 `CAP_ADMIN` 门控（`poc_perm` 覆盖跨 uid kill 与降权后拒绝）。
- `printf %s`：首地址 + 每页边界检查，跨页字符串不再 fault。
- canary：内核/用户 `start()` 随机化，用户 `start` 加 `no_stack_protector`。
- 完整性：exec/启动从 FNV-1a 升级为 SHA-512；启动测量范围扩为
  `.text + .rodata`，期望摘要放 `.data`；篡改 `.text` 或 `.rodata` 都会 panic。
- 加密：头部密封认证、拒绝空口令、2048 轮 SHA-512 KDF、栈副本口令清零。
- 测试：`run_all.py` 增加 expected 断言；`make RUST=0` 提供 C fallback
  构建（默认仍用 Rust 组件）。
- **文件 DAC**：dinode 扩为 128B 存 mode/uid（不占用 bigfile 的 minor 标志），
  open/create/unlink/link/chdir/exec 检查；init 创建 0777 的 `/tmp`；
  用户程序 0755、数据文件 0640。
- **资源与审计**：`perm` 增加 GETDENY/SETMEMLIMIT/SETFDLIMIT；`growproc`/
  `fdalloc` 执行配额；沙箱拒绝计数；`trace` 纳入 CAP_ADMIN。
- **纵深防御**：用户栈 ASLR、拒绝 RWX ELF 段（W^X）、`forktest` 去掉 `-N`、
  `-fstack-clash-protection`；`kcheck` 增加进程表基本不变量。
- 注意：dinode 改为 128B 后 **fs.img 格式变化**，必须 `make clean` 或重建
  `fs.img`；旧镜像不兼容。
- **测试兼容性修复**：A 的 trace/sandbox 测试把 bit63 当“非法系统调用”，
  而 63 已是 `SYS_rng`，改为 bit0（0 号系统调用永远非法）；`procinfo_wait`
  改为普通 UPROGS 并进入可信表（运行期生成的二进制会被完整性检查拒绝）；
  用户 canary 改用 U 态 `rdcycle/rdtime`（内核设置 `scounteren`），不再在
  `start()` 里发 `rng`，避免污染 `trace all`；`test-xv6.py` 先在 shell
  提示符就绪后再发命令，避免启动变慢导致的 crash 测试误判；`sched_check`
  去掉会产生瞬态误报的 RUNNABLE/队列交叉检查，只保留稳定的进程表字段检查。
- **crash 测试稳定性**：`logstress` 在创建 f5 后打印 `ready`，crash 测试
  等到该标记再 kill（保证 f5 的 create 已提交到日志）；`test-xv6.py` 用
  独立进程组并在超时/异常时 kill 整个组，避免残留 QEMU 占满 CPU；boot
  失败会快速重试并清理。重复 5 次 crash 测试均 3×OK。

最新日志：`results/2026-12-11-task5.log`、`...-bootcheck.log`、
`...-modules.log`、`...-usertests.log`（最终构建）。
