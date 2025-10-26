// Physical memory allocator, for user processes,
// kernel stacks, page-table pages,
// and pipe buffers. Allocates whole 4096-byte pages.

#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "riscv.h"
#include "defs.h"

void freerange(void *pa_start, void *pa_end);

extern char end[]; // first address after kernel.
                   // defined by kernel.ld.

struct run {
  struct run *next;
};

struct {
  struct spinlock lock;
  struct run *freelist;
} kmem;

#ifdef LAB_PGTBL
// Superpage (2 MiB) allocator. Maintains a small pool carved from top of RAM.
struct super_run {
  struct super_run *next;
};

struct {
  struct spinlock lock;
  struct super_run *freelist;
} super_kmem;

#define N_SUPERPG_POOL 32
#endif

void
kinit()
{
  initlock(&kmem.lock, "kmem");
#ifdef LAB_PGTBL
  initlock(&super_kmem.lock, "super_kmem");
  // Reserve a pool of 2 MiB-aligned superpages from the top of RAM.
  uint64 reserve_end = PHYSTOP;
  uint64 reserve_start = reserve_end;
  uint64 want = (uint64)N_SUPERPG_POOL * SUPERPGSIZE;
  if (reserve_end > (uint64)end + want) {
    reserve_start = SUPERPGROUNDDOWN(reserve_end - want);
  }
  // Initialize superpage free list.
  super_kmem.freelist = 0;
  for (uint64 p = reserve_start; p + SUPERPGSIZE <= reserve_end; p += SUPERPGSIZE) {
    struct super_run *r = (struct super_run *)p;
    r->next = super_kmem.freelist;
    super_kmem.freelist = r;
  }
  // Free remaining range to regular 4 KiB allocator.
  freerange(end, (void*)reserve_start);
#else
  freerange(end, (void*)PHYSTOP);
#endif
}

void
freerange(void *pa_start, void *pa_end)
{
  char *p;
  p = (char*)PGROUNDUP((uint64)pa_start);
  for(; p + PGSIZE <= (char*)pa_end; p += PGSIZE)
    kfree(p);
}

// Free the page of physical memory pointed at by pa,
// which normally should have been returned by a
// call to kalloc().  (The exception is when
// initializing the allocator; see kinit above.)
void
kfree(void *pa)
{
  struct run *r;

  if(((uint64)pa % PGSIZE) != 0 || (char*)pa < end || (uint64)pa >= PHYSTOP)
    panic("kfree");

  // Fill with junk to catch dangling refs.
  memset(pa, 1, PGSIZE);

  r = (struct run*)pa;

  acquire(&kmem.lock);
  r->next = kmem.freelist;
  kmem.freelist = r;
  release(&kmem.lock);
}

// Allocate one 4096-byte page of physical memory.
// Returns a pointer that the kernel can use.
// Returns 0 if the memory cannot be allocated.
void *
kalloc(void)
{
  struct run *r;

  acquire(&kmem.lock);
  r = kmem.freelist;
  if(r)
    kmem.freelist = r->next;
  release(&kmem.lock);

  if(r)
    memset((char*)r, 5, PGSIZE); // fill with junk
  return (void*)r;
}

#ifdef LAB_PGTBL
void *
superalloc(void)
{
  struct super_run *r;
  acquire(&super_kmem.lock);
  r = super_kmem.freelist;
  if (r)
    super_kmem.freelist = r->next;
  release(&super_kmem.lock);
  if (r)
    memset((char*)r, 5, SUPERPGSIZE);
  return (void*)r;
}

void
superfree(void *pa)
{
  if(((uint64)pa % SUPERPGSIZE) != 0 || (char*)pa < end || (uint64)pa > PHYSTOP)
    panic("superfree");
  memset(pa, 1, SUPERPGSIZE);
  struct super_run *r = (struct super_run *)pa;
  acquire(&super_kmem.lock);
  r->next = super_kmem.freelist;
  super_kmem.freelist = r;
  release(&super_kmem.lock);
}
#endif
