#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"
#include "kernel/fcntl.h"

int
main(void)
{
  char name[] = "this_is_a_very_very_long_filename_for_xv6_test_0123456789"; // 59 chars
  int fd = open(name, O_CREATE | O_WRONLY);
  if (fd < 0) {
    printf("longnametest: open failed\n");
    exit(1);
  }
  if(write(fd, "ok", 2) != 2) {
      printf("longnametest: write failed\n");
      exit(1);
  }
  close(fd);

  fd = open(name, O_RDONLY);
  if (fd < 0) {
    printf("longnametest: reopen failed\n");
    exit(1);
  }
  char buf[3] = {0};
  if(read(fd, buf, 2) != 2) {
      printf("longnametest: read failed\n");
      exit(1);
  }
  close(fd);

  if (strcmp(buf, "ok") != 0) {
    printf("longnametest: content mismatch %s\n", buf);
    exit(1);
  }

  // Test unlink
  if (unlink(name) < 0) {
    printf("longnametest: unlink failed\n");
    exit(1);
  }

  // Verify unlink
  fd = open(name, O_RDONLY);
  if (fd >= 0) {
    printf("longnametest: file still exists after unlink\n");
    close(fd);
    exit(1);
  }

  // Mixed length test
  char *shortname = "short";
  char *longname2 = "another_very_long_filename_to_test_mixed_lengths_in_directory"; // 61 chars

  int fd1 = open(shortname, O_CREATE | O_WRONLY);
  if(fd1 < 0) exit(1);
  close(fd1);

  int fd2 = open(longname2, O_CREATE | O_WRONLY);
  if(fd2 < 0) exit(1);
  close(fd2);

  // Read back
  fd1 = open(shortname, O_RDONLY);
  if(fd1 < 0) { printf("longnametest: shortname lost\n"); exit(1); }
  close(fd1);

  fd2 = open(longname2, O_RDONLY);
  if(fd2 < 0) { printf("longnametest: longname2 lost\n"); exit(1); }
  close(fd2);

  unlink(shortname);
  unlink(longname2);

  printf("longnametest: ok\n");
  exit(0);
}
