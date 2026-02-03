#ifndef PROC_FILESYS
#define PROC_FILESYS

#include <stdbool.h>
#include "userprog/shared-data.h"
#include <list.h>

typedef struct {
    struct lock lock;
    int opened_file_cnt;
    int next_fd;
    struct list opened_file_list;
} opened_files_t;

void proc_filesys_init(void);

opened_files_t* new_opened_files(void);
void free_opened_files(opened_files_t* opened_files);
bool fork_opened_files(opened_files_t *new_opened_files, opened_files_t *old_opened_files);

bool proc_filesys_create(const char *file, unsigned initial_size);
bool proc_filesys_remove(const char *file);
int proc_filesys_open(const char *file);
int proc_filesys_filesize(int fd);
int proc_filesys_read(int fd, void *buffer, unsigned size);
int proc_filesys_write(int fd, const void *buffer, unsigned size);
void proc_filesys_seek(int fd, unsigned position);
int proc_filesys_tell(int fd);
void proc_filesys_close(int fd);


#endif /* proc-filesys.h */