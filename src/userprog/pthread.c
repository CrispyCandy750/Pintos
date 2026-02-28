#include "userprog/pthread.h"
#include "threads/malloc.h"
#include "threads/palloc.h"
#include "threads/vaddr.h"
#include "userprog/process.h"
#include "userprog/pagedir.h"

static thread_func start_pthread;

typedef struct {
   struct process *pcb;
   stub_fun sf;
   pthread_fun tf;
   void* arg;
} pthread_exec_aux_t;

struct stub_fun_frame {
   void* eip;  /* Return address. */
   pthread_fun fun;
   void* arg;
};

static pthread_exec_aux_t* new_pthread_exec_aux(struct process*, stub_fun, pthread_fun, void*);
static uint8_t *alloc_user_stack_top_addr(struct process*);

/* Creates a new stack for the thread and sets up its arguments.
   Stores the thread's entry point into *EIP and its initial stack
   pointer into *ESP. Handles all cleanup if unsuccessful. Returns
   true if successful, false otherwise.

   This function will be implemented in Project 2: Multithreading. For
   now, it does nothing. You may find it necessary to change the
   function signature. */
static bool setup_thread(void (**eip)(void), void** esp, pthread_exec_aux_t* pthread_exec_aux) { 
   
   /*
      TODO: 1. 进程需要寻找一块没有分配过的用户地址空间，作为这个用户线程的开头吧
      TODO: 2. 然后用setup_stack来初始化esp
      TODO: 3. 然后需要为这个地方赋值参数吧, 这应该要靠一个frame, 这个参数应该是倒序的
      TODO: 4. 然后设置eip为pthread_exec_aux中的一个参数嘛
   */

   /* Setup the eip to the thread_func */
   *eip = (void (*)(void)) pthread_exec_aux->sf;

   /* Allocate the user stack memory and setup the esp */
   uint8_t* uaddr = alloc_user_stack_top_addr(pthread_exec_aux->pcb);
   if (uaddr == NULL) return false;
   setup_user_stack(esp, uaddr);

   /* Set the argumets for stub_fun */
   struct stub_fun_frame *sff;
   sff = *esp = (*esp) - sizeof(*sff);
   sff->eip = NULL;
   sff->fun = pthread_exec_aux->tf;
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
tid_t pthread_execute(stub_fun sf, pthread_fun tf, void* arg) { 
   struct thread* cur_thread = thread_current();

   pthread_exec_aux_t *pthread_exec_aux = new_pthread_exec_aux(cur_thread->pcb, sf, tf, arg);
   if (pthread_exec_aux == NULL) return TID_ERROR;
   
   return thread_create(cur_thread->name, cur_thread->priority, start_pthread, pthread_exec_aux);
}

/* A thread function that creates a new user thread and starts it
   running. Responsible for adding itself to the list of threads in
   the PCB.

   This function will be implemented in Project 2: Multithreading and
   should be similar to start_process (). For now, it does nothing. */
static void start_pthread(void* exec_) {
   pthread_exec_aux_t* pthread_exec_aux = (pthread_exec_aux_t*) exec_;

   /*
      TODO: 1. 首先应该将当前的线程与pcb绑定
      TODO: 2. 然后应该初始化一个intr_frame, 最后使用intr_exit来退出
      TODO: 3. 还应该设置好用户空间的参数，要不然太麻烦了
   */

  // Binds current thread and PCB
   struct thread *cur_thread = thread_current();
   cur_thread->pcb = pthread_exec_aux->pcb;
   process_add_child_thread(cur_thread->pcb, cur_thread);

   // Initialize the interrupt frame to user space
   struct intr_frame if_;
   init_intr_frame_for_user_space(&if_);
   if (!setup_thread(&if_.eip, &if_.esp, pthread_exec_aux))
      thread_exit();
}

/* Waits for thread with TID to die, if that thread was spawned
   in the same process and has not been waited on yet. Returns TID on
   success and returns TID_ERROR on failure immediately, without
   waiting.

   This function will be implemented in Project 2: Multithreading. For
   now, it does nothing. */
tid_t pthread_join(tid_t tid UNUSED) { return -1; }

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

/* Creates, initializes and returns a new pthread_exec_aux_t. */
static pthread_exec_aux_t* new_pthread_exec_aux(struct process *pcb, stub_fun sf, pthread_fun tf, void* arg) {
   pthread_exec_aux_t* pthread_exec_aux = (pthread_exec_aux_t*) malloc (sizeof (pthread_exec_aux_t));
   if (pthread_exec_aux == NULL) return NULL;

   pthread_exec_aux->pcb = pcb;
   pthread_exec_aux->sf = sf;
   pthread_exec_aux->tf = tf;
   pthread_exec_aux->arg = arg;

   return pthread_exec_aux;
}

/* Allocate a unmapped  */
static uint8_t *alloc_user_stack_top_addr(struct process* pcb) {
   ASSERT(pcb != NULL);
   uint32_t *pagedir = pcb->pagedir;
   uint8_t *upage;
   uint32_t user_stack_size = (PGSIZE) * MAX_STACK_PAGES;
   for (upage = PHYS_BASE - user_stack_size; upage >= (uint8_t*) user_stack_size; upage -= user_stack_size) {
      if (pagedir_is_unallocated(pagedir, upage))
         return (upage + user_stack_size);
   }
   return NULL;
}