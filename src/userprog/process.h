#ifndef USERPROG_PROCESS_H
#define USERPROG_PROCESS_H

#include "threads/thread.h"
#include "threads/interrupt.h"
#include "userprog/proc-filesys.h"
#include <stdint.h>

/* PIDs and TIDs are the same type. PID should be
   the TID of the main thread of the process */
typedef tid_t pid_t;

/* The process control block for a given process. Since
   there can be multiple threads per process, we need a separate
   PCB from the TCB. All TCBs in a process will have a pointer
   to the PCB, and the PCB will have a pointer to the main thread
   of the process, which is `special`. */
struct process {
  /* Owned by process.c. */
  uint32_t* pagedir;          /* Page directory. */
  char process_name[16];      /* Name of the main thread */
  struct thread* main_thread; /* Pointer to main thread */
  struct list child_proc_status_list;  /* The exit status of child processes. */
  struct list child_thread_status_list;  /* The exit status of child threads. */
  struct list child_threads; /* Child threads of the main thread. */
  opened_files_t *opened_files; /* Opened files. */
  struct file* process_file; /* The file corresponding to the process. */
};

void free_process(struct process* pcb);
struct process* new_process(const char *process_name, struct file *process_file);

void userprog_init(void);

pid_t process_execute(const char* file_name);
pid_t process_fork(struct intr_frame* parent_frame);
int process_wait(pid_t);
void handle_exit_status(int status);
void process_exit(void);
void process_activate(void);

bool is_main_thread(struct thread*, struct process*);
pid_t get_pid(struct process*);

void process_add_child_thread(struct process*, struct thread*);
bool setup_user_stack(void** esp, uint8_t* top_uaddr);

#endif /* userprog/process.h */
