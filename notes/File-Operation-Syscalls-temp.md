# File Operation Syscalls

## Syscall signatures

如下是需求

### create

```
bool create (const char *file, unsigned initial_size)
```

Creates a new file called `file` initially `initial_size` bytes in size. Returns true if successful, false otherwise. Creating a new file does not open it: opening the new file is a separate operation which would require an `open` system call.

### remove

```
bool remove (const char *file)
```

Deletes the file named `file`. Returns true if successful, false otherwise. A file may be removed regardless of whether it is open or closed, and removing an open file does not close it. See [this section](https://cs162.org/static/proj/proj-userprog/docs/faq/syscalls/#what-happens-when-an-open-file-is-removed) of the FAQ for more details.

### open

```
int open (const char *file)
```

Opens the file named `file`. Returns a nonnegative integer handle called a “file descriptor” (fd), or -1 if the file could not be opened.

File descriptors numbered 0 and 1 are reserved for the console: 0 (`STDIN_FILENO`) is standard input and 1 (`STDOUT_FILENO`) is standard output. `open` should never return either of these file descriptors, which are valid as system call arguments only as explicitly described below.

Each process has an independent set of file descriptors. File descriptors in Pintos are not inherited by child processes created by `exec`.

When a single file is opened more than once, whether by a single process or different processes, each open returns a new file descriptor. Different file descriptors for a single file are closed independently in separate calls to `close` and they do **not** share a file position.

> 也就是说，open可以打开多次，其实是一个文件创建了不同的open file description，然后close仅仅是关闭这些open file description罢了

### filesize

```
int filesize (int fd)
```

Returns the size, in bytes, of the open file with file descriptor `fd`. Returns `-1` if `fd` does not correspond to an entry in the file descriptor table.

### read

```
int read (int fd, void *buffer, unsigned size)
```

Reads `size` bytes from the file open as `fd` into `buffer`. Returns the number of bytes actually read (0 at end of file), or -1 if the file could not be read (due to a condition other than end of file, such as `fd` not corresponding to an entry in the file descriptor table). `STDIN_FILENO` reads from the keyboard using the `input_getc` function in `devices/input.c`.

### write

```
int write (int fd, const void *buffer, unsigned size)
```

Writes `size` bytes from `buffer` to the open file with file descriptor `fd`. Returns the number of bytes actually written, which may be less than `size` if some bytes could not be written. Returns `-1` if `fd` does not correspond to an entry in the file descriptor table.

Writing past end-of-file would normally extend the file, but file growth is not implemented by the basic file system. The expected behavior is to write as many bytes as possible up to end-of-file and return the actual number written, or 0 if no bytes could be written at all.

File descriptor 1 writes to the console. Your code to write to the console should write all of `buffer` in one call to the `putbuf` function `lib/kernel/console.c`, at least as long as size is not bigger than a few hundred bytes. It is reasonable to break up larger buffers. Otherwise, lines of text output by different processes may end up interleaved on the console, confusing both human readers and our autograder.

### seek

```
void seek (int fd, unsigned position)
```

Changes the next byte to be read or written in open file `fd` to `position`, expressed in bytes from the beginning of the file. Thus, a position of 0 is the file’s start. If `fd` does not correspond to an entry in the file descriptor table, this function should do nothing.

A `seek` past the current end of a file is not an error. A later read obtains 0 bytes, indicating end of file. A later write extends the file, filling any unwritten gap with zeros. However, in Pintos files have a fixed length until Project File Systems is complete, so writes past end-of-file will return an error. These semantics are implemented in the file system and do not require any special effort in the syscall implementation.

### tell

```
int tell(int fd)
```

Returns the position of the next byte to be read or written in open file `fd`, expressed in bytes from the beginning of the file. If the operation is unsuccessful, it can either `exit` with `-1` or it can just fail silently.

### close

```
void close (int fd)
```

Closes file descriptor `fd`. Exiting or terminating a process must implicitly close all its open file descriptors, as if by calling this function for each one. If the operation is unsuccessful, it can either `exit` with `-1` or it can just fail silently.

## Analysis

分析

在filesys库中是已经提供了的库函数，但是根据所提供的内容，实际上并没有file descriptor的内容，也就是说，这个需要我们自己来实现。

因此需要独立创建一个用户级别的文件系统user_filesys来实现file descriptor的内容

> - <del>这里filesys提供的相当于C中的fopen, fread, fwrite之类的底层的信息，其控制的内容是struct file*</del>
> - <del>但是我们要给上层提供的是使用fd来实现的接口，这个接口需要我们自己来实现的。</del>

![image-20260130152432066](.image/image-20260130152432066.png)

系统中已有的filesys已经实现了对Open File Description的操作

如下是提供的该结构

```c
/* An open file. */
struct file {
    struct inode* inode; /* File's inode. */
    off_t pos;           /* Current position. */
    bool deny_write;     /* Has file_deny_write() been called? */
};
```

并且已经有了一些接口了（在下面会列出来）

而我们现在要做的，就是将这些接口封装为使用`file descriptor`来操作的，实际上就是要添加一层映射。当然这一层映射仍然是在内核中的，而不是在用户层的

如下是已经有了的一些接口，我们这里要先分析其中的接口，然后才能实现

如下是对打开的文件进行操作的

```c
/* Opening and closing files. */
struct file* file_open(struct inode*);
struct file* file_reopen(struct file*);
void file_close(struct file*);
struct inode* file_get_inode(struct file*);

/* Reading and writing. */
off_t file_read(struct file*, void*, off_t);
off_t file_read_at(struct file*, void*, off_t size, off_t start);
off_t file_write(struct file*, const void*, off_t);
off_t file_write_at(struct file*, const void*, off_t size, off_t start);

/* Preventing writes. */
void file_deny_write(struct file*);
void file_allow_write(struct file*);

/* File position. */
void file_seek(struct file*, off_t);
off_t file_tell(struct file*);
off_t file_length(struct file*);
```

如下是对文件系统进行操作的

```c
void filesys_init(bool format);
void filesys_done(void);
bool filesys_create(const char* name, off_t initial_size);
struct file* filesys_open(const char* name);
bool filesys_remove(const char* name);
```

接下来对于每个系统调用函数进行具体分析，然后最后构建统一的数据结构

### create

```c
bool create (const char *file, unsigned initial_size)
```

Creates a new file called `file` initially `initial_size` bytes in size. Returns true if successful, false otherwise. Creating a new file does not open it: opening the new file is a separate operation which would require an `open` system call.

> 【思路】这里就直接调用`filesys_create`即可吧

### remove

```c
bool remove (const char *file)
```

Deletes the file named `file`. Returns true if successful, false otherwise. A file may be removed regardless of whether it is open or closed, and removing an open file does not close it. See [this section](https://cs162.org/static/proj/proj-userprog/docs/faq/syscalls/#what-happens-when-an-open-file-is-removed) of the FAQ for more details.

> 【this section】
>
> What happens when an open file is removed?
>
> You should implement the standard Unix semantics for files. That is, when a file is removed any process which has a file descriptor for that file may continue to use that descriptor. This means that they can read and write from the file. The file will not have a name, and no other processes will be able to open it, but it will continue to exist until all file descriptors referring to the file are closed or the machine shuts down.

### open

```c
int open (const char *file)
```

Opens the file named `file`. Returns a nonnegative integer handle called a “file descriptor” (fd), or -1 if the file could not be opened.

File descriptors numbered 0 and 1 are reserved for the console: 0 (`STDIN_FILENO`) is standard input and 1 (`STDOUT_FILENO`) is standard output. `open` should never return either of these file descriptors, which are valid as system call arguments only as explicitly described below.

Each process has an independent set of file descriptors. File descriptors in Pintos are not inherited by child processes created by `exec`.

When a single file is opened more than once, whether by a single process or different processes, each open returns a new file descriptor. Different file descriptors for a single file are closed independently in separate calls to `close` and they do **not** share a file position.

> 也就是说，open可以打开多次，其实是一个文件创建了不同的open file description，然后close仅仅是关闭这些open file description罢了
>
> 【这里需要有不同的映射啊】
>
> - <del>所以在内核中，需要有一个集合，维护全部的open file description，这个就维护在proc-filesys.c当中吧</del> 不需要这个结构
> - 只需要在process中，维护一个映射即可，能够将fd映射到file即可。
>
> 这里需要创建一个结构，需要有一个id，

### filesize

```c
int filesize (int fd)
```

Returns the size, in bytes, of the open file with file descriptor `fd`. Returns `-1` if `fd` does not correspond to an entry in the file descriptor table.

> 【结果】这里直接调用`file_length()`即可

### read

```
int read (int fd, void *buffer, unsigned size)
```

Reads `size` bytes from the file open as `fd` into `buffer`. Returns the number of bytes actually read (0 at end of file), or -1 if the file could not be read (due to a condition other than end of file, such as `fd` not corresponding to an entry in the file descriptor table). `STDIN_FILENO` reads from the keyboard using the `input_getc` function in `devices/input.c`.

> 【结论】
>
> 1. 如果fd对应的不是一个打开的文件，那么直接返回-1
> 2. 如果文件已经到了EOF，那么直接返回0
> 3. 如果fd是STDIN_FILENO，那么就直接读取一个字符吧，然后返回1
> 4. 如果fd是STDOUT_FILENO, 那么也返回-1吧

### write

```c
int write (int fd, const void *buffer, unsigned size)
```

Writes `size` bytes from `buffer` to the open file with file descriptor `fd`. Returns the number of bytes actually written, which may be less than `size` if some bytes could not be written. Returns `-1` if `fd` does not correspond to an entry in the file descriptor table.

Writing past end-of-file would normally extend the file, but file growth is not implemented by the basic file system. The expected behavior is to write as many bytes as possible up to end-of-file and return the actual number written, or 0 if no bytes could be written at all.

File descriptor 1 writes to the console. Your code to write to the console should write all of `buffer` in one call to the `putbuf` function `lib/kernel/console.c`, at least as long as size is not bigger than a few hundred bytes. It is reasonable to break up larger buffers. Otherwise, lines of text output by different processes may end up interleaved on the console, confusing both human readers and our autograder.

> 【思路】
>
> 这里我们先实现这个的任务吧

### seek

```
void seek (int fd, unsigned position)
```

Changes the next byte to be read or written in open file `fd` to `position`, expressed in bytes from the beginning of the file. Thus, a position of 0 is the file’s start. If `fd` does not correspond to an entry in the file descriptor table, this function should do nothing.

A `seek` past the current end of a file is not an error. A later read obtains 0 bytes, indicating end of file. A later write extends the file, filling any unwritten gap with zeros. However, in Pintos files have a fixed length until Project File Systems is complete, so writes past end-of-file will return an error. These semantics are implemented in the file system and do not require any special effort in the syscall implementation.

### tell

```
int tell(int fd)
```

Returns the position of the next byte to be read or written in open file `fd`, expressed in bytes from the beginning of the file. If the operation is unsuccessful, it can either `exit` with `-1` or it can just fail silently.

### close

```
void close (int fd)
```

Closes file descriptor `fd`. Exiting or terminating a process must implicitly close all its open file descriptors, as if by calling this function for each one. If the operation is unsuccessful, it can either `exit` with `-1` or it can just fail silently.

---



在上述内容中，可以分为如下两类

- open和close，这是创建和关闭的
- 剩下的read, write, seek, tell, filesize等实际上都是需要能够根据open得到的结果来获取信息的。

这里我们需要一个结构了，也就是shared_data吧

原先的shared_data是如下的结构，下面要进行重组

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

1. 首先这个东西是不一定需要信号量的，也就是我们可以将信号量提取出来，专门设计成同步的内容嘛？
2. 同时这个id也需要提取出来吧？因为shared_data并不需要这个id吧，这个id专门用于给

> 这里先暂不修改，先使用原先的内容，因为要删减的内容仅仅是冗余嘛，并不影响使用，首先在此基础上进行使用，后续再修改原有的内容

> 【Note】学习如下的这个静态变量的方法，这里可以使用哈
>
> ```c
> /* Returns a tid to use for a new thread. */
> static tid_t allocate_tid(void) {
>     static tid_t next_tid = 1;
>     tid_t tid;
> 
>     lock_acquire(&tid_lock);
>     tid = next_tid++;
>     lock_release(&tid_lock);
> 
>     return tid;
> }
> ```

### file_deny_write & file_allow_write

While a user process is running, you must ensure that nobody can modify its executable on disk. The `rox-*` tests check that this has been implemented correctly. The functions `file_deny_write` and `file_allow_write` can assist with this feature. Denying writes to executables backing live processes is important because an operating system may load code pages from the file lazily, or may page out some code pages and reload them from the file later. In Pintos, this is technically not a concern because the file is loaded into memory in its entirety before execution begins, and Pintos does not implement demand paging of any sort. However, you are still required to implement this, as it is good practice

这里不仅仅是在load的时候被添加了？因为一个程序可能被执行多次？如果是当前进行exec或者fork，那么可以监管到，但是对于一个系统，应该不是这样的了吧？

应该保留一个全局的list，这样当list不会是

- <del>这就需要在</del>

观察源码，可以看到如下的情况，也就是说这个代码的实现依靠的是对inode的计数，因此不需要process_file的内容吧

```c
/* Re-enables write operations on FILE's underlying inode.
   (Writes might still be denied by some other file that has the
   same inode open.) */
void file_allow_write(struct file* file) {
    ASSERT(file != NULL);
    if (file->deny_write) {
        file->deny_write = false;
        inode_allow_write(file->inode);
    }
}

/* Re-enables writes to INODE.
   Must be called once by each inode opener who has called
   inode_deny_write() on the inode, before closing the inode. */
void inode_allow_write(struct inode* inode) {
    ASSERT(inode->deny_write_cnt > 0);
    ASSERT(inode->deny_write_cnt <= inode->open_cnt);
    inode->deny_write_cnt--;
}

/* Prevents write operations on FILE's underlying inode
   until file_allow_write() is called or FILE is closed. */
void file_deny_write(struct file* file) {
    ASSERT(file != NULL);
    if (!file->deny_write) {
        file->deny_write = true;
        inode_deny_write(file->inode);
    }
}

/* Disables writes to INODE.
   May be called at most once per inode opener. */
void inode_deny_write(struct inode* inode) {
    inode->deny_write_cnt++;
    ASSERT(inode->deny_write_cnt <= inode->open_cnt);
}
```

- 进程是通过exec和fork的时候进行创建的，需要在这两个的时候调用file_deny_write()
- 然后在process_exit()的时候，准确的说是free_process的时候要删除吧？因为这个是真的不好搞吧？
- 但是使用shared_file真的太费功夫了，不如就直接通过文件名打开即可？

### fork

现在还需要在fork的时候将文件全都给复制过去吧

下面是一个小插曲

![image-20260202170652277](.image/image-20260202170652277.png)

应该static的函数是不在乎上下的顺序的，但是static在下面的话不能被上面的非static函数调用，除非是提前声明了



下面是要在fork的时候要能够复制所有的文件吧。