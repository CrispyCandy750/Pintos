#ifndef USERPROG_PROCESS_H
#define USERPROG_PROCESS_H

#include "threads/thread.h"
#include <stdint.h>

// At most 8MB can be allocated to the stack
// These defines will be used in Project 2: Multithreading
#define MAX_STACK_PAGES (1 << 11)
#define MAX_THREADS 127

/* PIDs and TIDs are the same type. PID should be
   the TID of the main thread of the process */
typedef tid_t pid_t;

/* Thread functions (Project 2: Multithreading) */
typedef void (*pthread_fun)(void*);
typedef void (*stub_fun)(pthread_fun, void*);

// typedef struct synched_status {
//    pid_t child_pid;
//    struct semaphore sema;
//    int status;
//    struct list_elem elem;

//    /* ref_cnt and lock for free the synched_status_t struct. */
//    int ref_cnt;
//    struct lock lock;
// } synched_status_t;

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
  struct list child_status_list;  /* The exit status of child processes. */
};

void userprog_init(void);

pid_t process_execute(const char* file_name);
int process_wait(pid_t);
void process_exit(void);
void process_activate(void);

bool is_main_thread(struct thread*, struct process*);
pid_t get_pid(struct process*);

tid_t pthread_execute(stub_fun, pthread_fun, void*);
tid_t pthread_join(tid_t);
void pthread_exit(void);
void pthread_exit_main(void);

// void synched_status_init(synched_status_t* synched_status);
// int get_status(synched_status_t* synched_status);
// void put_status(synched_status_t* synched_status, int status);

/* Modify the ref_cnt with given bias (e.g. 1 or -1) */
// void change_ref_cnt(synched_status_t* synched_status, int bias);

#endif /* userprog/process.h */
