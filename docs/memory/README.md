### Memory subsystem overview

- This directory documents xv6-riscv's memory subsystem from both kernel and user perspectives. See `docs/memory/kernel.md` and `docs/memory/user.md` for detailed walkthroughs.

#### High-level architecture
- Sv39 page tables: three levels, 512 PTEs per level; user and kernel have separate page tables with shared `TRAMPOLINE` mapping for trap entry/exit.
- Physical allocator: `kernel/kalloc.c` provides page-sized allocation/free of physical memory used for user pages, page-table pages, kernel stacks, etc.
- Kernel VM: `kernel/vm.c` builds a direct map of device MMIO, kernel text/data, RAM, per-process kernel stacks, and the trampoline.
- User VM: per-process page table created in `kernel/proc.c:proc_pagetable`, with mappings for `TRAMPOLINE` and a per-process `TRAPFRAME`. Executables are loaded by `kernel/exec.c`, heap growth via `sbrk` in `kernel/sysproc.c`.
- Copy helpers: `kernel/vm.c:copyin/copyout/copyinstr` safely move data across the user/kernel boundary.
- Traps: `kernel/trampoline.S` and `kernel/trap.c` coordinate switching page tables and saving/restoring state across traps and returns to user.
- Buffer Cache: `kernel/bio.c` manages a cache of disk blocks, using pages allocated by `kalloc.c` for buffer memory.

#### Slab allocator
- See `docs/memory/slab.md` for what the slab allocator is, what we implemented, current call sites using it, where we don’t use it and why, and future work.

#### USYSCALL shared page (LAB_PGTBL)
- `memlayout.h` defines `USYSCALL` and `struct usyscall` for a read-only user mapping populated by the kernel per process. Userspace `ugetpid()` reads PID from this page, avoiding a syscall.

#### Key files
- Kernel VM and helpers: `kernel/vm.c`, `kernel/memlayout.h`, `kernel/riscv.h`
- Physical allocator: `kernel/kalloc.c`
- Process/page table lifecycle: `kernel/proc.c`
- Program load and stack setup: `kernel/exec.c`
- Syscalls affecting memory: `kernel/sysproc.c` (`sys_sbrk`), `kernel/syscall.c`
- Trap path glue: `kernel/trampoline.S`, `kernel/trap.c`

See also: `docs/CODE_INDEX.md` sections “Kernel architecture” and “Typical control-flow walkthroughs”.


