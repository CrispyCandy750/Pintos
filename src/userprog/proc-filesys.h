#ifndef PROC_FILESYS
#define PROC_FILESYS

#include <stdbool.h>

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