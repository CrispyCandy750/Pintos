#include "userprog/shared-data.h"
#include "threads/malloc.h"
#include <stdlib.h>

static shared_data_list_elem_t* new_shared_data_list_elem(int id, shared_data_t *shared_data);
static shared_data_list_elem_t* list_get_shared_data_list_elem(struct list *list, int id);
static list_less_func list_less_shared_data_list_elem;
static bool less_shared_data_list_elem(const shared_data_list_elem_t *a, const shared_data_list_elem_t *b);
static shared_data_t* remove_shared_data_list_elem(shared_data_list_elem_t *shared_data_list_elem);
static bool shared_data_init(shared_data_t* shared_data, void* data, int initial_ref_cnt);

void* read_shared_data(shared_data_t* shared_data) {
    sema_down(&shared_data->sema);
    void* data = shared_data->data;
    try_to_free_shared_data(shared_data);
    return data;
}

void write_shared_data(shared_data_t* shared_data, void* data) {
    shared_data->data = data;
    sema_up(&shared_data->sema);
    try_to_free_shared_data(shared_data);
}

bool try_to_free_shared_data(shared_data_t* shared_data) {
    if (shared_data == NULL) return false;
    lock_acquire(&shared_data->lock);
    shared_data->ref_cnt--;
    int ref_cnt = shared_data->ref_cnt;
    lock_release(&shared_data->lock);
    if (ref_cnt == 0) {
        free(shared_data);
        return true;
    }
    return false;
}

void shared_data_inc_ref_cnt(shared_data_t* shared_data) {
    if (shared_data == NULL) return;
    lock_acquire(&shared_data->lock);
    shared_data->ref_cnt++;
    lock_release(&shared_data->lock);
}

shared_data_t* new_shared_data(void* data, int initial_ref_cnt) {
    shared_data_t* shared_data = (shared_data_t*) malloc (sizeof (shared_data_t));
    if (shared_data == NULL) return NULL;
    if (!shared_data_init(shared_data, data, initial_ref_cnt)) {
        free(shared_data);
        return NULL;
    }
    return shared_data;
}

/**
 * @brief encapsulate the shared_data with id and add it in the list in the order or id.
 * @return true if add successfully, false otherwise.
 */
bool list_add_shared_data(struct list *list, int id, shared_data_t *shared_data) {
    if (list == NULL) return false;

    shared_data_list_elem_t* shared_data_list_elem = new_shared_data_list_elem(id, shared_data);
    if (shared_data_list_elem == NULL) return false;

    list_insert_ordered(list, &shared_data_list_elem->elem, list_less_shared_data_list_elem, less_shared_data_list_elem);
    return true;
}

shared_data_t* list_get_shared_data(struct list *list, int id) {
    shared_data_list_elem_t *shared_data_list_elem = list_get_shared_data_list_elem(list, id);
    if (shared_data_list_elem == NULL) return NULL;
    return shared_data_list_elem->shared_data;
}

shared_data_t* list_remove_shared_data(struct list *list, int id) {
    shared_data_list_elem_t *shared_data_list_elem = list_get_shared_data_list_elem(list, id);
    return remove_shared_data_list_elem(shared_data_list_elem);
}

shared_data_t* list_remove_first_shared_data(struct list *list) {
    if (list_empty(list)) return false;
    shared_data_list_elem_t *shared_data_list_elem = list_entry(list_begin(list), shared_data_list_elem_t, elem);
    return remove_shared_data_list_elem(shared_data_list_elem);
}

bool fork_shared_data_list(struct list *new_shared_data_list, struct list *old_shared_data_list) {
    ASSERT(new_shared_data_list != NULL);
    ASSERT(old_shared_data_list != NULL);
    struct list_elem *e;
    shared_data_list_elem_t *shared_data_list_elem;
    shared_data_t *shared_data;

    for(e = list_begin(old_shared_data_list); e != list_end(old_shared_data_list); e = list_next(e)) {
        shared_data_list_elem = list_entry(e, shared_data_list_elem_t, elem);
        shared_data = shared_data_list_elem->shared_data;
        shared_data_inc_ref_cnt(shared_data);
        if (!list_add_shared_data(new_shared_data_list, shared_data_list_elem->id, shared_data))
            return false;
    }

    return true;
}





















/* ---------------- static method ---------------- */

/**
 * @brief Initialize the shared_data_list_elem.
 */
static bool shared_data_list_elem_init(shared_data_list_elem_t* shared_data_list_elem, int id, shared_data_t *shared_data) {
    if (shared_data_list_elem == NULL) return false;
    shared_data_list_elem->id = id;
    shared_data_list_elem->shared_data = shared_data;
    return true;
}

static shared_data_list_elem_t* new_shared_data_list_elem(int id, shared_data_t *shared_data) {
    shared_data_list_elem_t* shared_data_list_elem = (shared_data_list_elem_t*) malloc (sizeof(shared_data_list_elem_t));
    if (shared_data_list_elem == NULL) return NULL;
    shared_data_list_elem_init(shared_data_list_elem, id, shared_data);
    return shared_data_list_elem;
}

/**
 * @brief Compares a and b.
 * @return true if A is less than B, or false if A is greater than or equal to B.
 */
static bool less_shared_data_list_elem(const shared_data_list_elem_t *a, const shared_data_list_elem_t *b) {
    ASSERT(a != NULL);
    ASSERT(b != NULL);
    return a->id < b->id;
}

/**
 * @brief Compares the value of two list elements A and B, given auxiliary data AUX.
 * @returns true if A is less than B, or false if A is greater than or equal to B.
 */
bool list_less_shared_data_list_elem(const struct list_elem* a, const struct list_elem* b, void* aux) {
    ASSERT(a != NULL);
    ASSERT(b != NULL);
    shared_data_list_elem_t* a_shared_data_list_elem = list_entry(a, shared_data_list_elem_t, elem);
    shared_data_list_elem_t* b_shared_data_list_elem = list_entry(b, shared_data_list_elem_t, elem);
    bool (*less)(const shared_data_list_elem_t *a, const shared_data_list_elem_t *b) = aux;
    return less(a_shared_data_list_elem, b_shared_data_list_elem);
}

/**
 * @brief look up the shared_data_list_elem by id.
 */
static shared_data_list_elem_t* list_get_shared_data_list_elem(struct list *list, int id) {
    ASSERT(list != NULL);
    struct list_elem *e;
    shared_data_list_elem_t *shared_data_list_elem;
    for (e = list_begin(list); e != list_end(list); e = list_next(e)) {
        shared_data_list_elem = list_entry(e, shared_data_list_elem_t, elem);
        if (shared_data_list_elem->id == id) {
            return shared_data_list_elem;
        } else if (shared_data_list_elem->id > id) {
            return NULL;
        }
    }
    return NULL;
}

/**
 * @brief remove the list_elem from the list and free it.
 * @returns the shared_data in the list_elem.
 */
static shared_data_t* remove_shared_data_list_elem(shared_data_list_elem_t *shared_data_list_elem) {
    if (shared_data_list_elem == NULL) return NULL;
    shared_data_t *shared_data = shared_data_list_elem->shared_data;
    list_remove(&shared_data_list_elem->elem);
    free(shared_data_list_elem);
    return shared_data;
}

static bool shared_data_init(shared_data_t* shared_data, void* data, int initial_ref_cnt) {
    sema_init(&(shared_data->sema), 0);
    shared_data->data = data;
    shared_data->ref_cnt = initial_ref_cnt;
    lock_init(&shared_data->lock);
    return true;
}