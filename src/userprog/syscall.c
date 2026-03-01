#include "userprog/syscall.h"
#include <stdio.h>
#include <syscall-nr.h>
#include <stdlib.h>
#include <string.h>
#include "threads/interrupt.h"
#include "threads/thread.h"
#include "threads/vaddr.h"
#include "threads/palloc.h"
#include "threads/malloc.h"
#include "threads/synch.h"
#include "userprog/process.h"
#include "userprog/pagedir.h"
#include "userprog/proc-filesys.h"
#include "userprog/shared-data.h"
#include "userprog/pthread.h"
#include "devices/shutdown.h"

#define EXEC_FAILURE -1

static void syscall_handler(struct intr_frame*);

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

/* PThread syscalls */
static tid_t syscall_sys_pthread_create_handler(uint32_t* args);
static void syscall_sys_pthread_exit_handler(void);
static tid_t syscall_sys_pthread_join_handler(uint32_t* args);
static tid_t syscall_get_tid_handler(void);

/* User-level synchronization syscalls */
static bool syscall_lock_init_handler(uint32_t* args);
static bool syscall_lock_acquire_handler(uint32_t* args);
static bool syscall_lock_release_handler(uint32_t* args);
static bool syscall_sema_init_handler(uint32_t* args);
static bool syscall_sema_down_handler(uint32_t* args);
static bool syscall_sema_up_handler(uint32_t* args);

static uint32_t get_user_uint32(const uint32_t* addr);

void syscall_init(void) { intr_register_int(0x30, 3, INTR_ON, syscall_handler, "syscall"); }

static void syscall_handler(struct intr_frame* f) {

  uint32_t* args = ((uint32_t*)f->esp);

  /*
   * The following print statement, if uncommented, will print out the syscall
   * number whenever a process enters a system call. You might find it useful
   * when debugging. It will cause tests to fail, however, so you should not
   * include it in your final submission.
   */
  // printf("System call number: %d\n", args[0]);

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

    /* PThread Syscalls */
    case SYS_PT_CREATE: f->eax = syscall_sys_pthread_create_handler(args); break;
    case SYS_PT_EXIT: syscall_sys_pthread_exit_handler(); break;
    case SYS_PT_JOIN: f->eax = syscall_sys_pthread_join_handler(args); break;
    case SYS_GET_TID: f->eax = syscall_get_tid_handler(); break;

    /* User-level synchronization syscalls */
    case SYS_LOCK_INIT: f->eax = syscall_lock_init_handler(args); break;
    case SYS_LOCK_ACQUIRE: f->eax = syscall_lock_acquire_handler(args); break;
    case SYS_LOCK_RELEASE: f->eax = syscall_lock_release_handler(args); break;
    case SYS_SEMA_INIT: f->eax = syscall_sema_init_handler(args); break;
    case SYS_SEMA_UP: f->eax = syscall_sema_up_handler(args); break;
    case SYS_SEMA_DOWN: f->eax = syscall_sema_down_handler(args); break;

    default: break;
  }
}

static int get_user_byte(const uint8_t* addr);
static bool put_user_byte(uint8_t* addr, uint8_t byte);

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

/**
 * @brief the handler of EXEC syscall.
 * @returns the new process’s program id (pid). If the program cannot load or run for any reason, return -1.
 * @note syscall function prototype: lib/user/syscall.c: pid_t exec(const char* file)
 */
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

/**
 * @brief the handler of EXIT syscall.
 * @note syscall function prototype: lib/user/syscall.c: void exit(int status)
 */
static void syscall_exit_handler(int status) {
  handle_exit_status(status);
  process_exit();
}

/**
 * @brief the handler of WAIT syscall.
 * @note syscall function prototype: lib/user/syscall.c: int wait(pid_t pid)
 */
static int syscall_wait_handler(uint32_t* args) {
  pid_t child_pid = get_user_uint32(&args[1]);
  return process_wait(child_pid);
}

/**
 * @brief the handler of FORK syscall.
 * @note syscall function prototype: lib/user/syscall.c: pid_t fork(void)
 */
static int syscall_fork_handler(struct intr_frame* f) {
  return process_fork(f);
}

/**
 * @brief the handler of FORK syscall.
 * @note syscall function prototype: lib/user/syscall.c: int practice(int i)
 */
static int syscall_practice_handler(uint32_t* args) {
  return ((int) get_user_uint32(&args[1])) + 1;
}

/**
 * @brief the handler of HALT syscall.
 * @note syscall function prototype: lib/user/syscall.c: void halt(void)
 */
static void syscall_halt_handler(void) {
  shutdown();
}


/**
 * @brief the handler of EXIT syscall.
 * @note syscall function prototype: lib/user/syscall.c: int write(int fd, const void* buffer, unsigned size)
 */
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

/**
 * @brief the handler of EXIT syscall.
 * @note syscall function prototype: lib/user/syscall.c: bool create(const char* file, unsigned initial_size)
 */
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

/**
 * @brief the handler of OPEN syscall.
 * @note syscall function prototype: lib/user/syscall.c: int open(const char* file)
 */
static int syscall_open_handler(uint32_t* args) {
  const char* ufile = (char*) get_user_uint32(&args[1]);
  char* kfile = copy_user_str(ufile);
  if (kfile == NULL)
    syscall_exit_handler(EXEC_FAILURE);
  int fd = proc_filesys_open(kfile);
  free(kfile);
  return fd;
}

/**
 * @brief the handler of FILESIZE syscall.
 * @note syscall function prototype: lib/user/syscall.c: int filesize(int fd)
 */
static int syscall_filesize_handler(uint32_t* args) {
  int fd = get_user_uint32(&args[1]);
  return proc_filesys_filesize(fd);
}

/**
 * @brief the handler of READ syscall.
 * @note syscall function prototype: lib/user/syscall.c: int read(int fd, void* buffer, unsigned size)
 */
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

/**
 * @brief the handler of READ syscall.
 * @note syscall function prototype: lib/user/syscall.c: void seek(int fd, unsigned position)
 */
static void syscall_seek_handler(uint32_t* args) {
  int fd = get_user_uint32(&args[1]);
  unsigned position = get_user_uint32(&args[2]);
  proc_filesys_seek(fd, position);
}

/**
 * @brief the handler of TELL syscall.
 * @note syscall function prototype: lib/user/syscall.c: unsigned tell(int fd)
 */
static int syscall_tell_handler(uint32_t* args) {
  int fd = get_user_uint32(&args[1]);
  return proc_filesys_tell(fd);
}

/**
 * @brief the handler of CLOSE syscall.
 * @note syscall function prototype: lib/user/syscall.c: void close(int fd)
 */
static void syscall_close_handler(uint32_t* args) {
  int fd = get_user_uint32(&args[1]);
  proc_filesys_close(fd);
}

/**
 * @brief the handler of REMOVE syscall.
 * @note syscall function prototype: lib/user/syscall.c: bool remove(const char* file)
 */
static bool syscall_remove_handler(uint32_t* args) {
  const char* ufile_name = (char*) get_user_uint32(&args[1]);
  char* kfile_name = copy_user_str(ufile_name);
  if (kfile_name == NULL)
    syscall_exit_handler(EXEC_FAILURE);
  bool remove_status = proc_filesys_remove(kfile_name);
  free(kfile_name);
  return remove_status;
}

/* PThread syscalls */
/**
 * @brief the handler of SYS_PTHREAD_CREATE syscall.
 * @note syscall function prototype: lib/user/syscall.c: tid_t sys_pthread_create(stub_fun sfun, pthread_fun tfun, const void* arg)
 */
static tid_t syscall_sys_pthread_create_handler(uint32_t* args) {

  stub_fun sf = (stub_fun) get_user_uint32(&args[1]);
  pthread_fun tf = (pthread_fun) get_user_uint32(&args[2]);
  void* arg = (void*) get_user_uint32(&args[3]);

  return pthread_execute(sf, tf, arg);
  
}

/**
 * @brief the handler of SYS_PTHREAD_EXIT syscall.
 * @note syscall function prototype: lib/user/syscall.c: void sys_pthread_exit()
 */
static void syscall_sys_pthread_exit_handler(void) {
  // PANIC("This function is not implemented");
  pthread_exit();
}

/**
 * @brief the handler of SYS_PTHREAD_JOIN syscall.
 * @note syscall function prototype: lib/user/syscall.c: tid_t sys_pthread_join(tid_t tid)
 */
static tid_t syscall_sys_pthread_join_handler(uint32_t* args) {
  tid_t tid = (tid_t) get_user_uint32(&args[1]);
  return pthread_join(tid);
}

/**
 * @brief the handler of GET_TID syscall.
 * @note syscall function prototype: lib/user/syscall.c: tid_t get_tid(void)
 */
static tid_t syscall_get_tid_handler(void) {
  return thread_current()->tid;
}

/* User-level synchronization syscalls */
/**
 * @brief the handler of LOCK_INIT syscall.
 * @note syscall function prototype: lib/user/syscall.c: bool lock_init(lock_t* lock)
 */
static bool syscall_lock_init_handler(uint32_t* args) {
  // PANIC("This function is not implemented");
  struct lock* lock = (struct lock*) get_user_uint32(&args[1]);
  lock_init(lock);
  return true;
}

/**
 * @brief the handler of LOCK_ACQUIRE syscall.
 * @note syscall function prototype: lib/user/syscall.c: void lock_acquire(lock_t* lock)
 */
static bool syscall_lock_acquire_handler(uint32_t* args) {
  struct lock* lock = (struct lock*) get_user_uint32(&args[1]);
  lock_acquire(lock);
  return true;
}

/**
 * @brief the handler of LOCK_RELEASE syscall.
 * @note syscall function prototype: lib/user/syscall.c: void lock_release(lock_t* lock)
 */
static bool syscall_lock_release_handler(uint32_t* args UNUSED) {
  struct lock* lock = (struct lock*) get_user_uint32(&args[1]);
  lock_release(lock);
  return true;
}

/**
 * @brief the handler of SEMA_INIT syscall.
 * @note syscall function prototype: lib/user/syscall.c: bool sema_init(sema_t* sema, int val)
 */
static bool syscall_sema_init_handler(uint32_t* args) {
  struct semaphore* sema = (struct semaphore*) get_user_uint32(&args[1]);
  int val = (int) get_user_uint32(&args[2]);
  sema_init(sema, val);
  return true;
}

/**
 * @brief the handler of SEMA_DOWN syscall.
 * @note syscall function prototype: lib/user/syscall.c: void sema_down(sema_t* sema)
 */
static bool syscall_sema_down_handler(uint32_t* args UNUSED) {
  struct semaphore* sema = (struct semaphore*) get_user_uint32(&args[1]);
  sema_down(sema);
  return true;
}

/**
 * @brief the handler of SEMA_UP syscall.
 * @note syscall function prototype: lib/user/syscall.c: void sema_up(sema_t* sema)
 */
static bool syscall_sema_up_handler(uint32_t* args UNUSED) {
  struct semaphore* sema = (struct semaphore*) get_user_uint32(&args[1]);
  sema_up(sema);
  return true;
}
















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