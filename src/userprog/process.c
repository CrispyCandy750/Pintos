#include "userprog/process.h"
#include <debug.h>
#include <inttypes.h>
#include <round.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "userprog/gdt.h"
#include "userprog/pagedir.h"
#include "userprog/tss.h"
#include "userprog/shared-data.h"
#include "filesys/directory.h"
#include "filesys/file.h"
#include "filesys/filesys.h"
#include "threads/flags.h"
#include "threads/init.h"
#include "threads/interrupt.h"
#include "threads/malloc.h"
#include "threads/palloc.h"
#include "threads/synch.h"
#include "threads/thread.h"
#include "threads/vaddr.h"

typedef struct {
  int argc;
  char **argv;
} argv_t;

typedef struct {
  argv_t* argv_;
  shared_data_t *load_status;
  shared_data_t *exit_status;
} process_exec_aux_t;

typedef struct {
  shared_data_t* fork_status;
  shared_data_t* exit_status;
  struct intr_frame* parent_frame;
  struct process *parent_pcb;
} process_fork_aux_t;

static thread_func start_process NO_RETURN;
static thread_func start_pthread;
static thread_func copy_process NO_RETURN;

static struct lock deny_file_write_lock;
static struct lock load_file_open_lock;

static bool load(const char* file_name, void (**eip)(void), void** esp);
static bool copy_user_addr_space(uint32_t* parent_pd);
static argv_t* split_command_line(const char* command_line);
static bool pass_the_args_for_start(argv_t* argv_, void **esp);
bool setup_thread(void (**eip)(void), void** esp);

static process_exec_aux_t* new_process_exec_aux(argv_t* argv);
static void free_process_exec_aux_t(process_exec_aux_t* process_exec_aux);
static void free_all_child_status(struct list *child_status_list);
static void free_argv_t(argv_t* argv);
static tid_t handle_process_create_result(tid_t tid, shared_data_t *create_status, shared_data_t* exit_status);
static argv_t* split_command_line(const char* command_line);
static process_fork_aux_t* new_process_fork_aux(struct intr_frame* parent_frame, struct process *parent_pcb);
static void free_process_fork_aux(process_fork_aux_t* process_fork_aux);
static bool process_init(struct process* pcb, const char* process_name, struct file* process_file);
static void proc_file_deny_write(struct file *file);
static void proc_file_allow_write(struct file *file);
static struct process *fork_pcb(struct process *pcb);

/* Initializes user programs in the system by ensuring the main
   thread has a minimal PCB so that it can execute and wait for
   the first user process. Any additions to the PCB should be also
   initialized here if main needs those members */
void userprog_init(void) {
  struct thread* t = thread_current();
  bool success;

  /* Allocate process control block
     It is imoprtant that this is a call to calloc and not malloc,
     so that t->pcb->pagedir is guaranteed to be NULL (the kernel's
     page directory) when t->pcb is assigned, because a timer interrupt
     can come at any time and activate our pagedir */
  t->pcb = new_process(NULL, NULL);
  success = t->pcb != NULL;

  /* Kill the kernel if we did not succeed */
  ASSERT(success);

  lock_init(&deny_file_write_lock);
  lock_init(&load_file_open_lock);
}

struct process* new_process(const char *process_name, struct file *process_file) {
  struct process* pcb = (struct process*) malloc (sizeof(struct process));
  if (pcb == NULL) return NULL;
  if (!process_init(pcb, process_name, process_file)) {
    free(pcb);
    return NULL;
  }
  return pcb;
}

void free_process(struct process* pcb) {
  if (pcb == NULL) return;
  free_all_child_status(&pcb->child_status_list);
  free_opened_files(pcb->opened_files);

  if (pcb->process_file != NULL) {
    proc_file_allow_write(pcb->process_file);
    file_close(pcb->process_file);
  }

  free(pcb);
}

/* Starts a new thread running a user program loaded from
   FILENAME.  The new thread may be scheduled (and may even exit)
   before process_execute() returns.  Returns the new process's
   process id, or TID_ERROR if the thread cannot be created. */
pid_t process_execute(const char* cmd_line) {

  tid_t tid;

  /* Prepare the execute aux for new process. */

  // Split the argv from the initial command line.
  argv_t *argv = split_command_line(cmd_line);
  if (argv == NULL) return TID_ERROR;

  process_exec_aux_t* process_exec_aux = new_process_exec_aux(argv);
  if (process_exec_aux == NULL) {
    free_argv_t(argv);
    return TID_ERROR;
  }


  /* Create a new thread to execute FILE_NAME. */
  tid = thread_create(argv->argv[0], PRI_DEFAULT, start_process, process_exec_aux);
  /* Handle the result of loading the new process. */
  tid = handle_process_create_result(tid, process_exec_aux->load_status, process_exec_aux->exit_status);

  free_process_exec_aux_t(process_exec_aux);
  return tid;
}

/* A thread function that loads a user process and starts it running. */
UNUSED static void start_process(void* process_exec_aux_) {
  ASSERT(process_exec_aux_ != NULL);

  process_exec_aux_t* process_exec_aux = (process_exec_aux_t*) process_exec_aux_;
  argv_t *argv = process_exec_aux->argv_;
  shared_data_t* load_status = process_exec_aux->load_status;
  shared_data_t* exit_status = process_exec_aux->exit_status;
  char* file_name = argv->argv[0];

  struct thread* t = thread_current();
  struct intr_frame if_;
  bool success, pcb_success;

  /* Allocate process control block */
  struct process* new_pcb = new_process(t->name, NULL);
  success = pcb_success = new_pcb != NULL;

  /* Initialize process control block */
  if (success) {
    // Ensure that timer_interrupt() -> schedule() -> process_activate()
    // does not try to activate our uninitialized pagedir
    t->pcb = new_pcb;

    // Continue initializing the PCB as normal
    t->pcb->main_thread = t;
  }

  /* Initialize interrupt frame and load executable. */
  if (success) {
    memset(&if_, 0, sizeof if_);
    if_.gs = if_.fs = if_.es = if_.ds = if_.ss = SEL_UDSEG;
    if_.cs = SEL_UCSEG;
    if_.eflags = FLAG_IF | FLAG_MBS;
    success = load(file_name, &if_.eip, &if_.esp);
  }

  if (success) {
    success = pass_the_args_for_start(argv, &(if_.esp));
  }

  /* Handle failure with succesful PCB malloc. Must free the PCB */
  if (!success && pcb_success) {
    // Avoid race where PCB is freed before t->pcb is set to NULL
    // If this happens, then an unfortuantely timed timer interrupt
    // can try to activate the pagedir, but it is now freed memory
    struct process* pcb_to_free = t->pcb;
    t->pcb = NULL;
    free_process(pcb_to_free);
  }

  write_shared_data(load_status, (void*) success);
  t->exit_status = exit_status;

  if (!success) {
    thread_exit();
  }

  /* Start the user process by simulating a return from an interrupt, implemented by intr_exit (in threads/intr-stubs.S).  
     Because intr_exit takes all of its arguments on the stack in the form of a `struct intr_frame', we just point the stack pointer (%esp) to our stack frame and jump to it. */
  asm volatile("movl %0, %%esp; jmp intr_exit" : : "g"(&if_) : "memory");
  NOT_REACHED();
}

/* Waits for process with PID child_pid to die and returns its exit status.
   If it was terminated by the kernel (i.e. killed due to an
   exception), returns -1.  If child_pid is invalid or if it was not a
   child of the calling process, or if process_wait() has already
   been successfully called for the given PID, returns -1
   immediately, without waiting.

   This function will be implemented in problem 2-2.  For now, it
   does nothing. */
int process_wait(pid_t child_pid UNUSED) {
  shared_data_t* child_exit_status = list_remove_shared_data(&thread_current()->pcb->child_status_list, child_pid);
  if (child_exit_status == NULL) return -1;
  return (int) read_shared_data(child_exit_status);
}

/**
 * @brief print the exit message hand return the exit status for parent process.
 */
void handle_exit_status(int status) {
  struct thread* t = thread_current();
  write_shared_data(t->exit_status, (void*) status);
  printf("%s: exit(%d)\n", t->pcb->process_name, status);
}

/* Free the current process's resources. */
void process_exit(void) {
  struct thread* cur = thread_current();
  uint32_t* pd;

  /* If this thread does not have a PCB, don't worry */
  if (cur->pcb == NULL) {
    thread_exit();
    NOT_REACHED();
  }

  /* Destroy the current process's page directory and switch back
     to the kernel-only page directory. */
  pd = cur->pcb->pagedir;
  if (pd != NULL) {
    /* Correct ordering here is crucial.  We must set
         cur->pcb->pagedir to NULL before switching page directories,
         so that a timer interrupt can't switch back to the
         process page directory.  We must activate the base page
         directory before destroying the process's page
         directory, or our active page directory will be one
         that's been freed (and cleared). */
    cur->pcb->pagedir = NULL;
    pagedir_activate(NULL);
    pagedir_destroy(pd);
  }

  /* Free the PCB of this process and kill this thread
     Avoid race where PCB is freed before t->pcb is set to NULL
     If this happens, then an unfortuantely timed timer interrupt
     can try to activate the pagedir, but it is now freed memory */
  struct process* pcb_to_free = cur->pcb;
  cur->pcb = NULL;
  free_process(pcb_to_free);

  thread_exit();
}

/* Sets up the CPU for running user code in the current
   thread. This function is called on every context switch. */
void process_activate(void) {
  struct thread* t = thread_current();

  /* Activate thread's page tables. */
  if (t->pcb != NULL && t->pcb->pagedir != NULL)
    pagedir_activate(t->pcb->pagedir);
  else
    pagedir_activate(NULL);

  /* Set thread's kernel stack for use in processing interrupts.
     This does nothing if this is not a user process. */
  tss_update();
}

/* A thread function that copys the parent process and starts it running. */
UNUSED static void copy_process(void* process_fork_aux_) {
  ASSERT(process_fork_aux_ != NULL);

  process_fork_aux_t* process_fork_aux = (process_fork_aux_t*) process_fork_aux_;
  shared_data_t* fork_status = process_fork_aux->fork_status;
  shared_data_t* exit_status = process_fork_aux->exit_status;
  struct intr_frame* parent_frame = process_fork_aux->parent_frame;
  struct process *parent_pcb = process_fork_aux->parent_pcb;

  struct thread* t = thread_current();
  struct intr_frame if_;
  bool success, pcb_success;

  /* Allocate process control block */
  // struct process* new_pcb = new_process(t->name, NULL);
  struct process* new_pcb = fork_pcb(parent_pcb);
  success = pcb_success = new_pcb != NULL;

  /* Initialize process control block */
  if (success) {
    // Ensure that timer_interrupt() -> schedule() -> process_activate() does not try to activate our uninitialized pagedir
    t->pcb = new_pcb;

    // Continue initializing the PCB as normal
    t->pcb->main_thread = t;
  }

  /* Copy the interrupt frame and copy address space. */
  if (success) {
    /* Copy over the context. */
    memcpy(&if_, parent_frame, sizeof if_);
    if_.eax = 0;  // fork() of child process returns 0;
    success = copy_user_addr_space(parent_pcb->pagedir);
    proc_file_deny_write(new_pcb->process_file);
  }

  /* Handle failure with succesful PCB malloc. Must free the PCB */
  if (!success && pcb_success) {
    // Avoid race where PCB is freed before t->pcb is set to NULL
    // If this happens, then an unfortuantely timed timer interrupt
    // can try to activate the pagedir, but it is now freed memory
    struct process* pcb_to_free = t->pcb;
    t->pcb = NULL;
    free_process(pcb_to_free);
  }

  write_shared_data(fork_status, (void*) success);
  t->exit_status = exit_status;

  if (!success) {
    thread_exit();
  }

  /* Start the user process by simulating a return from an interrupt, implemented by intr_exit (in threads/intr-stubs.S).  
     Because intr_exit takes all of its arguments on the stack in the form of a `struct intr_frame', we just point the stack pointer (%esp) to our stack frame and jump to it. */
  asm volatile("movl %0, %%esp; jmp intr_exit" : : "g"(&if_) : "memory");
  NOT_REACHED();
}

/* Creates a copy of the calling process, including its file descriptors and address space.
   The new thread may be scheduled (and may even exit) before process_execute() returns.
   @return the new process's process id, or TID_ERROR if the thread cannot be created. */
pid_t process_fork(struct intr_frame* parent_frame UNUSED) {

  tid_t tid;
  struct process* pbc = thread_current()->pcb;

  /* Prepare the aux struct for copy process. */
  process_fork_aux_t* process_fork_aux = new_process_fork_aux(parent_frame, pbc);
  if (process_fork_aux == NULL) return TID_ERROR;

  /* Create a new thread to execute FILE_NAME. */
  tid = thread_create(pbc->process_name, PRI_DEFAULT, copy_process, process_fork_aux);

  /* Handle the result of fork new process. */
  tid = handle_process_create_result(tid, process_fork_aux->fork_status, process_fork_aux->exit_status);

  free_process_fork_aux(process_fork_aux);
  return tid;
}

/* We load ELF binaries.  The following definitions are taken
   from the ELF specification, [ELF1], more-or-less verbatim.  */

/* ELF types.  See [ELF1] 1-2. */
typedef uint32_t Elf32_Word, Elf32_Addr, Elf32_Off;
typedef uint16_t Elf32_Half;

/* For use with ELF types in printf(). */
#define PE32Wx PRIx32 /* Print Elf32_Word in hexadecimal. */
#define PE32Ax PRIx32 /* Print Elf32_Addr in hexadecimal. */
#define PE32Ox PRIx32 /* Print Elf32_Off in hexadecimal. */
#define PE32Hx PRIx16 /* Print Elf32_Half in hexadecimal. */

/* Executable header.  See [ELF1] 1-4 to 1-8.
   This appears at the very beginning of an ELF binary. */
struct Elf32_Ehdr {
  unsigned char e_ident[16];
  Elf32_Half e_type;
  Elf32_Half e_machine;
  Elf32_Word e_version;
  Elf32_Addr e_entry;
  Elf32_Off e_phoff;
  Elf32_Off e_shoff;
  Elf32_Word e_flags;
  Elf32_Half e_ehsize;
  Elf32_Half e_phentsize;
  Elf32_Half e_phnum;
  Elf32_Half e_shentsize;
  Elf32_Half e_shnum;
  Elf32_Half e_shstrndx;
};

/* Program header.  See [ELF1] 2-2 to 2-4.
   There are e_phnum of these, starting at file offset e_phoff
   (see [ELF1] 1-6). */
struct Elf32_Phdr {
  Elf32_Word p_type;
  Elf32_Off p_offset;
  Elf32_Addr p_vaddr;
  Elf32_Addr p_paddr;
  Elf32_Word p_filesz;
  Elf32_Word p_memsz;
  Elf32_Word p_flags;
  Elf32_Word p_align;
};

/* Values for p_type.  See [ELF1] 2-3. */
#define PT_NULL 0           /* Ignore. */
#define PT_LOAD 1           /* Loadable segment. */
#define PT_DYNAMIC 2        /* Dynamic linking info. */
#define PT_INTERP 3         /* Name of dynamic loader. */
#define PT_NOTE 4           /* Auxiliary info. */
#define PT_SHLIB 5          /* Reserved. */
#define PT_PHDR 6           /* Program header table. */
#define PT_STACK 0x6474e551 /* Stack segment. */

/* Flags for p_flags.  See [ELF3] 2-3 and 2-4. */
#define PF_X 1 /* Executable. */
#define PF_W 2 /* Writable. */
#define PF_R 4 /* Readable. */

static bool setup_stack(void** esp);
static bool validate_segment(const struct Elf32_Phdr*, struct file*);
static bool load_segment(struct file* file, off_t ofs, uint8_t* upage, uint32_t read_bytes,
                         uint32_t zero_bytes, bool writable);

/* Loads an ELF executable from FILE_NAME into the current thread.
   Stores the executable's entry point into *EIP
   and its initial stack pointer into *ESP.
   Returns true if successful, false otherwise. */
bool load(const char* file_name, void (**eip)(void), void** esp) {
  struct thread* t = thread_current();
  struct Elf32_Ehdr ehdr;
  struct file* file = NULL;
  off_t file_ofs;
  bool success = false;
  int i;

  /* Allocate and activate page directory. */
  t->pcb->pagedir = pagedir_create();
  if (t->pcb->pagedir == NULL)
    goto done;
  process_activate();

  /* Open executable file. */
  lock_acquire(&load_file_open_lock);
  file = filesys_open(file_name);
  lock_release(&load_file_open_lock);
  
  if (file == NULL) {
    printf("load: %s: open failed\n", file_name);
    goto done;
  }

  /* Ensure that nobody can modify its executable on disk */
  proc_file_deny_write(file);
  t->pcb->process_file = file;

  /* Read and verify executable header. */
  if (file_read(file, &ehdr, sizeof ehdr) != sizeof ehdr ||
      memcmp(ehdr.e_ident, "\177ELF\1\1\1", 7) || ehdr.e_type != 2 || ehdr.e_machine != 3 ||
      ehdr.e_version != 1 || ehdr.e_phentsize != sizeof(struct Elf32_Phdr) || ehdr.e_phnum > 1024) {
    printf("load: %s: error loading executable\n", file_name);
    goto done;
  }

  /* Read program headers. */
  file_ofs = ehdr.e_phoff;
  for (i = 0; i < ehdr.e_phnum; i++) {
    struct Elf32_Phdr phdr;

    if (file_ofs < 0 || file_ofs > file_length(file))
      goto done;
    file_seek(file, file_ofs);

    if (file_read(file, &phdr, sizeof phdr) != sizeof phdr)
      goto done;
    file_ofs += sizeof phdr;
    switch (phdr.p_type) {
      case PT_NULL:
      case PT_NOTE:
      case PT_PHDR:
      case PT_STACK:
      default:
        /* Ignore this segment. */
        break;
      case PT_DYNAMIC:
      case PT_INTERP:
      case PT_SHLIB:
        goto done;
      case PT_LOAD:
        if (validate_segment(&phdr, file)) {
          bool writable = (phdr.p_flags & PF_W) != 0;
          uint32_t file_page = phdr.p_offset & ~PGMASK;
          uint32_t mem_page = phdr.p_vaddr & ~PGMASK;
          uint32_t page_offset = phdr.p_vaddr & PGMASK;
          uint32_t read_bytes, zero_bytes;
          if (phdr.p_filesz > 0) {
            /* Normal segment.
                     Read initial part from disk and zero the rest. */
            read_bytes = page_offset + phdr.p_filesz;
            zero_bytes = (ROUND_UP(page_offset + phdr.p_memsz, PGSIZE) - read_bytes);
          } else {
            /* Entirely zero.
                     Don't read anything from disk. */
            read_bytes = 0;
            zero_bytes = ROUND_UP(page_offset + phdr.p_memsz, PGSIZE);
          }
          if (!load_segment(file, file_page, (void*)mem_page, read_bytes, zero_bytes, writable))
            goto done;
        } else
          goto done;
        break;
    }
  }

  /* Set up stack. */
  if (!setup_stack(esp))
    goto done;

  /* Start address. */
  *eip = (void (*)(void))ehdr.e_entry;

  success = true;

done:
  /* We arrive here whether the load is successful or not. */
  return success;
}

/* load() helpers. */

static bool install_page(void* upage, void* kpage, bool writable);

/* Checks whether PHDR describes a valid, loadable segment in
   FILE and returns true if so, false otherwise. */
static bool validate_segment(const struct Elf32_Phdr* phdr, struct file* file) {
  /* p_offset and p_vaddr must have the same page offset. */
  if ((phdr->p_offset & PGMASK) != (phdr->p_vaddr & PGMASK))
    return false;

  /* p_offset must point within FILE. */
  if (phdr->p_offset > (Elf32_Off)file_length(file))
    return false;

  /* p_memsz must be at least as big as p_filesz. */
  if (phdr->p_memsz < phdr->p_filesz)
    return false;

  /* The segment must not be empty. */
  if (phdr->p_memsz == 0)
    return false;

  /* The virtual memory region must both start and end within the
     user address space range. */
  if (!is_user_vaddr((void*)phdr->p_vaddr))
    return false;
  if (!is_user_vaddr((void*)(phdr->p_vaddr + phdr->p_memsz)))
    return false;

  /* The region cannot "wrap around" across the kernel virtual
     address space. */
  if (phdr->p_vaddr + phdr->p_memsz < phdr->p_vaddr)
    return false;

  /* Disallow mapping page 0.
     Not only is it a bad idea to map page 0, but if we allowed
     it then user code that passed a null pointer to system calls
     could quite likely panic the kernel by way of null pointer
     assertions in memcpy(), etc. */
  if (phdr->p_vaddr < PGSIZE)
    return false;

  /* It's okay. */
  return true;
}

/* Loads a segment starting at offset OFS in FILE at address
   UPAGE.  In total, READ_BYTES + ZERO_BYTES bytes of virtual
   memory are initialized, as follows:

        - READ_BYTES bytes at UPAGE must be read from FILE
          starting at offset OFS.

        - ZERO_BYTES bytes at UPAGE + READ_BYTES must be zeroed.

   The pages initialized by this function must be writable by the
   user process if WRITABLE is true, read-only otherwise.

   Return true if successful, false if a memory allocation error
   or disk read error occurs. */
static bool load_segment(struct file* file, off_t ofs, uint8_t* upage, uint32_t read_bytes,
                         uint32_t zero_bytes, bool writable) {
  ASSERT((read_bytes + zero_bytes) % PGSIZE == 0);
  ASSERT(pg_ofs(upage) == 0);
  ASSERT(ofs % PGSIZE == 0);

  file_seek(file, ofs);
  while (read_bytes > 0 || zero_bytes > 0) {
    /* Calculate how to fill this page.
         We will read PAGE_READ_BYTES bytes from FILE
         and zero the final PAGE_ZERO_BYTES bytes. */
    size_t page_read_bytes = read_bytes < PGSIZE ? read_bytes : PGSIZE;
    size_t page_zero_bytes = PGSIZE - page_read_bytes;

    /* Get a page of memory. */
    uint8_t* kpage = palloc_get_page(PAL_USER);
    if (kpage == NULL)
      return false;

    /* Load this page. */
    if (file_read(file, kpage, page_read_bytes) != (int)page_read_bytes) {
      palloc_free_page(kpage);
      return false;
    }
    memset(kpage + page_read_bytes, 0, page_zero_bytes);

    /* Add the page to the process's address space. */
    if (!install_page(upage, kpage, writable)) {
      palloc_free_page(kpage);
      return false;
    }

    /* Advance. */
    read_bytes -= page_read_bytes;
    zero_bytes -= page_zero_bytes;
    upage += PGSIZE;
  }
  return true;
}

/* Create a minimal stack by mapping a zeroed page at the top of
   user virtual memory. */
static bool setup_stack(void** esp) {
  uint8_t* kpage;
  bool success = false;

  kpage = palloc_get_page(PAL_USER | PAL_ZERO);
  if (kpage != NULL) {
    success = install_page(((uint8_t*)PHYS_BASE) - PGSIZE, kpage, true);
    if (success)
      *esp = PHYS_BASE;
    else
      palloc_free_page(kpage);
  }
  return success;
}

/**
 * @brief Adds a mapping from user virtual address UPAGE to kernel virtual address KPAGE to the page table.
 * @param writable If WRITABLE is true, the user process may modify the page; otherwise, it is read-only.
 * @param upage must not already be mapped.
 * @param kpage should probably be a page obtained from the user pool with palloc_get_page().
 * @returns true on success, false if UPAGE is already mapped or if memory allocation fails.
 */
static bool install_page(void* upage, void* kpage, bool writable) {
  struct thread* t = thread_current();

  /* Verify that there's not already a page at that virtual
     address, then map our page there. */
  return (pagedir_get_page(t->pcb->pagedir, upage) == NULL &&
          pagedir_set_page(t->pcb->pagedir, upage, kpage, writable));
}

/* Returns true if t is the main thread of the process p */
bool is_main_thread(struct thread* t, struct process* p) { return p->main_thread == t; }

/* Gets the PID of a process */
pid_t get_pid(struct process* p) { return (pid_t)p->main_thread->tid; }

/* Creates a new stack for the thread and sets up its arguments.
   Stores the thread's entry point into *EIP and its initial stack
   pointer into *ESP. Handles all cleanup if unsuccessful. Returns
   true if successful, false otherwise.

   This function will be implemented in Project 2: Multithreading. For
   now, it does nothing. You may find it necessary to change the
   function signature. */
bool setup_thread(void (**eip)(void) UNUSED, void** esp UNUSED) { return false; }

/* Starts a new thread with a new user stack running SF, which takes
   TF and ARG as arguments on its user stack. This new thread may be
   scheduled (and may even exit) before pthread_execute () returns.
   Returns the new thread's TID or TID_ERROR if the thread cannot
   be created properly.

   This function will be implemented in Project 2: Multithreading and
   should be similar to process_execute (). For now, it does nothing.
   */
tid_t pthread_execute(stub_fun sf UNUSED, pthread_fun tf UNUSED, void* arg UNUSED) { return -1; }

/* A thread function that creates a new user thread and starts it
   running. Responsible for adding itself to the list of threads in
   the PCB.

   This function will be implemented in Project 2: Multithreading and
   should be similar to start_process (). For now, it does nothing. */
// TODO: Compiler warning, UNUSED and no return.
UNUSED static void start_pthread(void* exec_ UNUSED) { return; }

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
void pthread_exit(void) {}

/* Only to be used when the main thread explicitly calls pthread_exit.
   The main thread should wait on all threads in the process to
   terminate properly, before exiting itself. When it exits itself, it
   must terminate the process in addition to all necessary duties in
   pthread_exit.

   This function will be implemented in Project 2: Multithreading. For
   now, it does nothing. */
void pthread_exit_main(void) {}





/* ------------------------------------ static methods ------------------------------------- */

static bool process_fork_aux_init(process_fork_aux_t* process_fork_aux, struct intr_frame* parent_frame, struct process *parent_pcb);
static bool copy_user_addr_space_helper(uint32_t* child_pd, uint32_t* parent_pd);

/**
 * @brief Initialize the process_exec_aux, including create the load_status and exit_status.
 * @returns true if init successfully, false otherwise.
 */
static bool process_exec_aux_init(process_exec_aux_t* process_exec_aux, argv_t* argv) {
  if (process_exec_aux == NULL) return false;

  shared_data_t* load_status = new_shared_data(NULL, 2);
  if (load_status == NULL) return false;

  shared_data_t *exit_status = new_shared_data(NULL, 2);
  if (exit_status == NULL) {
    free(load_status);
    return false;
  }

  process_exec_aux->exit_status = exit_status;
  process_exec_aux->argv_ = argv;
  process_exec_aux->load_status = load_status;

  return true;
}

/**
 * @returns a new initialized process_exec_aux
 */
static process_exec_aux_t* new_process_exec_aux(argv_t* argv) {
  process_exec_aux_t* process_exec_aux = (process_exec_aux_t*) malloc (sizeof(process_exec_aux_t));
  if (process_exec_aux == NULL) return NULL;
  if (!process_exec_aux_init(process_exec_aux, argv)) {
    free(process_exec_aux);
    return NULL;
  }
  return process_exec_aux;
}

/**
 * @returns all child status
 */
static void free_all_child_status(struct list *child_status_list) {
  while (!list_empty(child_status_list))
    try_to_free_shared_data(list_remove_first_shared_data(child_status_list));
}


/**
 * @brief Free the memory of process_exec_aux
 */
static void free_process_exec_aux_t(process_exec_aux_t* process_exec_aux) {
  if (process_exec_aux == NULL) return;
  free_argv_t(process_exec_aux->argv_);
  free(process_exec_aux);
}

/* Free the memory of argv. */
static void free_argv_t(argv_t* argv) {
  for (int i = 0; i < argv->argc; i++)
    free(argv->argv[i]);
  free(argv->argv);
  free(argv);
}

/**
 * @brief read the @param create_status and add or free the @param exit_status.
 */
static tid_t handle_process_create_result(tid_t tid, shared_data_t *create_status, shared_data_t* exit_status) {

  if (tid == TID_ERROR)
    return TID_ERROR;
  
  if (((bool) read_shared_data(create_status)) == true) {
    list_add_shared_data(&(thread_current()->pcb->child_status_list), tid, exit_status);
  } else {
    free(exit_status);
    tid = TID_ERROR;
  }

  return tid;
}


/**
 * @brief Splits the command line.
 * @returns the argv corresponding to the command_line
 */
static argv_t* split_command_line(const char* cmd_line) {
  argv_t *argv = (argv_t*) malloc (sizeof(argv_t));
  if (argv == NULL)
    return NULL;
  int argc = 0;

  // Iterate command line once to get the argc.
  const char *p = cmd_line;
  do {
    while (isspace(*p)) p++;  // skip the space
    while (!isspace(*p) && *p != '\0') p++;  // iterate the word
    argc++;
  } while (*p != '\0');

  // Iterate command line to split the agrv
  p = cmd_line;
  const char *start;
  argv->argc = 0;
  int argv_len;

  argv->argv = (char**) malloc (sizeof(char*) * (argc + 1));
  if (argv->argv == NULL) {
    free(argv);
    return NULL;
  }

  do {
    while (isspace(*p)) p++;
    start = p;
    while (!isspace(*p) && *p != '\0') p++;
    argv_len = p - start;
    argv->argv[argv->argc] = (char*) malloc (sizeof(char) * (argv_len + 1));

    if (argv->argv[argv->argc] == NULL) {
      free_argv_t(argv);
      return NULL;
    }

    memcpy(argv->argv[argv->argc], start, sizeof(char) * argv_len);
    argv->argv[argv->argc][argv_len] = '\0';
    argv->argc++;
  } while (*p != '\0');
  argv->argv[argc] = NULL;

  return argv;
}

/**
 * @brief Pass the arguments from argv_ to the start_() on the top of the user stack.
 */
static bool pass_the_args_for_start(argv_t* argv_, void **esp) {
  int argc = argv_->argc;
  int argv_len[argc], total_argv_len = 0, i;
  char **argv_val = argv_->argv;

  for (i = 0; i < argc; i++) {
    argv_len[i] = strlen(argv_val[i]) + 1;
    total_argv_len += argv_len[i];
  }
  
  // arg_space is meaningful space: int for argc, char** for argv, char* for argv[0] and argv[1]
  int arg_space = sizeof(int) + sizeof(char**) + sizeof(char*) * (argc + 1) + (total_argv_len);
  int stack_align_space = 0x10 - (arg_space % 0x10);
  *((uint8_t**)esp) -= (arg_space + stack_align_space);

  // set argc and argv
  *(int*)*(esp) = argc;
  char** argv = ((char**)*(esp)) + 2;
  *(((char***)*(esp)) + 1) = argv;

  // set the stack-align space to zero.
  uint8_t* stack_align_bottom = (uint8_t*)(argv + argc + 1);
  memset(stack_align_bottom, 0, sizeof(char) * stack_align_space);

  // Copy the argv_value to the stack and set the argv array on the stack.
  i = 0;
  argv[0] = (char*)(stack_align_bottom + stack_align_space);
  do {
    memcpy(argv[i], argv_val[i], sizeof(char) * (argv_len[i] + 1));
    argv[i + 1] = argv[i] + argv_len[i];
    i++;
  } while (i < argc);
  argv[argc] = NULL;

  (*(int**)esp) -= 1; // Reserve an unit for return address;
  return true;
}

/**
 * @returns a new process_for_aux.
 */
static process_fork_aux_t* new_process_fork_aux(struct intr_frame* parent_frame, struct process *parent_pcb) {
  process_fork_aux_t* process_fork_aux = (process_fork_aux_t*) malloc (sizeof(process_fork_aux_t));
  if (!process_fork_aux_init(process_fork_aux, parent_frame, parent_pcb)) {
    free(process_fork_aux);
    return NULL;
  }
  return process_fork_aux;
}


/**
 * @brief Initialize the process_fork_aux.
 */
static bool process_fork_aux_init(process_fork_aux_t* process_fork_aux, struct intr_frame* parent_frame, struct process *parent_pcb) {
  if (process_fork_aux == NULL) return false;

  shared_data_t *fork_status = new_shared_data(NULL, 2);
  if (fork_status == NULL) return false;

  shared_data_t* exit_status = new_shared_data(NULL, 2);
  if (exit_status == NULL) {
    free(fork_status);
    return false;
  }

  process_fork_aux->fork_status = fork_status;
  process_fork_aux->exit_status = exit_status;
  process_fork_aux->parent_frame = parent_frame;
  process_fork_aux->parent_pcb = parent_pcb;

  return true;
}

/**
 * @brief Copy the content of parent address space to child address space.
 */
static bool copy_user_addr_space_helper(uint32_t* child_pd, uint32_t* parent_pd) {
  if (child_pd == NULL || parent_pd == NULL) return false;
  uint8_t *upage;
  uint8_t *child_kpage, *parent_kpage;
  size_t cpy_size;

  for (upage = 0x0; upage < (uint8_t*) PHYS_BASE; upage += PGSIZE) {
    parent_kpage = pagedir_get_page(parent_pd, upage);
    if (parent_kpage == NULL) continue;

    child_kpage = palloc_get_page(PAL_ZERO);
    if (child_kpage == NULL) return false;

    cpy_size = ((uint8_t*) PHYS_BASE) - upage;
    cpy_size = cpy_size > PGSIZE ? PGSIZE : cpy_size;

    memcpy(child_kpage, parent_kpage, cpy_size);
    
    install_page(upage, child_kpage, pagedir_is_writable(parent_pd, parent_kpage));
  }

  return true;
}

/**
 * @brief creates the pagedir and copy the address space of parent into current process.
 * @returns true if copy successfully, false otherwise.
 */
static bool copy_user_addr_space(uint32_t* parent_pd) {
  struct thread* t = thread_current();

  /* Allocate and activate page directory. */
  t->pcb->pagedir = pagedir_create();
  if (t->pcb->pagedir == NULL)
    return false;
  process_activate();

  /* Copy over the address space of parent. */
  return copy_user_addr_space_helper(t->pcb->pagedir, parent_pd);
}

static void free_process_fork_aux(process_fork_aux_t* process_fork_aux) {
  if (process_fork_aux == NULL) return;
  free(process_fork_aux);
}

/**
 * @brief deny the file to be written.
 */
static void proc_file_deny_write(struct file *file) {
  ASSERT(file != NULL);
  lock_acquire(&deny_file_write_lock);
  file_deny_write(file);
  lock_release(&deny_file_write_lock);
}

/**
 * @brief allow the file to be written.
 */
static void proc_file_allow_write(struct file *file) {
  ASSERT(file != NULL);
  lock_acquire(&deny_file_write_lock);
  file_allow_write(file);
  lock_release(&deny_file_write_lock);
}

static bool process_init(struct process* pcb, const char* process_name, struct file* process_file) {
  ASSERT(pcb);

  opened_files_t *opened_files = new_opened_files();
  if (opened_files == NULL) return false;
  pcb->opened_files = opened_files;

  if (process_name != NULL)
    strlcpy(pcb->process_name, process_name, sizeof pcb->process_name);

  pcb->process_file = process_file;
  pcb->pagedir = NULL;
  list_init(&pcb->child_status_list);
  return true;
}

/**
 * @returns a new pcb forked from the given pcb
 */
static struct process *fork_pcb(struct process *pcb) {

  /* Reopen the process file. */
  if (pcb->process_file == NULL) return NULL;
  
  struct file* reopened_process_file = file_reopen(pcb->process_file);
  if (reopened_process_file == NULL) return NULL;
  
  /* Create new pcb. */
  struct process *new_pcb = new_process(pcb->process_name, reopened_process_file);
  if (new_pcb == NULL) return NULL;

  if (!fork_opened_files(new_pcb->opened_files, pcb->opened_files)) {
    file_close(reopened_process_file);
    free_process(new_pcb);
    return NULL;
  }

  return new_pcb;
}