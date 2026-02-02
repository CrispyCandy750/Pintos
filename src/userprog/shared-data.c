#include "userprog/shared-data.h"
#include "threads/malloc.h"
#include <stdlib.h>


bool shared_data_init(shared_data_t* shared_data, int id, void* data, int initial_ref_cnt) {
    shared_data->id = id;
    sema_init(&(shared_data->sema), 0);
    shared_data->data = data;
    shared_data->ref_cnt = initial_ref_cnt;
    lock_init(&shared_data->lock);
    return true;
}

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

void inc_ref_cnt(shared_data_t* shared_data) {
    if (shared_data == NULL) return;
    lock_acquire(&shared_data->lock);
    shared_data->ref_cnt++;
    lock_release(&shared_data->lock);
}