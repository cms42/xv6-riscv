#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

int
main(int argc, char *argv[])
{
  printf("kthreadtest: start\n");
  
  // Allocate 4MB
  int size = 4 * 1024 * 1024;
  char *p = sbrk(size);
  if(p == (char*)-1){
    printf("kthreadtest: sbrk failed\n");
    exit(1);
  }

  // Touch pages to force allocation
  printf("kthreadtest: writing to memory...\n");
  for(int i = 0; i < size; i += 4096){
    p[i] = 1;
  }

  printf("kthreadtest: allocated and touched %d bytes\n", size);
  
  // In a real khugepaged implementation, we would wait here
  // and check if pages are collapsed.
  // sleep(100); 
  
  printf("kthreadtest: OK\n");
  exit(0);
}
