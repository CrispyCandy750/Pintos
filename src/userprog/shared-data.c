#include "userprog/shared-data.h"
#include "threads/malloc.h"
#include <stdlib.h>


void shared_data_init(shared_data_t* shared_data) {
    // ASSERT(shared_data_ != NULL);
    // *shared_data_ = (shared_data_t*) malloc (sizeof(shared_data_t));
    // if (*shared_data_ == NULL) return;
    
    // shared_data_t *shared_data = *shared_data_;
    shared_data->id = 0;
    sema_init(&(shared_data->sema), 0);
    shared_data->data = NULL;
    shared_data->ref_cnt = 2; // 2 processes use it to share data, i.e. status/
    lock_init(&shared_data->lock);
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

void try_to_free_shared_data(shared_data_t* shared_data) {
    if (shared_data == NULL) return;
    lock_acquire(&shared_data->lock);
    shared_data->ref_cnt--;
    int ref_cnt = shared_data->ref_cnt;
    lock_release(&shared_data->lock);
    if (ref_cnt == 0)
        free(shared_data);
}