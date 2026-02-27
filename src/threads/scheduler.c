#include "threads/scheduler.h"
#include "threads/malloc.h"
#include <debug.h>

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

/* Jump table(schedulers) for dynamically dispatching the current scheduling policy in use by the kernel. */
static struct scheduler {
    schedule_list_push_func* list_push;
    schedule_list_pop_func* list_pop;
} schedulers[] = {
    {schedule_list_push_fifo, schedule_list_pop_fifo},
    {schedule_list_push_prio, schedule_list_pop_prio},
    {schedule_list_push_fair, schedule_list_pop_fair},
    {schedule_list_push_mlfqs, schedule_list_pop_mlfqs},
    {schedule_list_push_reserved, schedule_list_pop_reserved}
};

static struct list_elem* get_highest_prio_elem(schedule_list_t* schedule_list, priority_t* priority);

/* --------------------------------- public declaration --------------------------------- */

/* Determines which scheduler the kernel should use.
   Controlled by the kernel command-line options
    "-sched=fifo", "-sched=prio",
    "-sched=fair". "-sched=mlfqs"
   Is equal to SCHED_FIFO by default. */
enum sched_policy active_sched_policy;

void scheduler_init(void) {}

void schedule_list_init(schedule_list_t* schedule_list, enum sched_policy sched_policy, priority_getter_func* get_priority) {
    ASSERT(schedule_list);
    list_init(&schedule_list->sched_list);
    schedule_list->sched_policy = sched_policy;
    schedule_list->get_priority = get_priority;
}

bool schedule_list_empty(schedule_list_t* schedule_list) {
    ASSERT(schedule_list);
    return list_empty(&schedule_list->sched_list);
}

/* Returns the next obj according to the schedule policy of the list. */
struct list_elem* schedule_list_pop(schedule_list_t* schedule_list) {
    ASSERT(schedule_list);
    if (list_empty(&schedule_list->sched_list)) return NULL;
    return schedulers[schedule_list->sched_policy].list_pop(schedule_list);
}

/* Add the sched_obj in the schedule_list according the sched_policy. */
bool schedule_list_push(schedule_list_t* schedule_list, struct list_elem* elem) {
    ASSERT(schedule_list);
    ASSERT(elem);
    return schedulers[schedule_list->sched_policy].list_push(schedule_list, elem);
}

/* Returns highest effective priority in the schedule_list, -1 if the schedule_list is empty. */
priority_t schedule_list_highest_priority(schedule_list_t* schedule_list) {
    ASSERT(schedule_list != NULL)
    if (schedule_list_empty(schedule_list)) return -1;

    priority_t max_priority;
    get_highest_prio_elem(schedule_list, &max_priority);
    return max_priority;
}

bool elem_prio_less_func(const struct list_elem* a, const struct list_elem* b, void* aux) {
    ASSERT(a);
    ASSERT(b);
    ASSERT(aux);

    const priority_getter_func *get_priority = aux;
    return priority_less(get_priority(a), get_priority(b));
}

/* ---------------------------------- static method --------------------------------- */

static struct list_elem* get_highest_prio_elem(schedule_list_t* schedule_list, priority_t* max_priority) {
    ASSERT(schedule_list != NULL);
    ASSERT(max_priority != NULL);
    
    if (schedule_list_empty(schedule_list)) {
        *max_priority = -1;
        return NULL;
    }

    struct list* sched_list = &schedule_list->sched_list;

    struct list_elem* max = list_begin(sched_list);
    *max_priority = schedule_list->get_priority(max);

    struct list_elem *e;
    priority_t temp_prio;
    for (e = list_next(max); e != list_end(sched_list); e = list_next(e)) {
        temp_prio = schedule_list->get_priority(e);
        if (priority_less(*max_priority, temp_prio)) {
            max = e;
            *max_priority = temp_prio;
        }
    }

    return max;
}

/* ------------------------- schedule methods -----------------------------*/

static bool schedule_list_push_fifo (schedule_list_t* schedule_list, struct list_elem *elem) {
    list_push_back(&schedule_list->sched_list, elem);
    return true;
}

static struct list_elem* schedule_list_pop_fifo (schedule_list_t* schedule_list) {
    /* The order of pushing and poping is different. */
    return list_pop_front(&schedule_list->sched_list);
}

static bool schedule_list_push_prio (schedule_list_t* schedule_list, struct list_elem *elem UNUSED) {
    list_push_back(&schedule_list->sched_list, elem);
    return true;
}

static struct list_elem* schedule_list_pop_prio (schedule_list_t* schedule_list) {
    // PANIC("Unimplemented scheduler policy: \"-sched=prio\"");
    ASSERT(schedule_list);

    priority_t max_priority;
    struct list_elem* max_elem = get_highest_prio_elem(schedule_list, &max_priority);
    if (max_elem == NULL) return NULL;
    list_remove(max_elem);
    return max_elem;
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

static struct list_elem* schedule_list_pop_fair (schedule_list_t* schedule_list UNUSED) {
    PANIC("Unimplemented scheduler policy: \"-sched=fair\"");
}

static struct list_elem* schedule_list_pop_mlfqs (schedule_list_t* schedule_list UNUSED) {
    PANIC("Unimplemented scheduler policy: \"-sched=mlfqs\"");
}

static struct list_elem* schedule_list_pop_reserved (schedule_list_t* schedule_list UNUSED) {
    PANIC("Invalid scheduler policy value: %d", active_sched_policy);
}