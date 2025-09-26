#ifndef KMEM_H
#define KMEM_H

#include "types.h"

// Simple small-object allocator (slab-like) on top of page allocator.
// Power-of-two caches up to half a page.

void    kmem_init(void);
void*   kmalloc(int size);
void    kmfree(void *p, int size);

#endif // KMEM_H


