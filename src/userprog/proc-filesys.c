#include "userprog/proc-filesys.h"
#include "userprog/process.h"
#include "filesys/filesys.h"
#include "filesys/file.h"
#include "threads/thread.h"
#include "threads/malloc.h"
#include "devices/input.h"

#include <stdio.h>
#include <string.h>

#define MAX_OPENED_FILES 128
#define MIN_USER_FD 2 // 0 and 1 is occupied.

typedef struct {
    int fd;
    shared_data_t *shared_file;
    struct list_elem elem;
} opened_file_elem_t;

typedef shared_data_t shared_file_t;

static struct lock read_write_lock;

static bool opened_file_elem_init(opened_file_elem_t *opened_file_elem, int fd, struct file *file);
static void try_to_free_shared_file(shared_data_t *shared_file);
static void free_opened_file_elem(opened_file_elem_t *opened_file_elem);
static int opened_files_num(opened_files_t *opened_files);
static int add_opened_file(opened_files_t *opened_files, int fd, struct file *file);
static int allocate_fd(opened_files_t *opened_files);
static struct file* look_up_opened_file(int fd);
static opened_file_elem_t* look_up_opened_file_elem(int fd);
static void remove_opened_file_elem(opened_file_elem_t* opened_file_elem);
static void close_all_opened_file(opened_files_t* opened_files);

bool opened_files_init(opened_files_t* opened_files) {
    if (opened_files == NULL) return false;
    lock_init(&opened_files->lock);
    opened_files->opened_file_cnt = 0;
    opened_files->next_fd = MIN_USER_FD; 
    list_init(&opened_files->opened_file_list);
    return true;
}

/**
 * @brief close all opened files of current process and free the opened_files.
 */
void free_opened_files(opened_files_t* opened_files) {
    // if (opened_files == NULL) return;
    // close_all_opened_file(opened_files);
    // free(opened_files);
    return;
}


void proc_filesys_init(void) {
    lock_init(&read_write_lock);
}

/**
 * @brief Creates a new file called `file` initially `initial_size` bytes in size. 
 * @returns true if successful, false otherwise. 
 * @note Creating a new file does not open it: opening the new file is a separate operation which would require an `open` system call.
 */
bool proc_filesys_create(const char *file, unsigned initial_size) {
    return filesys_create(file, initial_size);
}

/**
 * @brief Deletes the file named file.
 * @returns true if successful, false otherwise. 
 * @note A file may be removed regardless of whether it is open or closed, and removing an open file does not close it. 
 * @details When a file is removed any process which has a file descriptor for that file may continue to use that descriptor. This means that they can read and write from the file. The file will not have a name, and no other processes will be able to open it, but it will continue to exist until all file descriptors referring to the file are closed or the machine shuts down.
 */
bool proc_filesys_remove(const char *file) {
    return filesys_remove(file);
}

/**
 * @brief Opens the file named `file`.
 * @returns a nonnegative integer handle called a “file descriptor” (fd), or -1 if the file could not be opened. 
 * - File descriptors numbered 0 and 1 are reserved for the console: 0 (`STDIN_FILENO`) is standard input and 1 (`STDOUT_FILENO`) is standard output. `open` should never return either of these file descriptors, which are valid as system call arguments only as explicitly described below.
 * 
 * @note Each process has an independent set of file descriptors. File descriptors in Pintos are not inherited by child processes created by `exec`.
 * 
 * When a single file is opened more than once, whether by a single process or different processes, each open returns a new file descriptor. Different file descriptors for a single file are closed independently in separate calls to `close` and they do **not** share a file position.
 */
int proc_filesys_open(const char *file_name) {

    opened_files_t *opened_files = thread_current()->pcb->opened_files;

    if (opened_files_num(opened_files) >= MAX_OPENED_FILES) return -1;
    struct file *file = filesys_open(file_name);
    if (file == NULL) return -1;

    int fd = add_opened_file(opened_files, allocate_fd(opened_files), file);
    if (fd == -1)  
        file_close(file);

    return fd;
}

/**
 * @returns the size, in bytes, of the open file with file descriptor `fd`. Returns `-1` if `fd` does not correspond to an entry in the file descriptor table.
 */
int proc_filesys_filesize(int fd) {
    struct file *file = look_up_opened_file(fd);
    if (file == NULL) return -1;
    return file_length(file);
}

/**
 * @brief Reads `size` bytes from the file open as `fd` into `buffer`.
 * @returns the number of bytes actually read (0 at end of file), or -1 if the file could not be read (due to a condition other than end of file, such as `fd` not corresponding to an entry in the file descriptor table). `STDIN_FILENO` reads from the keyboard using the `input_getc` function in `devices/input.c`.
 */
int proc_filesys_read(int fd, void *buffer, unsigned size) {
    int read_size;
    if (fd == STDOUT_FILENO) {
        read_size = -1;
    } else if (fd == STDIN_FILENO) {
        *((uint8_t*)buffer) = input_getc();
        read_size = 1;
    } else {
        struct file *file = look_up_opened_file(fd);
        if (file == NULL) return -1;
        lock_acquire(&read_write_lock);
        read_size = file_read(file, buffer, size);
        lock_release(&read_write_lock);
    }
    return read_size;
}

/**
 * @brief Writes `size` bytes from `buffer` to the open file with file descriptor `fd`.
 * @returns the number of bytes actually written, which may be less than `size` if some bytes could not be written. Returns `-1` if `fd` does not correspond to an entry in the file descriptor table.
 * 
 * @note Writing past end-of-file would normally extend the file, but file growth is not implemented by the basic file system. The expected behavior is to write as many bytes as possible up to end-of-file and return the actual number written, or 0 if no bytes could be written at all.
 * 
 * @note File descriptor 1 writes to the console. Your code to write to the console should write all of `buffer` in one call to the `putbuf` function `lib/kernel/console.c`, at least as long as size is not bigger than a few hundred bytes. It is reasonable to break up larger buffers. Otherwise, lines of text output by different processes may end up interleaved on the console, confusing both human readers and our autograder.
 */
int proc_filesys_write(int fd, const void *buffer, unsigned size) {
    if (fd == STDOUT_FILENO) {
        int len = strlen(buffer);
        putbuf(buffer, len);
        return len;
    } else if (fd == STDIN_FILENO) {
        return -1;
    } else {
        struct file *file = look_up_opened_file(fd);
        if (file == NULL) return -1;
        lock_acquire(&read_write_lock);
        return file_write(file, buffer, size);
        lock_release(&read_write_lock);
    }
}

/**
 * @brief Changes the next byte to be read or written in open file fd to position, expressed in bytes from the beginning of the file. Thus, a position of 0 is the file’s start. If fd does not correspond to an entry in the file descriptor table, this function should do nothing.
 * @note A seek past the current end of a file is not an error. A later read obtains 0 bytes, indicating end of file. A later write extends the file, filling any unwritten gap with zeros. However, in Pintos files have a fixed length until Project File Systems is complete, so writes past end-of-file will return an error. These semantics are implemented in the file system and do not require any special effort in the syscall implementation.
 */
void proc_filesys_seek(int fd, unsigned position) {
    struct file *file = look_up_opened_file(fd);
    if (file == NULL) return;
    file_seek(file, position);
}

/**
 * @returns the position of the next byte to be read or written in open file fd, expressed in bytes from the beginning of the file.
 * @note If the operation is unsuccessful, it can either exit with -1 or it can just fail silently.
 */
int proc_filesys_tell(int fd) {
    struct file *file = look_up_opened_file(fd);
    if (file == NULL) return -1;
    return file_tell(file);
}

/**
 * @brief Closes file descriptor fd. Exiting or terminating a process must implicitly close all its open file descriptors, as if by calling this function for each one.
 * @note If the operation is unsuccessful, it can either exit with -1 or it can just fail silently.
 */
void proc_filesys_close(int fd) {
    if (fd == STDOUT_FILENO || fd == STDIN_FILENO) return;
    opened_file_elem_t *opened_file_elem = look_up_opened_file_elem(fd);
    if (opened_file_elem == NULL) return;
    remove_opened_file_elem(opened_file_elem);
}

/**
 * @brief Allocates a new file descriptor.
 */
static int allocate_fd(opened_files_t *opened_files) {
    if (opened_files == NULL) return -1;
    int new_fd;
    lock_acquire(&opened_files->lock);
    new_fd = opened_files->next_fd++;
    lock_release(&opened_files->lock);
    return new_fd;
}

/**
 * @returns the number of opened files of current process.
 */
static int opened_files_num(opened_files_t *opened_files) {
    ASSERT(opened_files != NULL);
    int opened_files_cnt;
    lock_acquire(&opened_files->lock);
    opened_files_cnt = opened_files->opened_file_cnt;
    lock_release(&opened_files->lock);
    return opened_files_cnt;
}

/**
 * @brief add the opened file into the list of current process.
 */
static void add_opened_file_elem(opened_files_t *opened_files, opened_file_elem_t* opened_file_elem) {
    lock_acquire(&opened_files->lock);
    list_push_back(&opened_files->opened_file_list, &opened_file_elem->elem);
    opened_files->opened_file_cnt++;
    lock_release(&opened_files->lock);
}

/**
 * @brief add the opened file into the list of current process.
 * @returns the fd of the file if add successfully, -1 otherwise.
 */
static int add_opened_file(opened_files_t *opened_files, int fd, struct file *file) {
    if (opened_files == NULL || file == NULL) return -1;
    if (fd < MIN_USER_FD) return -1;

    shared_file_t *shared_file = new_shared_data(file, 1);
    if (shared_file == NULL) return -1;
    if (!list_add_shared_data(&opened_files->opened_file_list, fd, shared_file)) {
        free(shared_file);
        return -1;
    }

    return fd;
}

/**
 * @returns the opened_file_elem corresponding to the fd from the opened_files in process.
 */
static opened_file_elem_t* look_up_opened_file_elem(int fd) {
    opened_files_t *opened_files = thread_current()->pcb->opened_files;
    struct list *opened_files_list = &opened_files->opened_file_list;
    struct list_elem *e;
    opened_file_elem_t *opened_file_elem, *ret_opened_file_elem = NULL;

    lock_acquire(&opened_files->lock);
    for (e = list_begin(opened_files_list); e != list_end(opened_files_list); e = list_next(e)) {
        opened_file_elem = list_entry(e, opened_file_elem_t, elem);
        if (opened_file_elem->fd == fd) {
            ret_opened_file_elem = opened_file_elem;
            break;
        } else if (opened_file_elem->fd > fd) {
            break;
        }
    }
    lock_release(&opened_files->lock);

    return ret_opened_file_elem;
}


/**
 * @returns the open file description according to the @param fd
 */
static struct file* look_up_opened_file(int fd) {
    opened_file_elem_t *opened_file_elem = look_up_opened_file_elem(fd);
    if (opened_file_elem == NULL) return NULL;
    return (struct file*) opened_file_elem->shared_file->data;
}

/**
 * @brief removes the opened_file_elem from the list.
 */
static void remove_opened_file_elem(opened_file_elem_t* opened_file_elem) {
    opened_files_t *opened_files = thread_current()->pcb->opened_files;

    lock_acquire(&opened_files->lock);
    list_remove(&opened_file_elem->elem);
    opened_files->opened_file_cnt--;
    lock_release(&opened_files->lock);

    free_opened_file_elem(opened_file_elem);
}


/**
 * @brief clear all opened files of current process.
 */
static void close_all_opened_file(opened_files_t* opened_files) {
    struct list *opened_files_list = &opened_files->opened_file_list;
    struct list_elem *e = list_begin(opened_files_list), *next_e = NULL;
    opened_file_elem_t* opened_file_elem = NULL;
    while (e != list_end(opened_files_list)) {
        next_e = list_next(e);
        opened_file_elem = list_entry(e, opened_file_elem_t, elem);
        remove_opened_file_elem(opened_file_elem);
        e = next_e;
    }
    return;
}



/* ------------------------------- static method ---------------------------------- */

static bool opened_file_elem_init(opened_file_elem_t *opened_file_elem, int fd, struct file *file) {
    if (opened_file_elem == NULL) return false;
    shared_data_t *shared_file = (shared_data_t*) malloc (sizeof (shared_data_t));
    if (shared_file == NULL) return false;
    shared_data_init(shared_file, 0, file, 1);
    opened_file_elem->fd = fd;
    opened_file_elem->shared_file = shared_file;
    return true;
}

static void try_to_free_shared_file(shared_data_t *shared_file) {
    struct file *file = (struct file*)shared_file->data;
    if (try_to_free_shared_data(shared_file))
        file_close(file);
}

static void free_opened_file_elem(opened_file_elem_t *opened_file_elem) {
    try_to_free_shared_file(opened_file_elem->shared_file);
    free(opened_file_elem);
}