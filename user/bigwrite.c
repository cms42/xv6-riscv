#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"
#include "kernel/fcntl.h"

int
main(void)
{
  int fd = open("big", O_CREATE | O_WRONLY);
  if (fd < 0) {
    printf("bigwrite: open failed\n");
    exit(1);
  }

  static char buf[1024];
  // Write 3000 blocks (3MB).
  // Direct: 10
  // Single: 256
  // Double: starts at 266.
  // 3000 blocks will use ~2734 blocks in double indirect.
  // 2734 / 256 = 10 double indirect blocks used.
  for (int i = 0; i < 3000; i++) {
    *(int*)buf = i; // Write index into buffer for verification
    if (write(fd, buf, sizeof(buf)) != sizeof(buf)) {
      printf("bigwrite: write failed at i=%d\n", i);
      exit(1);
    }
  }

  close(fd);

  // Verify
  fd = open("big", O_RDONLY);
  if (fd < 0) {
    printf("bigwrite: open failed for read\n");
    exit(1);
  }

  for (int i = 0; i < 3000; i++) {
    if (read(fd, buf, sizeof(buf)) != sizeof(buf)) {
      printf("bigwrite: read failed at i=%d\n", i);
      exit(1);
    }
    if (*(int*)buf != i) {
      printf("bigwrite: data mismatch at i=%d\n", i);
      exit(1);
    }
  }
  close(fd);

  printf("bigwrite: ok\n");
  exit(0);
}
