#include "../types.h"
#include "../riscv.h"
#include "../param.h"
#include "../spinlock.h"
#include "../defs.h"
#include "../kmem.h"

static int
test_batch_alloc_free(int size)
{
  void *ptrs[64];
  for(int i = 0; i < 64; i++) ptrs[i] = 0;
  int n = 0;
  for(int i = 0; i < 64; i++){
    void *p = kmalloc(size);
    if(p == 0) break;
    ((char*)p)[0] = (char)0xa5;
    ((char*)p)[size - 1] = (char)0x5a;
    ptrs[n++] = p;
  }
  if(n == 0) return -1;
  for(int i = 0; i < n; i++) kmfree(ptrs[i], size);
  return 0;
}

static int
test_mixed_sizes(void)
{
  int sizes[] = {16,32,64,128,256,512,1024,2048};
  void *ptrs[64];
  int  lens[64];
  int n = 0;
  for(int r = 0; r < 64; r++){
    int s = sizes[r % (sizeof(sizes)/sizeof(sizes[0]))];
    void *p = kmalloc(s);
    if(p == 0) break;
    ((char*)p)[0] = (char)r;
    ((char*)p)[s-1] = (char)(255 - r);
    ptrs[n] = p; lens[n] = s; n++;
    if((r % 3) == 0 && n > 0){
      kmfree(ptrs[n-1], lens[n-1]);
      n--;
    }
  }
  for(int i = 0; i < n; i++) kmfree(ptrs[i], lens[i]);
  return 0;
}

static int
test_page_fallback(void)
{
  void *p = kmalloc(2049);
  if(p == 0) return -1;
  ((char*)p)[0] = 1;
  ((char*)p)[PGSIZE - 1] = 2; // page-sized
  kmfree(p, 2049);
  return 0;
}

int
kmem_selftest(void)
{
  int sizes[] = {16,32,64,128,256,512,1024,2048};
  for(int i = 0; i < (int)(sizeof(sizes)/sizeof(sizes[0])); i++){
    if(test_batch_alloc_free(sizes[i]) < 0){
      printf("kmem_selftest: batch failed size=%d\n", sizes[i]);
      return -1;
    }
  }
  if(test_mixed_sizes() < 0){
    printf("kmem_selftest: mixed sizes failed\n");
    return -1;
  }
  if(test_page_fallback() < 0){
    printf("kmem_selftest: page fallback failed\n");
    return -1;
  }
  if(kmalloc(0) != 0){
    printf("kmem_selftest: kmalloc(0) should return 0\n");
    return -1;
  }
  printf("kmem_selftest: OK\n");
  return 0;
}


