#ifndef SHARED_DATA_H
#define SHARED_DATA_H

#include "threads/synch.h"

typedef struct shared_data {
   int id;
   struct semaphore sema;
   void* data;
   struct list_elem elem;

   /* ref_cnt and lock for free the synched_status_t struct. */
   int ref_cnt;
   struct lock lock;
} shared_data_t;

void shared_data_init(shared_data_t** shared_data);
void* read_shared_data(shared_data_t* shared_data);
void write_shared_data(shared_data_t* shared_data, void* data);
void try_to_free_shared_data(shared_data_t* shared_data);

#endif /* shared-data.h */