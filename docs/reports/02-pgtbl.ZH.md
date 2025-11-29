### 实验报告：USYSCALL ugetpid 与大页内存

#### 概述

本次实验包含两部分：
1.  在 `USYSCALL` 地址实现了一个只读的用户页，用于存放进程ID。这使得用户程序可以通过 `ugetpid()` 函数快速获取 PID，而无需陷入内核态，避免了系统调用的开销。
2.  为用户堆（通过 `sbrk()` 增长）增加了 2 MiB 大页（Superpage）的支持。当内存分配的地址和大小都与 2 MiB 对齐时，系统会使用大页进行映射，以提升性能。该实现还包括了大页的“降级”（demotion）机制，以及在 `fork()` 时对大页的复制处理。

#### 实现摘要

*   **USYSCALL**:
    *   在 `allocproc()` 中为每个进程分配一个专用的物理页，并将其地址保存在 `p->usyscall` 中。该页用于存储 `struct usyscall`，其中包含进程的 `pid`。
    *   在 `proc_pagetable()` 中，将该物理页映射到用户虚拟地址 `USYSCALL`，权限设置为用户态只读 (`PTE_U|PTE_R`)。
    *   在 `proc_freepagetable()` 和 `freeproc()` 中分别负责解除映射和释放该物理页。
    *   用户空间的 `ugetpid()` 函数通过直接读取 `((struct usyscall*)USYSCALL)->pid` 来获取进程ID。

*   **大页 (Superpages)**:
    *   在系统启动时，从 `[end, PHYSTOP)` 内存区间中划分出一块区域，专门用于创建一个 2 MiB 对齐的大页内存池，并使用独立的 `superalloc()`/`superfree()` 进行管理。
    *   增加了 `walk_level()` 和 `mappages_super()` 函数，用于创建指向 2 MiB 物理内存的 1 级页表项（L1 PTE）。
    *   扩展了 `uvmalloc()`，使其能够智能地处理内存分配：对于 2 MiB 对齐且大小为 2 MiB 整数倍的区域，使用大页进行映射；对于头尾的零碎部分，则仍然使用标准的 4 KiB 页面。
    *   扩展了 `uvmunmap()`：当释放整个大页时，直接回收；当只释放大页的一部分时，执行“降级”操作——将一个 2 MiB 的大页拆分为 512 个 4 KiB 的小页，并保留原有的 PTE 权限，然后再释放指定的部分。
    *   扩展了 `uvmcopy()`：在 `fork` 时，如果父进程的某个 2 MiB 区域是用大页映射的，子进程也会直接复制为大页映射，否则回退到逐个复制 4 KiB 小页。

#### 关于测试中遇到的页面错误

测试过程中可能会看到以下内核信息：
*   `usertrap(): unexpected scause 0xf ...` (store page fault / 写页面错误)
*   `usertrap(): unexpected scause 0xd ...` (load page fault / 读页面错误)

这些是 `pgtbltest` 测试程序预期会触发的错误。测试代码会有意访问已释放的内存，以验证内核能否正确地捕获这些非法访问并终止出错的进程。

#### 测试结果

```
$ ./pgtbltest
print_pgtbl starting
va 0x0 pte 0x20F4C85B pa 0x83D32000 perm 0x5B
va 0x1000 pte 0x20F5185B pa 0x83D46000 perm 0x5B
va 0x2000 pte 0x20F50C17 pa 0x83D43000 perm 0x17
va 0x3000 pte 0x20F51007 pa 0x83D44000 perm 0x7
va 0x4000 pte 0x20F460D7 pa 0x83D18000 perm 0xD7
va 0x5000 pte 0x0 pa 0x0 perm 0x0
va 0x6000 pte 0x0 pa 0x0 perm 0x0
va 0x7000 pte 0x0 pa 0x0 perm 0x0
va 0x8000 pte 0x0 pa 0x0 perm 0x0
va 0x9000 pte 0x0 pa 0x0 perm 0x0
va 0x3FFFFF6000 pte 0x0 pa 0x0 perm 0x0
va 0x3FFFFF7000 pte 0x0 pa 0x0 perm 0x0
va 0x3FFFFF8000 pte 0x0 pa 0x0 perm 0x0
va 0x3FFFFF9000 pte 0x0 pa 0x0 perm 0x0
va 0x3FFFFFA000 pte 0x0 pa 0x0 perm 0x0
va 0x3FFFFFB000 pte 0x0 pa 0x0 perm 0x0
va 0x3FFFFFC000 pte 0x0 pa 0x0 perm 0x0
va 0x3FFFFFD000 pte 0x20F48013 pa 0x83D20000 perm 0x13
va 0x3FFFFFE000 pte 0x20F484C7 pa 0x83D21000 perm 0xC7
va 0x3FFFFFF000 pte 0x20001C4B pa 0x80007000 perm 0x4B
print_pgtbl: OK
ugetpid_test starting
ugetpid_test: OK
print_kpgtbl starting
print_kpgtbl: OK
superpg_fork starting
usertrap(): unexpected scause 0xf pid=70
            sepc=0x2f6 stval=0x5001
superpg_fork: OK
superpg_free starting
usertrap(): unexpected scause 0xd pid=71
            sepc=0x418 stval=0xfff001
superpg_free: OK
pgtbltest: all tests succeeded
```

*   **`ugetpid_test`**: 通过。在 `fork` 前后，`ugetpid()` 的返回值与 `getpid()` 系统调用的返回值一致。
*   **`superpg_fork`**: 通过。大页映射被正确地传递给了子进程；访问已释放的内存触发了预期的页面错误并杀死了进程。
*   **`superpg_free`**: 通过。大页降级操作正确地保留了相邻 4 KiB 页面的内容；被释放的内存区域已成功解除映射。
*   最终测试程序输出 `pgtbltest: all tests succeeded`，表示所有测试均已通过。

#### 关键代码位置

*   **USYSCALL**: `kernel/proc.c` (分配/释放/映射), `kernel/proc.h`, `user/ulib.c` (`ugetpid()`), `kernel/memlayout.h` (`USYSCALL`)。
*   **大页**: `kernel/kalloc.c` (大页内存池), `kernel/vm.c` (walk_level, mappages_super, uvmalloc, uvmunmap 降级, uvmcopy), `kernel/riscv.h` (SUPERPG 宏, PTE_LEAF)。

#### 局限与未来工作

*   当前实现不支持将已存在的多个 4 KiB 页面“升级”（promotion）为一个大页。
*   大页内存池的管理方式是一个简单的固定大小空闲链表，未考虑内存碎片等问题。
*   未来可以考虑通过 `USYSCALL` 页面暴露更多只读的内核信息，例如系统启动后的 `ticks` 计数。

#### 如何运行

*   编译并启动 xv6: `make qemu`，然后在 shell 中运行 `pgtbltest`。
*   或使用非交互式脚本运行: `./test-xv6.py pgtbltest`。
