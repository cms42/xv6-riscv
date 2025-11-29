### Kernel-side memory walkthrough

#### Physical memory and allocator
- `kernel/memlayout.h` defines physical layout and constants:
  - `KERNBASE` is the start of RAM used by the kernel; `PHYSTOP` is the upper bound xv6 uses.
  - Device MMIO addresses for `UART0`, `VIRTIO0`, and `PLIC`.
- `kernel/kalloc.c` implements a simple free-list allocator of page-sized (4096 B) chunks:
  - `kinit()` initializes the allocator and frees pages between `end` and `PHYSTOP`.
  - `kalloc()` returns a page filled with junk pattern 5 for use by page tables, user pages, kernel stacks, etc.
    - `5` here is to detect use of uninitialized memory.
  - `kfree()` frees a page and places it back on the free list.

#### Kernel virtual memory
- `kernel/vm.c` constructs and installs the kernel page table:
  - `kvmmake()` allocates a top-level page table and maps:
    - Device MMIO pages: `UART0`, `VIRTIO0`, `PLIC`
    - Kernel text (R|X) and data/BSS (R|W) from `KERNBASE` to `PHYSTOP`
    - `TRAMPOLINE` (R|X), containing `trampoline.S`
    - Per-process kernel stacks via `proc_mapstacks()` at high virtual addresses beneath `TRAMPOLINE`
  - `kvminit()` stores the built table in `kernel_pagetable`.
  - `kvminithart()` sets `satp` to the kernel page table and flushes the TLB (`sfence_vma`).
  - `kvmmap()` and `mappages()` are helpers to create PTEs; `walk()` traverses/allocates page-table pages under Sv39.

#### Process kernel stacks
- `kernel/proc.c:proc_mapstacks()` allocates one kernel stack page per process and maps it at `KSTACK(i)` with R|W, leaving a guard page below each stack (unmapped) to catch overflows.

#### Trap entry/exit glue
- `kernel/trampoline.S` is mapped at `TRAMPOLINE` in both kernel and user spaces; it:
  - Saves user registers to the per-process `TRAPFRAME` (mapped at `TRAPFRAME`)
  - Switches page tables from user `satp` to kernel `satp`
  - Calls `trap.c:usertrap()`
  - On return (`userret`), switches back to the user page table and restores user registers before `sret`.
- `kernel/trap.c`:
  - `trapinithart()` sets `stvec` to `kernelvec` for traps in supervisor code.
  - `usertrap()` handles syscalls, device interrupts, and user faults (including lazy-alloc page faults via `vmfault()`), then calls `prepare_return()` to set up return to user.
  - `prepare_return()` programs `stvec` to `uservec`, fills fields in `p->trapframe` used by `trampoline.S`, and prepares `sstatus`/`sepc` for `sret`.

#### USYSCALL shared user page (LAB_PGTBL)
- `kernel/memlayout.h` defines `USYSCALL` and `struct usyscall`.
- Lifecycle:
  - Allocated per-process in `allocproc()`; `p->usyscall->pid` initialized.
  - Mapped at `USYSCALL` in `proc_pagetable()` with `PTE_U|PTE_R` (user read-only).
  - Preserved across `exec` by remapping in the new page table; unmapped in `proc_freepagetable()`; freed in `freeproc()`.
- Userspace reads PID via `ugetpid()` without a syscall.

#### Copying between kernel and user
- `kernel/vm.c` provides:
  - `walkaddr()` to translate a user VA to a PA if mapped and user-accessible.
  - `copyin()`, `copyout()`, `copyinstr()` to safely move bytes across the boundary, page by page.
    - `copyin()`/`copyout()` may trigger lazy allocation via `vmfault()` when accessing pages grown with `sbrk(SBRK_LAZY)`; `copyinstr()` does not invoke `vmfault()` in the current code and will fail if the source VA isn't mapped.

#### Page-table utilities
- `walk()` returns a pointer to the PTE for a VA, optionally allocating intermediate page-table pages.
- `mappages()` creates leaf PTEs mapping VA ranges to physical pages with specified permissions.
- `uvmunmap()` removes mappings and optionally frees physical pages.
- Under superpages, `uvmunmap()` can detect a level-1 leaf (2 MiB) and either free the whole superpage or first “demote” it into 512 4 KiB leaves (preserving flags) before freeing a subset.
- `freewalk()` recursively frees page-table pages; `uvmfree()` first unmaps leaf pages, then frees the page-table hierarchy.

#### Small-object allocator (slab-like)
- `kernel/kmem.c` implements a simple slab on top of `kalloc()` for sub-page objects (16..2048 bytes), using per-size caches carved from pages.
- Initialized in `kernel/main.c` right after `kinit()` via `kmem_init()`.
- API: `kmalloc(size)` and `kmfree(ptr, size)` for small objects; page-sized allocations still use `kalloc()`/`kfree()`.
- Integrated at `kernel/pipe.c`: `struct pipe` instances come from `kmalloc(sizeof *pi)`, returned with `kmfree(..., sizeof *pi)` on last close. In `sys_exec`, argv strings are staged via a scratch page (`kalloc()`) then copied into `kmalloc()`-backed buffers before calling `kexec`.
  - Page-sized users (page tables, kernel stacks, VirtIO queues) remain on `kalloc()`.

#### Superpages (2 MiB) for heap (LAB_PGTBL)
- `kernel/kalloc.c` maintains a small pool of 2 MiB-aligned chunks via `superalloc()`/`superfree()`.
- `kernel/vm.c` adds:
  - `walk_level()` to target a page-table level.
  - `mappages_super()` to install a level-1 leaf mapping a 2 MiB window.
  - `uvmalloc()` uses superpages for fully covered aligned ranges; 4 KiB pages elsewhere.
  - `uvmcopy()` copies superpages whole when present in the parent.

#### See also
- `kernel/kalloc.c`
- `kernel/vm.c`
- `kernel/memlayout.h`
- `kernel/proc.c`
- `kernel/riscv.h`

#### Memory-mapped files (LAB_MMAP)
- Per-process VMA table tracks file-backed mappings: start/end VA, protection, flags, file, offset.
- Fault path (`trap.c`) delegates to a VMA-aware handler which allocates a page, reads file bytes via `readi()`, and maps with appropriate PTEs; this is fully lazy.
- `sys_mmap` records a VMA and returns the chosen VA (no physical allocation up front). Address selection scans downward below `TRAPFRAME` to find a non-overlapping gap.
- `sys_munmap` supports unmapping from VMA start/end or whole region; for `MAP_SHARED`, writes back mapped pages via `writei()` before unmapping.
- On `fork`, the VMA table is duplicated and file refs are bumped; the child faults in independently. On `exit`, all VMAs are unmapped and (for `MAP_SHARED`) written back.


