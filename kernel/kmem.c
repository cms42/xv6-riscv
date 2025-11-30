#include "types.h"
#include "riscv.h"
#include "param.h"
#include "spinlock.h"
#include "defs.h"
#include "kmem.h"

// Small-object allocator built on pages from kalloc().
// - Caches for sizes: 16, 32, 64, 128, 256, 512, 1024, 2048 bytes.
// - Each slab is one page.
// - Free objects are tracked in a singly-linked list within the slab.
// - Slab metadata is stored at the beginning of the page.
// - Pages are freed to kalloc() when completely empty.

struct free_node {
  struct free_node *next;
};

struct slab {
  struct slab *next;          // Next slab in the partial list
  struct free_node *freelist; // List of free objects in this slab
  int nfree;                  // Number of free objects
};

struct slab_cache {
  struct spinlock lock;
  int objsize;
  struct slab *slabs; // List of slabs with free space (partial slabs)
};

static struct slab_cache caches[] = {
  {{0}, 16,   0},
  {{0}, 32,   0},
  {{0}, 64,   0},
  {{0}, 128,  0},
  {{0}, 256,  0},
  {{0}, 512,  0},
  {{0}, 1024, 0},
  {{0}, 2048, 0},
};

static int
roundup_pow2(int n)
{
  if(n <= 16) return 16;
  if(n <= 32) return 32;
  if(n <= 64) return 64;
  if(n <= 128) return 128;
  if(n <= 256) return 256;
  if(n <= 512) return 512;
  if(n <= 1024) return 1024;
  if(n <= 2048) return 2048;
  return 4096; // fall back to a page
}

static struct slab_cache*
pick_cache(int size)
{
  int want = roundup_pow2(size);
  for(int i = 0; i < (int)(sizeof(caches)/sizeof(caches[0])); i++){
    if(caches[i].objsize == want)
      return &caches[i];
  }
  return 0;
}

void
kmem_init(void)
{
  // Initialize locks.
  for(int i = 0; i < (int)(sizeof(caches)/sizeof(caches[0])); i++){
    initlock(&caches[i].lock, "kmem");
  }
}

void*
kmalloc(int size)
{
  if(size <= 0)
    return 0;

  if(size > 2048){
    // Large: give a whole page (or multiple if caller rounds up).
    if(size <= PGSIZE)
      return kalloc();
    // Not supported: multi-page small allocator. Callers should use page-sized.
    return 0;
  }

  struct slab_cache *c = pick_cache(size);
  if(c == 0)
    return 0;

  acquire(&c->lock);

  struct slab *s = c->slabs;
  if(s == 0){
    // No partial slabs, allocate a new page
    char *page = (char*)kalloc();
    if(page == 0){
      release(&c->lock);
      return 0;
    }

    s = (struct slab*)page;
    s->nfree = 0;
    s->freelist = 0;
    
    // Initialize objects
    // Start after the slab header
    // We don't strictly need to align to objsize, but 8-byte alignment is good.
    // sizeof(struct slab) is typically 24 bytes (8-aligned).
    
    uint64 start = (uint64)page + sizeof(struct slab);
    // Align to 8 bytes (should be already, but just in case)
    // start = (start + 7) & ~7; 
    
    int avail = PGSIZE - (start - (uint64)page);
    int nobj = avail / c->objsize;
    
    for(int i = 0; i < nobj; i++){
      struct free_node *node = (struct free_node*)((char*)start + i * c->objsize);
      node->next = s->freelist;
      s->freelist = node;
      s->nfree++;
    }

    // Add to head of partial list
    s->next = c->slabs;
    c->slabs = s;
  }

  // Allocate object from s (which is at head of c->slabs)
  struct free_node *node = s->freelist;
  if(node == 0){
    // Should not happen if s is in c->slabs
    release(&c->lock);
    return 0; // Panic?
  }
  
  s->freelist = node->next;
  s->nfree--;

  // If slab became full, remove from partial list
  if(s->nfree == 0){
    c->slabs = s->next;
    s->next = 0; 
  }

  release(&c->lock);
  return (void*)node;
}

void
kmfree(void *p, int size)
{
  if(p == 0)
    return;
  if(size > 2048){
    if(size <= PGSIZE){
      kfree(p);
      return;
    }
    return; 
  }

  struct slab_cache *c = pick_cache(size);
  if(c == 0)
    return;

  acquire(&c->lock);

  // Find slab metadata at start of page
  struct slab *s = (struct slab*)PGROUNDDOWN((uint64)p);
  
  int was_full = (s->nfree == 0);

  struct free_node *node = (struct free_node*)p;
  node->next = s->freelist;
  s->freelist = node;
  s->nfree++;

  if(was_full){
    // It was full (not in list), now partial. Add to list.
    s->next = c->slabs;
    c->slabs = s;
  }

  // Check if slab is completely empty
  // Re-calculate max objects to verify
  uint64 start = (uint64)s + sizeof(struct slab);
  int avail = PGSIZE - (start - (uint64)s);
  int max_obj = avail / c->objsize;

  if(s->nfree == max_obj){
    // Slab is empty, free the page.
    // Remove s from c->slabs
    struct slab **pp = &c->slabs;
    int found = 0;
    while(*pp){
      if(*pp == s){
        *pp = s->next;
        found = 1;
        break;
      }
      pp = &(*pp)->next;
    }
    // Should be found
    if(found){
      kfree((void*)s);
    }
  }

  release(&c->lock);
}
