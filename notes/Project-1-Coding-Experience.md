# Project-1: Coding Experience

如下是从Project 1总结到的一些经验

## Enum & Switch

本次项目要实现多个系统调用，其中的涉及到的就是根据不同的System call numbers进行不同的处理，其中syscall numbers是由枚举定义的

```c
#ifndef __LIB_SYSCALL_NR_H
#define __LIB_SYSCALL_NR_H

/* System call numbers. */
enum {
    /* Projects 1 and later. */
    SYS_HALT,         /* Halt the operating system. */
        SYS_EXIT,         /* Terminate this process. */
        SYS_EXEC,         /* Start another process. */
        SYS_WAIT,         /* Wait for a child process to die. */
        SYS_CREATE,       /* Create a file. */
        SYS_REMOVE,       /* Delete a file. */
        SYS_OPEN,         /* Open a file. */
        SYS_FILESIZE,     /* Obtain a file's size. */
        SYS_READ,         /* Read from a file. */
        SYS_WRITE,        /* Write to a file. */
        SYS_SEEK,         /* Change position in a file. */
        SYS_TELL,         /* Report current position in a file. */
        SYS_CLOSE,        /* Close a file. */
        SYS_PRACTICE,     /* Returns arg incremented by 1 */
        // ...
};

#endif /* lib/syscall-nr.h */
```

每一个都对应的syscall_handler的不同的执行方法，最初提供的方法是使用if来分辨的，代码非常混乱，如下是初步更换为Switch的写法

```c
switch (syscall_number) {
    case SYS_EXIT:
        f->eax = get_user_uint32(&args[1]);
        process_exit_(f->eax);
        break;
    case SYS_PRACTICE:
        f->eax = (uint32_t)(((int) get_user_uint32(&args[1])) + 1);
        break;
    case SYS_HALT:
        shutdown_power_off();
        break;
    case SYS_EXEC: f->eax = syscall_exec_handler(args); break;
    case SYS_WAIT:
        pid_t child_pid = (pid_t) get_user_uint32(&args[1]);
        f->eax = (uint32_t) process_wait(child_pid);
        break;
    case SYS_FORK:
        f->eax = (uint32_t) process_fork(f);
        break;
    case SYS_CREATE:
        char* file = (char*) get_user_uint32(&args[1]);
        unsigned initial_size = (unsigned) get_user_uint32(&args[2]);
        f->eax = proc_filesys_create(file, initial_size);
        break;
    case SYS_WRITE: f->eax = syscall_write_handler(args); break;
    default: break;
}
```

因为每个Switch case的处理方式仍然暴露在外，因此将每个分支的处理都封装为一个函数，就清晰明了很多了

```c
/* Process Control Syscalls */
static int syscall_exec_handler(uint32_t* args);
static void syscall_exit_handler(int status);
static int syscall_wait_handler(uint32_t* args);
static int syscall_fork_handler(struct intr_frame* f);
static int syscall_practice_handler(uint32_t* args);
static void syscall_halt_handler(void);

/* File Operation Syscalls */
static bool syscall_create_handler(uint32_t* args);
static int syscall_write_handler(uint32_t* args);
static int syscall_read_handler(uint32_t* args);
static int syscall_open_handler(uint32_t* args);
static int syscall_filesize_handler(uint32_t* args);
static void syscall_seek_handler(uint32_t* args);
static int syscall_tell_handler(uint32_t* args);
static void syscall_close_handler(uint32_t* args);
static bool syscall_remove_handler(uint32_t* args);

static uint32_t get_user_uint32(const uint32_t* addr);

void syscall_init(void) { intr_register_int(0x30, 3, INTR_ON, syscall_handler, "syscall"); }

static void syscall_handler(struct intr_frame* f) {

    uint32_t* args = ((uint32_t*)f->esp);
    uint32_t syscall_number = get_user_uint32(&args[0]);

    switch (syscall_number) {
            /* Process Control Syscalls */
        case SYS_PRACTICE: f->eax = syscall_practice_handler(args); break;
        case SYS_HALT: syscall_halt_handler(); break;
        case SYS_EXIT: syscall_exit_handler(get_user_uint32(&args[1])); break;
        case SYS_EXEC: f->eax = syscall_exec_handler(args); break;
        case SYS_WAIT: f->eax = syscall_wait_handler(args); break;
        case SYS_FORK: f->eax = syscall_fork_handler(f); break;

            /* File Operation Syscalls */
        case SYS_CREATE: f->eax = syscall_create_handler(args); break;
        case SYS_OPEN: f->eax = syscall_open_handler(args); break;
        case SYS_FILESIZE: f->eax = syscall_filesize_handler(args); break;
        case SYS_READ: f->eax = syscall_read_handler(args); break;
        case SYS_WRITE: f->eax = syscall_write_handler(args); break;
        case SYS_SEEK: syscall_seek_handler(args); break;
        case SYS_TELL: f->eax = syscall_tell_handler(args); break;
        case SYS_CLOSE: syscall_close_handler(args); break;
        case SYS_REMOVE: f->eax = syscall_remove_handler(args); break;
        default: break;
    }
}
```

## pointers of struct

```c
typedef struct {
    argv_t* argv_;
    bool *load_success;
    struct semaphore sema;
} process_aux_t;
```

这个在传递之间的aux不应该直接使用值，而应该用指针，父节点有真实的内容，然后aux指针指向这一块内容，子节点使用完aux之后清除的是aux，而不是父节点的对象。

下面是更改过后的写法

```c
typedef struct {
    argv_t* argv_;
    bool *load_success;
    struct semaphore *sema;
} process_aux_t;
```

```c
sema_down(&sema);
```

这样出现的问题: `sema_down()`的写法如下，中间是用while训话

```c
void sema_down(struct semaphore* sema) {
    enum intr_level old_level;

    ASSERT(sema != NULL);
    ASSERT(!intr_context());

    old_level = intr_disable();
    while (sema->value == 0) {
        list_push_back(&sema->waiters, &thread_current()->elem);
        thread_block();
    }
    sema->value--;
    intr_set_level(old_level);
}
```

以exec-once为例，main→exec-once→child-simple

原先的写法中，main在调用一次sema_down()之后，在thread_block()停下，转由exec-once执行，其在start_process()中进行sema_up()唤醒了main，之后free掉aux，其中的sema也会被free，这样在main醒来之后循环又一次被阻塞了，而这次是永久阻塞。

总之在线程之间传递的时候，尽量使用指针。

## A file is a system

可以将每个文件都看做一个系统，以proc-filesys为例，其就是一个面向进程的文件系统

其对外提供了很多接口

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

而`proc-filesys.c`进行了实现，在实现的过程中，可以有很多static的内部方法和内部对象

如下，在开头声明了很多的内部方法用于实现，这些都是不对外的，而`proc_filesys_lock`也仅仅是用于内部的

```c
typedef shared_data_t shared_file_t;

static struct lock proc_filesys_lock;

static void try_to_free_shared_file(shared_data_t *shared_file);
static int opened_files_num(opened_files_t *opened_files);
static int add_opened_file(opened_files_t *opened_files, int fd, struct file *file);
static int allocate_fd(opened_files_t *opened_files);
static struct file* look_up_opened_file(opened_files_t *opened_files, int fd);
static void close_all_opened_file(opened_files_t* opened_files);
static bool opened_files_init(opened_files_t* opened_files);
static struct file *locked_file_open(const char *file_name);
static void locked_file_close(struct file *file);

opened_files_t* new_opened_files(void) {
    opened_files_t* opened_files = (opened_files_t*) malloc (sizeof(opened_files_t));
    if (opened_files == NULL) return NULL;
    if (!opened_files_init(opened_files)) {
        free(opened_files);
        return NULL;
    }
    return opened_files;
}
```

这样的写法就很像Java的结构，每个文件都是一个类，每个类都有对外的public的接口，以及对内的private的方法，那么C也可以通过这样的写法来写

在`.c`文件的内部，还可以写内部的结构体用于实现，不对外暴漏，对外只提供一层抽象

## OOP

C虽然没有面向对象编程的语法，但是仍然可以采用面向对象的方式来编写，这里以shared_data为例

```c
typedef struct shared_data {
    struct semaphore sema;
    void* data;

    /* ref_cnt and lock for free the synched_status_t struct. */
    int ref_cnt;
    struct lock lock;
} shared_data_t;


shared_data_t* new_shared_data(void* data, int initial_ref_cnt);
bool try_to_free_shared_data(shared_data_t* shared_data);

// bool shared_data_init(shared_data_t* shared_data, int id, void* data, int initial_ref_cnt);
void* read_shared_data(shared_data_t* shared_data);
void write_shared_data(shared_data_t* shared_data, void* data);
void shared_data_inc_ref_cnt(shared_data_t* shared_data);
```

提供了关于`shared_data`的`new()`函数和`free()`函数

new的内部逻辑如下

```c
shared_data_t* new_shared_data(void* data, int initial_ref_cnt) {
    shared_data_t* shared_data = (shared_data_t*) malloc (sizeof (shared_data_t));
    if (shared_data == NULL) return NULL;
    if (!shared_data_init(shared_data, data, initial_ref_cnt)) {
        free(shared_data);
        return NULL;
    }
    return shared_data;
}
```

发现这个逻辑和Java的new是一样的，先分配内存，然后调用初始构造函数，这里的init函数是static的

这样写的好处是在创建的时候将细节都隐藏了，这样外部调用的代码就会非常的简介干净

```c
static bool process_exec_aux_init(process_exec_aux_t* process_exec_aux, argv_t* argv) {
  if (process_exec_aux == NULL) return false;

  shared_data_t* load_status = new_shared_data(NULL, 2);
  if (load_status == NULL) return false;

  shared_data_t *exit_status = new_shared_data(NULL, 2);
  if (exit_status == NULL) {
    free(load_status);
    return false;
  }

  process_exec_aux->exit_status = exit_status;
  process_exec_aux->argv_ = argv;
  process_exec_aux->load_status = load_status;

  return true;
}
```

## large-scale code migration

在这次项目中，我曾经有过一次大规模的代码迁移，即将只用于`process.c`的`synched_status`整个独立出去形成一个通用的`shared_data`

这里一口气将头文件编写，实现库函数，函数修改操作统一进行之后才进行的测试，结果出现了很大的问题，而debug又非常困难，这样浪费了好几天。

无奈，最终只能重新撤回，先在源文件中逐步修改，等接口都替换完之后再抽出。

并且如果出现了bug，与其费劲的寻找bug，不如直接重新开始编写，因为思路已经有了。

## Design

Before you start writing any code for your project, you need to create an design plan for each feature and convince yourself that your design is correct. **You must submit a design document and attend a design review** with your TA. This will help you solidify your understanding of the project and have a solid attack plan before tackling a large codebase.

[template](https://www.dropbox.com/scl/fi/49f6zekp9kxme3rdh1jqv/Project-User-Programs-Design.paper?rlkey=ghevjn0wwr4uj33e4tzph1cbx&st=jjsiedxc&dl=0)

For each task except for Concept Check, you must explain the following aspects of your proposed design. We suggest you create a section for each task which has subsections for each of the following aspects.

- Data Structures and Functions

List any `struct` definitions, global or static variables, `typedef`s, or enumerations that you will be adding or modifying (if it already exists). These should be **written with C not pseudocode**. Include a **brief explanation** (i.e. a one line comment) of the purpose of each modification. A more in depth explanation should be left for the following sections.

- Algorithms

Tell us how you plan on writing the necessary code. Your description should be at a level below the high level description of requirements given in the assignment. **Do not repeat anything that is already stated on the spec**.

On the other hand, your description should be at a level above the code itself. Don’t give a line-by-line rundown of what code you plan to write. You may use *small snippets* of pseudocode or C in places you deem appropriate. Instead, you need to convince us that your design satisfies all the requirements, **especially any edge cases**. We expect you to have read through the Pintos source code when preparing your design document, and your design document should refer to the appropriate parts of the Pintos source code when necessary to clarify your implementation.

- Synchronization

List all resources that are shared across threads and processes. For each resource, explain how the it is accessed (e.g. from an interrupt context) and describe your strategy to ensure it is shared and modified safely (i.e. no race conditions, deadlocks).

In general, the best synchronization strategies are simple and easily verifiable. If your synchronization strategy is difficult to explain, this is a good indication that you should simplify your strategy. Discuss the time and memory costs of your synchronization approach, and whether your strategy will significantly limit the concurrency of the kernel and/or user processes/threads. When discussing the concurrency allowed by your approach, explain how frequently threads will contend on the shared resources, and any limits on the number of threads that can enter independent critical sections at a single time. You should aim to avoid locking strategies that are overly coarse.

- Rationale

Tell us why your design is better than the alternatives that you considered, or point out any shortcomings it may have. You should think about whether your design is easy to conceptualize, how much coding it will require, the time/space complexity of your algorithms, and how easy/difficult it would be to extend your design to accommodate additional features.