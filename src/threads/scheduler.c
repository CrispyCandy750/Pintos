#include "threads/scheduler.h"
#include <list.h>
#include <debug.h>

struct schedule_list {
    enum sched_policy sched_policy;
    struct list sched_list;
};


typedef struct {
    int effective_priority;
    void *sched_obj;
    struct list_elem elem;
} sched_elem_t;

/* Determines which scheduler the kernel should use.
   Controlled by the kernel command-line options
    "-sched=fifo", "-sched=prio",
    "-sched=fair". "-sched=mlfqs"
   Is equal to SCHED_FIFO by default. */
enum sched_policy active_sched_policy;

void scheduler_init(void) {}

void schedule_list_init(schedule_list_t* schedule_list, enum sched_policy sched_policy) {
    ASSERT(schedule_list);
    list_init(&schedule_list->sched_list);
    schedule_list->sched_policy = sched_policy;
}

/* Returns the next obj according to the schedule policy of the list. */
void* schedule_list_pop(schedule_list_t* schedule_list UNUSED) {
    return NULL;
}

bool schedule_list_push(schedule_list_t* schedule_list UNUSED, void* sched_obj UNUSED) {
    return true;
}