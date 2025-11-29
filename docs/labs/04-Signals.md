[Linux Signals](https://www.ic.unicamp.br/~celio/mc514/linux/linux_pgsignals.html)

## 实例程序

为了验证信号机制，我们可以设计一个简单的用户程序。这个程序会注册一个信号处理函数，然后`fork`一个子进程。子进程进入无限循环，父进程在短暂休眠后向子进程发送信号。我们以此观察信号处理函数是否被正确执行。

**`sigtest.c` (示例代码):**

```c
#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

// 信号处理函数
void sighandler(int signum) {
    printf("sigtest: 捕获到信号 %d\n", signum);
    // 信号处理完毕后，调用 sigreturn 恢复现场
    // 注意：这里不能使用 C 函数的 return
    sigreturn();
}

int main(int argc, char *argv[]) {
    int pid;

    printf("sigtest: 开始测试...\n");

    pid = fork();

    if (pid == 0) {
        // 子进程：注册信号处理函数并等待
        // 假设 2 号信号为 SIGINT
        signal(2, sighandler);
        printf("sigtest (子进程 %d): 等待信号...\n", getpid());
        while (1) {
            // 保持运行，等待信号中断
        }
    } else if (pid > 0) {
        // 父进程：等待一会儿，然后向子进程发送信号
        pause(50); // 等待 50 ticks
        printf("sigtest (父进程 %d): 向子进程 %d 发送信号 2\n", getpid(), pid);
        kill(pid, 2); // 发送信号
        wait(0); // 等待子进程退出
        printf("sigtest (父进程): 子进程已结束\n");
    } else {
        printf("sigtest: fork 失败\n");
    }

    exit(0);
}
```

**预期行为:**

1. 程序启动，打印 "sigtest: 开始测试..."。
2. `fork` 创建子进程。
3. 子进程打印 "sigtest (子进程 X): 等待信号..." 并进入循环。
4. 父进程等待一段时间。
5. 父进程打印 "sigtest (父进程 Y): 向子进程 X 发送信号 2"。
6. 父进程调用 `kill`。
7. 子进程的循环被中断，执行 `sighandler` 函数，打印 "sigtest: 捕获到信号 2"。
8. `sighandler` 调用 `sigreturn()`，内核恢复子进程的执行现场。
9. 子进程从被中断的地方继续执行（即 `while(1)` 循环）。

## 相关系统调用

为了实现一个基本的信号机制，我们至少需要以下三个系统调用：

1. **`int signal(int signum, void (\*handler)(int))`**
   - **功能:** 注册或修改指定信号 `signum` 的处理函数 `handler`。
   - **参数:** `signum`: 信号编号 (例如，2 代表 `SIGINT`)。 `handler`: 指向信号处理函数的指针。
   - **返回值:** 成功时返回 0，失败时返回 -1。
2. **`int kill(int pid, int signum)`**
   - **功能:** 向指定 `pid` 的进程发送信号 `signum`。
   - **参数:** `pid`: 目标进程的 ID。`signum`: 要发送的信号编号。
   - **返回值:** 成功时返回 0，失败时返回 -1 (例如，进程不存在)。
3. **`int sigreturn(void)`**
   - **功能:** 信号处理函数调用此系统调用，以恢复被信号中断前的进程现场。
   - **参数:** 无。
   - **返回值:** 恢复现场（不返回到调用处），如果失败则返回 -1。

## 3. 设计方案

### 数据结构修改

我们需要在进程控制块 (`struct proc`，位于 `proc.h`) 中添加字段来支持信号：

```
// 在 proc.h 的 struct proc 中添加：

struct proc {
  // ... 其他字段 ...
  int killed;                   // 进程是否被杀死
  struct file *ofile[NOFILE];   // 打开的文件
  struct inode *cwd;            // 当前目录
  char name[16];                // 进程名

  // --- 新增信号相关字段 ---
  uint pending_signals;         // 待处理信号的位掩码 (例如，第 2 位为 1 表示收到了 SIGINT)
  void (*handlers[MAXSIG])(int); // 信号处理函数指针数组 (MAXSIG 是最大信号数量，比如 32)
  struct trapframe tf_backup;   // 保存陷阱帧 (注意：是结构体本身，不是指针)
  int tf_backup_valid;        // 标记 tf_backup 是否有效
};
```

*(注意: `MAXSIG` 需要在 `param.h` 或类似文件中定义，例如 `#define MAXSIG 32`)*

### 3.1 `signal()` 系统调用设计

**`sys_signal()` (内核实现):**

1. **获取参数:** 从用户栈获取 `signum` 和 `handler` (函数指针)。
2. **参数校验:**
   - 检查 `signum` 是否在有效范围内 (例如 `0` 到 `MAXSIG-1`)。
   - (可选) 检查 `handler` 指针是否指向有效的用户空间地址。
3. **注册处理函数:**
   - 获取当前进程的 `struct proc` (使用 `myproc()`)。
   - 将处理函数指针存入进程的数组中：`myproc()->handlers[signum] = handler;`
4. **返回值:** 返回 0。

### 3.2 `kill()` 系统调用设计

**`sys_kill()` (内核实现):**

1. **获取参数:** 从用户栈获取 `pid` 和 `signum`。
2. **参数校验:**
   - 检查 `signum` 是否在有效范围内。
3. **查找目标进程:**
   - 遍历进程表 (`ptable`)。
   - 查找 `pid` 匹配的目标进程。
4. **发送信号:**
   - 如果找到目标进程：
     - 获取 `ptable.lock` 锁（确保原子操作）。
     - 使用位运算设置目标进程的 `pending_signals` 字段： `target_proc->pending_signals |= (1 << signum);`
     - 释放 `ptable.lock` 锁。
   - 如果未找到进程，返回 -1。
5. **返回值:** 返回 0。

### 3.3 `sigreturn()` 系统调用设计

**`sys_sigreturn()` (内核实现):**

1. **获取进程:** `struct proc *p = myproc();`
2. **检查备份有效性:**
   - 检查 `p->tf_backup_valid` 标志。如果为 0 (无效)，说明没有可恢复的现场（例如用户在非信号处理时调用了 `sigreturn`），返回 -1。
3. **恢复陷阱帧:**
   - `*p->tf = p->tf_backup;` // 从备份中复制数据，恢复 `tf`
4. **清除备份标志:**
   - `p->tf_backup_valid = 0;` // 标记备份已失效
5. **返回值:**
   - 返回 0。此时内核 `trap` 函数的后半部分会继续执行，但由于 `p->tf` 已被恢复，`iret` 指令将使用恢复后的 `eip`, `esp` 等寄存器，使进程返回到被信号中断前的地方。

### 3.4 核心机制：信号的检查与处理

信号的发送 (`kill`) 只是标记了进程“应该”处理一个信号。真正的处理需要发生在进程从内核态返回用户态的前夕，通常是在 `usertrap()` 函数（位于 `kernel/trap.c`）的末尾。

**修改 `usertrap()` (在 `kernel/trap.c` 中):**

在 `usertrap()` 函数处理完系统调用或时钟中断，即将返回用户空间之前，添加信号检查逻辑：

```c
// 在 kernel/trap.c 的 usertrap() 函数末尾，usertrapret() 之前

void usertrap(void) {
  // ... 原有的中断/系统调用处理 ...

  if(killed(p))
    kexit(-1);

  // give up the CPU if this is a timer interrupt.
  if(which_dev == 2)
    yield();
  
  // Handle signals
  // Check if we have pending signals and we are not already handling a signal (tf_backup_valid == 0)
  if(p->pending_signals && p->tf_backup_valid == 0){
    for(int i = 0; i < MAXSIG; i++){
      if((p->pending_signals & (1 << i))){
        p->pending_signals &= ~(1 << i); // Clear signal bit

        if(p->handlers[i]){
          // User defined handler
          p->tf_backup = *p->trapframe; // Backup trapframe
          p->tf_backup_valid = 1;

          // Setup arguments and PC for handler
          // RISC-V passes the first argument in a0
          p->trapframe->a0 = i; // Argument: signum
          
          // Set EPC to the handler address
          p->trapframe->epc = (uint64)p->handlers[i];
          
          break; // Handle one signal at a time
        } else {
          // Default action: kill
          setkilled(p);
        }
      }
    }
  }

  usertrapret();

  return 0;
}
```

**注意:** 

1. **`sigreturn()` 系统调用:** 当用户空间的 `sighandler` 执行完毕后，它必须调用 `sigreturn()`，该调用会从进程保存的 `tf_backup` 中恢复现场（包括原来的 `epc` 和寄存器状态），从而使进程能回到被中断的地方继续执行。
2. **信号屏蔽 (Signal Masking):** 简单的实现中，我们在处理一个信号时（`tf_backup_valid == 1`）不会处理其他信号，这起到了简单的屏蔽作用，防止重入。
