#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

static void
die(const char *msg)
{
  printf("slabtest: %s\n", msg);
  exit(1);
}

static void
test_pipes(void)
{
  int fds[2];
  int created = 0;
  // Create as many pipes as possible up to a cap
  for(int i = 0; i < 256; i++){
    if(pipe(fds) < 0){
      break;
    }
    // Immediately close to churn small-object alloc/free
    close(fds[0]);
    close(fds[1]);
    created++;
  }
  if(created == 0)
    die("could not create any pipe");
}

static void
test_exec_small_args(void)
{
  // Spawn a child that execs echo with small args
  int pid = fork();
  if(pid < 0) die("fork failed");
  if(pid == 0){
    char *argv[20];
    argv[0] = "echo";
    for(int i = 1; i < 19; i++){
      // Small varying strings
      char *s = malloc(16);
      if(!s) exit(1);
      for(int j = 0; j < 15; j++) s[j] = 'a' + (i + j) % 26;
      s[15] = 0;
      argv[i] = s;
    }
    argv[19] = 0;
    exec("echo", argv);
    // If exec fails
    exit(1);
  }
  int st = 0;
  if(wait(&st) < 0 || st != 0) die("exec small args failed");
}

static void
test_exec_large_arg(void)
{
  int pid = fork();
  if(pid < 0) die("fork failed");
  if(pid == 0){
    char *big = malloc(1000);
    if(!big) exit(1);
    for(int i = 0; i < 999; i++) big[i] = 'X';
    big[999] = 0;
    char *argv[3];
    argv[0] = "echo";
    argv[1] = big;
    argv[2] = 0;
    exec("echo", argv);
    exit(1);
  }
  int st = 0;
  if(wait(&st) < 0 || st != 0) die("exec large arg failed");
}

int
main(int argc, char *argv[])
{
  test_pipes();
  test_exec_small_args();
  test_exec_large_arg();
  printf("slabtest: OK\n");
  exit(0);
}


