# RISC-V Lab0: Slab 实验报告

> 陈明树, 24302010033

## 背景

- xv6 的内核侧内存分配管理机制：`kalloc()` / `kfree()`（简单的free-list机制），用于分配整Page(4096 Bytes)的内存空间
- `pipe`和`sysexec`等实现中涉及kernel memory的动态分配/释放，且分配粒度小于整页，导致内存浪费

## Slab算法介绍

- 有一系列预定义的分配大小（我们使用了`16/32/64/128/256/512/1024/2048`）
- 为每个大小创建对象池，用free-list管理
- 用户申请内存时，始终对齐到更大一级的对象大小

优势：
- 快（不需要搜索一段满足要求的连续内存区域）
- 减少内存碎片（同尺寸空间释放后可以立即返回free-list被其他地方使用）

## 实现细节

实现文件：`kernel/kmem.c`, `kernel/kmem.h`

哪些地方使用了slab分配：

- `kernel/pipe.c`中，利用`kmalloc/kmfree`接口分配`struct pipe`
- `kernel/sysfile.c:sys_exec`中，利用`kmalloc`分配`argv`

哪些地方没有使用slab：
- Page tables, user pages, kernel stacks, VirtIO queue pages
  - 这些地方本身就要分配整页空间
- `struct proc proc[NPROC]`, `struct file file[NFILE]`, `struct inode inode[NINODE]`, `struct buf buf[NBUF]`
  - 这些结构体可以动态分配，但为了简洁性，xv6直接静态分配了定长空间

## 测试

- 回归测试: 重新运行了xv6的所有usertests，与原先结果一致
- Kernel-space: `kernel/tests/kmemtest.c`
  - Kernel Init后执行
  - 通过编译选项`KMEM_SELFTEST`控制
- User-space: 
  - `user/slabtest.c`: 测试pipe和sysexec等功能
  - `user/slabfuzz.c`: 通过pipe实现的间接fuzztest

## 问题修复记录

### usertests 内存泄漏问题

**现象**:
在运行 `usertests` 时，出现 "FAILED -- lost some free pages" 错误。这表明系统中有内存页在测试结束后没有被正确释放回系统空闲列表。

**原因**:
Slab 最初的实现只支持从 `kalloc` 申请页面来扩充缓存，但未实现当 Slab 变空时归还页面的逻辑。当一个 Slab 页中的所有对象都被 `kmfree` 释放后，该页面仍然保留在 Slab 缓存链表中，没有归还给底层的页分配器 (`kfree`)。随着测试进行，大量页面滞留在 Slab 分配器中，导致系统级空闲页检测失败。

**解决方案**:
在 `kernel/kmem.c` 的 `kmfree` 函数中增加了回收逻辑：
1. 在释放对象时，检查所属 Slab 是否已完全变空（`nfree == max_obj`）。
2. 如果 Slab 完全空闲，将其从链表中移除。
3. 调用 `kfree()` 将物理页归还给系统。

修复后，`usertests` 不再报告丢失空闲页的错误。
