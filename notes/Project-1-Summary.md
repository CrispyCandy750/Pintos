# Project 1-Summary

在Pregame中分析过了当系统启动的时候，系统的开始进程是如何运行的，并且是如何通过开始进程创建第一个要执行的进程的。

下面对用户进程进行分析，分析一个进程是如何被创建并启动的。以及一个系统调用是如何运行的。

## The steps of a syscall(interrupt)

下面分析一个系统调用是怎么运行的 (系统调用仅仅是一种内中断，因此这条路径也适用于中断是如何执行的)

### Code Analysis

- 首先，系统给用户提供的系统调用接口都在`lib/user/syscall.c`中，如果进入这个文件，可以看到，其中的内容是非常简单的

> 当然，lib中的内容不一定都是系统调用，lib中包含了很多用户可以使用到的库

```c
pid_t exec(const char* file) { return (pid_t)syscall1(SYS_EXEC, file); }
int wait(pid_t pid) { return syscall1(SYS_WAIT, pid); }
bool create(const char* file, unsigned initial_size) {
  return syscall2(SYS_CREATE, file, initial_size);
}
bool remove(const char* file) { return syscall1(SYS_REMOVE, file); }
int open(const char* file) { return syscall1(SYS_OPEN, file); }
int filesize(int fd) { return syscall1(SYS_FILESIZE, fd); }
int read(int fd, void* buffer, unsigned size) { return syscall3(SYS_READ, fd, buffer, size); }
int write(int fd, const void* buffer, unsigned size) {
  return syscall3(SYS_WRITE, fd, buffer, size);
}
```

> 其中都是调用了syscall这个调用，第一个参数是系统调用的号(但是这里并不是中断向量号，这里要注意)，然后后续的是参数，syscall1就有一个参数，syscall2就有两个参数

如下是syscall2的内容

```c
/* Invokes syscall NUMBER, passing arguments ARG0 and ARG1, and
   returns the return value as an `int'. */
#define syscall2(NUMBER, ARG0, ARG1)                                                               \
  ({                                                                                               \
    int retval;                                                                                    \
    asm volatile("pushl %[arg1]; pushl %[arg0]; "                                                  \
                 "pushl %[number]; int $0x30; addl $12, %%esp"                                     \
                 : "=a"(retval)                                                                    \
                 : [number] "i"(NUMBER), [arg0] "r"(ARG0), [arg1] "r"(ARG1)                        \
                 : "memory");                                                                      \
    retval;                                                                                        \
  })
```

这是一个宏定义，其实其目的就是将参数放在栈上面，然后跳转到函数中

如下是一些指令的分析：

- `pushl %[arg1]; pushl %[arg0]; pushl %[number];` 是将三个参数从右往左推入栈中
- `int $0x30`: 这个是所有系统调用的中断指令，30才是中断向量号，也就是说，所有的系统调用都共享这么一个中断向量号，这对应的一个中断处理函数，在函数中通过number来判断怎样处理。
    - `int $0x30`是==**访管指令，通过这条指令进入到内核态**==
- `addl $12, %%esp` 是已经从中断处理函数返回了，这里是恢复栈(因为上面压入了3个数据，所以这里要add 12)
- `"=a"(retval)` 是 **GCC 内联汇编的输出约束**，含义是：
    - `=`：**只写输出**（该操作数只被汇编代码写）
    - `a`：使用 **EAX 寄存器**
    - `(retval)`：把 **EAX 的值** 输出到变量 `retval`
    - 总结一句话：**把汇编执行结束后 EAX 寄存器中的值，保存到 `retval` 中。**
- 这是 **GCC 内联汇编的输入约束和破坏描述**：
    - `:` 之后第一部分：**输入操作数**
        - `[number] "i"(NUMBER)`
            → 立即数（编译期常量），名字叫 `number`
        - `[arg0] "r"(ARG0)`
            → 放到任意通用寄存器
        - `[arg1] "r"(ARG1)`
            → 放到任意通用寄存器
    - 最后一个 `:` 后的 `"memory"`：
        → **告诉编译器内存可能被修改**，防止重排序
    - 一句话总结：**指定汇编的输入来源及寄存器/立即数约束，并声明内存被破坏。**

通过int 30，进入到的是intr-stubs.S中的内容

```c
STUB(30, zero) STUB(31, zero) STUB(32, zero) STUB(33, zero)
```

这里应该是根据不同的中断向量号来决定不同的指令位置吧

而如下是所有中断的入口 (此时就不仅仅是系统调用了，所有的中断都会进入到这样的一个地方)

```c
/* Main interrupt entry point.

   An internal or external interrupt starts in one of the
   intrNN_stub routines, which push the `struct intr_frame'
   frame_pointer, error_code, and vec_no members on the stack,
   then jump here.

   We save the rest of the `struct intr_frame' members to the
   stack, set up some registers as needed by the kernel, and then
   call intr_handler(), which actually handles the interrupt.

   We "fall through" to intr_exit to return from the interrupt.
*/
.func intr_entry
intr_entry:
	/* Save caller's registers. */
	pushl %ds
	pushl %es
	pushl %fs
	pushl %gs
	pushal

	/* Set up kernel environment. */
	cld			/* String instructions go upward. */
	mov $SEL_KDSEG, %eax	/* Initialize segment registers. */
	mov %eax, %ds
	mov %eax, %es
	leal 56(%esp), %ebp	/* Set up frame pointer. */

	/* Call interrupt handler. */
	pushl %esp
.globl intr_handler
	call intr_handler
	addl $4, %esp
.endfunc
```

- 前面的内容都是将数据压入到内存当中，其实这也是下面的中断处理函数的参数`intr_frame`的值
- 中断处理最终都要进入`intr_handler`当中

```c
/* Handler for all interrupts, faults, and exceptions.  This
   function is called by the assembly language interrupt stubs in
   intr-stubs.S.  FRAME describes the interrupt and the
   interrupted thread's registers. */
void intr_handler(struct intr_frame* frame) {
    bool external;
    intr_handler_func* handler;

    /* External interrupts are special.
     We only handle one at a time (so interrupts must be off)
     and they need to be acknowledged on the PIC (see below).
     An external interrupt handler cannot sleep. */
    external = frame->vec_no >= 0x20 && frame->vec_no < 0x30;
    if (external) {
        ASSERT(intr_get_level() == INTR_OFF);
        ASSERT(!intr_context());

        in_external_intr = true;
        yield_on_return = false;
    }

    /* Invoke the interrupt's handler. */
    handler = intr_handlers[frame->vec_no];
    if (handler != NULL)
        handler(frame);
    else if (frame->vec_no == 0x27 || frame->vec_no == 0x2f) {
        /* There is no handler, but this interrupt can trigger
         spuriously due to a hardware fault or hardware race
         condition.  Ignore it. */
    } else
        unexpected_interrupt(frame);

    /* Complete the processing of an external interrupt. */
    if (external) {
        ASSERT(intr_get_level() == INTR_OFF);
        ASSERT(intr_context());

        in_external_intr = false;
        pic_end_of_interrupt(frame->vec_no);

        if (yield_on_return)
            thread_yield();
    }
}
```

其中最关键的内容就是中断是如何如下

```c
/* Invoke the interrupt's handler. */
handler = intr_handlers[frame->vec_no];
if (handler != NULL)
    handler(frame);
```

intr_handlers[]是一个函数的数组，这里通过frame->vec_no来确定调用哪个函数，所以说这里才是根据中断向量号决定中断处理函数的地方(在系统调用中，中断向量号是30)

而这里的handler对应的函数就是`userprog/syscall.c`中的`syscall_handler()`

如下是系统已经给出的内容

```c
static void syscall_handler(struct intr_frame* f UNUSED) {
    uint32_t* args = ((uint32_t*)f->esp);

    /*
   * The following print statement, if uncommented, will print out the syscall
   * number whenever a process enters a system call. You might find it useful
   * when debugging. It will cause tests to fail, however, so you should not
   * include it in your final submission.
   */

    /* printf("System call number: %d\n", args[0]); */

    if (args[0] == SYS_EXIT) {
        f->eax = args[1];
        printf("%s: exit(%d)\n", thread_current()->pcb->process_name, args[1]);
        process_exit();
    }
}
```

- 通过f->esp来获取参数
    - 这里的esp实际上就是本进程在进行int 30之前的栈的位置，已经通过`pushl %[arg1]; pushl %[arg0]; pushl %[number];` 这里直接将这一地址赋值给了args，就可以访问这些内容了
    - `args[0]`对应的就是number，也就是系统调用对应的编号，例如在上述的exit()函数中，对应的值就是`SYS_EXIT`

```c
void exit(int status) {
    syscall1(SYS_EXIT, status);
    NOT_REACHED();
}
```

- 然后后续可能的args[1]就是上面的一个参数

根据args[0]就可以判断如何处理这个系统调用了

```c
if (args[0] == SYS_EXIT) {
    f->eax = args[1];
    printf("%s: exit(%d)\n", thread_current()->pcb->process_name, args[1]);
    process_exit();
}
```

这里的`process_exit()`就是内核中的函数，用于处理一个系统调用的

这里不一样的是，返回值并不是通过return来返回给应用程序的，而是要赋予`frame->eax`

在`syscall_handler`执行结束之后，继续回到了`intr_handler()`，执行完intr_handler之后，又回到了`intr_entry`

```assembly
	/* Call interrupt handler. */
	pushl %esp
.globl intr_handler
	call intr_handler
	addl $4, %esp
.endfunc
```

执行完了addl $4, %esp之后，紧接着就是intr_exit

```assembly
.func intr_entry
intr_entry:
	/* .... */

	/* Call interrupt handler. */
	pushl %esp
.globl intr_handler
	call intr_handler
	addl $4, %esp
.endfunc

/* Interrupt exit.

   Restores the caller's registers, discards extra data on the
   stack, and returns to the caller.

   This is a separate function because it is called directly when
   we launch a new user process (see start_process() in
   userprog/process.c). */
.globl intr_exit
.func intr_exit
intr_exit:
	/* Restore caller's registers. */
	popal
	popl %gs
	popl %fs
	popl %es
	popl %ds

        /* Discard `struct intr_frame' vec_no, error_code,
           frame_pointer members. */
	addl $12, %esp

        /* Return to caller. */
	iret
.endfunc
```

在`intr_exit`就是所有的中断返回的地方了，通过多个pop指令恢复现场，最终通过iret返回用户态

> Note:
>
> - 在整个系统调用的步骤中，通过`int`指令进入到内核态 (int指令是跳转到`intr_entry`)，然后通过`iret`恢复到用户态
> - 当然，不同的中断通过不同的方式进入到内核中，例如有外中断，或者其他的内中断等等，不一定是通过int指令进入到内核中，但是一般都是进入到`intr_entry`保存现场，进入到`intr_handler`，然后通过`intr_exit`恢复现场，返回到用户态当中

```c
pid_t exec(const char* file) { return (pid_t)syscall1(SYS_EXEC, file); }
int wait(pid_t pid) { return syscall1(SYS_WAIT, pid); }
bool create(const char* file, unsigned initial_size) {
  return syscall2(SYS_CREATE, file, initial_size);
}
bool remove(const char* file) { return syscall1(SYS_REMOVE, file); }
int open(const char* file) { return syscall1(SYS_OPEN, file); }
int filesize(int fd) { return syscall1(SYS_FILESIZE, fd); }
int read(int fd, void* buffer, unsigned size) { return syscall3(SYS_READ, fd, buffer, size); }
int write(int fd, const void* buffer, unsigned size) {
  return syscall3(SYS_WRITE, fd, buffer, size);
}
```

### Summary

整个系统调用的过程如下：

- 首先是用户进程通过`lib/user/syscall.c`中提供的函数进行调用的
- 在syscall.c中的函数仅仅是调用了syscall()这样的宏定义函数，其本质就是几个汇编指令:
    - 将系统调用的编号和用户提供的参数放到栈中
    - 通过`int 30` (所有的系统调用都是采用30的中断向量号，不同的系统调用的区别在于系统调用的编号，而不同的中断的中断向量号才是不一样的，这里关键是int指令)进入到`intr-stubs.S`提供的`intr_entry`中
    - `intr_entry`负责保护现场(将寄存器的值存到栈中，实际上也是正好推入到了`interrupt_frame`的一个结构当中)，然后调用`intr_handler()`这个函数 (看名称就可以看出`intr_handler()`是处理所有的中断的，不仅仅是系统调用)
- `intr_handler`其主要的目的是区分内外中断，并且根据传递的中断向量号来调用对应的中断处理函数，例如系统调用是内中断，并且中断向量号30对应的中断处理函数是`syscall_handler()`(同样，根据名字也可以得到这个函数是处理所有的系统调用的)
- 在`syscall_handler()`中根据给出的系统调用的编号，例如`SYS_EXEC`, `SYS_WAIT`进行处理，可以调用不同的内核函数，并且将返回值存到了`frame->eax`中，因为最终不是通过return返回用户程序的，不能用return
- `syscall_handler()`之后返回到了`intr_handler()`，然后返回到了`intr_entry`
- `intr_entry`执行结束之后，返回到了`intr_exit`，这是所有的中断恢复到用户态的函数
    - intr_exit负责恢复现场，并且通过iret来恢复到用户态并跳转到用户态原先的指令

### page fault

如下再次演示一下page fault的执行流程，也是进行中断，但是中断向量号不一样，并且没有使用int指令

```c
void test_main(void) {
  msg("Congratulations - you have successfully dereferenced NULL: %d", *(volatile int*)NULL);
  fail("should have exited with -1");
}
```

这个地址是访问NULL，如果是访问内核区域，或者是未分配的内存，其流程都一样

```c
0xc00224d7 in intr0e_stub ()
Dump of assembler code for function intr0e_stub:
0xc00224d7 <+0>:     push   (%esp)
0xc00224da <+3>:     mov    %ebp,0x4(%esp)
0xc00224de <+7>:     push   $0xe
0xc00224e0 <+9>:     jmp    0xc0022433 <intr_entry>
```

这里的push的是0xe，进入到了intr_entry

```assembly
.func intr_entry
intr_entry:
	/* Save caller's registers. */
	pushl %ds
	pushl %es
	pushl %fs
	pushl %gs
	pushal

	/* Set up kernel environment. */
	cld			/* String instructions go upward. */
	mov $SEL_KDSEG, %eax	/* Initialize segment registers. */
	mov %eax, %ds
	mov %eax, %es
	leal 56(%esp), %ebp	/* Set up frame pointer. */

	/* Call interrupt handler. */
	pushl %esp
.globl intr_handler
	call intr_handler
	addl $4, %esp
.endfunc
```

然后同样进入了`intr_handler()`

其中得到的intr_frame->vec_no = 14，这是page_fault的vecno，其handler是page_fault()

```c
static void page_fault(struct intr_frame* f) {
    bool not_present; /* True: not-present page, false: writing r/o page. */
    bool write;       /* True: access was write, false: access was read. */
    bool user;        /* True: access by user, false: access by kernel. */
    void* fault_addr; /* Fault address. */

    /* Obtain faulting address, the virtual address that was
     accessed to cause the fault.  It may point to code or to
     data.  It is not necessarily the address of the instruction
     that caused the fault (that's f->eip).
     See [IA32-v2a] "MOV--Move to/from Control Registers" and
     [IA32-v3a] 5.15 "Interrupt 14--Page Fault Exception
     (#PF)". */
    asm("movl %%cr2, %0" : "=r"(fault_addr));

    /* Turn interrupts back on (they were only off so that we could
     be assured of reading CR2 before it changed). */
    intr_enable();

    /* Count page faults. */
    page_fault_cnt++;

    /* Determine cause. */
    not_present = (f->error_code & PF_P) == 0;
    write = (f->error_code & PF_W) != 0;
    user = (f->error_code & PF_U) != 0;

    /* To implement virtual memory, delete the rest of the function
     body, and replace it with code that brings in the page to
     which fault_addr refers. */
    //   printf("Page fault at %p: %s error %s page in %s context.\n", fault_addr,
    //          not_present ? "not present" : "rights violation", write ? "writing" : "reading",
    //          user ? "user" : "kernel");
    kill(f);
}
```

## How to create a process and how does a process starts?

下面介绍如何创建一个进程，并且一个进程是如何启动的。由于这里还没有实现exec系统调用(这是这个项目中后续的任务)，但是这里可以通过系统的主进程如何创建第一个用户进程来举例（并且现在的代码是有一些bug，后续需要修改的)

### main process: run_task()

main process会调用`run_task()`函数来创建第一个用户进程

```c
/* Runs the task specified in ARGV[1]. */
static void run_task(char** argv) {
    const char* task = argv[1];

    printf("Executing '%s':\n", task);
    #ifdef USERPROG
    process_wait(process_execute(task));
    #endif
    printf("Execution of '%s' complete.\n", task);
}
```

`task`就是用户进程的命令行

### process_execute()

如下是`process_execute()`的命令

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

首先是初始化信号量

```c
sema_init(&temporary, 0);
```

- 这里是用于实现主进程的`process_wait()`的

```c
/* Waits for process with PID child_pid to die and returns its exit status.
   If it was terminated by the kernel (i.e. killed due to an
   exception), returns -1.  If child_pid is invalid or if it was not a
   child of the calling process, or if process_wait() has already
   been successfully called for the given PID, returns -1
   immediately, without waiting.

   This function will be implemented in problem 2-2.  For now, it
   does nothing. */
int process_wait(pid_t child_pid UNUSED) {
    sema_down(&temporary);
    return 0;
}
```

>- 上述是项目原先的代码，temporary是一个全局的信号量，`process_wait()`就是通过全局的信号量来实现同步的
>- 但是这里是有一个bug的，每次进行`process_execute()`的时候都会重新初始化一遍`temporary`，而观察`sema_init()`的代码可知，其就是将信号量中的list重新初始化了，这样会清空原先的内容，这就导致每调用一次`process_execut()`，就会导致原先已经被`process_wait()`阻塞的进程从list中丢失，在`sema_up()`的时候就无法恢复。

然后复制`file_name()`

```c
/* Make a copy of FILE_NAME.
     Otherwise there's a race between the caller and load(). */
fn_copy = palloc_get_page(0);
if (fn_copy == NULL)
    return TID_ERROR;
strlcpy(fn_copy, file_name, PGSIZE);
```

这里的注释是因为caller是当前进程会执行的内容，而load()是创建的新进程执行的结果

接着创建新的进程

```c
tid = thread_create(file_name, PRI_DEFAULT, start_process, fn_copy);
```

`thread_create()`返回的是新创建的线程的tid

最后返回

```c
if (tid == TID_ERROR)
    palloc_free_page(fn_copy);
return tid;
```

`process_execute()`最后返回的是也是创建的tid

### thread_create()

```c
/* Creates a new kernel thread named NAME with the given initial
   PRIORITY, which executes FUNCTION passing AUX as the argument,
   and adds it to the ready queue.  Returns the thread identifier
   for the new thread, or TID_ERROR if creation fails.

   If thread_start() has been called, then the new thread may be
   scheduled before thread_create() returns.  It could even exit
   before thread_create() returns.  Contrariwise, the original
   thread may run for any amount of time before the new thread is
   scheduled.  Use a semaphore or some other form of
   synchronization if you need to ensure ordering.

   The code provided sets the new thread's `priority' member to
   PRIORITY, but no actual priority scheduling is implemented.
   Priority scheduling is the goal of Problem 1-3. */
tid_t thread_create(const char* name, int priority, thread_func* function, void* aux) {
    struct thread* t;
    struct kernel_thread_frame* kf;
    struct switch_entry_frame* ef;
    struct switch_threads_frame* sf;
    tid_t tid;

    ASSERT(function != NULL);

    /* Allocate thread. */
    t = palloc_get_page(PAL_ZERO);
    if (t == NULL)
        return TID_ERROR;

    /* Initialize thread. */
    init_thread(t, name, priority);
    tid = t->tid = allocate_tid();

    /* Stack frame for kernel_thread(). */
    kf = alloc_frame(t, sizeof *kf);
    kf->eip = NULL;
    kf->function = function;
    kf->aux = aux;

    /* Stack frame for switch_entry(). */
    ef = alloc_frame(t, sizeof *ef);
    ef->eip = (void (*)(void))kernel_thread;

    /* Stack frame for switch_threads(). */
    sf = alloc_frame(t, sizeof *sf);
    sf->eip = switch_entry;
    sf->ebp = 0;

    /* Add to run queue. */
    thread_unblock(t);

    return tid;
}
```

通过其上述的注释就可以看到函数的参数的含义

这里我们重点关注如下的内容

- `kernel_frame`

```c
/* Stack frame for kernel_thread(). */
kf = alloc_frame(t, sizeof *kf);
kf->eip = NULL;
kf->function = function;
kf->aux = aux;
```

这里将参数的function和aux都传递给了这个frame，这样在后续的kernel_thread()的时候会调用这两个内容

ef和sf都是在函数进行跳转的时候使用的，现在还不用关注

最后将这个tcb进行unblock

```c
/* Add to run queue. */
thread_unblock(t);
```

```c
/* Transitions a blocked thread T to the ready-to-run state.
   This is an error if T is not blocked.  (Use thread_yield() to
   make the running thread ready.)

   This function does not preempt the running thread.  This can
   be important: if the caller had disabled interrupts itself,
   it may expect that it can atomically unblock a thread and
   update other data. */
void thread_unblock(struct thread* t) {
    enum intr_level old_level;

    ASSERT(is_thread(t));

    old_level = intr_disable();
    ASSERT(t->status == THREAD_BLOCKED);
    thread_enqueue(t);
    t->status = THREAD_READY;
    intr_set_level(old_level);
}
```

这个函数就是将tcb加入到就绪队列当中，并且设置了状态为READY

至此，caller，也就是父进程的任务就结束了。子进程接下来就可以等待被调用了。

### kernel_thread()

子进程被调度之后，执行的函数的上面指定的`kernel_thread()` (此时才是子进程开始执行)

```c
ef->eip = (void (*)(void))kernel_thread;
```

```c
/* Function used as the basis for a kernel thread. */
static void kernel_thread(thread_func* function, void* aux) {
    ASSERT(function != NULL);

    intr_enable(); /* The scheduler runs with interrupts off. */
    function(aux); /* Execute the thread function. */
    thread_exit(); /* If function() returns, kill the thread. */
}
```

其中关键的是调用了前面传递的`function(aux)`，在`process_execute()`中，`function`为`start_process`, `aux`为`file_name`

```c
tid = thread_create(file_name, PRI_DEFAULT, start_process, fn_copy);
```

然后进入到了`start_process()`的阶段

### start_process

```c
/* A thread function that loads a user process and starts it running. */
static void start_process(void* file_name_) {
  char* file_name = (char*)file_name_;
  struct thread* t = thread_current();
  struct intr_frame if_;
  bool success, pcb_success;

  /* Allocate process control block */
  struct process* new_pcb = malloc(sizeof(struct process));
  success = pcb_success = new_pcb != NULL;

  /* Initialize process control block */
  if (success) {
    // Ensure that timer_interrupt() -> schedule() -> process_activate()
    // does not try to activate our uninitialized pagedir
    new_pcb->pagedir = NULL;
    t->pcb = new_pcb;

    // Continue initializing the PCB as normal
    t->pcb->main_thread = t;
    strlcpy(t->pcb->process_name, t->name, sizeof t->name);
  }

  /* Initialize interrupt frame and load executable. */
  if (success) {
    memset(&if_, 0, sizeof if_);
    if_.gs = if_.fs = if_.es = if_.ds = if_.ss = SEL_UDSEG;
    if_.cs = SEL_UCSEG;
    if_.eflags = FLAG_IF | FLAG_MBS;
    success = load(file_name, &if_.eip, &if_.esp);
  }

  /* Handle failure with succesful PCB malloc. Must free the PCB */
  if (!success && pcb_success) {
    // Avoid race where PCB is freed before t->pcb is set to NULL
    // If this happens, then an unfortuantely timed timer interrupt
    // can try to activate the pagedir, but it is now freed memory
    struct process* pcb_to_free = t->pcb;
    t->pcb = NULL;
    free(pcb_to_free);
  }

  /* Clean up. Exit on failure or jump to userspace */
  palloc_free_page(file_name);
  if (!success) {
    sema_up(&temporary);
    thread_exit();
  }

  /* Start the user process by simulating a return from an
     interrupt, implemented by intr_exit (in
     threads/intr-stubs.S).  Because intr_exit takes all of its
     arguments on the stack in the form of a `struct intr_frame',
     we just point the stack pointer (%esp) to our stack frame
     and jump to it. */
  asm volatile("movl %0, %%esp; jmp intr_exit" : : "g"(&if_) : "memory");
  NOT_REACHED();
}
```

在`start_process()`中主要涉及如下==两个结构的初始化==，以及加载可执行文件

- `struct process* new_pcb`: 这是新的进程的pcb
    - `process_execute()`其实仅仅是创建了一个新的线程，这是OS调度的单位，但是实际上还并没有新的进程的概念
    - 这里是当新创建的线程开始运行之后，才创建pcb，此时才有了进程的概念
- `struct intr_frame if_`: 这是用于在返回到用户态的时候的信息，用于`intr_exit`恢复现场和跳转回用户进程
    - 在函数最后也调用了`intr_exit()`: `asm volatile("movl %0, %%esp; jmp intr_exit" : : "g"(&if_) : "memory")`
- `load()`加载可执行文件，并且设置`eip`和`esp`

### load()

其实上述的过程中，还有最关键的一步没有执行，那就是还没有加载可执行文件。而加载的过程就是在新的线程被调度后的start_process()执行的

load()的代码比较多，而且一部分涉及到ELF文件的读取，这些不是我们重点要研究的，如下只给出关键代码

```c
/* Loads an ELF executable from FILE_NAME into the current thread.
   Stores the executable's entry point into *EIP and its initial stack pointer into *ESP.
   Returns true if successful, false otherwise. */
bool load(const char* file_name, void (**eip)(void), void** esp) {
    struct thread* t = thread_current();
    struct Elf32_Ehdr ehdr;
    struct file* file = NULL;
    off_t file_ofs;
    bool success = false;
    int i;

    /* Allocate and activate page directory. */
    t->pcb->pagedir = pagedir_create();
    if (t->pcb->pagedir == NULL)
        goto done;
    process_activate();

    /* Open executable file. */
    file = filesys_open(file_name);
    if (file == NULL) {
        printf("load: %s: open failed\n", file_name);
        goto done;
    }

    /* Read and verify executable header. */
    if (file_read(file, &ehdr, sizeof ehdr) != sizeof ehdr ||
        memcmp(ehdr.e_ident, "\177ELF\1\1\1", 7) || ehdr.e_type != 2 || ehdr.e_machine != 3 ||
        ehdr.e_version != 1 || ehdr.e_phentsize != sizeof(struct Elf32_Phdr) || ehdr.e_phnum > 1024) {
        printf("load: %s: error loading executable\n", file_name);
        goto done;
    }

    /* Read program headers. */
    file_ofs = ehdr.e_phoff;
    for (i = 0; i < ehdr.e_phnum; i++) {
      	// .........   
    }

    /* Set up stack. */
    if (!setup_stack(esp))
        goto done;

    /* Start address. */
    *eip = (void (*)(void))ehdr.e_entry;

    success = true;

    done:
    /* We arrive here whether the load is successful or not. */
    file_close(file);
    return success;
}
```

load()主要负责如下几个任务：

- 创建新的`pagedir()`: `t->pcb->pagedir = pagedir_create()`
- `process_activate()`

```c
/* Sets up the CPU for running user code in the current
   thread. This function is called on every context switch. */
void process_activate(void) {
    struct thread* t = thread_current();

    /* Activate thread's page tables. */
    if (t->pcb != NULL && t->pcb->pagedir != NULL)
        pagedir_activate(t->pcb->pagedir);
    else
        pagedir_activate(NULL);

    /* Set thread's kernel stack for use in processing interrupts.
     This does nothing if this is not a user process. */
    tss_update();
}
```

- 读取可执行文件并加载
- 设置`esp`和`eip`: `setup_stack(esp)`, `*eip = (void (*)(void))ehdr.e_entry;`

### intr_exit

```c
asm volatile("movl %0, %%esp; jmp intr_exit" : : "g"(&if_) : "memory");
```

新的进程被创建的开始就是处于内核态，在启动任务结束之后，要通过intr_exit来恢复到用户态，尽管这里并不是通过中断进入到内核的，但是和中断一样采用统一的`intr_exit()`来恢复

## intr_exit: kernel→user

在上述的两个内容中，分别介绍了进行系统调用(或者中断)以及创建新的进程的过程，二者都涉及一个步骤，那就是如何从内核态恢复到用户态（这个对于理解exec系统调用以及实现fork系统调用都有帮助）

首先，二者进入到内核态的方法就不一样

- 系统调用是通过`int`指令进入到`intr_entry`的，其余中断不一定是int，但是可能会通过其他的方式进入到`intr_entry`
- 而创建新的进程一开始就是内核态的，其要做的是返回到用户态

那么二者是如何返回到用户态的？

- 中断在`intr_entry`中会调用`intr_handler()`，处理完之后紧接着就会进入到下面的intr_exit恢复现场并返回到用户态
- 而新的进程在返回到用户态时，也是使用`intr_exit`来返回的: `asm volatile("movl %0, %%esp; jmp intr_exit" : : "g"(&if_) : "memory")`

进行intr_exit的时候需要将栈中的数据pop到寄存器当中，这个过程就是在intr_exit的时候将sp设置为`intr_frame`的底部，然后进行pop的时候自动地讲intr_frame的值返回到寄存器了

当然，上述两个过程的`intr_frame`的形成也是不一样的

- 系统调用/中断是通过`intr_entry`保存的
- 而创建新的进程，是需要程序手动初始化的，例如在上述的`start_process`当中初始化了`intr_frame`，然后将esp指向`intr_frame`底部，并最终调用`intr_exit`返回

在系统的主进程创建第一个用户进程(这里主要指exec系统调用以及要实现fork系统调用的时候)，涉及了上述的两个过程：

- 主进程，也就是caller是执行了exec系统调用创建了新的进程，并且返回，这里是通过int进入内核，然后自动通过intr_exit返回的
- 子进程，也就是被创建的进程要手动初始化intr_frame，然后手动跳转到intr_exit恢复到用户态
