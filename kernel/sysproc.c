#include "types.h"
#include "riscv.h"
#include "param.h"
#include "defs.h"
#include "memlayout.h"
#include "spinlock.h"
#include "proc.h"
#ifdef PGTBL_SOL
#include "riscv.h"
#endif
#include "vm.h"
#include "sleeplock.h"
#include "fs.h"
#include "file.h"
#include "fcntl.h"

uint64
sys_exit(void)
{
  int n;
  argint(0, &n);
  kexit(n);
  return 0;  // not reached
}

uint64
sys_getpid(void)
{
  return myproc()->pid;
}

uint64
sys_fork(void)
{
  return kfork();
}

uint64
sys_wait(void)
{
  uint64 p;
  argaddr(0, &p);
  return kwait(p);
}

uint64
sys_sbrk(void)
{
  uint64 addr;
  int t;
  int n;

  argint(0, &n);
  argint(1, &t);
  addr = myproc()->sz;

  if(t == SBRK_EAGER || n < 0) {
    if(growproc(n) < 0) {
      return -1;
    }
  } else {
    // Lazily allocate memory for this process: increase its memory
    // size but don't allocate memory. If the processes uses the
    // memory, vmfault() will allocate it.
    if(addr + n < addr)
      return -1;
    if(addr + n > TRAPFRAME)
      return -1;
    myproc()->sz += n;
  }
  return addr;
}

uint64
sys_pause(void)
{
  int n;
  uint ticks0;


  argint(0, &n);
  if(n < 0)
    n = 0;
  acquire(&tickslock);
  ticks0 = ticks;
  while(ticks - ticks0 < n){
    if(killed(myproc())){
      release(&tickslock);
      return -1;
    }
    sleep(&ticks, &tickslock);
  }
  release(&tickslock);
  return 0;
}


#ifdef LAB_PGTBL
int
sys_pgpte(void)
{
  uint64 va;
  struct proc *p;  

  p = myproc();
  argaddr(0, &va);
  pte_t *pte = pgpte(p->pagetable, va);
  if(pte != 0) {
      return (uint64) *pte;
  }
  return 0;
}
#endif

#ifdef LAB_PGTBL
int
sys_kpgtbl(void)
{
  struct proc *p;  

  p = myproc();
  vmprint(p->pagetable);
  return 0;
}
#endif


uint64
sys_kill(void)
{
  int pid;
  int signum;

  argint(0, &pid);
  argint(1, &signum);
  
  // If signum is not provided (old behavior) or 0, behave as SIGKILL (9) for backward compatibility or specific logic
  // But here we expect 2 arguments.
  // Wait, argint(1, &signum) will fetch garbage if not provided. 
  // The user library 'kill' now takes 2 args.
  
  return kkill(pid, signum);
}

uint64
sys_signal(void)
{
  int signum;
  void (*handler)(int);

  argint(0, &signum);
  argaddr(1, (uint64*)&handler);

  if(signum < 0 || signum >= MAXSIG)
    return -1;

  struct proc *p = myproc();
  p->handlers[signum] = handler;
  return 0;
}

uint64
sys_sigreturn(void)
{
  struct proc *p = myproc();
  if(!p->tf_backup_valid)
    return -1;
  
  // Restore trapframe
  *p->trapframe = p->tf_backup;
  p->tf_backup_valid = 0;
  
  // The return value of this syscall is irrelevant because
  // we just overwrote the trapframe (including a0) with the backup.
  // The process will resume exactly where it was interrupted.
  return p->trapframe->a0; 
}

#ifdef LAB_KTHREAD
uint64
sys_hugepage_stats(void)
{
  uint64 stats_ptr;
  argaddr(0, &stats_ptr);
  
  uint64 total, attempts, success, failures, pages;
  hugepage_get_stats(&total, &attempts, &success, &failures, &pages);
  
  // Copy stats to user space
  struct {
    uint64 total_scans;
    uint64 collapse_attempts;
    uint64 collapse_success;
    uint64 collapse_failures;
    uint64 pages_collapsed;
  } user_stats = {
    total, attempts, success, failures, pages
  };
  
  if(copyout(myproc()->pagetable, stats_ptr, (char*)&user_stats, sizeof(user_stats)) < 0)
    return -1;
    
  return 0;
}
#endif

// return how many clock tick interrupts have occurred
// since start.
uint64
sys_uptime(void)
{
  uint xticks;

  acquire(&tickslock);
  xticks = ticks;
  release(&tickslock);
  return xticks;
}

#ifdef LAB_MMAP
// Minimal stubs for mmap/munmap to enable building and initial testing.
uint64
sys_mmap(void)
{
  uint64 addr; int len; int prot; int flags; int fd; uint64 off;
  argaddr(0, &addr);
  argint(1, &len);
  argint(2, &prot);
  argint(3, &flags);
  argint(4, &fd);
  argaddr(5, &off);
  // Validate basic args
  if(len <= 0)
    return (uint64)-1;
  if(!(flags == MAP_SHARED || flags == MAP_PRIVATE))
    return (uint64)-1;
  if((prot & ~(PROT_READ|PROT_WRITE|PROT_EXEC)) != 0)
    return (uint64)-1;

  // Must be a valid file descriptor
  if(fd < 0 || fd >= NOFILE)
    return (uint64)-1;
  struct proc *p = myproc();
  struct file *f = p->ofile[fd];
  if(f == 0 || f->type != FD_INODE)
    return (uint64)-1;
  // If MAP_SHARED and requesting writable, require writable file
  if((flags == MAP_SHARED) && (prot & PROT_WRITE) && !f->writable)
    return (uint64)-1;

  // Page-align length
  uint64 plen = (len + PGSIZE - 1) & ~(PGSIZE - 1);

  // Choose a region near top of user VA, below TRAPFRAME.
  // Scan downward to avoid overlaps with existing VMAs.
  uint64 hi = TRAPFRAME;
  if(hi < p->sz + plen)
    return (uint64)-1;
  uint64 base = PGROUNDDOWN(hi - plen);
  int moved;
  do {
    moved = 0;
    for(int i = 0; i < 16; i++){
      if(p->vmas[i].used){
        uint64 s = p->vmas[i].start;
        uint64 e = p->vmas[i].end;
        if(!(base + plen <= s || base >= e)){
          // overlap; move base just below this VMA and restart scan
          hi = s;
          if(hi < p->sz + plen)
            return (uint64)-1;
          base = PGROUNDDOWN(hi - plen);
          moved = 1;
          break;
        }
      }
    }
  } while(moved);

  // Record VMA
  int slot = -1;
  for(int i = 0; i < 16; i++){
    if(p->vmas[i].used == 0){ slot = i; break; }
  }
  if(slot < 0)
    return (uint64)-1;
  p->vmas[slot].start = base;
  p->vmas[slot].end = base + plen;
  p->vmas[slot].prot = prot;
  p->vmas[slot].flags = flags;
  p->vmas[slot].f = filedup(f);
  p->vmas[slot].off = 0;
  p->vmas[slot].used = 1;

  return base;
}

uint64
sys_munmap(void)
{
  uint64 addr; int len;
  argaddr(0, &addr);
  argint(1, &len);
  if(len <= 0)
    return -1;
  struct proc *p = myproc();
  uint64 a = PGROUNDDOWN(addr);
  uint64 end = (addr + len + PGSIZE - 1) & ~(PGSIZE - 1);
  // find vma covering the range
  for(int i = 0; i < 16; i++){
    if(p->vmas[i].used && a >= p->vmas[i].start && end <= p->vmas[i].end){
      // Write-back MAP_SHARED pages before unmapping
      if(p->vmas[i].flags == MAP_SHARED){
        struct file *f = p->vmas[i].f;
        struct inode *ip = f ? f->ip : 0;
        if(ip){
          uint64 va_cur = a;
          while(va_cur < end){
            // only write back if this page is actually mapped
            if(ismapped(p->pagetable, va_cur)){
              uint off = p->vmas[i].off + (va_cur - p->vmas[i].start);
              begin_op();
              ilock(ip);
              // bytes to write must not extend file size
              uint maxn = 0;
              if(off < ip->size){
                uint remain = ip->size - off;
                maxn = remain < PGSIZE ? remain : PGSIZE;
              }
              if(maxn > 0){
                // write directly from user VA; writei will copyin when user_src=1
                (void)writei(ip, 1, va_cur, off, maxn);
              }
              iunlock(ip);
              end_op();
            }
            va_cur += PGSIZE;
          }
        }
      }

      // Unmap and free physical pages
      uint64 npages = (end - a) / PGSIZE;
      uvmunmap(p->pagetable, a, npages, 1);
      if(a == p->vmas[i].start && end == p->vmas[i].end){
        fileclose(p->vmas[i].f);
        p->vmas[i].used = 0;
      } else if(a == p->vmas[i].start){
        p->vmas[i].start = end;
        p->vmas[i].off += (end - a);
      } else if(end == p->vmas[i].end){
        p->vmas[i].end = a;
      } else {
        // middle unmap not supported in this lab
        return -1;
      }
      return 0;
    }
  }
  return -1;
}
#endif
