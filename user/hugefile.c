#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"
#include "kernel/fcntl.h"

int
main(void)
{
  printf("hugefile: starting...\n");
  int fd = open("huge", O_CREATE | O_WRONLY);
  if (fd < 0) {
    printf("hugefile: open failed\n");
    exit(1);
  }

  static char buf[1024];
  // Direct: 10
  // Single: 256
  // Double: 65536
  // Total: 65802
  // We need to write more than 65802 blocks to use triple indirect.
  int N = 65802 + 10; 

  for (int i = 0; i < N; i++) {
    *(int*)buf = i; 
    if (write(fd, buf, sizeof(buf)) != sizeof(buf)) {
      printf("hugefile: write failed at i=%d\n", i);
      exit(1);
    }
    if (i % 1000 == 0) {
      printf("hugefile: wrote %d blocks\n", i);
    }
  }

  close(fd);

  printf("hugefile: write done. verifying...\n");

  fd = open("huge", O_RDONLY);
  if (fd < 0) {
    printf("hugefile: open failed for read\n");
    exit(1);
  }

  for (int i = 0; i < N; i++) {
    if (read(fd, buf, sizeof(buf)) != sizeof(buf)) {
      printf("hugefile: read failed at i=%d\n", i);
      exit(1);
    }
    if (*(int*)buf != i) {
      printf("hugefile: data mismatch at i=%d\n", i);
      exit(1);
    }
    if (i % 1000 == 0) {
      printf("hugefile: verified %d blocks\n", i);
    }
  }
  close(fd);

  printf("hugefile: ok\n");
  exit(0);
}
