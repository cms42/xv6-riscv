# 实验报告：kthread 与 khugepaged

## TL;DR

```
After 2MB allocation and waiting:
  Total scans: 3
  Collapse attempts: 7
  Successful collapses: 1
  Failed collapses: 6
  Pages collapsed: 512

Verifying memory integrity...
Memory integrity verified - all 512 pages accessible

=== ANALYSIS ===
✓ SUCCESS: Hugepage collapse occurred!
  512 pages were collapsed into 1 hugepage(s)
```

## 1. Buddy Allocator 实现

为了支持透明巨页（Transparent Huge Pages, THP），我们需要一个能够分配连续物理内存的分配器。原有的 xv6 `kalloc.c` 仅支持固定 4KB 大小的页面分配，且不保证物理地址连续性。因此，我们实现了一个 Buddy Allocator（伙伴分配器）。

### 实现细节

1.  **数据结构**：
    *   定义了 `MAX_ORDER` 为 11，支持从 Order 0 (4KB) 到 Order 11 (8MB) 的内存块。
    *   使用 `struct page` 数组作为元数据，记录每个物理页面的 Order 和分配状态 (`allocated`)。
    *   `buddy.freelist` 是一个数组，`freelist[k]` 存储所有空闲的 Order `k` 的内存块链表。

2.  **初始化 (`kinit`)**：
    *   计算物理内存总页数。
    *   将元数据 (`buddy.pages`) 放置在内核结束位置 (`end`) 之后。
    *   初始化元数据，标记所有页面为已分配，然后通过 `freerange` 将实际可用内存释放回分配器，构建初始的 Free List。

3.  **分配 (`kalloc_order`)**：
    *   根据请求的 Order `k`，在 `freelist[k]` 中查找空闲块。
    *   如果当前 Order 没有空闲块，则向上查找更大的 Order `j > k`。
    *   找到大块后，将其分裂（Split），直到获得所需大小的块，并将剩余的伙伴块（Buddy）放入对应的 Free List。
    *   `kalloc()` 封装为 `kalloc_order(0)`。
    *   `kalloc_huge()` 封装为 `kalloc_order(9)` (2MB)。

4.  **释放 (`kfree`)**：
    *   根据物理地址计算页索引。
    *   检查元数据获取该块的 Order。
    *   尝试与伙伴块（Buddy）合并：如果伙伴块空闲且 Order 相同，则合并成更大的块，并继续尝试向上合并。
    *   将最终合并的块放入对应的 Free List。
    *   `kfree_huge()` 直接调用 `kfree()`，利用元数据自动处理释放。

### 测试结果

通过 `usertests` 回归测试，证明新的内存分配器能够正确处理内存分配和释放，未破坏原有系统功能。

## 2. 虚拟机系统修改

为了支持 2MB 巨页映射，我们对 `kernel/vm.c` 进行了修改。

### 修改细节

1.  **`walk()` 函数增强**：
    *   修改了页表遍历逻辑，当遇到叶子节点（PTE_V 有效且 R/W/X 位不全为 0）时，直接返回该 PTE。
    *   这允许 `walk` 函数识别并正确处理中间层级（如 Level 1）的巨页映射，而不是错误地将其视为下一级页表的指针。

2.  **新增 `mappages_huge()`**：
    *   实现了专门用于建立 2MB 巨页映射的函数。
    *   该函数在 Level 1 页表项中直接写入物理地址，并设置 PTE 属性，从而建立 2MB 的虚拟地址到物理地址的映射。
    *   函数会检查虚拟地址和物理地址是否按 2MB 对齐。

3.  **宏定义更新**：
    *   在 `riscv.h` 中定义了 `SUPERPGSIZE` (2MB) 及相关宏。
    *   更新 `PTE_LEAF` 宏以支持 `LAB_KTHREAD` 环境。

## 3. 内核线程支持

实现了内核线程（Kernel Thread）的基础设施，允许在内核空间运行并发任务。

### 实现细节

1.  **进程结构体 (`struct proc`) 扩展**：
    *   新增 `is_kthread` 标志位，区分内核线程和普通用户进程。
    *   新增 `kthread_func` 和 `kthread_arg` 用于存储线程入口函数和参数。
    *   移除了内核线程不需要的字段（如 `tf_backup` 等仅用于用户进程的部分）。

2.  **`kthread_create()`**：
    *   分配新的进程结构体 (`allocproc`)。
    *   设置 `is_kthread = 1`。
    *   设置线程入口函数和参数。
    *   构造内核栈上下文 (`context`)，将 `ra` 设置为 `kthread_entry`，以便线程调度后直接执行。

3.  **`kthread_entry()`**：
    *   作为内核线程的统一入口适配器。
    *   释放进程锁（`allocproc` 返回时持有锁）。
    *   调用实际的线程函数 `func(arg)`。
    *   函数返回后调用 `kexit(0)` 退出线程。

4.  **限制与保护**：
    *   在 `kfork`、`exec` 和 `usertrap` 中增加了检查，禁止内核线程调用这些仅适用于用户进程的操作，防止系统异常。

## 4. 编译系统更新

*   修改了构建系统，确保 `LAB_KTHREAD` 宏被正确定义，启用了上述功能模块。
*   新增了 `user/kthreadtest.c` 测试程序，用于验证内存分配和后续的巨页功能。
*   在 `Makefile` 中添加了 `kthread` 实验的特定逻辑，包括编译标志和用户程序。

## 5. Khugepaged 守护线程

为了实现透明巨页的自动合并，我们实现了一个名为 `khugepaged` 的内核守护线程。

### 实现细节

1.  **守护线程主循环 (`khugepaged_main`)**：
    *   这是一个死循环，定期唤醒。
    *   调用 `scan_all_procs_for_collapse()` 扫描所有活动进程。
    *   扫描结束后通过 `tickslock` 进行简单的休眠调度。

2.  **页表扫描 (`khugepaged_scan_pagetable`)**：
    *   遍历进程的页表结构（Sv39 三级页表）。
    *   正确处理页表层级：L2 (1GB) -> L1 (2MB)。
    *   当发现 L1 页表项指向一个有效的 L0 页表（即由 512 个 4KB 页面组成）时，尝试进行合并 (`try_collapse_pages`)。

3.  **巨页合并 (`try_collapse_pages`)**：
    *   **检查**：验证 L0 表中的所有 512 个 PTE 是否都有效且权限一致（如连续的读写页）。
    *   **分配**：调用 `kalloc_huge()` 分配一个新的 2MB 物理页。
    *   **复制**：将 512 个 4KB 小页的内容拷贝到新的巨页中。
    *   **更新映射**：修改 L1 页表项，将其指向新的巨页物理地址，并设置正确的标志位（PTE_V, PTE_U, R/W/X），使其成为叶子节点。
    *   **清理**：刷新 TLB (`sfence_vma`)，释放旧的 L0 页表和原来的 512 个 4KB 物理页。

4.  **并发控制**：
    *   由于 `khugepaged` 与用户进程并发运行，需要安全地访问进程页表。
    *   使用了非阻塞锁机制 (`try_lock`) 获取进程锁 `p->lock`，避免死锁。

## 6. 遇到的问题与解决方案

在实现过程中，我们遇到并解决了以下关键问题：

### 1. 启动时内核 Panic (Spinlock pop_off)
*   **现象**：系统启动后不久立即触发 `panic: pop_off`。
*   **原因**：`khugepaged` 在尝试获取进程锁 `p->lock` 时，直接使用了原子指令或 `acquire`，但没有先调用 `push_off()` 关闭中断。xv6 的自旋锁实现要求 `push_off` 和 `pop_off` 配对使用，以防止持有锁时发生中断导致死锁。
*   **解决方案**：在尝试获取锁之前调用 `push_off()`。如果获取锁失败，立即调用 `pop_off()`；如果成功，则在释放锁后调用 `pop_off()`。

### 2. 巨页合并失败 (页表遍历逻辑错误)
*   **现象**：测试程序 `hugepage_test3` 显示内存已对齐，但 `khugepaged` 无法识别可合并的页面，或者错误地报告 L1 条目无效。
*   **原因**：最初的遍历逻辑对 Sv39 页表结构理解有误，未正确处理 L2 -> L1 -> L0 的层级关系，导致未能正确识别指向 L0 表的 L1 表项。
*   **解决方案**：重写了 `khugepaged_scan_pagetable`，严格遵循 Sv39 规范：
    *   遍历 L2 表项（覆盖 1GB 范围）。
    *   若 L2 有效且非叶子节点，深入遍历 L1 表项（覆盖 2MB 范围）。
    *   若 L1 有效且非叶子节点（指向 L0 表），则识别为潜在的合并候选者。

### 3. 测试程序内存对齐问题
*   **现象**：`khugepaged` 无法合并页面。
*   **原因**：用户态测试程序使用 `malloc` 分配的内存未必按 2MB 对齐，而透明巨页合并要求虚拟地址和物理地址均对齐。
*   **解决方案**：修改测试程序 `hugepage_test3.c`，使用 `sbrk` 并手动计算填充（padding），确保分配的 2MB 内存块起始地址严格对齐到 2MB 边界。

### 验证结果
通过修复上述问题，`hugepage_test3` 成功运行：
*   程序分配 2MB 对齐内存。
*   `khugepaged` 扫描并检测到该区域。
*   成功将 512 个 4KB 页面折叠为 1 个 2MB 巨页。
*   内存完整性验证通过。

## 7. 最终测试效果

```
$ ./hugepage_test3
Comprehensive Hugepage Test Program
===================================

Initial hugepage statistics:
  Total scans: 1
  Collapse attempts: 0
  Successful cokhugepaged: scanning process 1 (state=2)
khugepaged: scanning pagetable for process 1 (sz=4000)
khugepaged: finished scanning, 1 attempts made
khugepaged: scanning process 3 (state=2)
khugepaged: scanning pagetable for process 3 (sz=5000)
khugepaged: finished scanning, 1 attempts made
khugepaged: scanning process 5 (state=4)
khugepaged: scanning pagetable for process 5 (sz=5000)
khugepaged: finished scanning, 1 attempts made
khugepaged: scanned 3 processes
llapses: 0
  Failed collapses: 0
  Pages collapsed: 0

Test: Allocating 2MB aligned memory...
Aligning heap: adding 2076672 bytes padding
Allocated 2097152 bytes at address 0x0000000000200000 (aligned to 2MB)
Touching all 512 pages to make them resident...
All pages touched and should be mapped
Waiting 10 seconds for khugepaged to scan multiple times...
.........khugepaged: scanning process 1 (state=2)
khugepaged: scanning pagetable for process 1 (sz=4000)
khugepaged: finished scanning, 1 attempts made
khugepaged: scanning process 3 (state=2)
khugepaged: scanning pagetable for process 3 (sz=5000)
khugepaged: finished scanning, 1 attempts made
khugepaged: scanning process 5 (state=2)
khugepaged: scanning pagetable for process 5 (sz=400000)
khugepaged: all 512 pages are compatible, allocating hugepage
khugepaged: collapsing 2MB at va 0x200000
khugepaged: successfully collapsed 2MB hugepage at va 0x200000
khugepaged: finished scanning, 2 attempts made
khugepaged: scanned 3 processes
.

After 2MB allocation and waiting:
  Total scans: 3
  Collapse attempts: 7
  Successful collapses: 1
  Failed collapses: 6
  Pages collapsed: 512

Verifying memory integrity...
Memory integrity verified - all 512 pages accessible

=== ANALYSIS ===
✓ SUCCESS: Hugepage collapse occurred!
  512 pages were collapsed into 1 hugepage(s)

Test completed!
```
