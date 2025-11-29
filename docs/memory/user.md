### User-side memory walkthrough

#### Per-process address space layout
- Defined conceptually in `kernel/memlayout.h`:
  - Low addresses: program text, data, bss loaded by `exec`
  - Next: fixed-size user stack (`USERSTACK` pages; default 1)
  - Above: expandable heap grown via `sbrk`
  - High addresses: `USYSCALL` (read-only user page for fast-paths), `TRAPFRAME` (per-process struct used by trampoline) and `TRAMPOLINE` code page

#### Page table creation and lifetime
- `kernel/proc.c:proc_pagetable()` creates a new empty Sv39 page table for a process and maps:
  - `TRAMPOLINE` with R|X (supervisor-only, not PTE_U)
  - `TRAPFRAME` with R|W, pointing to the process’s `p->trapframe`
  - Under `LAB_PGTBL`, `USYSCALL` with R (user), pointing to `p->usyscall`
- `proc_freepagetable()` removes those mappings and frees all user memory and page-table pages via `uvmfree()`.

#### Program load (exec)
- `kernel/exec.c:kexec()` loads an ELF program:
  - Builds a fresh page table via `proc_pagetable()`.
  - For each `ELF_PROG_LOAD` segment, allocates and maps pages up to `ph.vaddr + ph.memsz` via `uvmalloc()` with permissions derived from ELF flags (`flags2perm()` → `PTE_X`/`PTE_W`, `PTE_R` implied for mapped pages).
  - Copies file bytes into memory via `loadseg()` using `walkaddr()` to get physical addresses and `readi()` to fill them.
  - Sets up user stack: grows by `(USERSTACK+1)` pages, marks the lowest of these as a guard page via `uvmclear()` (clears `PTE_U`), initializes `sp`, and pushes argv strings and the argv pointer vector. Stores argv pointer array address in `a1`.
  - Swaps the process to the new page table and size, sets user `epc`/`sp`, and frees the old image.

#### Heap growth (sbrk)
- User API: `user/ulib.c:sbrk(int n)` calls `sys_sbrk(n, SBRK_EAGER)`; `sbrklazy(int n)` calls `sys_sbrk(n, SBRK_LAZY)`.
  - `SBRK_EAGER` immediately allocates and maps physical pages.
  - `SBRK_LAZY` only increases the process's size, deferring physical page allocation until a page fault occurs.
- Kernel side: `kernel/sysproc.c:sys_sbrk()`:
  - Returns the previous break (`addr = p->sz`).
  - If eager or shrinking (`n < 0`), calls `growproc(n)` which invokes `uvmalloc()`/`uvmdealloc()` to allocate/free physical pages and PTEs, updating `p->sz`.
  - If lazy and growing, only increases `p->sz` without allocating or mapping; actual allocation happens on first access.
  - Under `LAB_PGTBL`, `uvmalloc()` uses 2 MiB superpages when the grown range is aligned and large enough; otherwise maps 4 KiB pages. Partial frees can demote a superpage into 4 KiB leaves before freeing.

#### Lazy allocation and page faults
- On user page fault (`scause` 13=load, 15=store/amo) in `kernel/trap.c:usertrap()`, the kernel attempts lazy allocation via `vmfault(p->pagetable, r_stval(), is_read)` if the faulting VA is below `p->sz`.
- `kernel/vm.c:vmfault()`:
  - Aligns VA to page, checks not already mapped, then `kalloc()`s a zeroed page and maps it with `PTE_U|PTE_R|PTE_W`.
  - Returns the physical address on success; otherwise leaves the fault to be handled as a kill.
- `copyin()`/`copyout()` also trigger `vmfault()` if the VA falls within `p->sz` but is not yet mapped. `copyinstr()` does not invoke `vmfault()` and requires the source mapping to exist.

#### User allocator (libc-like malloc)
- `user/umalloc.c` implements a K&R-style allocator:
  - `malloc()` maintains a circular free list of blocks; when more memory is needed, `morecore()` requests pages from the kernel via `sbrk()`.
  - `free()` coalesces adjacent free blocks.
  - Errors use `SBRK_ERROR` (`(char*)-1`) from `user/user.h`.

#### Invariants and protections
- User mappings must have `PTE_U` set; kernel-only mappings (e.g., `TRAMPOLINE`) do not.
- `walkaddr()` ensures user accesses only translate for user pages (`PTE_U`).
- `copyout()` rejects writes to user read-only pages (e.g., text).
- Accesses above `MAXVA` or into kernel addresses (e.g., `KERNBASE` and above) are not mapped in user space and will trap.
  - During paging lab tests, intentional faults (load/store page faults) are expected when referencing freed memory; the kernel kills the offending process.

#### See also
- `kernel/proc.c`
- `kernel/exec.c`
- `kernel/sysproc.c`
- `kernel/vm.c`
- `user/ulib.c`
- `user/umalloc.c`

#### Memory-mapped files (LAB_MMAP)
- API: `void* mmap(void* addr, size_t len, int prot, int flags, int fd, off_t off)` and `int munmap(void* addr, size_t len)`; only `addr=0`, `off=0`, and `flags` in `{MAP_PRIVATE, MAP_SHARED}` are supported.
- Protection bits: `PROT_READ`, `PROT_WRITE` (execute is defined but not required by the tests). A read/write `MAP_SHARED` mapping requires the file to be opened with write permissions.
- `mmap` returns a kernel-chosen VA for the mapping and does not allocate physical memory up front. First access to each page faults and loads from the file lazily.
- `munmap` unmaps from the start, end, or entire mapping. For `MAP_SHARED`, modified pages are written back to the file upon unmap or process exit.


