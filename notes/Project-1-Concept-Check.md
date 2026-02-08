# Project-1: Concept Check

The following are conceptual questions meant to be answered in your design document. You won’t need to write any code for these questions, but you may need to read and reference some.

1. Take a look at the Project User Programs test suite in `src/tests/userprog`. Some of the test cases will intentionally provide invalid pointers as syscall arguments, in order to test whether your implementation safely handles the reading and writing of user process memory. Identify a test case that uses an **invalid** stack pointer (`%esp`) when making a syscall. Provide the name of the test and explain how the test works. Your explanation should be very specific (i.e. use line numbers and the actual names of variables when explaining the test case).

`child-bad.c`

```c
void test_main(void) {
    asm volatile("movl $0x20101234, %esp; int $0x30");
    fail("should have exited with -1");
}
```

2. Please identify a test case that uses a **valid** stack pointer when making a syscall, but the stack pointer is too close to a page boundary leading to some of the syscall arguments being located in invalid memory. Provide the name of the test and explain how the test works. Your explanation should be very specific (i.e. use line numbers and the actual names of variables when explaining the test case).

`exec-bound-2.c`

```c
void test_main(void) {
    char* p = get_bad_boundary() - 5;
    *((int*)p) = SYS_EXEC;
    p[4] = '!';

    /* Invoke the system call. */
    asm volatile("movl %0, %%esp; int $0x30" : : "g"(p));
    fail("should have killed process");
}
```

3. Identify **one** part of the project requirements which is **not** fully tested by the existing test suite. Provide the name of the test and explain how the test works. Explain what kind of test needs to be added to the test suite, in order to provide coverage for that part of the project.

`fork-write.c`

```c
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
            close(handle);
        } else {
            wait(pid_2);
            byte_cnt = write(handle, str2, strlen(str2));
            if (byte_cnt != strlen(str2)) {
                fail("write() returned %d instead of %zu", byte_cnt, strlen(str2));
            }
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
        msg(buffer);
        close(handle);

        CHECK((handle = open("test.txt")) > 1, "open \"test.txt\"");
        byte_cnt = read(handle, buffer, 100);
        buffer[byte_cnt] = '\0';
        msg(buffer);
        close(handle);
    }
}
```

`fork-write-2.c`

```c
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
            msg(buffer);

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
        msg(buffer);
        close(handle);
    }
}
```

