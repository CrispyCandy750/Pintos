#include "threads/scheduler.h"
#include "threads/malloc.h"
#include <debug.h>

// struct schedule_list {
//     enum sched_policy sched_policy;
//     struct list sched_list;
// };

typedef struct {
    priority_t effective_priority;
    void *sched_obj;
    struct list_elem elem;
} sched_elem_t;

static sched_elem_t* new_sched_elem(priority_t effective_priority, void* sched_obj);

typedef bool schedule_list_push_func(schedule_list_t*, struct list_elem *elem);
typedef struct list_elem* schedule_list_pop_func(schedule_list_t*);

/* Schedule Methods. */
static schedule_list_push_func schedule_list_push_fifo;
static schedule_list_pop_func schedule_list_pop_fifo;

static schedule_list_push_func schedule_list_push_prio;
static schedule_list_pop_func schedule_list_pop_prio;

static schedule_list_push_func schedule_list_push_fair;
static schedule_list_pop_func schedule_list_pop_fair;

static schedule_list_push_func schedule_list_push_mlfqs;
static schedule_list_pop_func schedule_list_pop_mlfqs;

static schedule_list_push_func schedule_list_push_reserved;
static schedule_list_pop_func schedule_list_pop_reserved;

static struct {
    schedule_list_push_func* list_push;
    schedule_list_pop_func* list_pop;
} schedulers[] = {
    {schedule_list_push_fifo, schedule_list_pop_fifo},
    {schedule_list_push_prio, schedule_list_pop_prio},
    {schedule_list_push_fair, schedule_list_pop_fair},
    {schedule_list_push_mlfqs, schedule_list_pop_mlfqs},
    {schedule_list_push_reserved, schedule_list_pop_reserved}
};

/* --------------------------------- public declaration --------------------------------- */

/* Determines which scheduler the kernel should use.
   Controlled by the kernel command-line options
    "-sched=fifo", "-sched=prio",
    "-sched=fair". "-sched=mlfqs"
   Is equal to SCHED_FIFO by default. */
enum sched_policy active_sched_policy;

void scheduler_init(void) {}

void schedule_list_init(schedule_list_t* schedule_list, enum sched_policy sched_policy, list_less_func* schedule_less_func) {
    ASSERT(schedule_list);
    list_init(&schedule_list->sched_list);
    schedule_list->sched_policy = sched_policy;
    schedule_list->schedule_less_func = schedule_less_func;
}

/* Returns the next obj according to the schedule policy of the list. */
struct list_elem* schedule_list_pop(schedule_list_t* schedule_list) {
    ASSERT(schedule_list);
    // sched_elem_t *sched_elem = schedulers[schedule_list->sched_policy].list_pop(schedule_list);
    // if (sched_elem == NULL) return NULL;
    // void* sched_obj = sched_elem->sched_obj;
    // free(sched_elem);
    // return sched_obj;
    return schedulers[schedule_list->sched_policy].list_pop(schedule_list);
}

/* Add the sched_obj in the schedule_list according the sched_policy. */
bool schedule_list_push(schedule_list_t* schedule_list, struct list_elem* elem) {
    ASSERT(schedule_list);
    ASSERT(elem);
    // sched_elem_t *sched_elem = new_sched_elem(effective_priority, sched_obj);
    // if (sched_elem == NULL) return false;
    return schedulers[schedule_list->sched_policy].list_push(schedule_list, elem);
}




/* ---------------------------------- static method --------------------------------- */

static bool sched_elem_init(sched_elem_t* sched_elem, priority_t effective_priority, void* sched_obj) {
    ASSERT(sched_elem);
    sched_elem->effective_priority = effective_priority;
    sched_elem->sched_obj = sched_obj;
    return true;
}

UNUSED static sched_elem_t* new_sched_elem(priority_t effective_priority, void* sched_obj) {
    sched_elem_t* sched_elem = (sched_elem_t*) malloc (sizeof(sched_elem_t));
    if (sched_elem == NULL) return NULL;
    if (!sched_elem_init(sched_elem, effective_priority, sched_obj)) {
        free(sched_elem);
        return NULL;
    }
    return sched_elem;
}











/* -------------------------schedule methods -----------------------------*/

static bool schedule_list_push_fifo (schedule_list_t* schedule_list, struct list_elem *elem) {
    list_push_front(&schedule_list->sched_list, elem);
    return true;
}

static struct list_elem* schedule_list_pop_fifo (schedule_list_t* schedule_list) {
    // return list_entry(list_pop_back(&schedule_list->sched_list), sched_elem_t, elem);
    return list_pop_back(&schedule_list->sched_list);
}

static bool schedule_list_push_prio (schedule_list_t* schedule_list UNUSED, struct list_elem *elem UNUSED) {
    PANIC("Unimplemented scheduler policy: \"-sched=prio\"");
}

static bool schedule_list_push_fair (schedule_list_t* schedule_list UNUSED, struct list_elem *elem UNUSED) {
    PANIC("Unimplemented scheduler policy: \"-sched=fair\"");
}

static bool schedule_list_push_mlfqs (schedule_list_t* schedule_list UNUSED, struct list_elem *elem UNUSED) {
    PANIC("Unimplemented scheduler policy: \"-sched=mlfqs\"");
}

static bool schedule_list_push_reserved (schedule_list_t* schedule_list UNUSED, struct list_elem *elem UNUSED) {
    PANIC("Invalid scheduler policy value: %d", active_sched_policy);
}

static struct list_elem* schedule_list_pop_prio (schedule_list_t* schedule_list UNUSED) {
    PANIC("Unimplemented scheduler policy: \"-sched=prio\"");
}

static struct list_elem* schedule_list_pop_fair (schedule_list_t* schedule_list UNUSED) {
    PANIC("Unimplemented scheduler policy: \"-sched=fair\"");
}

static struct list_elem* schedule_list_pop_mlfqs (schedule_list_t* schedule_list UNUSED) {
    PANIC("Unimplemented scheduler policy: \"-sched=mlfqs\"");
}

static struct list_elem* schedule_list_pop_reserved (schedule_list_t* schedule_list UNUSED) {
    PANIC("Invalid scheduler policy value: %d", active_sched_policy);
}