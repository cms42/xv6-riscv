### Plan: USYSCALL getpid fast-path and superpages (design only, no code)

#### Goals
- Speed up getpid() via a shared read-only user page at `USYSCALL` that exposes `struct usyscall { int pid; }`.
- Add superpage (2 MiB) support for sbrk()-driven heap growth when ranges are 2 MiB-aligned and sized.

#### Background
- `LAB_PGTBL` provides `USYSCALL` and `struct usyscall` in `kernel/memlayout.h`; userspace `ugetpid()` reads from this mapping.
- Paging: Sv39 supports megapage mappings by setting a leaf at level-1 PTE with `PTE_V|PTE_R` (and optionally `PTE_W`) and a 2 MiB-aligned physical address.

#### Part 1: USYSCALL (ugetpid)
Design and lifecycle hooks:
- Allocation: on process creation (in `allocproc()`), allocate one kernel page to hold `struct usyscall`, initialize `pid` to `p->pid`.
- Mapping: in `proc_pagetable()`, map `USYSCALL` to the physical page as user-accessible read-only: `PTE_U|PTE_R`.
- Fork: in `kfork()`, child inherits the same virtual mapping but needs its own backing page with its own PID; either:
  - Copy-on-fork: allocate a new page and copy contents, set `pid` to child pid.
  - Or write child PID after `allocproc()` before making it RUNNABLE.
- Exec: keep the mapping across `kexec()` since `proc_pagetable()` is rebuilt; ensure we remap `USYSCALL` to the existing per-proc page and preserve content.
- Exit: free the per-proc `USYSCALL` page in `freeproc()` after unmapping.
- PID updates: write `p->usys->pid = p->pid` once at creation and when PID changes (it doesn't change after allocation), but ensure it’s correct for the child path.
Permissions:
- User read-only: `PTE_U|PTE_R`. Do not set `PTE_W` (kernel may still write via direct-PA).
Testing:
- `user/pgtbltest.c:ugetpid_test()` must pass. Also sanity-check multiple forks and waits.
Potential extensions:
- Expose additional read-mostly data: `ticks` (uptime), page size, CPU count; this could speed up `uptime()`, etc.

Which other syscalls can be sped up?
- `uptime()`: export `ticks` via USYSCALL; userspace reads it directly.
- `getppid()` (if present) or current UID/GID (not in base xv6) as read-only fields.
- Read-only limits (e.g., `NPROC`, page size) or HZ constants.

#### Part 2: Superpages for sbrk
High-level approach:
- Physical allocator: reserve a small pool of 2 MiB-aligned regions at boot and manage them via `superalloc()`/`superfree()` (a freelist protected by a spinlock). Do not mix with 4 KiB freelist.
- Virtual mappings: extend `uvmalloc()`/`uvmdealloc()` (or called from `growproc()`) to detect 2 MiB-aligned, 2 MiB-sized-or-larger spans. For each fully covered 2 MiB-aligned window, map a single level-1 leaf PTE using `superalloc()`.
- Partial coverage: for head/tail fragments not forming a full 2 MiB window, fall back to standard 4 KiB pages.

Kernel changes:
1) `kalloc.c`:
   - During `kinit()`, carve out a handful (e.g., 8) of 2 MiB-aligned chunks from `[end, PHYSTOP)`. Maintain `struct super_run { struct super_run* next; }` freelist and `super_kmem` lock.
   - Implement `void* superalloc()` returning 2 MiB-aligned PA, and `void superfree(void*)` returning it.
2) `riscv.h`/helpers:
   - Use existing `SUPERPGSIZE`, `SUPERPGROUNDUP/ DOWN` macros. Add helper to map an aligned 2 MiB VA→PA with a level-1 leaf PTE.
3) `vm.c` mapping routines:
   - Add `mappages_super(pagetable, va_aligned_2m, SUPERPGSIZE, pa_aligned_2m, perm)` that sets a level-1 leaf PTE with R/W/U.
   - Extend `uvmalloc()` path: when growing, scan from `PGROUNDUP(oldsz)` to `newsz`:
     - Map leading tail up to next 2 MiB boundary with 4 KiB pages.
     - While at least `SUPERPGSIZE` remains, allocate one superpage PA and install a level-1 leaf.
     - Map trailing remainder (<2 MiB) with 4 KiB pages.
4) `uvmdealloc()` / `uvmunmap()`:
   - On unmap, detect if the target VA is covered by a level-1 leaf (superpage). If freeing entire superpage: clear PTE and `superfree()` the 2 MiB PA.
   - If freeing a subset (e.g., last 4 KiB from superpg_free test): “demote” the superpage:
     - Allocate a temporary page table page for the level-0 entries.
     - Populate 512 4 KiB leaf PTEs covering the former superpage using the superpage PA + offsets.
     - Then continue freeing the specific 4 KiB range(s) via the existing logic.
5) `uvmcopy()`:
   - When encountering a level-1 leaf PTE in parent, allocate a new superpage for child and copy 2 MiB of memory at once; or, simpler but more memory: split into 4 KiB pages and copy per-page. For the lab, either approach is acceptable; direct superpage→superpage is more efficient and required by tests expecting identical PTEs across 2 MiB window.

Edge cases and correctness:
- Alignment: only create superpages when both VA and PA are 2 MiB-aligned and a full 2 MiB span is requested.
- Permissions: user pages should be `PTE_U|PTE_R|PTE_W` for heap.
- Demotion path must preserve content for remaining 4 KiB pages (superpg_free validates persistence of data across the boundary after partial free).
- TLB: existing `sfence_vma()` on context switches suffices; no special flush beyond normal mapping changes.

Testing strategy:
- `pgtbltest`:
  - `ugetpid_test`: verify `ugetpid()` equals `getpid()` across forks.
  - `superpg_fork`: allocate `8 * SUPERPGSIZE`, verify identical PTE across 2 MiB range, write/read patterns, fork and validate in child.
  - `superpg_free`: trim to 2 MiB boundary, verify superpage PTE, write two adjacent pages, free one 4 KiB page, ensure the other page’s content remains, verify child cannot read freed memory, and final unmap leaves no valid PTE.
- Add ad-hoc sanity checks via `vmprint()` if desired.

Out-of-scope (for this lab):
- Promotion of existing small pages into a superpage.
- NUMA-aware placement, fragmentation-aware reclamation.

Documentation updates to make:
- `docs/memory/kernel.md`: mention USYSCALL mapping lifecycle; note that `copyinstr()` doesn’t lazy allocate.
- `docs/memory/user.md`: clarify lazy allocation behavior for `copyin/out` vs `copyinstr()`.
- `docs/CODE_INDEX.md`: reference `USYSCALL`, `pgtbltest.c`.

