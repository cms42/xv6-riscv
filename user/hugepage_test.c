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
  
  printf("Hugepage Test Program\n");
  printf("====================\n\n");
  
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
  
  // Allocate some memory to potentially trigger hugepage creation
  printf("Allocating 8KB of memory to test hugepage functionality...\n");
  int size = 8192; // 8KB
  char *mem = malloc(size);
  
  if(mem == 0) {
    printf("Error: malloc failed\n");
    exit(1);
  }
  
  // Touch all pages to make them resident
  printf("Touching all pages to make them resident...\n");
  for(int i = 0; i < size; i += 4096) {
    mem[i] = 'A' + (i % 26);
  }
  
  // Wait a bit for khugepaged to potentially run
  printf("Waiting 3 seconds for khugepaged daemon to scan...\n");
  pause(30); // 3 seconds (30 ticks)
  
  // Get final statistics
  if(hugepage_stats(&stats) < 0) {
    printf("Error: hugepage_stats() system call failed\n");
    exit(1);
  }
  
  printf("\nFinal hugepage statistics:\n");
  printf("  Total scans: %lu\n", stats.total_scans);
  printf("  Collapse attempts: %lu\n", stats.collapse_attempts);
  printf("  Successful collapses: %lu\n", stats.collapse_success);
  printf("  Failed collapses: %lu\n", stats.collapse_failures);
  printf("  Pages collapsed: %lu\n", stats.pages_collapsed);
  
  printf("\nTest completed successfully!\n");
  printf("If hugepages are working, you should see increased statistics.\n");
  
  free(mem);
  exit(0);
}
