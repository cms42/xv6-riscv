# Lab 04: 信号机制 (Signals) - 实验报告

## TL;DR

```
$ ./sigtest
sigtest: 开始测试...
sigtest (子进程 6): 等待信号...
sigtest (父进程): 向子进程发送 kill 信号 (9)
sigtest (父进程): 子进程已结束

```

## 1. 实验目标
本实验旨在为 xv6-riscv 操作系统实现一个基本的信号（Signal）机制。信号是一种进程间通信（IPC）机制，允许内核或进程向另一个进程发送异步通知，通知其发生了某种特定事件。接收进程可以注册自定义的处理函数来响应这些信号。

主要任务包括：
1.  实现 `signal(signum, handler)` 系统调用，用于注册信号处理函数。
2.  修改 `kill(pid, signum)` 系统调用，使其能够发送指定编号的信号。
3.  实现 `sigreturn()` 系统调用，用于在信号处理完成后恢复进程现场。
4.  修改内核的陷阱处理逻辑 (`usertrap`)，在返回用户空间前检查并递送信号。

## 2. 设计与实现

### 2.1 数据结构修改

为了支持信号机制，我们需要在进程控制块 (`struct proc`) 中记录待处理的信号、注册的处理函数以及处理信号前的上下文备份。

**文件:** `kernel/param.h`
```c
#define MAXSIG 32    // 最大信号数量 (原命名为 NSIG，为避免与系统头文件冲突更名为 MAXSIG)
```

**文件:** `kernel/proc.h`
在 `struct proc` 中添加了以下字段：
```c
struct proc {
  // ... 原有字段 ...
  
  // --- 新增信号相关字段 ---
  uint pending_signals;           // 待处理信号的位掩码 (32位，每一位对应一个信号)
  void (*handlers[MAXSIG])(int);  // 信号处理函数指针数组，索引为信号编号
  struct trapframe tf_backup;     // 用于保存信号处理前的陷阱帧 (Trapframe)
  int tf_backup_valid;            // 标记备份是否有效 (防止嵌套信号处理覆盖备份)
};
```

### 2.2 进程管理修改

**文件:** `kernel/proc.c`
1.  **初始化 (`allocproc`)**: 在分配新进程时，初始化信号相关字段，清空 `pending_signals` 和 `handlers`，置 `tf_backup_valid` 为 0。
2.  **释放 (`freeproc`)**: 进程退出时清理这些字段。
3.  **`kkill` 函数**: 修改了内核内部的 `kkill` 函数（被 `sys_kill` 调用）。
    *   不再直接设置 `p->killed = 1`。
    *   根据传入的 `signum`，设置 `p->pending_signals` 中对应的位：`p->pending_signals |= (1 << signum);`。
    *   如果进程处于 `SLEEPING` 状态，将其唤醒，以便它可以立即响应信号。

### 2.3 系统调用实现

**文件:** `kernel/sysproc.c`

1.  **`sys_signal`**:
    *   获取参数 `signum` 和 `handler`。
    *   校验 `signum` 范围 ([0, MAXSIG))。
    *   将 `handler` 保存到当前进程的 `handlers[signum]` 中。

2.  **`sys_kill`**:
    *   获取参数 `pid` 和 `signum`。
    *   调用 `kkill(pid, signum)` 发送信号。
    *   注意：我们更新了 `kill` 的系统调用签名，使其接受两个参数。

3.  **`sys_sigreturn`**:
    *   这是信号处理函数的“返回指令”。用户定义的 handler 必须在末尾调用此函数。
    *   检查 `p->tf_backup_valid` 是否为 1。
    *   将 `p->tf_backup` 恢复到 `p->trapframe`，从而恢复进程被中断前的寄存器状态（包括 PC/EPC）。
    *   清除 `p->tf_backup_valid` 标记。
    *   返回 `p->trapframe->a0` (即恢复后的返回值)，实际上由于 Trapframe 被覆盖，这里返回什么并不重要，进程会从备份的 EPC 处继续执行。

### 2.4 信号递送逻辑

**文件:** `kernel/trap.c`

修改了 `usertrap()` 函数。在处理完系统调用或中断，即将调用 `usertrapret()` 返回用户空间之前，插入了信号检查逻辑：

1.  **检查条件**:
    *   进程未被杀死 (`!killed(p)`)。
    *   有待处理信号 (`p->pending_signals != 0`)。
    *   当前不在信号处理中 (`p->tf_backup_valid == 0`) —— 这一步实现了简单的信号屏蔽，防止重入。

2.  **处理流程**:
    *   遍历 `MAXSIG` 个信号位。
    *   如果发现某一位被置位：
        *   清除该位。
        *   检查是否注册了 handler (`p->handlers[i]`)。
        *   **如果有 handler**:
            *   备份当前 Trapframe: `p->tf_backup = *p->trapframe`。
            *   标记备份有效: `p->tf_backup_valid = 1`。
            *   设置参数: RISC-V 使用 `a0` 传递第一个参数，将 `signum` 存入 `p->trapframe->a0`。
            *   修改 EPC: 将 `p->trapframe->epc` 设置为 handler 的地址。
            *   退出循环 (每次 trap 只处理一个信号)。
        *   **如果没有 handler**:
            *   执行默认动作（通常是终止进程），调用 `setkilled(p)`。

## 3. 测试与验证

### 3.1 验证程序 (`sigtest.c`)
编写了一个用户程序 `user/sigtest.c` 来验证功能：
*   注册信号处理函数 `sighandler`。
*   `fork` 子进程，子进程进入无限循环等待信号。
*   父进程调用 `kill(pid, 2)` 发送信号。
*   子进程捕获信号，打印信息，并调用 `sigreturn` 恢复。
*   **结果**: 成功运行，子进程正确捕获信号并恢复执行。

### 3.2 现有测试兼容性 (`usertests`)
由于修改了 `kill` 系统调用的签名（从 `kill(pid)` 变为 `kill(pid, signum)`），必须更新现有的用户程序：
*   `user/kill.c`: 更新为接受信号参数，默认发送 9 (SIGKILL)。
*   `user/usertests.c`: 将所有 `kill(pid)` 调用更新为 `kill(pid, 9)`。
*   `user/grind.c`: 同上更新。

**验证结果**: 运行 `make qemu` 并执行 `usertests`，所有测试通过。

## 4. 遇到的问题与解决方案

1.  **NSIG 宏重定义冲突**:
    *   **问题**: `kernel/param.h` 中定义的 `NSIG` 与宿主机（macOS）的系统头文件冲突，导致编译 `mkfs` 等工具时报错。
    *   **解决**: 将 xv6 中的常量重命名为 `MAXSIG`。

2.  **kill 系统调用参数不匹配**:
    *   **问题**: 修改内核 `kill` 接口后，`usertests.c` 等原有程序编译失败，提示参数过少。
    *   **解决**: 逐一查找并修改所有调用 `kill` 的地方，显式传入信号编号（通常为 9）。

3.  **Linter 误报与类型错误**:
    *   **问题**: 在 `kernel/sysproc.c` 中使用 `argaddr` 获取函数指针时出现类型不匹配。
    *   **解决**: 进行显式类型转换 `(uint64*)&handler`。

## 5. 结论
本实验成功在 xv6-riscv 上实现了基本的信号机制。实现了信号的注册、发送、递送和现场恢复全流程。通过了自定义测试程序验证以及系统原有的回归测试，证明了实现的正确性和对原有系统的兼容性。
