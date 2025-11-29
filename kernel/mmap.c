#ifdef LAB_MMAP
#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "spinlock.h"
#include "proc.h"
#include "defs.h"
#include "sleeplock.h"
#include "fs.h"
#include "file.h"
#include "fcntl.h"

// Return 0 if handled, non-zero if not an mmap VMA or error.
int
mmap_handle_pagefault(struct proc *p, uint64 va, int is_write)
{
  // Check if VA is within any VMA
  int i;
  for(i = 0; i < 16; i++){
    if(p->vmas[i].used && va >= p->vmas[i].start && va < p->vmas[i].end){
      struct file *f = p->vmas[i].f;
      if(f == 0)
        return -1;
      // Permissions: if write but mapping doesn't allow, fault
      if(is_write && !(p->vmas[i].prot & PROT_WRITE))
        return -1;

      uint64 pgva = PGROUNDDOWN(va);
      // Allocate a physical page
      char *mem = kalloc();
      if(mem == 0)
        return -1;
      // Compute file offset for this page
      uint off = p->vmas[i].off + (pgva - p->vmas[i].start);

      // Read from file into mem, up to PGSIZE
      ilock(f->ip);
      int n = readi(f->ip, 0, (uint64)mem, off, PGSIZE);
      iunlock(f->ip);
      if(n < 0){
        kfree(mem);
        return -1;
      }
      if(n < PGSIZE)
        memset(mem + n, 0, PGSIZE - n);

      int perm = PTE_U | PTE_R;
      if(p->vmas[i].prot & PROT_WRITE)
        perm |= PTE_W;
      // Map into user page table
      if(mappages(p->pagetable, pgva, PGSIZE, (uint64)mem, perm) < 0){
        kfree(mem);
        return -1;
      }
      return 0; // handled
    }
  }
  return -1;
}

#ifdef LAB_MMAP
// Unmap and write back all VMAs for a process (called at exit).
void
mmap_cleanup_proc(struct proc *p)
{
  for(int i = 0; i < 16; i++){
    if(!p->vmas[i].used) continue;
    uint64 a = p->vmas[i].start;
    uint64 end = p->vmas[i].end;
    // write-back if MAP_SHARED
    if(p->vmas[i].flags == MAP_SHARED && p->vmas[i].f && p->vmas[i].f->ip){
      struct inode *ip = p->vmas[i].f->ip;
      uint64 va_cur = a;
      while(va_cur < end){
        if(ismapped(p->pagetable, va_cur)){
          uint off = p->vmas[i].off + (va_cur - p->vmas[i].start);
          begin_op();
          ilock(ip);
          uint maxn = 0;
          if(off < ip->size){
            uint remain = ip->size - off;
            maxn = remain < PGSIZE ? remain : PGSIZE;
          }
          if(maxn > 0){
            (void)writei(ip, 1, va_cur, off, maxn);
          }
          iunlock(ip);
          end_op();
        }
        va_cur += PGSIZE;
      }
    }
    // unmap and free
    uint64 npages = (end - a) / PGSIZE;
    if(npages)
      uvmunmap(p->pagetable, a, npages, 1);
    // close file and clear slot
    if(p->vmas[i].f)
      fileclose(p->vmas[i].f);
    p->vmas[i].used = 0;
  }
}

// Copy parent's VMAs into child on fork.
void
mmap_fork_copy(struct proc *child, struct proc *parent)
{
  for(int i = 0; i < 16; i++){
    if(parent->vmas[i].used){
      child->vmas[i] = parent->vmas[i];
      if(parent->vmas[i].f)
        child->vmas[i].f = filedup(parent->vmas[i].f);
    } else {
      child->vmas[i].used = 0;
    }
  }
}
#endif

#endif // LAB_MMAP


