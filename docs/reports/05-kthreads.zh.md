# 实验报告：kthread 与 khugepaged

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
