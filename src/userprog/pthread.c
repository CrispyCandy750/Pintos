#include "userprog/pthread.h"
#include "threads/malloc.h"
#include "threads/palloc.h"
#include "threads/vaddr.h"
#include "userprog/process.h"
#include "userprog/pagedir.h"

#include <stdio.h>

static thread_func start_pthread;

typedef struct {
   struct process *pcb;
   stub_fun stub_func;
   pthread_fun thread_func;
   void* arg;
   shared_data_t *exec_status;
   shared_data_t *exit_status;
} pthread_exec_aux_t;

struct stub_fun_frame {
   void* eip;  /* Return address. */
   pthread_fun fun;
   void* arg;
};

static pthread_exec_aux_t* new_pthread_exec_aux(struct process*, stub_fun, pthread_fun, void*);
static uint8_t *alloc_user_stack_top_addr(struct process*);
static void free_all_user_stack(void);

static void get_here(int i) {
   printf("get here: %d\n", i);
   pthread_exit();
}

/* Creates a new stack for the thread and sets up its arguments.
   Stores the thread's entry point into *EIP and its initial stack
   pointer into *ESP. Handles all cleanup if unsuccessful. Returns
   true if successful, false otherwise.

   This function will be implemented in Project 2: Multithreading. For
   now, it does nothing. You may find it necessary to change the
   function signature. */
static bool setup_thread(void (**eip)(void), void** esp, pthread_exec_aux_t* pthread_exec_aux) { 

   /* Setup the eip to the thread_func */
   *eip = (void (*)(void)) pthread_exec_aux->stub_func;

   /* Allocate the user stack memory and setup the esp */
   uint8_t* uaddr = alloc_user_stack_top_addr(pthread_exec_aux->pcb);
   if (uaddr == NULL) return false;
   if (!setup_user_stack(esp, uaddr)) return false;

   /* Set the argumets for stub_fun */
   struct stub_fun_frame *sff;
   sff = *esp = (*esp - sizeof(*sff));
   sff->eip = NULL;
   sff->fun = pthread_exec_aux->thread_func;
   sff->arg = pthread_exec_aux->arg;

   return true;
}

/* Starts a new thread with a new user stack running SF, which takes
   TF and ARG as arguments on its user stack. This new thread may be
   scheduled (and may even exit) before pthread_execute () returns.
   Returns the new thread's TID or TID_ERROR if the thread cannot
   be created properly.

   This function will be implemented in Project 2: Multithreading and
   should be similar to process_execute (). For now, it does nothing.
   */
tid_t pthread_execute(stub_fun stub_func, pthread_fun thread_func, void* arg) {

   if (stub_func == NULL) return TID_ERROR;

   struct thread* cur_thread = thread_current();

   pthread_exec_aux_t *pthread_exec_aux = new_pthread_exec_aux(cur_thread->pcb, stub_func, thread_func, arg);
   if (pthread_exec_aux == NULL) return TID_ERROR;
   
   tid_t tid = thread_create(cur_thread->name, cur_thread->priority, start_pthread, pthread_exec_aux);

   // Read the execute status of new thread.
   bool exec_success = (bool) read_shared_data(pthread_exec_aux->exec_status);
   if (exec_success) 
      list_add_shared_data(&cur_thread->pcb->child_thread_status_list, tid, pthread_exec_aux->exit_status);
   else 
      free(pthread_exec_aux->exit_status);

   free(pthread_exec_aux);

   return exec_success ? tid : TID_ERROR;
}

/* A thread function that creates a new user thread and starts it
   running. Responsible for adding itself to the list of threads in
   the PCB.

   This function will be implemented in Project 2: Multithreading and
   should be similar to start_process (). For now, it does nothing. */
static void start_pthread(void* exec_) {
   pthread_exec_aux_t* pthread_exec_aux = (pthread_exec_aux_t*) exec_;

  // Binds current thread and PCB
   struct thread *cur_thread = thread_current();
   cur_thread->pcb = pthread_exec_aux->pcb;
   process_add_child_thread(cur_thread->pcb, cur_thread);

   // Initialize the interrupt frame to user space
   struct intr_frame if_;
   init_intr_frame_for_user_space(&if_);
   if (!setup_thread(&if_.eip, &if_.esp, pthread_exec_aux)) {
      write_shared_data(pthread_exec_aux->exec_status, (void*) false);
      pthread_exit();
   }

   cur_thread->exit_status = pthread_exec_aux->exit_status;
   write_shared_data(pthread_exec_aux->exec_status, (void*) true);

   /* Start the user process by simulating a return from an interrupt, implemented by intr_exit (in threads/intr-stubs.S).  
     Because intr_exit takes all of its arguments on the stack in the form of a `struct intr_frame', we just point the stack pointer (%esp) to our stack frame and jump to it. */
   asm volatile("movl %0, %%esp; jmp intr_exit" : : "g"(&if_) : "memory");
   NOT_REACHED();
}

/* Waits for thread with TID to die, if that thread was spawned
   in the same process and has not been waited on yet. Returns TID on
   success and returns TID_ERROR on failure immediately, without
   waiting.

   This function will be implemented in Project 2: Multithreading. For
   now, it does nothing. */
tid_t pthread_join(tid_t tid UNUSED) {
   shared_data_t* child_exit_status = list_remove_shared_data(&thread_current()->pcb->child_thread_status_list, tid);
   if (child_exit_status == NULL) return TID_ERROR;
   read_shared_data(child_exit_status);
   return tid;
}

/* Free the current thread's resources. Most resources will
   be freed on thread_exit(), so all we have to do is deallocate the
   thread's userspace stack. Wake any waiters on this thread.

   The main thread should not use this function. See
   pthread_exit_main() below.

   This function will be implemented in Project 2: Multithreading. For
   now, it does nothing. */
void pthread_exit(void) {
   struct thread* cur_thread = thread_current();
   list_remove(&cur_thread->proc_elem);

   // TODO: free all resource
   /*
      TODO: 1. free all user memory.
      TODO: 2. free all locks.
   */
   release_all_locks(&cur_thread->held_locks);
   free_all_user_stack();

   write_shared_data(cur_thread->exit_status, (void*) true);
   thread_exit();
}

/* Only to be used when the main thread explicitly calls pthread_exit.
   The main thread should wait on all threads in the process to
   terminate properly, before exiting itself. When it exits itself, it
   must terminate the process in addition to all necessary duties in
   pthread_exit.

   This function will be implemented in Project 2: Multithreading. For
   now, it does nothing. */
void pthread_exit_main(void) {}


/* -------------------------------- static methods --------------------------------- */

/* Free all user stacks in current thread. */
static void free_all_user_stack(void) {
   struct thread* cur_thread = thread_current();
   uint8_t* upage = cur_thread->user_stack - PGSIZE;
   if (upage == NULL) return;
   uint8_t* kpage;
   uint32_t* pagedir = cur_thread->pcb->pagedir;

   for (int i = 0; i < MAX_STACK_PAGES; i++, upage -= PGSIZE) {
      kpage = pagedir_get_page(pagedir, upage);
      if (kpage == NULL) return;
      palloc_free_page(kpage);
      pagedir_clear_page(pagedir, upage);
   }
   pagedir_activate(pagedir);

}

/* Creates, initializes and returns a new pthread_exec_aux_t. */
static pthread_exec_aux_t* new_pthread_exec_aux(struct process *pcb, stub_fun stub_func, pthread_fun thread_func, void* arg) {
   pthread_exec_aux_t* pthread_exec_aux = (pthread_exec_aux_t*) malloc (sizeof (pthread_exec_aux_t));
   if (pthread_exec_aux == NULL) return NULL;

   pthread_exec_aux->exec_status = new_shared_data(NULL, 2);
   if (pthread_exec_aux->exec_status == NULL) {
      free(pthread_exec_aux);
      return NULL;
   }

   pthread_exec_aux->exit_status = new_shared_data(NULL, 2);
   if (pthread_exec_aux->exit_status == NULL) {
      free(pthread_exec_aux->exec_status);
      free(pthread_exec_aux);
      return NULL;
   }

   pthread_exec_aux->pcb = pcb;
   pthread_exec_aux->stub_func = stub_func;
   pthread_exec_aux->thread_func = thread_func;
   pthread_exec_aux->arg = arg;

   return pthread_exec_aux;
}

/* Allocate a unmapped  */
static uint8_t *alloc_user_stack_top_addr(struct process* pcb) {
   ASSERT(pcb != NULL);
   uint32_t *pagedir = pcb->pagedir;
   uint8_t *upage;
   uint32_t user_stack_size = (PGSIZE) * MAX_STACK_PAGES;
   for (upage = PHYS_BASE - 1; upage >= (uint8_t*) user_stack_size; upage -= user_stack_size) {
      if (pagedir_is_unallocated(pagedir, upage))
         return (upage + 1);
   }
   return NULL;
}