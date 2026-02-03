#ifndef SHARED_DATA_H
#define SHARED_DATA_H

#include "threads/synch.h"

typedef struct shared_data {
   // int id;
   struct semaphore sema;
   void* data;
   // struct list_elem elem;

   /* ref_cnt and lock for free the synched_status_t struct. */
   int ref_cnt;
   struct lock lock;
} shared_data_t;

typedef struct {
   int id;
   shared_data_t *shared_data;
   struct list_elem elem;
} shared_data_list_elem_t;

shared_data_t* new_shared_data(void* data, int initial_ref_cnt);
bool try_to_free_shared_data(shared_data_t* shared_data);

// bool shared_data_init(shared_data_t* shared_data, int id, void* data, int initial_ref_cnt);
void* read_shared_data(shared_data_t* shared_data);
void write_shared_data(shared_data_t* shared_data, void* data);
void shared_data_inc_ref_cnt(shared_data_t* shared_data);


bool list_add_shared_data(struct list *list, int id, shared_data_t *shared_data);
shared_data_t* list_get_shared_data(struct list *list, int id);
shared_data_t* list_remove_shared_data(struct list *list, int id);
shared_data_t* list_remove_first_shared_data(struct list *list);
bool fork_shared_data_list(struct list *new_shared_data_list, struct list *old_shared_data_list);

#endif /* shared-data.h */