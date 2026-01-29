#include "userprog/syscall.h"
#include <stdio.h>
#include <syscall-nr.h>
#include "threads/interrupt.h"
#include "threads/thread.h"
#include "threads/vaddr.h"
#include "threads/palloc.h"
#include "threads/malloc.h"
#include "userprog/process.h"
#include "userprog/pagedir.h"
#include "devices/shutdown.h"

static void syscall_handler(struct intr_frame*);

static void syscall_exec_handler(uint32_t* args, uint32_t* eax);
static void syscall_fork_handler(struct intr_frame* f);

static bool copy_from_user_space(uint8_t* dest, uint8_t* src, size_t max_size);

static uint32_t get_user_uint32(const uint32_t* addr);

void syscall_init(void) { intr_register_int(0x30, 3, INTR_ON, syscall_handler, "syscall"); }

static void process_exit_(int exit_code) {
  handle_exit_code(exit_code);
  process_exit();
}

/**
 * TODO: 这里整个interrupt frame的空间分配是没问题的，是int其设置的，最大的问题只有是args的问题
 */
static void syscall_handler(struct intr_frame* f UNUSED) {

  uint32_t* args = ((uint32_t*)f->esp);

  /*
   * The following print statement, if uncommented, will print out the syscall
   * number whenever a process enters a system call. You might find it useful
   * when debugging. It will cause tests to fail, however, so you should not
   * include it in your final submission.
   */

  /* printf("System call number: %d\n", args[0]); */

  uint32_t syscall_number = get_user_uint32(&args[0]);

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
    case SYS_EXEC:
      syscall_exec_handler(args, &(f->eax));
      break;
    case SYS_WAIT:
      pid_t child_pid = (pid_t) get_user_uint32(&args[1]);
      f->eax = (uint32_t) process_wait(child_pid);
      break;
    case SYS_FORK:
      f->eax = (uint32_t) process_fork(f);
      break;
    default: break;
  }
}

/* Reads a byte at user virtual address UADDR.
   UADDR must be below PHYS_BASE.
   Returns the byte value if successful,
   -1 if a segfault occurred. */
static int get_user (const uint8_t *uaddr) {
    int result;
    asm ("movl $1f, %0; movzbl %1, %0; 1:"
    : "=&a" (result) : "m" (*uaddr));
    return result;
}

/* Writes BYTE to user address UDST.
   UDST must be below PHYS_BASE.
   Returns true if successful,
   false if a segfault occurred. */
static bool put_user (uint8_t *udst, uint8_t byte) {
    int error_code;
    asm ("movl $1f, %0; movb %b2, %1; 1:"
    : "=&a" (error_code), "=m" (*udst) : "q" (byte));
    return error_code != -1;
}

/* Returns the byte from the user space;  */
static int get_user_byte(const uint8_t* addr) {
  if (addr == NULL || !is_user_vaddr(addr)) return -1;
  return get_user(addr);
}

/* Returns the uint32 from the user space;  */
static uint32_t get_user_uint32(const uint32_t* addr) {
  int n = sizeof(uint32_t) / sizeof(uint8_t), temp;
  uint8_t uint32[n];
  uint8_t* p = (uint8_t*) addr;
  for (int i = 0; i < n; i++) {
    temp = get_user_byte(p++);
    if (temp == -1)
      process_exit_(-1);
    uint32[i] = (uint8_t) temp;
  }
  return ((uint32_t*) uint32)[0];
}

/* Copy the char from the user space. */
static bool copy_from_user_space(uint8_t* dest, uint8_t* src, size_t max_size) {
  if (dest == NULL || src == NULL)
    return false;
  uint8_t* s = src, *d = dest;
  int user_byte;
  size_t i = 0;
  do {
    user_byte = get_user_byte(s++);
    if (user_byte == -1) return false;
    *(d++) = (char) user_byte;
  } while ((uint8_t) user_byte != '\0' && (++i) < max_size);
  return true;
}

static void syscall_exec_handler(uint32_t* args, uint32_t* eax) {
  uint8_t *cmd_line_ = (uint8_t*) get_user_uint32(&args[1]);
  char *cmd_line;
  bool success = (cmd_line_ != NULL);

  if (success) {
    cmd_line = palloc_get_page(0);
    success = (cmd_line != NULL);
  }

  if (success) {
    success = copy_from_user_space((uint8_t*)cmd_line, cmd_line_, PGSIZE);
  }

  if (!success) {
    *eax = -1;
    process_exit_(-1);
  }
  *eax = process_execute(cmd_line); 
  palloc_free_page(cmd_line);
}


/**
 * TODO: 1. 这里只需要调用process_fork()即可，然后返回值就是fork的结果，也就是fork()的返回值，正确的话就是pid，错误的话就是-1
 */
UNUSED static void syscall_fork_handler(struct intr_frame* f UNUSED) {
  return;
}
