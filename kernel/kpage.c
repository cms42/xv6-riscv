#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "proc.h"
#include "defs.h"

// External declarations
extern struct proc proc[NPROC];
extern struct spinlock tickslock;
extern uint ticks;

// Hugepage statistics for debugging
struct {
    struct spinlock lock;
    uint64 total_scans;
    uint64 collapse_attempts;
    uint64 collapse_success;
    uint64 collapse_failures;
    uint64 pages_collapsed;  // Total 4KB pages converted to hugepages
} hugepage_stats;

// Initialize hugepage statistics
void
hugepage_init(void)
{
    initlock(&hugepage_stats.lock, "hugepage_stats");
    hugepage_stats.total_scans = 0;
    hugepage_stats.collapse_attempts = 0;
    hugepage_stats.collapse_success = 0;
    hugepage_stats.collapse_failures = 0;
    hugepage_stats.pages_collapsed = 0;
}

// Get hugepage statistics (for debug interface)
void
hugepage_get_stats(uint64 *scans, uint64 *attempts, uint64 *success, uint64 *failures, uint64 *pages)
{
    acquire(&hugepage_stats.lock);
    if(scans) *scans = hugepage_stats.total_scans;
    if(attempts) *attempts = hugepage_stats.collapse_attempts;
    if(success) *success = hugepage_stats.collapse_success;
    if(failures) *failures = hugepage_stats.collapse_failures;
    if(pages) *pages = hugepage_stats.pages_collapsed;
    release(&hugepage_stats.lock);
}

// Forward declarations
void try_collapse_pages(struct proc *p, pte_t *l2_pte, pagetable_t l1_table, uint64 va);
void khugepaged_scan_pagetable(struct proc *p);
void scan_all_procs_for_collapse(void);

// Main khugepaged daemon loop
void
khugepaged_main(void *arg)
{
    printf("khugepaged: daemon started\n");
    
    while(1) {
        // Scan all processes for collapse opportunities
        scan_all_procs_for_collapse();
        
        // Sleep for a while (simple implementation using ticks)
        // In a real implementation, this would be more sophisticated
        acquire(&tickslock);
        uint start_ticks = ticks;
        release(&tickslock);
        
        // Sleep for ~1 second (100 ticks)
        while(1) {
            acquire(&tickslock);
            uint current_ticks = ticks;
            release(&tickslock);
            
            if(current_ticks - start_ticks >= 100)
                break;
                
            // Yield to other processes
            yield();
        }
    }
}

// Scan all processes for hugepage collapse opportunities
void
scan_all_procs_for_collapse(void)
{
    struct proc *p;
    int scanned = 0;
    
    acquire(&hugepage_stats.lock);
    hugepage_stats.total_scans++;
    release(&hugepage_stats.lock);
    
    for(p = proc; p < &proc[NPROC]; p++) {
        // Skip unused processes
        if(p->state == UNUSED)
            continue;
            
        // Skip kernel threads
#ifdef LAB_KTHREAD
        if(p->is_kthread)
            continue;
#endif
            
        // Try to acquire the process lock non-blocking
        push_off(); // disable interrupts to avoid deadlock
        if(holding(&p->lock)) {
            pop_off();
            printf("khugepaged: process %d already locked, skipping\n", p->pid);
            continue;  // Skip if already locked
        }
        
        // Try to acquire lock without blocking
        if(__sync_lock_test_and_set(&p->lock.locked, 1) != 0) {
            pop_off();
            printf("khugepaged: failed to lock process %d, skipping\n", p->pid);
            continue;  // Skip if lock is already held
        }
        
        // Successfully acquired lock
        __sync_synchronize();
        p->lock.cpu = mycpu();
        printf("khugepaged: scanning process %d (state=%d)\n", p->pid, p->state);
        
        // Only scan runnable/sleeping processes
        if(p->state == RUNNABLE || p->state == RUNNING || p->state == SLEEPING) {
            if(p->pagetable) {
                khugepaged_scan_pagetable(p);
                scanned++;
            }
        }
        
        release(&p->lock);
    }
    
    if(scanned > 0) {
        printf("khugepaged: scanned %d processes\n", scanned);
    }
}

// Scan a process's page table for collapse opportunities
void
khugepaged_scan_pagetable(struct proc *p)
{
    pagetable_t pagetable = p->pagetable;
    uint64 va;
    int attempts = 0;
    
    printf("khugepaged: scanning pagetable for process %d (sz=%lx)\n", p->pid, p->sz);
    
    // Walk through L2 page table entries (Root)
    for(int l2_idx = 0; l2_idx < 512; l2_idx++) {
        uint64 l2_va_start = (uint64)l2_idx << 30; // 1GB aligned
        
        // Skip if entirely beyond process size
        if(l2_va_start >= p->sz) {
            // printf("khugepaged: l2_idx %d va %lx >= sz %lx, breaking\n", l2_idx, l2_va_start, p->sz);
            break;
        }
        
        pte_t *l2_pte = &pagetable[l2_idx];
        
        // Check if L2 PTE is valid and points to L1 table
        if((*l2_pte & PTE_V) && !(*l2_pte & (PTE_R | PTE_W | PTE_X))) {
            pagetable_t l1_table = (pagetable_t)PTE2PA(*l2_pte);
            
            // Iterate L1 table (entries cover 2MB)
            for(int l1_idx = 0; l1_idx < 512; l1_idx++) {
                va = l2_va_start | ((uint64)l1_idx << 21); // 2MB aligned
                
                // Skip if beyond process size
                if(va >= p->sz) {
                    goto finished_scan;
                }
                
                pte_t *l1_pte = &l1_table[l1_idx];
                
                // Check if L1 PTE is valid and points to L0 table (non-huge page)
                // If it is a leaf (huge page), skip it
                if((*l1_pte & PTE_V) && !(*l1_pte & (PTE_R | PTE_W | PTE_X))) {
                    // Found a candidate 2MB range backed by 4KB pages
                    pagetable_t l0_table = (pagetable_t)PTE2PA(*l1_pte);
                    
                    // printf("khugepaged: found L0 table at L1[%d] (va %lx), trying collapse\n", l1_idx, va);
                    
                    acquire(&hugepage_stats.lock);
                    hugepage_stats.collapse_attempts++;
                    release(&hugepage_stats.lock);
                    
                    try_collapse_pages(p, l1_pte, l0_table, va);
                    attempts++;
                    
                    // Limit attempts per scan to avoid holding lock too long
                    if(attempts >= 4)
                        goto finished_scan;
                }
            }
        }
    }

finished_scan:
    if(attempts > 0)
        printf("khugepaged: finished scanning, %d attempts made\n", attempts);
}

// Try to collapse 512 4KB pages into one 2MB hugepage
void
try_collapse_pages(struct proc *p, pte_t *l1_pte, pagetable_t l0_table, uint64 va)
{
    int mappable = 1;
    uint64 flags = PTE_V | PTE_U;
    
    // printf("khugepaged: trying to collapse 2MB at va 0x%lx\n", va);
    
    // Check if all 512 L0 entries are mapped and have compatible flags
    for(int l0_idx = 0; l0_idx < 512; l0_idx++) {
        pte_t *l0_pte = &l0_table[l0_idx];
        
        if(!(*l0_pte & PTE_V)) {
            // printf("khugepaged: L0[%d] not valid, cannot collapse\n", l0_idx);
            mappable = 0;
            break;
        }
        
        // Collect flags from first entry
        if(l0_idx == 0) {
            flags |= (*l0_pte & (PTE_R | PTE_W | PTE_X));
            // printf("khugepaged: first L0 flags: %lx\n", flags);
        } else {
            // Check if flags are compatible
            if((*l0_pte & (PTE_R | PTE_W | PTE_X)) != (flags & (PTE_R | PTE_W | PTE_X))) {
                // printf("khugepaged: L0[%d] flags incompatible, cannot collapse\n", l0_idx);
                mappable = 0;
                break;
            }
        }
    }
    
    if(!mappable) {
        // printf("khugepaged: collapse failed - pages not compatible\n");
        acquire(&hugepage_stats.lock);
        hugepage_stats.collapse_failures++;
        release(&hugepage_stats.lock);
        return;
    }
    
    printf("khugepaged: all 512 pages are compatible, allocating hugepage\n");
    
    // Allocate a new 2MB hugepage
    char *new_hugepage = kalloc_huge();
    if(new_hugepage == 0) {
        printf("khugepaged: failed to allocate hugepage\n");
        acquire(&hugepage_stats.lock);
        hugepage_stats.collapse_failures++;
        release(&hugepage_stats.lock);
        return;
    }
    
    printf("khugepaged: collapsing 2MB at va 0x%lx\n", va);
    
    // Copy data from old 4KB pages to new hugepage
    for(int i = 0; i < 512; i++) {
        pte_t *l0_pte = &l0_table[i];
        if(*l0_pte & PTE_V) {
            char *old_page = (char*)PTE2PA(*l0_pte);
            memmove(new_hugepage + (i * PGSIZE), old_page, PGSIZE);
        }
    }
    
    // Update L1 PTE to point to hugepage (Leaf)
    // Note: We modify *l1_pte which is in the L1 table
    *l1_pte = PA2PTE((uint64)new_hugepage) | flags | PTE_R | PTE_W | PTE_X;
    
    // Flush TLB for this address
    sfence_vma();
    
    // Free old L0 page table and 4KB pages
    for(int i = 0; i < 512; i++) {
        pte_t *l0_pte = &l0_table[i];
        if(*l0_pte & PTE_V) {
            kfree((void*)PTE2PA(*l0_pte));
        }
    }
    kfree((void*)l0_table);
    
    // Update statistics
    acquire(&hugepage_stats.lock);
    hugepage_stats.collapse_success++;
    hugepage_stats.pages_collapsed += 512;
    release(&hugepage_stats.lock);
    
    printf("khugepaged: successfully collapsed 2MB hugepage at va 0x%lx\n", va);
}
