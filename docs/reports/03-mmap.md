### mmap/munmap implementation plan (xv6-riscv)

#### Current repo snapshot
- Branch: mschen/03-mmap
- Untracked: user/mmaptest.c (to be compiled once syscalls are wired)
- Makefile already includes `_mmaptest` under LAB=mmap

#### Scope and assumptions
- Implement file-backed memory mappings only, with lazy population on page fault.
- Inputs constrained as per lab: addr=0 (kernel chooses VA), offset=0, prot is a subset of read/write, flags is MAP_SHARED or MAP_PRIVATE.
- It is acceptable if different processes mapping the same MAP_SHARED file do not share physical pages.
- Write-back on MAP_SHARED may conservatively write all mapped pages without consulting hardware dirty bits.

#### High-level design
- Track per-process VMAs (virtual memory areas) in a fixed-size array attached to `struct proc` (size 16 is sufficient). Each VMA records: start VA, length in bytes, page-aligned bounds, prot, flags, file pointer, file offset (0 for this lab), and bookkeeping for mapped pages.
- Choose VMA address ranges from the high end of user address space, below the permanent high mappings (`USYSCALL`, `TRAPFRAME`, `TRAMPOLINE`), and grow downward. Search for a hole that does not overlap existing VMAs or the program image/heap/stack.
- Do not allocate physical memory during `mmap`. Only install the VMA metadata.
- On user page fault, if the faulting VA lies in a VMA, allocate a page, read the corresponding file page into it (or zero-fill beyond end-of-file), and map it with permissions derived from `prot`. This mirrors the existing lazy sbrk path but sources bytes from the file.
- `munmap` removes mappings in the specified subrange. For MAP_SHARED, write pages in the unmapped range back to the file before unmapping. When a VMA is fully unmapped, drop the file reference and free the VMA slot.
- On `exit`, unmap all VMAs as if `munmap` were called for each, including write-back for MAP_SHARED.
- On `fork`, copy the parent's VMA table into the child and increment file references; do not share physical pages (each process faults in its own pages).

#### Detailed steps
1) Wire up syscalls and headers
- Add syscall numbers for mmap and munmap.
- Declare kernel prototypes and user-space stubs; expose user prototypes in `user.h`.
- Ensure user constants are available: PROT_READ/PROT_WRITE and MAP_SHARED/MAP_PRIVATE.
- Add `_mmaptest` to the filesystem image by enabling LAB=mmap (Makefile already has the guard); initially return failure from syscalls to bootstrap the build.

2) Extend process state with VMA table
- Add a fixed-size array (e.g., 16 entries) of VMA structs to `struct proc`, plus a counter or simple allocator for free slots.
- VMA fields: start (page-aligned), end, length in bytes (original len), prot, flags, file pointer, file offset (0), and a small bitmap or presence check helper for whether a given page within the VMA is currently mapped (optional; present PTE check is usually sufficient).
- Initialize VMA table on process creation and clear on free.

3) Implement `sys_mmap`
- Validate arguments: len > 0; prot in allowed set; flags is one of MAP_SHARED/MAP_PRIVATE; fd refers to a regular file; for MAP_SHARED with PROT_WRITE, require the FD to be opened O_RDWR.
- Choose a VA range: compute the number of pages (page-align up len). Scan downwards from a defined `MMAPHI` base below `USYSCALL` to find the first non-overlapping hole among existing VMAs and [0, p->sz) and the user stack area. Prefer page alignment.
- Allocate a VMA slot, fill metadata, increase file reference via filedup, and return the chosen start VA.

4) Page-fault population for mapped files
- In the user fault path, after handling device interrupts and existing lazy-alloc logic, check if `stval` falls inside any VMA.
- If so: align the faulting VA to a page; compute file offset within the mapping; allocate a physical page; read up to PGSIZE bytes from the file at that offset. If the read returns fewer bytes because it crosses EOF, zero-fill the remainder. For offsets beyond EOF, zero-fill the whole page.
- Map the page into the user page table with flags: user, valid, readable; add writable if prot requests write; do not add exec for this lab unless explicitly required.
- Return cleanly to user; subsequent accesses should succeed.

5) Implement `sys_munmap`
- Validate that the [addr, addr+len) range aligns with some VMA and that the unmapping covers either the start, or the end, or the whole VMA (no middle holes needed for this lab). Page-align the range internally.
- For each page in the to-be-unmapped range: if the page is currently mapped and the VMA is MAP_SHARED, write the page back to the file at the correct file offset. Then unmap the page from the user page table; free the physical page when unmapping.
- If a VMA becomes empty after partial unmap, release its file via fileclose and free the VMA slot. If partially unmapped at start or end, adjust the VMA bounds and file offset accordingly.

6) Process lifecycle hooks
- `exit`: iterate all VMAs and invoke the same unmap-and-writeback logic as in `munmap` for the full remaining range.
- `fork`: copy the VMA array to the child; for each copied VMA, increment the file reference. Physical pages are not copied; both processes will fault and populate independently.

7) Permissions and protections
- Enforce PROT bits via PTE flags: do not set PTE_W if PROT_WRITE is not present. Attempted writes to read-only mappings should trap and result in process kill (as with other invalid accesses).
- MAP_PRIVATE vs MAP_SHARED: only MAP_SHARED triggers write-back on unmap/exit. For MAP_PRIVATE, allow writes to the mapped memory if PROT_WRITE is set, but never write those changes back to the file.

8) Edge cases and validation
- Handle files shorter than the mapping: bytes beyond EOF read back as zero; write-back only within the original file length for MAP_SHARED. Growing the file via MAP_SHARED write-back is acceptable for the lab if the mapped range exceeds EOF (mmaptest writes within pre-existing file size).
- Multiple concurrent mappings to the same file descriptor: independent VMAs with their own lazy population; correctness does not rely on shared physical pages.
- Interactions with `sbrk`: ensure the chosen VMA ranges do not overlap `p->sz` growth; picking addresses from the high end avoids collisions.

9) Testing plan
- Build with LAB=mmap so `_mmaptest` is included in the image.
- Phase 1: syscalls stubbed to return errors; verify `_mmaptest` fails at first mmap as expected.
- Phase 2: implement `mmap` VMA creation and VA selection (no page population); verify first access faults and is handled by killing the process.
- Phase 3: add lazy page-fault population; verify tests through first `munmap` succeed.
- Phase 4: implement `munmap` with write-back for MAP_SHARED; verify dirty write tests pass.
- Phase 5: implement `exit` cleanup; verify tests up to “mmap two files” pass.
- Phase 6: implement `fork` VMA duplication; run full `_mmaptest` and `usertests -q`.

#### File-by-file checklist (no code, just where changes go)
- kernel/syscall.h: add syscall numbers for mmap/munmap.
- kernel/syscall.c: dispatch table entries for mmap/munmap.
- kernel/defs.h: prototypes for kernel-side helpers (e.g., vm fault helper, vma management, syscalls).
- kernel/sysproc.c (or new kernel/sysmmap.c): implement `sys_mmap` and `sys_munmap`.
- kernel/proc.h: add VMA struct definition and VMA table to `struct proc`.
- kernel/proc.c: initialize/cleanup VMA table; hook into `exit`; duplicate in `fork`.
- kernel/trap.c (and/or kernel/vm.c): extend user fault handling to service VMA-backed faults by allocating, reading from file (via inode), and mapping pages.
- kernel/file.c and kernel/fs.c: no structural changes; reuse `readi`/`writei` with proper inode locking and log `begin_op`/`end_op` around write-back.
- user/user.h and user/usys.pl: add user-level `mmap`/`munmap` stubs and prototypes.
- Makefile: already includes `_mmaptest` under LAB=mmap; ensure LAB=mmap is set during runs.

#### Risks and mitigations
- VA collision with heap/stack or other VMAs: mitigate by scanning for holes from high addresses downward and enforcing page alignment.
- Partial `munmap` correctness: limit to unmaps at the start, end, or full VMA; adjust metadata carefully and ensure correct file offsets when unmapping from the start.
- I/O correctness: wrap write-back in file-system log transactions; hold inode locks around `readi`/`writei`.
- Permission enforcement: rely on PTE flags to generate faults; do not silently upgrade permissions on fault.

#### Done criteria
- `_mmaptest` prints “mmaptest: all tests succeeded”.
- `./test-xv6.py -q usertests` continues to pass.

#### Implementation summary and results
- Implemented syscall wiring and user stubs for `mmap`/`munmap`.
- Added per-process fixed-size VMA table (`vmas[16]`) with start/end, prot, flags, backing file, and offset.
- `mmap` selects a gap below `TRAPFRAME` by scanning downward to avoid overlaps with existing VMAs; installs a VMA and `filedup()`s the backing file.
- Lazy population: on user page fault, handler detects VMA hits and allocates a page, reads file bytes via `readi()` (zero-fills past EOF), and maps with PTE flags derived from `prot`.
- `munmap` supports unmapping at the start, end, or entire VMA; performs write-back for `MAP_SHARED` pages using `writei()` and then unmaps/frees. Partial unmaps adjust VMA bounds and offset.
- `exit`: unmaps and writes back all remaining VMAs as if `munmap` were called.
- `fork`: duplicates the VMA table and bumps file references; child faults in its own pages (no physical page sharing).
- Permissions enforced via PTE flags (write to read-only mappings traps and kills process).
- Result: `mmaptest` passes all tests; lazy access and dirty write-back validated. No shared physical pages across processes (acceptable per lab scope).

#### Notes and limitations
- Only file-backed mappings with `addr=0`, `offset=0`, `prot` in `PROT_READ|PROT_WRITE`, and `flags` in `{MAP_SHARED, MAP_PRIVATE}` are supported.
- Dirty-bit optimization is not used; `MAP_SHARED` write-back may conservatively write on unmap/exit if the page is mapped.
- VMAs are managed in a fixed array of size 16 per process.


