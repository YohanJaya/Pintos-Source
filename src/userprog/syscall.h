#ifndef USERPROG_SYSCALL_H
#define USERPROG_SYSCALL_H

#include "threads/synch.h"
#include <list.h>

/* Process identifier type */
typedef int pid_t;

/* Structure for child process tracking */
struct child_process
{
  int pid;                      /* Process ID */
  int exit_status;              /* Exit status of the child */
  bool waited;                  /* Has parent waited for this child? */
  bool exited;                  /* Has the child exited? */
  bool load_success;            /* Did the child load successfully? */
  struct list_elem elem;        /* List element for child list */
  struct semaphore wait_sema;   /* Semaphore for waiting */
  struct semaphore load_sema;   /* Semaphore for load completion */
};

/* Structure for open files */
struct process_file
{
  struct file *file;            /* Pointer to file */
  int fd;                       /* File descriptor */
  struct list_elem elem;        /* List element for file list */
};

void syscall_init (void);
void syscall_exit (int status);

#endif /* userprog/syscall.h */
