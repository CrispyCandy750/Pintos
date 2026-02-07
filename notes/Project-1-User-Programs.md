# Project 1: User Programs

## Argument Passing

### Analysis

这是如下的内容

在创建进程的时候，首先需要执行`process_execute(char*)`，在这个函数中创建新的进程

```c
/* Starts a new thread running a user program loaded from
   FILENAME.  The new thread may be scheduled (and may even exit)
   before process_execute() returns.  Returns the new process's
   process id, or TID_ERROR if the thread cannot be created. */
pid_t process_execute(const char* file_name) {
    char* fn_copy;
    tid_t tid;

    sema_init(&temporary, 0);
    /* Make a copy of FILE_NAME.
     Otherwise there's a race between the caller and load(). */
    fn_copy = palloc_get_page(0);
    if (fn_copy == NULL)
        return TID_ERROR;
    strlcpy(fn_copy, file_name, PGSIZE);

    /* Create a new thread to execute FILE_NAME. */
    tid = thread_create(file_name, PRI_DEFAULT, start_process, fn_copy);
    if (tid == TID_ERROR)
        palloc_free_page(fn_copy);
    return tid;
}
```

- 原先的参数是`file_name`，因为只有一个参数，但是现在的任务要求实现多个参数，此时参数不再是`file_name`，而是`command_line`

```c
pid_t process_execute(const char* command_line);
```

- `thread_create`的第一个参数是`file_name`，但是现在`process_execute`的参数是完整的`command_line`，包括后面的flags，因此直接传入不大合适，因此需要在此之前(在`process_execute`之内)将`command_line`分开，其中第一个参数是`file_name`
    - thread的name一般是文件名，不包括选项，可以重复的
- 在`thread_create`被调用后面有创建失败的释放内存的函数，自己在实现的时候也要对这里进行修改

如下是`thread_create()`的内容

```c
tid_t thread_create(const char* name, int priority, thread_func* function, void* aux) {
	// ...

    /* Allocate thread. */
	// ...

    /* Initialize thread. */
	// ...

    /* Stack frame for kernel_thread(). */
    kf = alloc_frame(t, sizeof *kf);
    kf->eip = NULL;
    kf->function = function;
    kf->aux = aux;

    /* Stack frame for switch_entry(). */
    ef = alloc_frame(t, sizeof *ef);
    ef->eip = (void (*)(void))kernel_thread;

    /* Stack frame for switch_threads(). */
	// ...

    /* Add to run queue. */
    thread_unblock(t);

    return tid;
}
```

- 在`thread_create()`内部的最后，会将tcb放在就绪队列中，等待程序被调度后执行
- 值得注意的是，这个函数的最后一个参数是`void* aux`，并且将其存在了`kernel frame`中: `kf->aux = aux`

当程序被调度之后，后续执行的函数为

```c
/* A thread function that loads a user process and starts it running. */
static void start_process(void* file_name_);
```

- 其功能在注释中已经标明了
- 在Proj0中，就是在`start_process()`中将参数存放在了栈上，因此这里也是在这个地方
- 初始文件的参数类型也是`void* file_name_`
    - 不难想象，这是因为最初接受的命令就是一个文件，因此直接将文件名传递过来了
    - 并且`void*`的类型也表明了这可能是前面的aux(经过测试可知确实如此)
    - `void*`的数据流为`thread_create(..., ..., ..., void* aux)` → `kf->aux = aux` → `start_process(void*)`

并且在`start_process()`中要进行加载load，加载的参数也是`file_name`，这里一定是不能包括后续的flag的(深入`load()`可以看到)

```c
/* Initialize interrupt frame and load executable. */
if (success) {
    memset(&if_, 0, sizeof if_);
    if_.gs = if_.fs = if_.es = if_.ds = if_.ss = SEL_UDSEG;
    if_.cs = SEL_UCSEG;
    if_.eflags = FLAG_IF | FLAG_MBS;
    success = load(file_name, &if_.eip, &if_.esp);
}
```

### Solution Approach

由此可以得到解题思路

- 在`process_execute(char*)`中将command_line给划分为多个words，并由此得到`file_name`
    - 最好就在`process_execute()`中分好，因为在这里就需要得到`file_name`
- 然后将分好的words传给`create_thread()`的最后一个参数aux，传到`start_process()`
- 最后在`start_process()`中将参数放在栈上
- 而由于这些word是有多个的，保存在`char**`中，并且还需要数字计数，至少有两个参数，而`aux`或者`start_process()`的参数一个，可以想到用结构体来保存

### Solution

如下是最终的结果

- 如下是保存划分结果的结构体

```c
typedef struct {
    int argc;
    char **argv;
} argv_t;

/* Free the memory of argv. */
static void free_argv_t(argv_t* argv, int allocated_argc) {
    for (int i = 0; i < allocated_argc; i++)
        free(argv->argv[i]);
    free(argv->argv);
    free(argv);
}
```

- `process_execute()`的修改

```c
pid_t process_execute(const char* command_line) {

    argv_t *argv;
    tid_t tid;
    sema_init(&temporary, 0);

    // Split the argv from the initial command line.
    argv = split_command_line(command_line);
    if (argv == NULL)
        return TID_ERROR;

    /* Create a new thread to execute FILE_NAME. */
    tid = thread_create(argv->argv[0], PRI_DEFAULT, start_process, argv);

    if (tid == TID_ERROR) 
        free_argv_t(argv, argv->argc);

    return tid;
}
```

`split_command_line()`的实现如下，其思路为

- 首先遍历一遍`command_line`，得到`argc`
- 然后再遍历一次`command_line`，提取出`argc`个`argv`
- 这里需要遍历两次，因为知道argc之后才能知道`char**`要分配多大的空间 (当然可以直接分配很大的char**，但是我认为那样的实现不是很好，并且`command_line`的长度一般来说不算长，遍历两次对性能影响不大)

```c
/* Splits the command line. */
static argv_t* split_command_line(const char* command_line) {
    argv_t *argv = (argv_t*) malloc (sizeof(argv_t));
    if (argv == NULL)
        return NULL;
    argv->argc = 0;

    // Iterate command line once to get the argc.
    const char *p = command_line;
    do {
        while (isspace(*p)) p++;  // skip the space
        while (!isspace(*p) && *p != '\0') p++;  // iterate the word
        argv->argc++;
    } while (*p != '\0');

    // Iterate command line to split the agrv
    p = command_line;
    const char *start;
    int i = 0, argv_len;

    argv->argv = (char**) malloc (sizeof(char*) * (argv->argc + 1));
    if (argv->argv == NULL) {
        free(argv);
        return NULL;
    }

    do {
        while (isspace(*p)) p++;
        start = p;
        while (!isspace(*p) && *p != '\0') p++;
        argv_len = p - start;
        argv->argv[i] = (char*) malloc (sizeof(char) * (argv_len + 1));

        if (argv->argv[i] == NULL) {
            free_argv_t(argv, i);
            return NULL;
        }

        memcpy(argv->argv[i], start, sizeof(char) * argv_len);
        argv->argv[i][argv_len] = '\0';
        i++;
    } while (*p != '\0');
    argv->argv[argv->argc] = NULL;

    return argv;
}
```

然后是在`start_execute()`中将参数放在stack上

```c
/* A thread function that loads a user process and starts it
   running. */
static void start_process(void* argv_) {
    argv_t *argv = (argv_t*) argv_;
    char* file_name = argv->argv[0];
    struct thread* t = thread_current();
    struct intr_frame if_;
    bool success, pcb_success;

    /* Allocate process control block */
	// ...

    /* Initialize process control block */
	// ...

    /* Initialize interrupt frame and load executable. */
    if (success) {
        memset(&if_, 0, sizeof if_);
        if_.gs = if_.fs = if_.es = if_.ds = if_.ss = SEL_UDSEG;
        if_.cs = SEL_UCSEG;
        if_.eflags = FLAG_IF | FLAG_MBS;
        success = load(file_name, &if_.eip, &if_.esp);
    }

    if (success) {
        success = pass_the_args_for_start(argv, &(if_.esp));
    }

	// ...

    /* Clean up. Exit on failure or jump to userspace */
    free_argv_t(argv, argv->argc);

	// ...
}
```

如下是`pass_the_args_for_start`的实现

```c
/* Pass the arguments from argv_ to the start_() on the stack. */
static bool pass_the_args_for_start(argv_t* argv_, void **esp) {
    int argc = argv_->argc;
    int argv_len[argc], total_argv_len = 0, i;
    char **argv_val = argv_->argv;

    for (i = 0; i < argc; i++) {
        argv_len[i] = strlen(argv_val[i]) + 1;
        total_argv_len += argv_len[i];
    }

    // arg_space is meaningful space: int for argc, char** for argv, char* for argv[0] and argv[1]
    int arg_space = sizeof(int) + sizeof(char**) + sizeof(char*) * (argc + 1) + (total_argv_len);
    int stack_align_space = 0x10 - (arg_space % 0x10);
    *((uint8_t**)esp) -= (arg_space + stack_align_space);

    // set argc and argv
    *(int*)*(esp) = argc;
    char** argv = ((char**)*(esp)) + 2;
    *(((char***)*(esp)) + 1) = argv;

    // set the stack-align space to zero.
    uint8_t* stack_align_bottom = (uint8_t*)(argv + argc + 1);
    memset(stack_align_bottom, 0, sizeof(char) * stack_align_space);

    // Copy the argv_value to the stack and set the argv array on the stack.
    i = 0;
    argv[0] = (char*)(stack_align_bottom + stack_align_space);
    do {
        memcpy(argv[i], argv_val[i], sizeof(char) * (argv_len[i] + 1));
        argv[i + 1] = argv[i] + argv_len[i];
        i++;
    } while (i < argc);
    argv[argc] = NULL;

    (*(int**)esp) -= 1; // Reserve an unit for return address;
    return true;
}
```

### Optimization

这里可以优化的是，用于解析命令行生成参数的最好是子进程，父进程只需要将命令行传给子进程即可，解析分解的任务由子进程来完成，这样可以提高并发性和解耦性

但是在process_execute()中就需要用到file_name，也就是需要解析命令行，因此这里仍然保留在process_execute中进行解析命令行为argv

## Process Control Syscalls

在实现或回顾后续的系统调用，可以先查看关于Proj1的Summary，其中分析了整个系统调用的执行流程，后续的笔记都是在此基础之上写的

### safely read and write user memory

具体的要求在文档中：

To implement syscalls, you first need a way to safely read and write memory that’s in a user process’s virtual address space. The syscall arguments are located on the user process’s stack, right above the user process’s stack pointer. You are not allowed to have the kernel crash while trying to dereference an invalid or null pointer. For example, if the stack pointer is invalid when a user program makes a syscall, the kernel ought not crash when trying to read syscall arguments from the stack. Additionally, some syscall arguments are pointers to buffers inside the user process’s address space. Those buffer pointers could be invalid as well.

Try to avoid writing large amounts of repetitive code for implementing system calls. Each system call argument, whether an integer or a pointer, takes up 4 bytes on the stack. You should be able to take advantage of this to avoid writing much near-identical code for retrieving each system call’s arguments from the stack.

You will need to gracefully handle cases where a syscall cannot be completed due to invalid memory access including null pointers, invalid pointers (e.g. pointing to unmapped memory), and illegal pointers (e.g. pointing to kernel memory). Beware: a 4-byte memory region (e.g. a 32-bit integer) may consist of 2 bytes of valid memory and 2 bytes of invalid memory, if the memory lies on a page boundary. You should handle these cases by terminating the user process. **We recommend testing this part of your code before implementing any other system call functionality**. See [Accessing User Memory](https://cs162.org/static/proj/pintos-docs/docs/userprog/accessing-user-mem/) and [Syscalls](https://cs162.org/static/proj/pintos-docs/docs/userprog/syscalls/) for more information.

比较典型的测试样例如下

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

这里不是执行系统调用，而是直接执行访管指令，当然这是被允许的，但是一般编程的时候不这么做

```c
void test_main(void) {
    char* p = get_bad_boundary() - 1;
    *p = 'a';
    exec(p);
    fail("should have killed process");
}
```

```c
void test_main(void) { wait(exec(copy_string_across_boundary("child-args arg1 arg2"))); }
```

在[Accessing User Memory](https://cs162.org/static/proj/pintos-docs/docs/userprog/accessing-user-mem/)中提供了一些方法，这里选择采用pte来判断非法访问的问题

如下是提供的两个函数，在访问用户的参数的时候需要使用这两个方法

```c
/**
 * @brief Reads a byte at user virtual address UADDR.
 * @param uaddr must be below PHYS_BASE.
 * @returns the byte value if successful, -1 if a segfault occurred.
 */
static int get_user(const uint8_t *uaddr) {
    int result;
    asm ("movl $1f, %0; movzbl %1, %0; 1:"
         : "=&a" (result) : "m" (*uaddr));
    return result;
} 

/**
 * @brief Writes BYTE to user address UDST.
 * @param udst must be below PHYS_BASE.
 * @returns true if successful, false if a segfault occurred.
 */
static bool put_user(uint8_t *udst, uint8_t byte) {
    int error_code;
    asm ("movl $1f, %0; movb %b2, %1; 1:"
         : "=&a" (error_code), "=m" (*udst) : "q" (byte));
    return error_code != -1;
}
```

这两个函数采用汇编指令来访问，如果访问错误，那么会将结果保存在result和error_code中。但是要保证地址是合法的，并且要设置page_fault的处理是将返回值设置为-1

因此对其进行了如下的封装：

首先判断地址的合法性

```c
/**
 * @returns the byte from the user space, -1 if the addr is illegal.
 */
static int get_user_byte(const uint8_t* addr) {
    if (addr == NULL || !is_user_vaddr(addr)) return -1;
    return get_user(addr);
}

/**
 * @brief Writes BYTE to user address UDST.
 * @returns true if successful, false if a segfault occurred.
 */
static bool put_user_byte(uint8_t* addr, uint8_t byte) {
    if (addr == NULL || !is_user_vaddr(addr)) return false;
    return put_user(addr, byte);
}
```

在这两个函数中，首先需要判断地址是否合法：`addr == NULL || !is_user_vaddr(addr)`

并且需要修改在page_fault的处理

```c
/* Handler for an exception (probably) caused by a user process. */
static void kill(struct intr_frame* f) {
    switch (f->cs) {
        case SEL_UCSEG:
            /* User's code segment, so it's a user exception, as we
         expected.  Kill the user process.  */
            // ...
        case SEL_KCSEG:
            /* Kernel's code segment, which indicates a kernel bug.
         Kernel code shouldn't throw exceptions.  (Page faults
         may cause kernel exceptions--but they shouldn't arrive
         here.)  Panic the kernel to make the point.  */
            // intr_dump_frame(f);
            // PANIC("Kernel bug - unexpected interrupt in kernel");
            f->eip = (void (*)(void)) f->eax;
            f->eax = 0xffffffff;
            return;

        default:
            /* Some other code segment? Shouldn't happen. Panic the kernel. */
            // ...
    }
}
```

最后就是，根据题目要求，主要有两种内容是需要注意的

- 首先是每次读取的都是32b，这32b涉及4 bytes，也就是4个地址，每个地址都有可能出错，因此专门设计了一个方法，来读取4个bytes，然后将整个uint32返回

```c
/**
 * @returns the uint32 from the user space
 * @exception if the space is illegal, exit with -1 immediately.
 */
static uint32_t get_user_uint32(const uint32_t* addr) {
    int n = sizeof(uint32_t) / sizeof(uint8_t), temp;
    uint8_t uint32[n];
    uint8_t* p = (uint8_t*) addr;
    for (int i = 0; i < n; i++) {
        temp = get_user_byte(p++);
        if (temp == -1)
            syscall_exit_handler(EXEC_FAILURE);
        uint32[i] = (uint8_t) temp;
    }
    return ((uint32_t*) uint32)[0];
}
```

这里将4个bytes读到一个`uint8_t[4]`，然后将其整合成一个`uint32_t`返回

- 另一个就是对于字符串的读写，在args中仅仅有字符串的首地址，首地址可以使用`get_user_uint32`读取，但是这并不意味着整个字符串都是有效的，这里需要整个用户提供的字符串逐一复制到内核区中

```c
/**
 * @returns the length of string in user space. If a space is invalid or not allocated, returns -1.
 */
static unsigned user_strlen(const char* ubuffer) {
    if (ubuffer == NULL) return -1;
    const uint8_t* s;
    int len = 0, user_byte;
    for (s = (uint8_t*) ubuffer, len = 0; (user_byte = get_user_byte(s++)) != -1 && (char) user_byte != '\0'; len++);
    if (user_byte == -1)
        return -1;
    return len;
}

/**
 * @returns the copy string of ubuffer.
 */
static char* copy_user_str(const char* ubuffer) {
    int len = user_strlen(ubuffer);
    if (len == -1) return NULL;

    char* kbuffer = (char*) malloc (sizeof(char) * (len + 1));
    if (kbuffer == NULL) return NULL;

    memcpy(kbuffer, ubuffer, len);
    kbuffer[len] = 0;

    return kbuffer;
}
```

然后再写的时候，也是都是在内核区中进行操作，最后再统一写到用户区中

如下也是为其编写的函数

```c
/**
 * @brief copy the content in ksrc to the udest.
 * @returns true if the copy is successful, false otherwise.
 */
static bool copy_to_user(uint8_t *udest, const uint8_t *ksrc, unsigned size) {
    for (unsigned i = 0; i < size; i++)
        if (!put_user_byte(&udest[i], ksrc[i]))
            return false;
    return true;
}
```

核心思路是所有的检测都是在系统调用的开始进行的，在整个处理过程中不用担心，最后回到用户态的时候再写回到用户区

### Practice & Halt

Practice和halt的需求是很简单的，只是提供系统的调用

```c
switch (syscall_number) {
    case SYS_PRACTICE: f->eax = syscall_practice_handler(args); break;
    case SYS_HALT: syscall_halt_handler(); break;
        // ...
}
```

```c
static int syscall_practice_handler(uint32_t* args) { return ((int) get_user_uint32(&args[1])) + 1; }

static void syscall_halt_handler(void) { shutdown(); }
```

### exec

exec的执行流程是比较复杂的，如下是涉及的要求

- Runs the executable whose name is given in `cmd_line`, passing any given arguments, and returns the new process’s program id (`pid`). If the program cannot load or run *for any reason*, return -1. Thus, the parent process cannot return from a call to `exec` until it knows whether the child process successfully loaded its executable. You must use appropriate synchronization to ensure this.

```c
static int syscall_exec_handler(uint32_t* args) {

    /* ucmd_line is the cmd_line in user space. */
    char *ucmd_line = (char*) get_user_uint32(&args[1]);
    /* ucmd_line is the cmd_line in kernel space. */
    char *kcmd_line = copy_user_str(ucmd_line);
    if (kcmd_line == NULL)
        syscall_exit_handler(EXEC_FAILURE);

    pid_t child_pid = process_execute(kcmd_line);

    free(kcmd_line);

    return child_pid;
}
```

真正实现逻辑的是`process_execute`的执行逻辑

> 关于程序执行的过程，已经在Project1-Summary中总结过了

根据要求，这里最关键的内容就是在caller创建了子线程之后，不能够立即返回，而是需要等待子进程加载之后才能返回，很显然，这里需要信号量来实现。

因此，在创建进程时候的aux，不仅仅是之前的参数了，还要包含一个信号量的内容，如下是这个aux的结构

```c
typedef struct {
    argv_t* argv_;
    bool* load_success;
    struct semaphore sema;
} process_aux_t;
```

然后在process_execute最初的步骤如下(如下是最初的代码，后面会进行整改的)

```c
pid_t process_execute(const char* command_line) {

    argv_t *argv;
    tid_t tid;
    process_aux_t* process_aux;
    process_aux_init(&process_aux);
    if (process_aux == NULL) return TID_ERROR;

    // sema_init only once
    if (!is_sema_init) {
        sema_init(&temporary, 0);
        is_sema_init = true;
    }

    // Split the argv from the initial command line.
    argv = split_command_line(command_line);
    if (argv == NULL)
        return TID_ERROR;
    process_aux->argv_ = argv;

    bool load_success = true;
    process_aux->load_success = &load_success;
    /* Create a new thread to execute FILE_NAME. */
    tid = thread_create(argv->argv[0], PRI_DEFAULT, start_process, process_aux);

    if (tid == TID_ERROR) {
        free(process_aux);
    } else {
        sema_down(&(process_aux->sema)); // Wait the child process loads its executable
        if (!load_success) {  // Failed to load
            tid = TID_ERROR;
        }
    }

    return tid;
}
```

其中主要的步骤分为三步

1. 创建process_aux，包括解析参数，初始化信号量等等
2. 使用thread_create来创建新的线程，包括传入process_aux
3. 后续通过sema_down()来同步，并通过`load_success`来读取加载的情况

> 当然，这个代码还很冗余，后续还会重新调整

### wait

wait的要求如下

```c
int wait (pid_t pid)
```

Waits for a child process `pid` and retrieves the child’s exit status. If `pid` is still alive, waits until it terminates. Then, returns the status that `pid` passed to exit. If `pid` did not call `exit` but was terminated by the kernel (e.g. killed due to an exception), `wait` must return `-1`. It is perfectly legal for a parent process to wait for child processes that have already terminated by the time the parent calls wait, but the kernel must still allow the parent to retrieve its child’s exit status, or learn that the child was terminated by the kernel.

`wait` must fail and return `-1` immediately if any of the following conditions are true:

- `pid` does not refer to a direct child of the calling process. `pid` is a direct child of the calling process if and only if the calling process received `pid` as a return value from a successful call to `exec`. Note that children are not inherited: if A spawns child B and B spawns child process C, then A cannot wait for C, even if B is dead. A call to `wait(C)` by process A must fail. Similarly, orphaned processes are not assigned to a new parent if their parent process exits before they do.
- The process that calls `wait` has already called `wait` on `pid`. That is, a process may wait for any given child at most once.

Processes may spawn any number of children, wait for them in any order, and may even exit without having waited for some or all of their children. Your design should consider all the ways in which waits can occur. All of a process’s resources, including its `struct thread`, must be freed whether its parent ever waits for it or not, and regardless of whether the child exits before or after its parent.

You must ensure that Pintos does not terminate until the initial process exits. The supplied Pintos code tries to do this by calling the `process_wait` function in `userprog/process.c` from the `main` function in `threads/init.c`. We suggest that you implement the `process_wait` function in `userprog/process.c` according to the docstring and then implement `wait` in terms of `process_wait`.

**Implementing wait requires considerably more work than the other syscalls.**

分析后主要的内容如下

1. 每个进程对于每一个子进程都要有一个能够获取退出信号的结构，子进程在退出的时候通过这个结构传送exit_code，而父进程在wait的时候通过这个结构来获取exit_code
    - 二者之间有同步关系，因此需要一个信号量来实现同步
    - 父进程和子进程的退出是有先后关系的，而这个结构最终一定要删除的，这样就出现了问题：如果父进程先退出，那么子进程要删除这个结构，如果子进程先退出，那么父进程要删除这个结构。一定要保证后退出的删除这个结构，这里参照了在Discussion中给出的shared_data的结构，设置一个ref_cnt，当ref_cnt == 0的时候删除这个结构。并且ref_cnt的增减是需要lock来保护的
2. 这个结构需要通过一个id来标识，这里用tid来标识
3. 父进程需要保存所有这样的结构，因此可以用一个list来保存结构
4. wait只能对一个子进程的tid实现一次

因此思路如下

1. 与上述的exec的load时一样，这里也要有一个数据和信号量的组合，因此将两个结构都整合为了一个统一的结构体，最初的设想是专门用于process.c中的，但是后来抽出来，作为一个通用的结构

```c
typedef struct shared_data {
   int id;
   struct semaphore sema;
   void* data;
   struct list_elem elem;

   /* ref_cnt and lock for free the synched_status_t struct. */
   int ref_cnt;
   struct lock lock;
} shared_data_t;
```

> 这里的id和elem在后续又再次提取出来了，因为用于后面的open file description的时候发现，不同的id可能对应同一个shared_data
>
> ```c
> typedef struct shared_data {
>    struct semaphore sema;
>    void* data;
> 
>    /* ref_cnt and lock for free the synched_status_t struct. */
>    int ref_cnt;
>    struct lock lock;
> } shared_data_t;
> 
> typedef struct {
>    int id;
>    shared_data_t *shared_data;
>    struct list_elem elem;
> } shared_data_list_elem_t;
> ```

然后设计read和write的函数，其中就包含了信号量了

```c
void* read_shared_data(shared_data_t* shared_data) {
    sema_down(&shared_data->sema);
    void* data = shared_data->data;
    try_to_free_shared_data(shared_data);
    return data;
}

void write_shared_data(shared_data_t* shared_data, void* data) {
    shared_data->data = data;
    sema_up(&shared_data->sema);
    try_to_free_shared_data(shared_data);
}

bool try_to_free_shared_data(shared_data_t* shared_data) {
    if (shared_data == NULL) return false;
    lock_acquire(&shared_data->lock);
    shared_data->ref_cnt--;
    int ref_cnt = shared_data->ref_cnt;
    lock_release(&shared_data->lock);
    if (ref_cnt == 0) {
        free(shared_data);
        return true;
    }
    return false;
}
```

struct process需要有一个list来保存这个结构

```c
struct process {
  /* Owned by process.c. */
  uint32_t* pagedir;          /* Page directory. */
  char process_name[16];      /* Name of the main thread */
  struct thread* main_thread; /* Pointer to main thread */
  struct list child_status_list;  /* The exit status of child processes. */
};
```

```c
typedef struct {
    argv_t* argv_;
    shared_data_t *load_status;
    shared_data_t *exit_status;
} process_exec_aux_t;
```

然后process_execute的结构整合为如下，仍然是分为三个步骤

```c
pid_t process_execute(const char* cmd_line) {

  tid_t tid;

  /* Prepare the execute aux for new process. */

  // Split the argv from the initial command line.
  argv_t *argv = split_command_line(cmd_line);
  if (argv == NULL) return TID_ERROR;

  process_exec_aux_t* process_exec_aux = new_process_exec_aux(argv);
  if (process_exec_aux == NULL) {
    free_argv_t(argv);
    return TID_ERROR;
  }


  /* Create a new thread to execute FILE_NAME. */
  tid = thread_create(argv->argv[0], PRI_DEFAULT, start_process, process_exec_aux);
  /* Handle the result of loading the new process. */
  tid = handle_process_create_result(tid, process_exec_aux->load_status, process_exec_aux->exit_status);

  free_process_exec_aux_t(process_exec_aux);
  return tid;
}
```

`handle_process_create_result()`是用于获取加载的信息并由此进行后续处理的，由于后面的fork也是需要同样的逻辑，就提取出来了

```c
static tid_t handle_process_create_result(tid_t tid, shared_data_t *create_status, shared_data_t* exit_status) {

    if (tid == TID_ERROR)
        return TID_ERROR;

    if (((bool) read_shared_data(create_status)) == true) {
        list_add_shared_data(&(thread_current()->pcb->child_status_list), tid, exit_status);
    } else {
        free(exit_status);
        tid = TID_ERROR;
    }

    return tid;
}
```

这里只有在子进程加载成功的时候，才会将exit_status给放到list当中去。

然后`process_wait`的逻辑如下

```c
int process_wait(pid_t child_pid UNUSED) {
  shared_data_t* child_exit_status = list_remove_shared_data(&thread_current()->pcb->child_status_list, child_pid);
  if (child_exit_status == NULL) return -1;
  return (int) read_shared_data(child_exit_status);
}
```

这里直接remove，就能够实现只能`wait`一次的逻辑，后续再`wait`的时候得到的`child_exit_status`就是`NULL`

子进程需要在退出的时候保存这个信息（由于在子进程加载失败的情况下父进程不会将exit_status加入到list当中，因此子进程如果加载失败了不用考虑这个），一般来说只有当出现Exception或者主动调用`exit() `，或者正常返回(正常返回的时候也会调用`exit(返回值)`)

这里专门提供了一个函数来处理返回结果

```c
void handle_exit_status(int status) {
    struct thread* t = thread_current();
    write_shared_data(t->exit_status, (void*) status);
    printf("%s: exit(%d)\n", t->pcb->process_name, status);
}
```

如下是在两种情况下的处理

一个是在`exception.c`的情况

```c
static void kill(struct intr_frame* f) {
    switch (f->cs) {
        case SEL_UCSEG:
            /* User's code segment, so it's a user exception, as we
         expected.  Kill the user process.  */
            printf("%s: dying due to interrupt %#04x (%s).\n", thread_name(), f->vec_no, intr_name(f->vec_no));
            intr_dump_frame(f);
            handle_exit_status(-1);
            process_exit();
            NOT_REACHED();

        case SEL_KCSEG:
            // ...

        default:
            // ...
    }
}
```

另一种就是正常系统调用的情况

```c
static void syscall_exit_handler(int status) {
    handle_exit_status(status);
    process_exit();
}
```

最后要保证结构都被删除，在父进程退出的时候也要尝试删除这些结构

```c
void free_process(struct process* pcb) {
    if (pcb == NULL) return;
    free_all_child_status(&pcb->child_status_list);
    free_opened_files(pcb->opened_files);

    if (pcb->process_file != NULL) {
        proc_file_allow_write(pcb->process_file);
        file_close(pcb->process_file);
    }

    free(pcb);
}
```

```c
static void free_all_child_status(struct list *child_status_list) {
    while (!list_empty(child_status_list))
        try_to_free_shared_data(list_remove_first_shared_data(child_status_list));
}
```

### fork

fork的要求如下

Creates a copy of the calling process, including its file descriptors and address space. We will refer to the calling process as the *parent process* and the new process as the *child process*. Here is the list of expected behaviors:

- In the parent process, returns the new process’s program id (`pid`). The new process’s PID must be unique. If the program cannot load or run *for any reason*, return -1.
- In the child process, returns 0.
- The child process is considered a **direct child** of the calling process, according to `wait`.
- The child process has a copy of the parent’s descriptors, which reference the same underlying `struct file`. You do not need to worry about STDIN and STDOUT.

Some advice:

It is far easier to implement `exec` + `wait` first, and then build `fork` with small changes on top of these two syscalls.

When you copy over the address space, you need to learn to map a virtual address to a physical address. One good place to see is `load` + `install_page` on how Pintos initializes the process address space.

You will learn that Linux’s implementation of `fork` does not create a copy of the entire address space immediately. Refer to [copy-on-write](https://en.wikipedia.org/wiki/Copy-on-write) for more information. We do not expect you to implement this. If you have a fully working implementation with copy-on-write, please contact the instructors of the course, since we’d love to see it.

> 这里先暂且不实现copy-on-write的逻辑

fork的逻辑和Exec的逻辑是一样的，首先通过如下的样例来指导要实现什么内容

```c
void test_main(void) {
    int b = 1;

    pid_t pid = fork();
    if (pid < 0)
        fail("fork returned %d", pid);
    else if (pid == 0) {
        a++;
        b--;
        msg("Child sees a as %d", a);
        msg("Child sees b as %d", b);
    } else {
        a--;
        b++;
        wait(pid);
        msg("Parent sees a as %d", a);
        msg("Parent sees b as %d", b);
    }
}
```

有如下几个注意事项

1. 前面已经知道了如何创建新的线程，并且父进程和子进程的退出方式是不一样的
    - 父进程通过系统调用进入到intr_entry并进入到内核当中，intr_entry会保存当前的上下文到intr_frame当中，再通过intr_exit自动退出
    - 而对于exec的进程，需要自己设置intr_frame的值，然后跳转到intr_exit，根据设置的intr_frame来退出，而对于fork，是一样的情况
2. fork需要有和父进程一样的地址空间，需要复制这个内容
3. fork需要有和父进程一样的上下文，并且这个上下文是保存在intr_frame当中的，这里可以进行复制
    - 特别注意的一点是父子进程的返回值是不一样的，子进程的fork()需要返回0，这里要通过`f->eax`来设置

由此可以仿照exec的执行流程，

首先是同样需要经过thread_create来创建新的进程，只不过不是start_process了，需要自己写一个函数，并且需要创建新的aux结构

如下

```c
typedef struct {
    shared_data_t* fork_status;
    shared_data_t* exit_status;
    struct intr_frame* parent_frame;
    struct process *parent_pcb;
} process_fork_aux_t;
```

- 同样，fork也是有结果的，fork_status是用来传递保存的结果的
- `exit_status`适用于wait获取子进程返回结果的
- `parent_frame`是用于子进程来复制上下文的
- `parent_pcb`是用于设置子进程的pcb的

如下是父进程的代码

```c
static int syscall_fork_handler(struct intr_frame* f) {
    return process_fork(f);
}
```

```c
pid_t process_fork(struct intr_frame* parent_frame UNUSED) {

    tid_t tid;
    struct process* pbc = thread_current()->pcb;

    /* Prepare the aux struct for copy process. */
    process_fork_aux_t* process_fork_aux = new_process_fork_aux(parent_frame, pbc);
    if (process_fork_aux == NULL) return TID_ERROR;

    /* Create a new thread to execute FILE_NAME. */
    tid = thread_create(pbc->process_name, PRI_DEFAULT, copy_process, process_fork_aux);

    /* Handle the result of fork new process. */
    tid = handle_process_create_result(tid, process_fork_aux->fork_status, process_fork_aux->exit_status);

    free_process_fork_aux(process_fork_aux);
    return tid;
}
```

同样是三步：

1. 初始化`fork_aux`
2. 通过`thread_create()`来创建新的线程，但是这里的启动函数改为自己编写的copy_process了
3. 然后来获取创建的情况

如下是copy_process的情况

```c
/* A thread function that copys the parent process and starts it running. */
UNUSED static void copy_process(void* process_fork_aux_) {
    ASSERT(process_fork_aux_ != NULL);

    process_fork_aux_t* process_fork_aux = (process_fork_aux_t*) process_fork_aux_;
    shared_data_t* fork_status = process_fork_aux->fork_status;
    shared_data_t* exit_status = process_fork_aux->exit_status;
    struct intr_frame* parent_frame = process_fork_aux->parent_frame;
    struct process *parent_pcb = process_fork_aux->parent_pcb;

    struct thread* t = thread_current();
    struct intr_frame if_;
    bool success, pcb_success;

    /* Allocate process control block */
    // struct process* new_pcb = new_process(t->name, NULL);
    struct process* new_pcb = fork_pcb(parent_pcb);
    success = pcb_success = new_pcb != NULL;

    /* Initialize process control block */
    if (success) {
        // Ensure that timer_interrupt() -> schedule() -> process_activate() does not try to activate our uninitialized pagedir
        t->pcb = new_pcb;

        // Continue initializing the PCB as normal
        t->pcb->main_thread = t;
    }

    /* Copy the interrupt frame and copy address space. */
    if (success) {
        /* Copy over the context. */
        memcpy(&if_, parent_frame, sizeof if_);
        if_.eax = 0;  // fork() of child process returns 0;
        success = copy_user_addr_space(parent_pcb->pagedir);
        proc_file_deny_write(new_pcb->process_file);
    }

    /* Handle failure with succesful PCB malloc. Must free the PCB */
    if (!success && pcb_success) {
        // Avoid race where PCB is freed before t->pcb is set to NULL
        // If this happens, then an unfortuantely timed timer interrupt
        // can try to activate the pagedir, but it is now freed memory
        struct process* pcb_to_free = t->pcb;
        t->pcb = NULL;
        free_process(pcb_to_free);
    }

    write_shared_data(fork_status, (void*) success);
    t->exit_status = exit_status;

    if (!success) {
        thread_exit();
    }

    /* Start the user process by simulating a return from an interrupt, implemented by intr_exit (in threads/intr-stubs.S).  
     Because intr_exit takes all of its arguments on the stack in the form of a `struct intr_frame', we just point the stack pointer (%esp) to our stack frame and jump to it. */
    asm volatile("movl %0, %%esp; jmp intr_exit" : : "g"(&if_) : "memory");
    NOT_REACHED();
}
```

同样，这里也有三个关键的内容

- 设置新的pcb，这里直接采用fork_pcb来初始化

```c
static struct process *fork_pcb(struct process *pcb) {

    /* Reopen the process file. */
    if (pcb->process_file == NULL) return NULL;

    struct file* reopened_process_file = file_reopen(pcb->process_file);
    if (reopened_process_file == NULL) return NULL;

    /* Create new pcb. */
    struct process *new_pcb = new_process(pcb->process_name, reopened_process_file);
    if (new_pcb == NULL) return NULL;

    if (!fork_opened_files(new_pcb->opened_files, pcb->opened_files)) {
        file_close(reopened_process_file);
        free_process(new_pcb);
        return NULL;
    }

    return new_pcb;
}
```

其中一些内容涉及到后续的file Operation

- 另一个是设置intr_frame

```c
memcpy(&if_, parent_frame, sizeof if_);
if_.eax = 0;  // fork() of child process returns 0;
```

首先是复制parent_frame，本质上是复制上下文，在intr_exit的时候恢复现场用，这里特备要将if.eax设置为0，因为子进程的fork()的返回值是0

- 最后是要复制整个地址空间

```c
static bool copy_user_addr_space(uint32_t* parent_pd) {
    struct thread* t = thread_current();

    /* Allocate and activate page directory. */
    t->pcb->pagedir = pagedir_create();
    if (t->pcb->pagedir == NULL)
        return false;
    process_activate();

    /* Copy over the address space of parent. */
    return copy_user_addr_space_helper(t->pcb->pagedir, parent_pd);
}
```

```c
static bool copy_user_addr_space_helper(uint32_t* child_pd, uint32_t* parent_pd) {
    if (child_pd == NULL || parent_pd == NULL) return false;
    uint8_t *upage;
    uint8_t *child_kpage, *parent_kpage;
    size_t cpy_size;

    for (upage = 0x0; upage < (uint8_t*) PHYS_BASE; upage += PGSIZE) {
        parent_kpage = pagedir_get_page(parent_pd, upage);
        if (parent_kpage == NULL) continue;

        child_kpage = palloc_get_page(PAL_ZERO);
        if (child_kpage == NULL) return false;

        cpy_size = ((uint8_t*) PHYS_BASE) - upage;
        cpy_size = cpy_size > PGSIZE ? PGSIZE : cpy_size;

        memcpy(child_kpage, parent_kpage, cpy_size);

        install_page(upage, child_kpage, pagedir_is_writable(parent_pd, parent_kpage));
    }

    return true;
}
```

> 这里涉及到了pagedir的函数，可以深入学习其到底是做了什么

## File Operation Syscalls

File Operation Syscalls的实现已经有了，可以在`filesys/`中查看接口，我们要做的就是调用这些实现，提供面向用户的接口。

可以通过如下的图来理解

![image-20260130152432066](.image/image-20260130152432066.png)

项目已经提供了实现对Open File Description的操作(也就是`struct file`的结构体)，而用户面向的是file descriptor，因此我们要做的主要内容就是实现这个映射

因此在这里，我提供了proc-filesys.h的Layer，用于实现这两个层次之间的过度。

```c
#ifndef PROC_FILESYS
#define PROC_FILESYS

#include <stdbool.h>
#include "userprog/shared-data.h"
#include <list.h>

typedef struct {
    struct lock lock;
    int opened_file_cnt;
    int next_fd;
    struct list opened_file_list;
} opened_files_t;

void proc_filesys_init(void);

opened_files_t* new_opened_files(void);
void free_opened_files(opened_files_t* opened_files);
bool fork_opened_files(opened_files_t *new_opened_files, opened_files_t *old_opened_files);

bool proc_filesys_create(const char *file, unsigned initial_size);
bool proc_filesys_remove(const char *file);
int proc_filesys_open(const char *file);
int proc_filesys_filesize(int fd);
int proc_filesys_read(int fd, void *buffer, unsigned size);
int proc_filesys_write(int fd, const void *buffer, unsigned size);
void proc_filesys_seek(int fd, unsigned position);
int proc_filesys_tell(int fd);
void proc_filesys_close(int fd);


#endif /* proc-filesys.h */
```

- `syscall.c`调用的是proc-filesys的函数，而proc-filesys调用`filesys/`的库来实现真正的操作

那么如何建立这个映射呢？这里要考虑的有几点

- 每个进程有自己独立的映射，每个进程的fd是独立的，不同的进程可以有不同的fd，不同进程之间的多个fd可能对应同一个文件
- 在fork的时候，是需要复制fd的，父子进程之间的相同的fd可能指向同一个file
- 只有当一个file在没有fd指向的时候，其才会被关闭

可以想到，上述写的`shared_data`完全可以适用于这个场景，有多个进程会引用，并且不同的id指向同一个，当所有的引用都关闭时，才会释放这个结构

```c
typedef struct shared_data {
    struct semaphore sema;
    void* data;

    /* ref_cnt and lock for free the synched_status_t struct. */
    int ref_cnt;
    struct lock lock;
} shared_data_t;

typedef struct {
    int id;
    shared_data_t *shared_data;
    struct list_elem elem;
} shared_data_list_elem_t;
```

而在一个进程当中，需要有一个list的结构来记录这个映射，其中还包括其余的信息，这里都统一设计为一个结构体

```c
typedef struct {
    struct lock lock;
    int opened_file_cnt;
    int next_fd;
    struct list opened_file_list;
} opened_files_t;
```

- `lock`是用于保护list的增删改查的操作的
- `next_fd`是用于生成fd的，因为不同的进程有不同的fd，因此`next_fd`都是独立的

接下来就是实现了

### create

```c
bool create (const char *file, unsigned initial_size)
```

Creates a new file called `file` initially `initial_size` bytes in size. Returns true if successful, false otherwise. Creating a new file does not open it: opening the new file is a separate operation which would require an `open` system call.

实现如下

```c
static bool syscall_create_handler(uint32_t* args) {
    char* ufile = (char*) get_user_uint32(&args[1]);
    char* kfile = copy_user_str(ufile);
    if (kfile == NULL)
        syscall_exit_handler(EXEC_FAILURE);
    unsigned initial_size = (unsigned) get_user_uint32(&args[2]);

    bool create_result = proc_filesys_create(kfile, initial_size);
    free(kfile);
    return create_result;
}
```

```c
bool proc_filesys_create(const char *file, unsigned initial_size) {
    return filesys_create(file, initial_size);
}
```

### remove

```c
bool remove (const char *file)
```

Deletes the file named `file`. Returns true if successful, false otherwise. A file may be removed regardless of whether it is open or closed, and removing an open file does not close it. See [this section](https://cs162.org/static/proj/proj-userprog/docs/faq/syscalls/#what-happens-when-an-open-file-is-removed) of the FAQ for more details.

```c
static void syscall_close_handler(uint32_t* args) {
    int fd = get_user_uint32(&args[1]);
    proc_filesys_close(fd);
}
```

```c
void proc_filesys_close(int fd) {
    if (fd == STDOUT_FILENO || fd == STDIN_FILENO) return;
    opened_files_t *opened_files = thread_current()->pcb->opened_files;
    shared_file_t *shared_file = list_remove_shared_data(&opened_files->opened_file_list, fd);
    if (shared_file == NULL) return;
    try_to_free_shared_file(shared_file);
}
```

这里要注意STDOUT_FILENO和STDIN_FILEIN是不能关闭的

> remove这里还有一部分未实现，就是当全部file都关闭之后才能删除，这里留着后续Filesys那一节再实现

### open

```c
int open (const char *file)
```

Opens the file named `file`. Returns a nonnegative integer handle called a “file descriptor” (fd), or -1 if the file could not be opened.

File descriptors numbered 0 and 1 are reserved for the console: 0 (`STDIN_FILENO`) is standard input and 1 (`STDOUT_FILENO`) is standard output. `open` should never return either of these file descriptors, which are valid as system call arguments only as explicitly described below.

Each process has an independent set of file descriptors. File descriptors in Pintos are not inherited by child processes created by `exec`.

- 这也是上述提到的，每个进程单独生成fd

When a single file is **opened more than once**, whether by a single process or different processes, each open returns a new file descriptor. Different file descriptors for a single file are closed independently in separate calls to `close` and they do **not** share a file position.

```c
static int syscall_open_handler(uint32_t* args) {
    const char* ufile = (char*) get_user_uint32(&args[1]);
    char* kfile = copy_user_str(ufile);
    if (kfile == NULL)
        syscall_exit_handler(EXEC_FAILURE);
    int fd = proc_filesys_open(kfile);
    free(kfile);
    return fd;
}
```

```c
int proc_filesys_open(const char *file_name) {

    opened_files_t *opened_files = thread_current()->pcb->opened_files;

    if (opened_files_num(opened_files) >= MAX_OPENED_FILES) return -1;

    struct file *file = locked_file_open(file_name);

    if (file == NULL) return -1;

    int fd = add_opened_file(opened_files, allocate_fd(opened_files), file);
    if (fd == -1) {
        locked_file_close(file);
    }

    return fd;
}
```

#### mapping: fd ↔ file

在open这里实现了file和fd之间的映射，如下是提供的关于这个映射的一些函数

```c
static int add_opened_file(opened_files_t *opened_files, int fd, struct file *file) {
    if (opened_files == NULL || file == NULL) return -1;
    if (fd < MIN_USER_FD) return -1;

    shared_file_t *shared_file = new_shared_data(file, 1);
    if (shared_file == NULL) return -1;

    bool add_success;

    lock_acquire(&opened_files->lock);
    if ((add_success = list_add_shared_data(&opened_files->opened_file_list, fd, shared_file)))
        opened_files->opened_file_cnt++;
    lock_release(&opened_files->lock);

    return add_success ? fd : -1;;
}
```

```c
static struct file* look_up_opened_file(opened_files_t *opened_files, int fd) {
    shared_file_t *shared_file = list_get_shared_data(&opened_files->opened_file_list, fd);
    if (shared_file == NULL) return NULL;
    return shared_file->data;
}
```

### filesize

```c
int filesize (int fd)
```

Returns the size, in bytes, of the open file with file descriptor `fd`. Returns `-1` if `fd` does not correspond to an entry in the file descriptor table.

```c
int proc_filesys_filesize(int fd) {
    opened_files_t *opened_files = thread_current()->pcb->opened_files;
    struct file *file = look_up_opened_file(opened_files, fd);
    if (file == NULL) return -1;
    return file_length(file);
}
```

### read

```c
int read (int fd, void *buffer, unsigned size)
```

Reads `size` bytes from the file open as `fd` into `buffer`. Returns the number of bytes actually read (0 at end of file), or -1 if the file could not be read (due to a condition other than end of file, such as `fd` not corresponding to an entry in the file descriptor table). `STDIN_FILENO` reads from the keyboard using the `input_getc` function in `devices/input.c`.

```c
static int syscall_read_handler(uint32_t* args) {

    unsigned size = get_user_uint32(&args[3]);
    if (size == 0) return 0;

    int fd = get_user_uint32(&args[1]);

    char* ubuffer = (char*) get_user_uint32(&args[2]);
    if (ubuffer == NULL) syscall_exit_handler(EXEC_FAILURE);

    char* kbuffer = (char*) malloc (sizeof(char) * size);
    if (kbuffer == NULL) return -1;

    int read_size = proc_filesys_read(fd, kbuffer, size);
    if (read_size > 0) {
        if (!copy_to_user((uint8_t*) ubuffer, (uint8_t*) kbuffer, read_size)) {
            free(kbuffer);
            syscall_exit_handler(EXEC_FAILURE);
        }
    }

    free(kbuffer);
    return read_size;
}
```

这里要注意的就是，需要先将内容读到kernel buffer，然后最终再复制到user buffer上

```c
int proc_filesys_read(int fd, void *buffer, unsigned size) {
    int read_size;
    if (fd == STDOUT_FILENO) {
        read_size = -1;
    } else if (fd == STDIN_FILENO) {
        *((uint8_t*)buffer) = input_getc();
        read_size = 1;
    } else {
        opened_files_t *opened_files = thread_current()->pcb->opened_files;
        struct file *file = look_up_opened_file(opened_files, fd);
        if (file == NULL) return -1;
        lock_acquire(&proc_filesys_lock);
        read_size = file_read(file, buffer, size);
        lock_release(&proc_filesys_lock);
    }
    return read_size;
}
```

要区分`STDOUT_FILENO`和`STDIN_FILENO`的处理方式

### write

```c
static int syscall_write_handler(uint32_t* args) {
    unsigned size = (unsigned) get_user_uint32(&args[3]);
    if (size == 0) return 0;

    int fd = (int) get_user_uint32(&args[1]);
    const char* ubuffer = (char*) get_user_uint32(&args[2]);

    char* kbuffer = copy_user_str(ubuffer);
    if (kbuffer == NULL)
        syscall_exit_handler(EXEC_FAILURE);

    int write_size = proc_filesys_write(fd, kbuffer, size);
    free(kbuffer);
    return write_size;
}
```

```c
int proc_filesys_write(int fd, const void *buffer, unsigned size) {
    if (fd == STDOUT_FILENO) {
        int len = strlen(buffer);
        putbuf(buffer, len);
        return len;
    } else if (fd == STDIN_FILENO) {
        return -1;
    } else {
        opened_files_t *opened_files = thread_current()->pcb->opened_files;
        struct file *file = look_up_opened_file(opened_files, fd);
        if (file == NULL) return -1;
        lock_acquire(&proc_filesys_lock);
        int write_size = file_write(file, buffer, size);
        lock_release(&proc_filesys_lock);
        return write_size;
    }
}
```

### seek

```c
void seek (int fd, unsigned position)
```

Changes the next byte to be read or written in open file `fd` to `position`, expressed in bytes from the beginning of the file. Thus, a position of 0 is the file’s start. If `fd` does not correspond to an entry in the file descriptor table, this function should do nothing.

A `seek` past the current end of a file is not an error. A later read obtains 0 bytes, indicating end of file. A later write extends the file, filling any unwritten gap with zeros. However, in Pintos files have a fixed length until Project File Systems is complete, so writes past end-of-file will return an error. These semantics are implemented in the file system and do not require any special effort in the syscall implementation.

```c
static void syscall_seek_handler(uint32_t* args) {
    int fd = get_user_uint32(&args[1]);
    unsigned position = get_user_uint32(&args[2]);
    proc_filesys_seek(fd, position);
}
```

```c
void proc_filesys_seek(int fd, unsigned position) {
    opened_files_t *opened_files = thread_current()->pcb->opened_files;
    struct file *file = look_up_opened_file(opened_files, fd);
    if (file == NULL) return;
    file_seek(file, position);
}
```

### tell

```c
int tell(int fd)
```

Returns the position of the next byte to be read or written in open file `fd`, expressed in bytes from the beginning of the file. If the operation is unsuccessful, it can either `exit` with `-1` or it can just fail silently.

```c
int proc_filesys_tell(int fd) {
    opened_files_t *opened_files = thread_current()->pcb->opened_files;
    struct file *file = look_up_opened_file(opened_files, fd);
    if (file == NULL) return -1;
    return file_tell(file);
}
```

### close

```c
void close (int fd)
```

Closes file descriptor `fd`. Exiting or terminating a process must implicitly close all its open file descriptors, as if by calling this function for each one. If the operation is unsuccessful, it can either `exit` with `-1` or it can just fail silently.

```c
void proc_filesys_close(int fd) {
    if (fd == STDOUT_FILENO || fd == STDIN_FILENO) return;
    opened_files_t *opened_files = thread_current()->pcb->opened_files;
    shared_file_t *shared_file = list_remove_shared_data(&opened_files->opened_file_list, fd);
    if (shared_file == NULL) return;
    try_to_free_shared_file(shared_file);
}
```

```c
static void try_to_free_shared_file(shared_file_t *shared_file) {
    struct file *file = (struct file*)shared_file->data;
    if (try_to_free_shared_data(shared_file))
        locked_file_close(file);
}
```

```c
static void locked_file_close(struct file *file) {
    lock_acquire(&proc_filesys_lock);
    file_close(file);
    lock_release(&proc_filesys_lock);
}
```

close的时候，可能涉及到一个文件被不同的进程引用，因此不能直接调用`file_close()`

### fork

在文档的要求中，涉及到当执行fork的时候，需要将所有的fd都复制一份，但是要指向相同的file

```c
bool fork_opened_files(opened_files_t *new_opened_files, opened_files_t *old_opened_files) {
    ASSERT(new_opened_files != NULL);
    ASSERT(old_opened_files != NULL);

    if (!fork_shared_data_list(&new_opened_files->opened_file_list, &old_opened_files->opened_file_list))
        return false;
    new_opened_files->opened_file_cnt = old_opened_files->opened_file_cnt;
    new_opened_files->next_fd = old_opened_files->next_fd;

    return true;
}
```

```c
bool fork_shared_data_list(struct list *new_shared_data_list, struct list *old_shared_data_list) {
    ASSERT(new_shared_data_list != NULL);
    ASSERT(old_shared_data_list != NULL);
    struct list_elem *e;
    shared_data_list_elem_t *shared_data_list_elem;
    shared_data_t *shared_data;

    for(e = list_begin(old_shared_data_list); e != list_end(old_shared_data_list); e = list_next(e)) {
        shared_data_list_elem = list_entry(e, shared_data_list_elem_t, elem);
        shared_data = shared_data_list_elem->shared_data;
        shared_data_inc_ref_cnt(shared_data);
        if (!list_add_shared_data(new_shared_data_list, shared_data_list_elem->id, shared_data))
            return false;
    }

    return true;
}
```

- 这里`fork_shared_data_list`是shared_data库中的通用的函数
- 这里的`shared_data`都是同一个，在fork的时候需要添加索引

### process_exit

在进程退出的时候，需要将这些文件都关闭

```c
static void close_all_opened_file(opened_files_t* opened_files) {
    struct list *opened_files_list = &opened_files->opened_file_list;
    shared_file_t *shared_file;
    while (!list_empty(opened_files_list)) {
        lock_acquire(&opened_files->lock);
        shared_file = list_remove_first_shared_data(opened_files_list);
        lock_release(&opened_files->lock);
        try_to_free_shared_file(shared_file);
    }
}
```

### deny & allow write

在文档中有这样的要求

While a user process is running, you must ensure that nobody can modify its executable on disk. The `rox-*` tests check that this has been implemented correctly. The functions `file_deny_write` and `file_allow_write` can assist with this feature. Denying writes to executables backing live processes is important because an operating system may load code pages from the file lazily, or may page out some code pages and reload them from the file later. In Pintos, this is technically not a concern because the file is loaded into memory in its entirety before execution begins, and Pintos does not implement demand paging of any sort. However, you are still required to implement this, as it is good practice.

这里最初的想法是将文件使用shared_data保存，在fork的时候添加ref_cnt，在第一次被加载的时候使用file_deny_write，在最后一次关闭的时候使用file_allow_write，但可能的问题是，一个可执行文件被执行多次不一定都是通过fork，两个exec执行的进程是没有任何关系的，因此也就不会共享shared_data。

观察这两个函数的底层实现以及file的实现可以看到

```c
struct file {
    struct inode* inode; /* File's inode. */
    off_t pos;           /* Current position. */
    bool deny_write;     /* Has file_deny_write() been called? */
};
```

```c
void file_deny_write(struct file* file) {
    ASSERT(file != NULL);
    if (!file->deny_write) {
        file->deny_write = true;
        inode_deny_write(file->inode);
    }
}
```

```c
void inode_deny_write(struct inode* inode) {
    inode->deny_write_cnt++;
    ASSERT(inode->deny_write_cnt <= inode->open_cnt);
}
```

```c
void file_allow_write(struct file* file) {
    ASSERT(file != NULL);
    if (file->deny_write) {
        file->deny_write = false;
        inode_allow_write(file->inode);
    }
}
```

```c
void inode_allow_write(struct inode* inode) {
    ASSERT(inode->deny_write_cnt > 0);
    ASSERT(inode->deny_write_cnt <= inode->open_cnt);
    inode->deny_write_cnt--;
}
```

- 其实多个file都保存着一个inode，只是`Offset`和`deny_write`不一样，可写性是操作于inode的

因此思路就很清晰了，只需要在进程执行的时候独立的调用一次deny，结束的时候allow即可

而进程的启动有两种方法：exec中load加载文件，fork。

那么，只需要在exec中load的时候调用deny，fork的时候再调用一次即可

```c
bool load(const char* file_name, void (**eip)(void), void** esp) {
    
    // ...
    
    /* Open executable file. */
    file = filesys_open(file_name);

    if (file == NULL) {
        printf("load: %s: open failed\n", file_name);
        goto done;
    }

    /* Ensure that nobody can modify its executable on disk */
    proc_file_deny_write(file);
    t->pcb->process_file = file;
    
    // ...
}
```

```c
static void proc_file_deny_write(struct file *file) {
    ASSERT(file != NULL);
    lock_acquire(&deny_file_write_lock);
    file_deny_write(file);
    lock_release(&deny_file_write_lock);
}
```

```c
UNUSED static void copy_process(void* process_fork_aux_) {
    struct process* new_pcb = fork_pcb(parent_pcb);
    success = pcb_success = new_pcb != NULL;

    /* Initialize process control block */
    if (success) {
        // Ensure that timer_interrupt() -> schedule() -> process_activate() does not try to activate our uninitialized pagedir
        t->pcb = new_pcb;

        // Continue initializing the PCB as normal
        t->pcb->main_thread = t;
    }

    /* Copy the interrupt frame and copy address space. */
    if (success) {
        /* Copy over the context. */
        memcpy(&if_, parent_frame, sizeof if_);
        if_.eax = 0;  // fork() of child process returns 0;
        success = copy_user_addr_space(parent_pcb->pagedir);
        proc_file_deny_write(new_pcb->process_file); // 
    }
}
```

allow_write在最终关闭进程的时候调用

```c
void free_process(struct process* pcb) {
    if (pcb == NULL) return;
    free_all_child_status(&pcb->child_status_list);
    free_opened_files(pcb->opened_files);

    if (pcb->process_file != NULL) {
        proc_file_allow_write(pcb->process_file);
        file_close(pcb->process_file);
    }

    free(pcb);
}
```

### pass fork-tree cases

在上述的实现之后，fork-tree test case难以通过，在进行debug的时候发现，在某一个情况下load中打开文件可能会失败，但是观察底层代码也不知道为何会失败。

而对其中的`filesys_open`加锁之后就成功了

```c
bool load(const char* file_name, void (**eip)(void), void** esp) {

    /* Open executable file. */
    lock_acquire(&load_file_open_lock);
    file = filesys_open(file_name);
    lock_release(&load_file_open_lock);

    if (file == NULL) {
        printf("load: %s: open failed\n", file_name);
        goto done;
    }

    /* Ensure that nobody can modify its executable on disk */
    proc_file_deny_write(file);
    t->pcb->process_file = file;
}
```
