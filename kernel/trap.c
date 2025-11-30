#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "spinlock.h"
#include "proc.h"
#include "defs.h"

struct spinlock tickslock;
uint ticks;

extern char trampoline[], uservec[], userret[];

void usertrapret(void);

// in kernelvec.S, calls kerneltrap().
void kernelvec();

extern int devintr();

void
trapinit(void)
{
  initlock(&tickslock, "time");
}

// set up to take exceptions and traps while in the kernel.
void
trapinithart(void)
{
  w_stvec((uint64)kernelvec);
}

//
// handle an interrupt, exception, or system call from user space.
// called from, and returns to, trampoline.S
// return value is user satp for trampoline.S to switch to.
//
uint64
usertrap(void)
{
  int which_dev = 0;

  if((r_sstatus() & SSTATUS_SPP) != 0)
    panic("usertrap: not from user mode");

  // send interrupts and exceptions to kerneltrap(),
  // since we're now in the kernel.
  w_stvec((uint64)kernelvec);  //DOC: kernelvec

  struct proc *p = myproc();

#ifdef LAB_KTHREAD
  if(p->is_kthread)
    panic("kthread in usertrap");
#endif
  
  // save user program counter.
  p->trapframe->epc = r_sepc();
  
  if(r_scause() == 8){
    // system call

    if(killed(p))
      kexit(-1);

    // sepc points to the ecall instruction,
    // but we want to return to the next instruction.
    p->trapframe->epc += 4;

    // an interrupt will change sepc, scause, and sstatus,
    // so enable only now that we're done with those registers.
    intr_on();

    syscall();
  } else if((which_dev = devintr()) != 0){
    // ok
  } else if((r_scause() == 15 || r_scause() == 13)) {
    uint64 va = r_stval();
    int is_read = (r_scause() == 13) ? 1 : 0;
#ifdef LAB_MMAP
    int is_write = (r_scause() == 15) ? 1 : 0;
#endif
    // First try lazy sbrk faults
    if(vmfault(p->pagetable, va, is_read) != 0) {
      // handled by lazy allocator
    } else {
#ifdef LAB_MMAP
      if(mmap_handle_pagefault(p, va, is_write) == 0) {
        // handled by mmap
      } else
#endif
      {
        printf("usertrap(): unexpected page fault pid=%d va=0x%lx\n", p->pid, va);
        setkilled(p);
      }
    }
  } else {
    printf("usertrap(): unexpected scause 0x%lx pid=%d\n", r_scause(), p->pid);
    printf("            sepc=0x%lx stval=0x%lx\n", r_sepc(), r_stval());
    setkilled(p);
  }

  if(killed(p))
    kexit(-1);

  // give up the CPU if this is a timer interrupt.
  if(which_dev == 2)
    yield();
  
  // Handle signals
  // Check if we have pending signals and we are not already handling a signal (tf_backup_valid == 0)
  if(p->pending_signals && p->tf_backup_valid == 0){
    for(int i = 0; i < MAXSIG; i++){
      if((p->pending_signals & (1 << i))){
        p->pending_signals &= ~(1 << i); // Clear signal bit

        if(p->handlers[i]){
          // User defined handler
          p->tf_backup = *p->trapframe; // Backup trapframe
          p->tf_backup_valid = 1;

          // Setup stack for handler
          // In xv6 user stack grows down.
          // We need to push arguments if we were following standard calling convention strictly,
          // but for simple handler(int signum), we just put signum in a0.
          // The return address ra is usually set to a place that calls sigreturn.
          // But here we just set epc to handler. 
          // Wait, if the handler returns, where does it go?
          // In standard unix, the kernel sets up a stack frame such that the return address points to a "trampoline" code
          // in user space that calls sigreturn.
          // However, the lab instructions say:
          // "Modify trap.c... to handle signal delivery... 
          // When a process has a pending signal, the kernel should... 
          // cause the process to start executing the signal handler...
          // The handler function will return by calling sigreturn()."
          // This implies the user handler calls sigreturn explicitly at the end.
          // So we don't need to set ra to a trampoline if the user code does it.
          // But standard C functions return to 'ra'. 
          // If the user writes: void handler(int s) { ... sigreturn(); }
          // Then it's fine.
          // But if they write: void handler(int s) { ... return; }
          // Then 'ra' will be garbage (whatever was in the trapframe), likely crashing.
          // The provided example sigtest.c shows the handler calling sigreturn().
          // So we just set a0 and epc.
          
          p->trapframe->a0 = i; // Argument: signum
          p->trapframe->epc = (uint64)p->handlers[i];
          
          // We don't strictly need to adjust sp unless we want to be safe or push something.
          // But let's just leave sp as is.
          
          break; // Handle one signal at a time
        } else {
          // Default action: kill
          // Unless it is a specific ignored signal? Lab simplifies to "default action (e.g. kill)".
          // So we kill it.
          setkilled(p);
        }
      }
    }
  }

  usertrapret();

  return 0; // usertrapret() doesn't return, but compiler wants this
}

//
// return to user space
//
void
usertrapret(void)
{
  struct proc *p = myproc();

  // we're about to switch the destination of traps from
  // kerneltrap() to usertrap(). because a trap from kernel
  // code to usertrap would be a disaster, turn off interrupts.
  intr_off();

  // send syscalls, interrupts, and exceptions to uservec in trampoline.S
  uint64 trampoline_uservec = TRAMPOLINE + (uservec - trampoline);
  w_stvec(trampoline_uservec);

  // set up trapframe values that uservec will need when
  // the process next traps into the kernel.
  p->trapframe->kernel_satp = r_satp();         // kernel page table
  p->trapframe->kernel_sp = p->kstack + PGSIZE; // process's kernel stack
  p->trapframe->kernel_trap = (uint64)usertrap;
  p->trapframe->kernel_hartid = r_tp();         // hartid for cpuid()

  // set up the registers that trampoline.S's sret will use
  // to get to user space.
  
  // set S Previous Privilege mode to User.
  unsigned long x = r_sstatus();
  x &= ~SSTATUS_SPP; // clear SPP to 0 for user mode
  x |= SSTATUS_SPIE; // enable interrupts in user mode
  w_sstatus(x);

  // set S Exception Program Counter to the saved user pc.
  w_sepc(p->trapframe->epc);

  // tell trampoline.S the user page table to switch to.
  uint64 satp = MAKE_SATP(p->pagetable);

  // jump to trampoline.S at the top of memory, which 
  // switches to the user page table, restores user registers,
  // and switches to user mode with sret.
  uint64 trampoline_userret = TRAMPOLINE + (userret - trampoline);
  ((void (*)(uint64))trampoline_userret)(satp);
}

// interrupts and exceptions from kernel code go here via kernelvec,
// on whatever the current kernel stack is.
void 
kerneltrap()
{
  int which_dev = 0;
  uint64 sepc = r_sepc();
  uint64 sstatus = r_sstatus();
  uint64 scause = r_scause();
  
  if((sstatus & SSTATUS_SPP) == 0)
    panic("kerneltrap: not from supervisor mode");
  if(intr_get() != 0)
    panic("kerneltrap: interrupts enabled");

  if((which_dev = devintr()) == 0){
    // interrupt or trap from an unknown source
    printf("scause=0x%lx sepc=0x%lx stval=0x%lx\n", scause, r_sepc(), r_stval());
    panic("kerneltrap");
  }

  // give up the CPU if this is a timer interrupt.
  if(which_dev == 2 && myproc() != 0)
    yield();

  // the yield() may have caused some traps to occur,
  // so restore trap registers for use by kernelvec.S's sepc instruction.
  w_sepc(sepc);
  w_sstatus(sstatus);
}

void
clockintr()
{
  if(cpuid() == 0){
    acquire(&tickslock);
    ticks++;
    wakeup(&ticks);
    release(&tickslock);
  }

  // ask for the next timer interrupt. this also clears
  // the interrupt request. 1000000 is about a tenth
  // of a second.
  w_stimecmp(r_time() + 1000000);
}

// check if it's an external interrupt or software interrupt,
// and handle it.
// returns 2 if timer interrupt,
// 1 if other device,
// 0 if not recognized.
int
devintr()
{
  uint64 scause = r_scause();

  if(scause == 0x8000000000000009L){
    // this is a supervisor external interrupt, via PLIC.

    // irq indicates which device interrupted.
    int irq = plic_claim();

    if(irq == UART0_IRQ){
      uartintr();
    } else if(irq == VIRTIO0_IRQ){
      virtio_disk_intr();
    } else if(irq){
      printf("unexpected interrupt irq=%d\n", irq);
    }

    // the PLIC allows each device to raise at most one
    // interrupt at a time; tell the PLIC the device is
    // now allowed to interrupt again.
    if(irq)
      plic_complete(irq);

    return 1;
  } else if(scause == 0x8000000000000005L){
    // timer interrupt.
    clockintr();
    return 2;
  } else {
    return 0;
  }
}

