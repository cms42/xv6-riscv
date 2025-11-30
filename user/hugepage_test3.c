#include "kernel/types.h"
#include "user/user.h"
#include "kernel/stat.h"

#define PAGE_SIZE 4096
#define HUGE_PAGE_SIZE (2 * 1024 * 1024)  // 2MB
#define PAGES_PER_HUGE (HUGE_PAGE_SIZE / PAGE_SIZE)  // 512 pages

struct {
    uint64 total_scans;
    uint64 collapse_attempts;
    uint64 collapse_success;
    uint64 collapse_failures;
    uint64 pages_collapsed;
} stats;

void print_stats(const char* label) {
    if(hugepage_stats(&stats) < 0) {
        printf("Failed to get hugepage stats\n");
        return;
    }
    
    printf("\n%s:\n", label);
    printf("  Total scans: %ld\n", stats.total_scans);
    printf("  Collapse attempts: %ld\n", stats.collapse_attempts);
    printf("  Successful collapses: %ld\n", stats.collapse_success);
    printf("  Failed collapses: %ld\n", stats.collapse_failures);
    printf("  Pages collapsed: %ld\n", stats.pages_collapsed);
}

int main() {
    printf("Comprehensive Hugepage Test Program\n");
    printf("===================================\n");
    
    print_stats("Initial hugepage statistics");
    
    printf("\nTest: Allocating 2MB aligned memory...\n");
    
    // Align to 2MB boundary
    uint64 sz = (uint64)sbrk(0);
    uint64 next_boundary = (sz + HUGE_PAGE_SIZE - 1) & ~(HUGE_PAGE_SIZE - 1);
    uint64 padding = next_boundary - sz;
    
    if(padding > 0) {
        printf("Aligning heap: adding %ld bytes padding\n", padding);
        if(sbrk(padding) == (char*)-1) {
            printf("Failed to align heap\n");
            exit(1);
        }
    }
    
    // Allocate exactly 2MB
    char *mem = sbrk(HUGE_PAGE_SIZE);
    if(mem == (char*)-1) {
        printf("Failed to allocate memory\n");
        exit(1);
    }
    
    printf("Allocated %d bytes at address %p (aligned to 2MB)\n", HUGE_PAGE_SIZE, mem);
    
    // Touch every single page to make them resident and mapped
    printf("Touching all %d pages to make them resident...\n", PAGES_PER_HUGE);
    for(int i = 0; i < PAGES_PER_HUGE; i++) {
        mem[i * PAGE_SIZE] = (char)(i & 0xFF);
    }
    
    printf("All pages touched and should be mapped\n");
    
    // Wait for khugepaged to scan multiple times
    printf("Waiting 10 seconds for khugepaged to scan multiple times...\n");
    for(int i = 0; i < 10; i++) {
        pause(10); // 1 second (10 ticks)
        printf(".");
    }
    printf("\n");
    
    print_stats("After 2MB allocation and waiting");
    
    // Verify the memory is still accessible
    printf("\nVerifying memory integrity...\n");
    int errors = 0;
    for(int i = 0; i < PAGES_PER_HUGE; i++) {
        if(mem[i * PAGE_SIZE] != (char)(i & 0xFF)) {
            errors++;
            if(errors <= 5) {
                printf("Error at page %d: expected %d, got %d\n", 
                       i, (char)(i & 0xFF), mem[i * PAGE_SIZE]);
            }
        }
    }
    
    if(errors == 0) {
        printf("Memory integrity verified - all %d pages accessible\n", PAGES_PER_HUGE);
    } else {
        printf("Memory corruption detected: %d errors\n", errors);
    }
    
    // free(mem); // Cannot free sbrk-allocated memory
    
    printf("\n=== ANALYSIS ===\n");
    if(hugepage_stats(&stats) < 0) {
        printf("Failed to get final stats\n");
        exit(1);
    }
    
    if(stats.collapse_success > 0) {
        printf("✓ SUCCESS: Hugepage collapse occurred!\n");
        printf("  %ld pages were collapsed into %ld hugepage(s)\n", 
               stats.pages_collapsed, stats.collapse_success);
    } else if(stats.collapse_attempts > 0) {
        printf("⚠ Attempts were made but no successful collapses\n");
        printf("  This suggests the pages weren't contiguous or compatible\n");
        printf("  Check debug output for specific reasons\n");
    } else {
        printf("✗ No collapse attempts detected\n");
        printf("  Khugepaged may not be scanning this process\n");
    }
    
    printf("\nTest completed!\n");
    exit(0);
}
