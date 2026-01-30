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
#include "userprog/proc-filesys.h"
#include "devices/shutdown.h"

static void syscall_handler(struct intr_frame*);

static int syscall_exec_handler(uint32_t* args);
static int syscall_write_handler(uint32_t* args);
static bool syscall_create_handler(uint32_t* args);

static bool copy_from_user_space(uint8_t* dest, const uint8_t* src, size_t max_size);

static uint32_t get_user_uint32(const uint32_t* addr);

void syscall_init(void) { intr_register_int(0x30, 3, INTR_ON, syscall_handler, "syscall"); }

static void process_exit_(int exit_code) {
  handle_exit_code(exit_code);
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

/**
 * @returns the length of string in user space. If a space is invalid or not allocated, returns -1.
 */
static unsigned user_strlen(const uint8_t* ubuffer) {
  if (ubuffer == NULL) return -1;
  const uint8_t* s;
  int len = 0, user_byte;
  for (s = ubuffer, len = 0; (user_byte = get_user_byte(s++)) != -1 && (char) user_byte != '\0'; len++);
  if (user_byte == -1)
    return -1;
  return len;
}

/**
 * @returns the copy string of ubuffer.
 */
static char* copy_user_str(const uint8_t* ubuffer) {
  int len = user_strlen(ubuffer);
  if (len == -1) return NULL;
  
  char* kbuffer = (char*) malloc (sizeof(char) * (len + 1));
  if (kbuffer == NULL) return NULL;
  
  for (int i = 0; i < len; i++)
    kbuffer[i] = ubuffer[i];
  kbuffer[len] = 0;

  return kbuffer;
}

/* Copy the char from the user space. */
static bool copy_from_user_space(uint8_t* dest, const uint8_t* src, size_t max_size) {
  if (dest == NULL || src == NULL)
    return false;
  const uint8_t* s = src;
  uint8_t *d = dest;
  int user_byte;
  size_t i = 0;
  do {
    user_byte = get_user_byte(s++);
    if (user_byte == -1) return false;
    *(d++) = (char) user_byte;
  } while ((uint8_t) user_byte != '\0' && (++i) < max_size);
  return true;
}

static void syscall_exec_handler_(uint32_t* args, uint32_t* eax) {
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
 * @brief the handler of EXEC syscall.
 * @returns the new process’s program id (pid). If the program cannot load or run for any reason, return -1.
 * @cite lib/user/syscall.c: pid_t exec(const char* file)
 */
static int syscall_exec_handler(uint32_t* args) {
  
  /* ucmd_line is the cmd_line in user space. */
  uint8_t *ucmd_line = (uint8_t*) get_user_uint32(&args[1]);
  /* ucmd_line is the cmd_line in kernel space. */
  char *kcmd_line = copy_user_str(ucmd_line);
  if (kcmd_line == NULL)
    process_exit_(-1);

  pid_t child_pid = process_execute(kcmd_line);

  free(kcmd_line);

  return child_pid;
}

/* Process the WRITE syscall. */
static int syscall_write_handler(uint32_t* args) {
  int fd = (int) get_user_uint32(&args[1]);
  const uint8_t* ubuffer = (const uint8_t*) get_user_uint32(&args[2]);
  unsigned size = (unsigned) get_user_uint32(&args[3]);

  void* kbuffer = (void*) malloc (size + 1);
  if (!copy_from_user_space(kbuffer, ubuffer, size)) {
    free(kbuffer);
    process_exit_(-1);
  }
  ((char*)kbuffer)[size] = '\0';
  
  int retval = proc_filesys_write(fd, kbuffer, size);
  free(kbuffer);
  return retval;
}

static bool syscall_create_handler(uint32_t* args) {
  char* ufile = (char*) get_user_uint32(&args[1]);
  unsigned initial_size = (unsigned) get_user_uint32(&args[2]);
  return true;
}
