### Slab allocator in xv6-riscv

#### What it is and what it does
- A small-object allocator built on top of the page allocator (`kalloc`/`kfree`).
- Maintains power-of-two size caches (16..2048 bytes). Each cache carves a page (`PGSIZE`) into fixed-size objects and uses an embedded singly-linked free list.
- Benefits:
  - Reduces waste vs. full-page allocations for sub-page kernel objects
  - Can reduce allocator contention and initialization overhead for frequent small allocations

#### Current implementation status
- Files: `kernel/kmem.c`, `kernel/kmem.h`
- Initialization: `kmem_init()` called in `kernel/main.c` immediately after `kinit()`
- Interfaces:
  - `void* kmalloc(int size)`
  - `void  kmfree(void* p, int size)`
- Call sites using slab:
  - `kernel/pipe.c`: `struct pipe` via `kmalloc(sizeof *pi)` / `kmfree(..., sizeof *pi)`
  - `kernel/sysfile.c:sys_exec`: argv strings allocated with `kmalloc(len+1)` using a single scratch page for copying from user

#### Where we do not use slab and why
- Page-granular allocations, where slab provides no benefit:
  - Page tables, user pages, kernel stacks (`kernel/vm.c`, `kernel/proc.c`)
  - VirtIO queue pages (`kernel/virtio_disk.c`)
- Large static arrays kept for simplicity and pedagogy (potential but nontrivial refactor):
  - `struct proc proc[NPROC]`, `struct file file[NFILE]`, `struct inode inode[NINODE]`, `struct buf buf[NBUF]`

#### Future work (optional)
- Add header tagging to support `kmfree(void*)` without passing size
- Per-type caches for safety (avoid size mismatches) and stats
- Opportunistic adoption in other small-object sites if needed


