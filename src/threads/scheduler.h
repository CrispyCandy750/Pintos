#ifndef SCHEDULER_H
#define SCHEDULER_H

#include <stdbool.h>
#include <list.h>

/* Types of scheduler that the user can request the kernel
 * use to schedule threads at runtime. */
enum sched_policy {
  SCHED_FIFO,  // First-in, first-out scheduler
  SCHED_PRIO,  // Strict-priority scheduler with round-robin tiebreaking
  SCHED_FAIR,  // Implementation-defined fair scheduler
  SCHED_MLFQS, // Multi-level Feedback Queue Scheduler
};

typedef struct {
    enum sched_policy sched_policy;
    struct list sched_list;
    list_less_func* schedule_less_func;
} schedule_list_t;

typedef int priority_t;

#define SCHED_DEFAULT SCHED_FIFO

/* Determines which scheduling policy the kernel should use.
 * Controller by the kernel command-line options
 *  "-sched-default", "-sched-fair", "-sched-mlfqs", "-sched-fifo"
 * Is equal to SCHED_FIFO by default. */
extern enum sched_policy active_sched_policy;

void scheduler_init(void);

void schedule_list_init(schedule_list_t* schedule_list, enum sched_policy sched_policy, list_less_func* schedule_less_func);

bool schedule_list_empty(schedule_list_t* schedule_list);

/* Returns the next obj according to the schedule policy of the list. */
struct list_elem* schedule_list_pop(schedule_list_t* schedule_list);
bool schedule_list_push(schedule_list_t* schedule_list, struct list_elem *elem);

#endif