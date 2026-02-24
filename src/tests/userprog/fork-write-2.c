#include <syscall.h>
#include <string.h>
#include "tests/lib.h"
#include "tests/main.h"

void test_main(void) {
  int handle;
  size_t byte_cnt;
  CHECK(create("test.txt", 100), "create \"test.txt\"");
  CHECK((handle = open("test.txt")) > 1, "open \"test.txt\"");

  char *str1 = "abcdefg";
  char *str2 = "hijklmno";
  char *str3 = "pqrstu";

  pid_t pid = fork();
  if (pid < 0) {
    fail("fork returned %d", pid);
  } else if (pid == 0) {  // child process
    pid_t pid_2 = fork();

    if (pid_2 < 0) {
        fail("fork returned %d", pid);
    } else if (pid_2 == 0) {
        byte_cnt = write(handle, str1, strlen(str1));
        if (byte_cnt != strlen(str1)) {
            fail("write() returned %d instead of %zu", byte_cnt, strlen(str1));
        }
        seek(handle, 2);
        close(handle);
    } else {
        wait(pid_2);
        byte_cnt = write(handle, str2, strlen(str2));
        if (byte_cnt != strlen(str2)) {
            fail("write() returned %d instead of %zu", byte_cnt, strlen(str2));
        }
        seek(handle, 3);
        char buffer[100];
        byte_cnt = read(handle, buffer, 100);
        buffer[byte_cnt] = '\0';
        msg("%s", buffer);

        seek(handle, 8);
        close(handle);
    }
  } else { // parent process
    wait(pid);
    byte_cnt = write(handle, str3, strlen(str3));
    if (byte_cnt != strlen(str3) ) {
        fail("write() returned %d instead of %zu", byte_cnt, strlen(str3));
    }

    seek(handle, 0);
    char buffer[100];
    byte_cnt = read(handle, buffer, 100);
    buffer[byte_cnt] = '\0';
    msg("%s", buffer);
    close(handle);
  }
}