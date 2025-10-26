### What this repo is
- xv6 is a small teaching OS (Unix V6-inspired) for RISC‑V SMP. It runs on QEMU, uses a simple log-structured recovery for the FS, and a minimal userland to exercise kernel functionality.

### Build and run
- Build and boot in QEMU: `make qemu`
- Build only: `make kernel/kernel`; build FS image: `make fs.img`
- Automated tests: `./test-xv6.py usertests`, `./test-xv6.py -q usertests`, `./test-xv6.py crash`, `./test-xv6.py log`
- QEMU defaults: `-machine virt`, `-smp 3`, `-m 128M`, uses a VirtIO block device for `fs.img`

### Top-level structure
- `kernel/`: all kernel code, linker script, headers
- `user/`: user-space libc-ish support, syscall stubs, and programs
- `mkfs/`: file system image builder
- `Makefile`: full build for kernel, user programs, and FS image
- `test-xv6.py`: run usertests or crash/recovery tests non-interactively

### Kernel architecture (how pieces fit)
- Boot and trap path:
  - `entry.S` enters at reset in M-mode, jumps to `start.c`
  - `start.c` switches each hart to S-mode, basic per-CPU init, jumps to `main.c`
  - `main.c` initializes subsystems and starts the first user process (`init`)
  - `kernelvec.S`, `trap.c`, `trampoline.S` implement trap/interrupt entry/exit and user↔kernel transitions
- Memory management:
  - `vm.c` page-table management, kernel/user mappings, copyin/out
  - `kalloc.c` physical page allocator (free list)
  - `memlayout.h` memory map constants; `vm.h` VM interfaces; `riscv.h` CSR/instruction helpers
  - Under `LAB_PGTBL`, `memlayout.h` defines `USYSCALL` and `struct usyscall` for the shared user read-only page used by `ugetpid()`
- Processes and scheduling:
  - `proc.c` process table, scheduler, fork/exit/wait, context setup
  - `swtch.S` low-level context switch
  - `exec.c` loads ELF user programs
- System calls:
  - `syscall.c` syscall dispatch and tracing hooks
  - `sysproc.c` process-related syscalls (fork, exit, wait, sbrk, sleep, uptime)
  - `sysfile.c` file-related syscalls (open, read, write, link, unlink, fstat, mkdir, mknod, chdir, pipe)
  - `syscall.h` syscall numbers; `elf.h` ELF constants; `fcntl.h` open flags
- File system stack (top→bottom):
  - `file.c` per-process file descriptors; `file.h` file abstraction
  - `pipe.c` in-kernel pipe implementation
  - `fs.c` inode, directory, pathname lookup, block/inode allocation; `fs.h` on-disk and in-memory FS structures
  - `log.c` write-ahead logging for crash recovery (wraps `fs.c` mutations)
  - `bio.c` buffer cache; `buf.h` cached block buffers
  - `virtio_disk.c` block device driver (backed by QEMU); `virtio.h` VirtIO defs
- Devices, console, interrupts:
  - `uart.c` 16550 UART driver; `console.c` ties UART to the kernel console, implements console I/O
  - `plic.c` RISC‑V Platform-Level Interrupt Controller config/ack
  - `trap.c` handles external/soft/timer interrupts and exceptions
- Synchronization and utilities:
  - `spinlock.c/.h` busy-wait locks; `sleeplock.c/.h` blocking locks (sleep + wakeup, used by FS)
  - `printf.c`, `string.c` kernel printf and string routines
  - `defs.h` cross-file function prototypes; `param.h` kernel sizing constants; `types.h` integer types
- Link/boot glue:
  - `kernel.ld` linker script for kernel image layout

### Kernel files: quick purpose map
- Boot/traps: `entry.S` (reset entry), `start.c` (S-mode bring-up), `main.c` (subsystem init), `kernelvec.S` (trap vector), `trap.c` (trap/interrupt handling), `trampoline.S` (user↔kernel trampoline)
- VM/mem: `vm.c` (page tables, copyin/out, mapping), `vm.h` (VM APIs), `kalloc.c` (page allocator), `memlayout.h` (addresses), `riscv.h` (CSR/instructions)
- Proc: `proc.c` (ptable, fork/exec/sched/sleep-wakeup), `proc.h` (struct proc, states), `swtch.S` (context switch)
- Syscalls: `syscall.c` (dispatch), `sysproc.c` (proc syscalls), `sysfile.c` (file syscalls), `syscall.h` (numbers), `elf.h` (ELF ABI), `fcntl.h` (flags)
- FS: `file.c`/`file.h` (open file table), `pipe.c` (pipes), `fs.c`/`fs.h` (inodes, dirs, allocation), `log.c` (WAL), `bio.c`/`buf.h` (buffer cache), `stat.h` (stat struct)
- Devices: `uart.c` (UART), `console.c` (TTY), `plic.c` (interrupt controller), `virtio_disk.c`/`virtio.h` (block device)
- Sync/util: `spinlock.c/.h`, `sleeplock.c/.h`, `printf.c`, `string.c`, `defs.h`, `param.h`, `types.h`
- Link: `kernel.ld`

### User space (what’s here and why)
- Runtime support:
  - `user.h` user-space API (syscall wrappers, libc-like prototypes)
  - `ulib.c` basic libc functions (e.g., `str*`, `mem*`, `stat`, `open`, `read` wrappers)
  - `printf.c` simple user printf; `umalloc.c` bump-pointer malloc
  - `user.ld` user program linker script
  - `usys.pl` generates `usys.S` syscall stubs (built by Makefile)
- Init and shell:
  - `init.c` first user process; creates console, starts `sh`
  - `sh.c` minimal shell invoking built-in commands and forking other programs
- Core utilities and tests:
  - Standard utils: `cat.c`, `echo.c`, `grep.c`, `kill.c`, `ln.c`, `ls.c`, `mkdir.c`, `rm.c`, `wc.c`
  - Process tests: `forktest.c` (max process table), `zombie.c` (zombie handling)
  - FS stress/tests: `stressfs.c` (concurrency), `grind.c` (random syscalls)
  - Crash-recovery harness: `logstress.c` (log durability), `forphan.c`/`dorphan.c` (orphaned files and log recovery)
  - Full suite: `usertests.c` (broad coverage; supports a “quick” subset)
  - Paging lab tests: `pgtbltest.c` (checks USYSCALL `ugetpid`, superpages fork/free behavior)

### mkfs
- `mkfs.c`: constructs `fs.img` with directory tree and initial files (README and selected user binaries). Keep it in sync with on-disk formats defined in `kernel/fs.h`.

### Typical control-flow walkthroughs
- Boot to first process:
  - `entry.S` → `start.c` (per-CPU init, drop to S-mode) → `main.c` (drivers, VM, trap setup, `procinit`) → `userinit` creates first process running `initcode` → `exec` of `/init` (from FS) → `init` launches `sh`.
- Syscall path (e.g., write):
  - user `write` → `ecall` → `trap.c` routes to `syscall.c` → `sysfile.c:sys_write` → `file.c:filewrite` → either pipe or inode write → `fs.c` data/meta updates wrapped by `log.c` → `bio.c` to cache blocks → `virtio_disk.c` device I/O.
- Trap/interrupt:
  - External interrupt arrives → `kernelvec.S` → `trap.c:devintr` → device handler (e.g., `uart.c`/`plic.c`, `virtio_disk.c`) → possibly `wakeup` sleeping procs → return via `sret` using `trampoline.S`.
- Scheduling:
  - `proc.c:scheduler` runs on each CPU; picks RUNNABLE proc, switches via `swtch.S`. Sleep/wakeup pairs coordinate blocking syscalls and `sleeplock` operations.

### Where to change what (common tasks)
- Change max processes, files, inodes, pipe sizes: `param.h`
- Add a new syscall: add number in `syscall.h`, prototype in `defs.h`, implement in `sys*.c`, expose wrapper in `user.h` and `usys.pl` (regen stubs), add user test
- Add device or timer handling: `trap.c` + device driver; hook into `plic.c`
- Change memory map/page sizes: `memlayout.h`, `vm.c`
- Modify file formats or limits: `fs.h`, `fs.c`, `file.h`, `param.h`

### Index by file with one-liners
- Boot/traps: `entry.S` (reset entry), `start.c` (S-mode bring-up), `main.c` (subsystem init), `kernelvec.S` (trap vector), `trap.c` (trap/interrupt handling), `trampoline.S` (user↔kernel trampoline)
- VM: `vm.c` (page tables, copyin/out, mapping), `vm.h` (VM APIs), `kalloc.c` (page allocator), `memlayout.h` (addresses), `riscv.h` (CSR/instructions)
- Proc: `proc.c` (ptable, fork/exec/sched/sleep-wakeup), `proc.h` (struct proc, states), `swtch.S` (context switch)
- Syscalls: `syscall.c` (dispatch), `sysproc.c` (proc syscalls), `sysfile.c` (file syscalls), `syscall.h` (numbers), `elf.h` (ELF ABI), `fcntl.h` (flags)
- FS: `file.c`/`file.h` (open file table), `pipe.c` (pipes), `fs.c`/`fs.h` (inodes, dirs, allocation), `log.c` (WAL), `bio.c`/`buf.h` (buffer cache), `stat.h` (stat struct)
- Devices: `uart.c` (UART), `console.c` (TTY), `plic.c` (interrupt controller), `virtio_disk.c`/`virtio.h` (block device)
- Sync/util: `spinlock.c/.h`, `sleeplock.c/.h`, `printf.c`, `string.c`, `defs.h`, `param.h`, `types.h`
- Link: `kernel.ld`
