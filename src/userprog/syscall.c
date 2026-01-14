#include "userprog/syscall.h"
#include <stdio.h>
#include <syscall-nr.h>
#include "threads/interrupt.h"
#include "threads/thread.h"
#include "threads/vaddr.h"
#include "threads/palloc.h"
#include "userprog/process.h"
#include "userprog/pagedir.h"
#include "devices/shutdown.h"
// #include <stdlib.h>

static void syscall_handler(struct intr_frame*);

static void syscall_exec_handler(uint32_t* args, uint32_t* eax);

void syscall_init(void) { intr_register_int(0x30, 3, INTR_ON, syscall_handler, "syscall"); }

static void process_exit_(int exit_code) {
  printf("%s: exit(%d)\n", thread_current()->pcb->process_name, exit_code);
  process_exit();
}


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
    process_exit_(f->eax);
  } else if (args[0] == SYS_PRACTICE) {
    f->eax = args[1] + 1;
  } else if (args[0] == SYS_HALT) {
    shutdown_power_off();
  } else if (args[0] == SYS_EXEC) {
    syscall_exec_handler(args, &(f->eax));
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

/* Copy the char from the user space. */
static bool copy_from_user_space(uint8_t* dest, uint8_t* src) {
  if (dest == NULL || src == NULL)
    return false;
  uint8_t* s = src, *d = dest;
  int user_byte, i = 0;
  do {
    user_byte = get_user_byte(s);
    if (user_byte == -1) return false;
    *(d++) = (char) user_byte;
  } while ((char) user_byte != '\0' && (++i) < PGSIZE);
  return true;
}

static void syscall_exec_handler(uint32_t* args, uint32_t* eax) {
  uint8_t *cmd_line_ = (uint8_t*) args[1];
  char *cmd_line;
  bool success = (cmd_line_ != NULL);

  if (success) {
    cmd_line = palloc_get_page(0);
    success = (cmd_line != NULL);
  }

  if (success) {
    success = copy_from_user_space((uint8_t*)cmd_line, cmd_line_);
    palloc_free_page(cmd_line);
  }

  if (!success) {
    *eax = -1;
    process_exit_(-1);
  }

  *eax = process_execute(cmd_line); 
}

