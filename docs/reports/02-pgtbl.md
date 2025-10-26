### Experiment Report: USYSCALL ugetpid and Superpages

#### Overview
- Implemented a read-only per-process user page at `USYSCALL` providing `struct usyscall { int pid; }` to enable a syscall-free `ugetpid()` fast path.
- Added 2 MiB superpage support for heap growth via `sbrk()` when ranges are 2 MiB aligned and sized, including demotion on partial frees and superpage-aware `fork()` copying.

#### Implementation summary
- USYSCALL:
  - Allocated per-process page in `allocproc()`, stored at `p->usyscall`, initialized `pid`.
  - Mapped in `proc_pagetable()` at `USYSCALL` with `PTE_U|PTE_R`; unmapped in `proc_freepagetable()`; freed in `freeproc()`.
  - Userspace `ugetpid()` reads `((struct usyscall*)USYSCALL)->pid`.

- Superpages:
  - Boot-time carved a small pool of 2 MiB-aligned regions from `[end, PHYSTOP)` into a separate freelist (`superalloc()/superfree()`).
  - Added `walk_level()` and `mappages_super()` to create level-1 leaf PTEs for 2 MiB mappings.
  - Extended `uvmalloc()` to map leading/trailing fragments with 4 KiB pages and full 2 MiB windows with superpages.
  - Extended `uvmunmap()` to free whole superpages or “demote” a superpage into 512 4 KiB PTEs (preserving original PTE flags) before freeing partial regions.
  - Extended `uvmcopy()` to copy 2 MiB regions as superpages when the parent has a level-1 leaf, falling back to 4 KiB copies otherwise.

#### Notes on faults seen during tests
- You may see lines like:
  - `usertrap(): unexpected scause 0xf ...` (store page fault)
  - `usertrap(): unexpected scause 0xd ...` (load page fault)
- These are expected during `pgtbltest`: the tests intentionally touch freed memory to validate the kernel kills the offending process.

#### Results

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

- Ran `pgtbltest` inside xv6:
  - `ugetpid_test`: OK — `ugetpid()` matched `getpid()` across forks.
  - `superpg_fork`: OK — superpage mapping propagated to child; touching freed memory triggered the expected page fault/kill.
  - `superpg_free`: OK — demotion preserved content of adjacent 4 KiB page; freed regions became unmapped.
- Final output concluded with: `pgtbltest: all tests succeeded`.

#### Key code touchpoints
- USYSCALL: `kernel/proc.c` (alloc/free/map), `kernel/proc.h`, `user/ulib.c` (`ugetpid()`), `kernel/memlayout.h` (`USYSCALL`).
- Superpages: `kernel/kalloc.c` (superpage pool), `kernel/vm.c` (walk_level, mappages_super, uvmalloc, uvmunmap demotion, uvmcopy), `kernel/riscv.h` (SUPERPG macros, PTE_LEAF).

#### Limitations and future work
- No promotion of existing 4 KiB pages into a superpage.
- Superpage pool is a simple fixed-size freelist; no fragmentation-aware reclamation.
- Potential extensions: expose more read-mostly fields via USYSCALL (e.g., `ticks`).

#### How to run
- Build and boot: `make qemu`, then run `pgtbltest` at the shell.
- Or non-interactively: `./test-xv6.py pgtbltest`.

