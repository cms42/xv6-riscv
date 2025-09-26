#include "types.h"
#include "riscv.h"
#include "param.h"
#include "spinlock.h"
#include "defs.h"
#include "kmem.h"

// Small-object allocator built on pages from kalloc().
// - Caches for sizes: 16, 32, 64, 128, 256, 512, 1024, 2048 bytes.
// - Each slab is one page; free list is embedded in freed objects.

struct free_node {
  struct free_node *next;
};

struct slab_cache {
  struct spinlock lock;
  int objsize;
  struct free_node *freelist;  // singly-linked free objects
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

static void
refill_cache(struct slab_cache *c)
{
  // Allocate a page and carve it into fixed-size objects.
  char *page = (char*)kalloc();
  if(page == 0)
    return;
  int nobj = PGSIZE / c->objsize;
  for(int i = 0; i < nobj; i++){
    struct free_node *node = (struct free_node*)(page + i * c->objsize);
    node->next = c->freelist;
    c->freelist = node;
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
  if(c->freelist == 0)
    refill_cache(c);
  if(c->freelist == 0){
    release(&c->lock);
    return 0;
  }
  struct free_node *node = c->freelist;
  c->freelist = node->next;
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
    return; // unsupported multi-page free
  }
  struct slab_cache *c = pick_cache(size);
  if(c == 0)
    return;
  struct free_node *node = (struct free_node*)p;
  acquire(&c->lock);
  node->next = c->freelist;
  c->freelist = node;
  release(&c->lock);
}

// selftest moved to kernel/tests/kmemtest.c


