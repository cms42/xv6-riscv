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

#define MAX_ORDER 11
#define MIN_ORDER 0

struct page {
  uint8 order;
  uint8 allocated;
};

struct {
  struct spinlock lock;
  struct run *freelist[MAX_ORDER + 1];
  struct page *pages;
  uint64 n_pages;
} buddy;

uint64
pa2idx(void *pa)
{
  return ((uint64)pa - KERNBASE) / PGSIZE;
}

void*
idx2pa(uint64 idx)
{
  return (void*)(KERNBASE + idx * PGSIZE);
}

void
kinit()
{
  initlock(&buddy.lock, "buddy");
  
  uint64 phystop = PHYSTOP;
  uint64 kernbase = KERNBASE;
  buddy.n_pages = (phystop - kernbase) / PGSIZE;
  
  // Place metadata at the end of the kernel
  buddy.pages = (struct page*)PGROUNDUP((uint64)end);
  
  uint64 metadata_size = sizeof(struct page) * buddy.n_pages;
  void *metadata_end = (void*)((uint64)buddy.pages + metadata_size);
  
  // Initialize metadata
  // Mark all as allocated so we can free the available ones
  memset(buddy.pages, 0, metadata_size);
  for(int i = 0; i < buddy.n_pages; i++){
    buddy.pages[i].allocated = 1;
    buddy.pages[i].order = 0;
  }
  
  // The actual free memory starts after the metadata
  void *free_start = (void*)PGROUNDUP((uint64)metadata_end);
  
  freerange(free_start, (void*)phystop);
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

  if(((uint64)pa % PGSIZE) != 0 || (char*)pa < (char*)KERNBASE || (uint64)pa >= PHYSTOP)
    panic("kfree");

  acquire(&buddy.lock);
  
  uint64 idx = pa2idx(pa);
  
  if(buddy.pages[idx].allocated == 0) {
    release(&buddy.lock);
    panic("kfree: double free");
  }
  
  uint8 order = buddy.pages[idx].order;
  buddy.pages[idx].allocated = 0;

  while(order < MAX_ORDER) {
    uint64 buddy_idx = idx ^ (1 << order);
    
    if(buddy_idx >= buddy.n_pages) break;
    
    if(buddy.pages[buddy_idx].allocated == 0 && buddy.pages[buddy_idx].order == order) {
      // Merge with buddy
      struct run **pp = &buddy.freelist[order];
      struct run *b = (struct run*)idx2pa(buddy_idx);
      int found = 0;
      
      // Remove buddy from list
      while(*pp) {
        if(*pp == b) {
          *pp = b->next;
          found = 1;
          break;
        }
        pp = &(*pp)->next;
      }
      
      if(!found) {
        // Should not happen if metadata is consistent
        release(&buddy.lock);
        panic("kfree: buddy inconsistent");
      }
      
      if(buddy_idx < idx) idx = buddy_idx;
      
      order++;
      buddy.pages[idx].order = order;
    } else {
      break;
    }
  }
  
  r = (struct run*)idx2pa(idx);
  r->next = buddy.freelist[order];
  buddy.freelist[order] = r;
  
  release(&buddy.lock);
}

void *
kalloc_order(int k)
{
  struct run *r;
  
  acquire(&buddy.lock);
  
  int j = k;
  while(j <= MAX_ORDER && buddy.freelist[j] == 0) {
    j++;
  }
  
  if(j > MAX_ORDER) {
    release(&buddy.lock);
    return 0;
  }
  
  r = buddy.freelist[j];
  buddy.freelist[j] = r->next;
  
  uint64 idx = pa2idx(r);
  
  while(j > k) {
    j--;
    uint64 buddy_idx = idx ^ (1 << j);
    struct run *b = (struct run*)idx2pa(buddy_idx);
    
    b->next = buddy.freelist[j];
    buddy.freelist[j] = b;
    
    buddy.pages[buddy_idx].order = j;
    buddy.pages[buddy_idx].allocated = 0;
    buddy.pages[idx].order = j;
  }
  
  buddy.pages[idx].allocated = 1;
  buddy.pages[idx].order = k;
  
  release(&buddy.lock);
  
  memset((char*)r, 5, (PGSIZE << k)); 
  return (void*)r;
}

// Allocate one 4096-byte page of physical memory.
// Returns a pointer that the kernel can use.
// Returns 0 if the memory cannot be allocated.
void *
kalloc(void)
{
  return kalloc_order(0);
}

void *
kalloc_huge(void)
{
  return kalloc_order(9);
}

void
kfree_huge(void *pa)
{
  kfree(pa);
}
