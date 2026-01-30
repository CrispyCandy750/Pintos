#ifndef USER_FILESYS
#define USER_FILESYS

#include <stdbool.h>

bool user_filesys_create(const char *file, unsigned initial_size);
bool user_filesys_remove(const char *file);
int user_filesys_open(const char *file);
int user_filesys_filesize(int fd);
int user_filesys_read(int fd, void *buffer, unsigned size);
int user_filesys_write(int fd, const void *buffer, unsigned size);
void user_filesys_seek(int fd, unsigned position);
int user_filesys_tell(int fd);
void user_filesys_close(int fd);


#endif /* user-filesys.h */