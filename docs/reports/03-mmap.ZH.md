### 实验报告：mmap 与 munmap 系统调用

#### 概述

本实验在 xv6-riscv 操作系统中实现了文件支持的内存映射功能，包括 `mmap` 和 `munmap` 两个系统调用。其核心特性是惰性页面加载（lazy page population）：物理内存仅在首次访问映射区域时才分配并从文件中读取数据。本实现支持 `MAP_SHARED` 和 `MAP_PRIVATE` 两种模式。

#### 实现细节

1.  **系统调用接入**:
    *   为 `mmap` 和 `munmap` 添加了系统调用号、内核原型和用户态stub。

2.  **进程虚拟内存区域 (VMA)**:
    *   在 `struct proc` 中增加了一个固定大小（16个条目）的 VMA (Virtual Memory Area) 数组，用于追踪每个进程的内存映射区域。
    *   每个 VMA 结构记录了映射的起止虚拟地址、权限（`prot`）、标志（`flags`）、对应的文件指针及文件内偏移。

3.  **`mmap` 实现**:
    *   `mmap` 在用户地址空间的高地址处（`TRAPFRAME` 之下）向下扫描，寻找一个足够大的、不与现有 VMA 或其他内存区域（如堆、栈）重叠的空闲地址区间。
    *   找到合适的地址后，初始化一个新的 VMA 条目来记录映射信息，并增加对应文件的引用计数（通过 `filedup()`）。此阶段不分配物理内存。

4.  **惰性页面加载 (Lazy Population)**:
    *   当用户程序访问一个已映射但尚未分配物理页面的虚拟地址时，会触发页面错误（page fault）。
    *   在页面错误处理程序中，内核会检查该地址是否落在一个 VMA 内。
    *   如果是，内核将分配一页物理内存，通过 `readi()` 从文件中读取相应的数据填充该页（若读取位置超出文件末尾，则用零填充），然后将该物理页映射到用户页表中，并根据 VMA 中记录的 `prot` 设置正确的 PTE 权限位。

5.  **`munmap` 实现**:
    *   `munmap` 支持解除映射区域的起始、末尾或整个部分。
    *   对于 `MAP_SHARED` 映射，在解除映射前，会通过 `writei()` 将相应内存页写回文件。
    *   之后，内核会解除页表映射并释放物理页面。如果一个 VMA 被部分解除，其边界和偏移会相应调整；如果被完全解除，则释放该 VMA 条目。

6.  **进程生命周期管理**:
    *   **`exit`**: 进程退出时，会像调用 `munmap` 一样，自动解除所有剩余的 VMA 映射，并对 `MAP_SHARED` 区域执行写回操作。
    *   **`fork`**: 创建子进程时，父进程的 VMA 表会被复制到子进程，并增加相关文件的引用计数。子进程通过页面错误独立地加载其自己的物理页面，不与父进程共享物理内存。

7.  **权限控制**:
    *   映射的内存权限（读/写）通过页表项（PTE）的标志位强制执行。尝试写入只读区域会触发保护性陷阱，导致进程被终止。

#### 测试结果

```
test basic mmap
test basic mmap: OK
test mmap private
test mmap private: OK
test mmap read-only
test mmap read-only: OK
test mmap read/write
test mmap read/write: OK
test mmap dirty
test mmap dirty: OK
test not-mapped unmap
test not-mapped unmap: OK
test lazy access
test lazy access: OK
test mmap two files
test mmap two files: OK
test fork
test fork: OK
test munmap prevents access
usertrap(): unexpected page fault pid=6 va=0x3fffff9000
usertrap(): unexpected page fault pid=7 va=0x3fffff8000
test munmap prevents access: OK
test writes to read-only mapped memory
usertrap(): unexpected page fault pid=8 va=0x3fffff8000
test writes to read-only mapped memory: OK
mmaptest: all tests succeeded
```

*   `mmaptest` 测试程序中的所有测试项均成功通过。
*   `./test-xv6.py -q usertests` 测试套件也全部通过。

测试验证了惰性加载、`MAP_SHARED` 模式下的脏页写回、`MAP_PRIVATE` 模式的私有性以及在 `fork` 和 `exit` 场景下的正确行为。

#### 备注与限制

*   本次实现仅支持文件支持的映射，且 `addr` 必须为0（由内核选择地址），`offset` 必须为0。
*   权限 `prot` 仅支持 `PROT_READ` 和 `PROT_WRITE` 的组合。
*   标志 `flags` 仅支持 `MAP_SHARED` 或 `MAP_PRIVATE`。
*   不同进程对同一文件的 `MAP_SHARED` 映射不会共享物理页面。
*   写回操作未基于硬件脏位进行优化，可能会保守地写回所有被 `munmap` 的 `MAP_SHARED` 页面。
*   每个进程最多支持 16 个 VMA 映射区域。
