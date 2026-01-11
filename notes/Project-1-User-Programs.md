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