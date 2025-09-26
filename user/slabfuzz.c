#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

static unsigned int seed = 1;
static unsigned int initial_seed = 1;
static unsigned int
xorshift32(void)
{
  unsigned int x = seed;
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  seed = x;
  return x;
}

static int sizes[] = {16,32,64,128,256,512,1024,2048};

struct blk { void *p; int sz; };
static struct blk pool[256];

static void
do_alloc(void)
{
  // find empty slot
  int idx = -1;
  for(int i = 0; i < 256; i++) if(pool[i].p == 0){ idx = i; break; }
  if(idx < 0) return;
  int s = sizes[xorshift32() % (sizeof(sizes)/sizeof(sizes[0]))];
  // allocate via argv path: fork/exec to trigger kernel kmalloc; or just churn pipes
  // Use pipe churn for speed
  if(s <= 128){
    // create a pipe and close immediately
    int fds[2];
    if(pipe(fds) == 0){
      close(fds[0]);
      close(fds[1]);
    }
  }
  // userspace malloc to generate some memory pressure and verify we can run
  void *p = malloc(s);
  if(p){
    memset(p, (xorshift32() & 0xff), s);
    pool[idx].p = p;
    pool[idx].sz = s;
  }
}

static void
do_free(void)
{
  int start = xorshift32() % 256;
  for(int i = 0; i < 256; i++){
    int j = (start + i) % 256;
    if(pool[j].p){
      free(pool[j].p);
      pool[j].p = 0;
      pool[j].sz = 0;
      return;
    }
  }
}

int
main(int argc, char *argv[])
{
  if(argc >= 2){
    initial_seed = atoi(argv[1]);
    seed = initial_seed;
  }

  int iterations = 5000;
  if(argc >= 3)
    iterations = atoi(argv[2]);

  for(int i = 0; i < 256; i++) pool[i].p = 0;

  for(int i = 0; i < iterations; i++){
    if((xorshift32() & 1) == 0) do_alloc(); else do_free();
    if(i % 1024 == 0) printf("slabfuzz: iter %d\n", i);
  }

  // cleanup
  for(int i = 0; i < 256; i++) if(pool[i].p) free(pool[i].p);
  printf("slabfuzz: done (seed=%d, iters=%d)\n", initial_seed, iterations);
  exit(0);
}


