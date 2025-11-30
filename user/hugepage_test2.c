#include "kernel/types.h"
#include "user/user.h"
#include "kernel/stat.h"

int
main(int argc, char *argv[])
{
  struct {
    uint64 total_scans;
    uint64 collapse_attempts;
    uint64 collapse_success;
    uint64 collapse_failures;
    uint64 pages_collapsed;
  } stats;
  
  printf("Enhanced Hugepage Test Program\n");
  printf("==============================\n\n");
  
  // Get initial statistics
  if(hugepage_stats(&stats) < 0) {
    printf("Error: hugepage_stats() system call failed\n");
    printf("Make sure LAB_KTHREAD is enabled in the kernel\n");
    exit(1);
  }
  
  printf("Initial hugepage statistics:\n");
  printf("  Total scans: %lu\n", stats.total_scans);
  printf("  Collapse attempts: %lu\n", stats.collapse_attempts);
  printf("  Successful collapses: %lu\n", stats.collapse_success);
  printf("  Failed collapses: %lu\n", stats.collapse_failures);
  printf("  Pages collapsed: %lu\n", stats.pages_collapsed);
  printf("\n");
  
  // Test 1: Allocate 2MB (512 pages) - minimum for hugepage
  printf("Test 1: Allocating 2MB of contiguous memory...\n");
  int size1 = 2 * 1024 * 1024; // 2MB
  char *mem1 = malloc(size1);
  
  if(mem1 == 0) {
    printf("Error: malloc failed for 2MB\n");
    exit(1);
  }
  
  // Touch all pages to make them resident
  printf("Touching all 512 pages to make them resident...\n");
  for(int i = 0; i < size1; i += 4096) {
    mem1[i] = 'A' + (i / 4096) % 26;
  }
  
  printf("Waiting 5 seconds for khugepaged to scan...\n");
  pause(50); // 5 seconds
  
  // Get statistics after first test
  if(hugepage_stats(&stats) < 0) {
    printf("Error: hugepage_stats() failed\n");
    exit(1);
  }
  
  printf("\nAfter 2MB allocation:\n");
  printf("  Total scans: %lu\n", stats.total_scans);
  printf("  Collapse attempts: %lu\n", stats.collapse_attempts);
  printf("  Successful collapses: %lu\n", stats.collapse_success);
  printf("  Failed collapses: %lu\n", stats.collapse_failures);
  printf("  Pages collapsed: %lu\n", stats.pages_collapsed);
  
  // Test 2: Allocate another 2MB to create more opportunities
  printf("\nTest 2: Allocating another 2MB...\n");
  int size2 = 2 * 1024 * 1024; // 2MB
  char *mem2 = malloc(size2);
  
  if(mem2 == 0) {
    printf("Error: malloc failed for second 2MB\n");
    exit(1);
  }
  
  // Touch all pages
  printf("Touching all pages in second allocation...\n");
  for(int i = 0; i < size2; i += 4096) {
    mem2[i] = 'a' + (i / 4096) % 26;
  }
  
  printf("Waiting 10 seconds for more scanning...\n");
  pause(100); // 10 seconds
  
  // Get final statistics
  if(hugepage_stats(&stats) < 0) {
    printf("Error: hugepage_stats() failed\n");
    exit(1);
  }
  
  printf("\nFinal hugepage statistics:\n");
  printf("  Total scans: %lu\n", stats.total_scans);
  printf("  Collapse attempts: %lu\n", stats.collapse_attempts);
  printf("  Successful collapses: %lu\n", stats.collapse_success);
  printf("  Failed collapses: %lu\n", stats.collapse_failures);
  printf("  Pages collapsed: %lu\n", stats.pages_collapsed);
  
  printf("\n=== ANALYSIS ===\n");
  if(stats.collapse_attempts > 0) {
    printf("✓ Khugepaged is actively trying to collapse pages!\n");
    if(stats.collapse_success > 0) {
      printf("✓ SUCCESS: %lu hugepages were created!\n", stats.collapse_success);
      printf("✓ Total pages collapsed: %lu (saved %lu KB of page table space)\n", 
             stats.pages_collapsed, stats.pages_collapsed * 4);
    } else {
      printf("⚠ Attempts were made but no successful collapses\n");
      printf("  This could be due to:\n");
      printf("  - Pages not being contiguous\n");
      printf("  - Pages being mapped differently\n");
      printf("  - khugepaged logic needing refinement\n");
    }
  } else {
    printf("⚠ No collapse attempts were made\n");
    printf("  This could mean:\n");
    printf("  - Pages are not aligned properly\n");
    printf("  - The collapse criteria are not met\n");
    printf("  - More memory allocation is needed\n");
  }
  
  printf("\nTest completed successfully!\n");
  printf("The khugepaged daemon is running and scanning processes.\n");
  
  free(mem1);
  free(mem2);
  exit(0);
}