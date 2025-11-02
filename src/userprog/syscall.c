#include "userprog/syscall.h"
#include <stdio.h>
#include <syscall-nr.h>
#include <string.h>
#include "threads/interrupt.h"
#include "threads/thread.h"
#include "threads/vaddr.h"
#include "threads/synch.h"
#include "threads/malloc.h"
#include "userprog/pagedir.h"
#include "userprog/process.h"
#include "filesys/filesys.h"
#include "filesys/file.h"
#include "devices/shutdown.h"
#include "devices/input.h"

static void syscall_handler (struct intr_frame *);
static struct lock filesys_lock;  /* Lock for file system operations */

/* User memory access functions */
static int get_user (const uint8_t *uaddr);
static bool put_user (uint8_t *udst, uint8_t byte);
static void validate_user_pointer (const void *ptr);
static void validate_user_buffer (const void *buffer, unsigned size);
static void validate_user_string (const char *str);

/* System call implementations */
static void sys_halt (void);
static void sys_exit (int status);
static pid_t sys_exec (const char *cmd_line);
static int sys_wait (pid_t pid);
static bool sys_create (const char *file, unsigned initial_size);
static bool sys_remove (const char *file);
static int sys_open (const char *file);
static int sys_filesize (int fd);
static int sys_read (int fd, void *buffer, unsigned size);
static int sys_write (int fd, const void *buffer, unsigned size);
static void sys_seek (int fd, unsigned position);
static unsigned sys_tell (int fd);
static void sys_close (int fd);

/* Helper functions */
static struct process_file *get_file (int fd);
static int allocate_fd (void);

void
syscall_init (void) 
{
  intr_register_int (0x30, 3, INTR_ON, syscall_handler, "syscall");
  lock_init (&filesys_lock);
}

/* Reads a byte at user virtual address UADDR.
   Returns the byte value if successful, -1 if a segfault occurred. */
static int
get_user (const uint8_t *uaddr)
{
  if (!is_user_vaddr (uaddr))
    return -1;
  
  int result;
  asm ("movl $1f, %0; movzbl %1, %0; 1:"
       : "=&a" (result) : "m" (*uaddr));
  return result;
}

/* Writes BYTE to user address UDST.
   Returns true if successful, false if a segfault occurred. */
static bool
put_user (uint8_t *udst, uint8_t byte)
{
  if (!is_user_vaddr (udst))
    return false;
  
  int error_code;
  asm ("movl $1f, %0; movb %b2, %1; 1:"
       : "=&a" (error_code), "=m" (*udst) : "q" (byte));
  return error_code != -1;
}

/* Validates that a user pointer is valid */
static void
validate_user_pointer (const void *ptr)
{
  if (ptr == NULL || !is_user_vaddr (ptr) || 
      pagedir_get_page (thread_current ()->pagedir, ptr) == NULL)
  {
    sys_exit (-1);
  }
}

/* Validates a buffer in user space */
static void
validate_user_buffer (const void *buffer, unsigned size)
{
  unsigned i;
  char *buf = (char *) buffer;
  for (i = 0; i < size; i++)
  {
    validate_user_pointer ((const void *) (buf + i));
  }
}

/* Validates a string in user space */
static void
validate_user_string (const char *str)
{
  validate_user_pointer ((const void *) str);
  const char *ptr = str;
  while (is_user_vaddr (ptr) && pagedir_get_page (thread_current ()->pagedir, ptr) != NULL)
  {
    if (*ptr == '\0')
      return;
    ptr++;
  }
  /* If we get here, we hit invalid memory before finding null terminator */
  sys_exit (-1);
}

/* Main system call handler */
static void
syscall_handler (struct intr_frame *f) 
{
  int *esp = (int *) f->esp;
  
  /* Validate stack pointer */
  validate_user_pointer (esp);
  
  int syscall_number = *esp;
  
  switch (syscall_number)
  {
    case SYS_HALT:
      sys_halt ();
      break;
      
    case SYS_EXIT:
      validate_user_pointer (esp + 1);
      sys_exit (*(esp + 1));
      break;
      
    case SYS_EXEC:
      validate_user_pointer (esp + 1);
      validate_user_string ((char *) *(esp + 1));
      f->eax = sys_exec ((char *) *(esp + 1));
      break;
      
    case SYS_WAIT:
      validate_user_pointer (esp + 1);
      f->eax = sys_wait (*(esp + 1));
      break;
      
    case SYS_CREATE:
      validate_user_pointer (esp + 1);
      validate_user_pointer (esp + 2);
      validate_user_string ((char *) *(esp + 1));
      f->eax = sys_create ((char *) *(esp + 1), *(esp + 2));
      break;
      
    case SYS_REMOVE:
      validate_user_pointer (esp + 1);
      validate_user_string ((char *) *(esp + 1));
      f->eax = sys_remove ((char *) *(esp + 1));
      break;
      
    case SYS_OPEN:
      validate_user_pointer (esp + 1);
      validate_user_string ((char *) *(esp + 1));
      f->eax = sys_open ((char *) *(esp + 1));
      break;
      
    case SYS_FILESIZE:
      validate_user_pointer (esp + 1);
      f->eax = sys_filesize (*(esp + 1));
      break;
      
    case SYS_READ:
      validate_user_pointer (esp + 1);
      validate_user_pointer (esp + 2);
      validate_user_pointer (esp + 3);
      validate_user_buffer ((void *) *(esp + 2), *(esp + 3));
      f->eax = sys_read (*(esp + 1), (void *) *(esp + 2), *(esp + 3));
      break;
      
    case SYS_WRITE:
      validate_user_pointer (esp + 1);
      validate_user_pointer (esp + 2);
      validate_user_pointer (esp + 3);
      validate_user_buffer ((void *) *(esp + 2), *(esp + 3));
      f->eax = sys_write (*(esp + 1), (void *) *(esp + 2), *(esp + 3));
      break;
      
    case SYS_SEEK:
      validate_user_pointer (esp + 1);
      validate_user_pointer (esp + 2);
      sys_seek (*(esp + 1), *(esp + 2));
      break;
      
    case SYS_TELL:
      validate_user_pointer (esp + 1);
      f->eax = sys_tell (*(esp + 1));
      break;
      
    case SYS_CLOSE:
      validate_user_pointer (esp + 1);
      sys_close (*(esp + 1));
      break;
      
    default:
      sys_exit (-1);
      break;
  }
}

/* Halt the system */
static void
sys_halt (void)
{
  shutdown_power_off ();
}

/* Exit the current process */
static void
sys_exit (int status)
{
  struct thread *cur = thread_current ();
  
  /* Print exit message */
  printf ("%s: exit(%d)\n", cur->name, status);
  
  /* Set exit status for parent */
  if (cur->child_process != NULL)
  {
    cur->child_process->exit_status = status;
    cur->child_process->exited = true;
  }
  
  thread_exit ();
}

/* Execute a program */
static pid_t
sys_exec (const char *cmd_line)
{
  lock_acquire (&filesys_lock);
  pid_t pid = process_execute (cmd_line);
  lock_release (&filesys_lock);
  return pid;
}

/* Wait for a child process */
static int
sys_wait (pid_t pid)
{
  return process_wait (pid);
}

/* Create a file */
static bool
sys_create (const char *file, unsigned initial_size)
{
  if (file == NULL)
    sys_exit (-1);
  
  lock_acquire (&filesys_lock);
  bool success = filesys_create (file, initial_size);
  lock_release (&filesys_lock);
  
  return success;
}

/* Remove a file */
static bool
sys_remove (const char *file)
{
  if (file == NULL)
    sys_exit (-1);
  
  lock_acquire (&filesys_lock);
  bool success = filesys_remove (file);
  lock_release (&filesys_lock);
  
  return success;
}

/* Open a file */
static int
sys_open (const char *file)
{
  if (file == NULL)
    return -1;
  
  lock_acquire (&filesys_lock);
  struct file *f = filesys_open (file);
  lock_release (&filesys_lock);
  
  if (f == NULL)
    return -1;
  
  struct process_file *pf = malloc (sizeof (struct process_file));
  if (pf == NULL)
  {
    file_close (f);
    return -1;
  }
  
  pf->file = f;
  pf->fd = allocate_fd ();
  
  list_push_back (&thread_current ()->file_name_list, &pf->elem);
  
  return pf->fd;
}

/* Get file size */
static int
sys_filesize (int fd)
{
  struct process_file *pf = get_file (fd);
  if (pf == NULL)
    return -1;
  
  lock_acquire (&filesys_lock);
  int size = file_length (pf->file);
  lock_release (&filesys_lock);
  
  return size;
}

/* Read from a file */
static int
sys_read (int fd, void *buffer, unsigned size)
{
  if (fd == 0)  /* STDIN */
  {
    unsigned i;
    uint8_t *buf = (uint8_t *) buffer;
    for (i = 0; i < size; i++)
    {
      buf[i] = input_getc ();
    }
    return size;
  }
  
  struct process_file *pf = get_file (fd);
  if (pf == NULL)
    return -1;
  
  lock_acquire (&filesys_lock);
  int bytes_read = file_read (pf->file, buffer, size);
  lock_release (&filesys_lock);
  
  return bytes_read;
}

/* Write to a file */
static int
sys_write (int fd, const void *buffer, unsigned size)
{
  if (fd == 1)  /* STDOUT */
  {
    putbuf (buffer, size);
    return size;
  }
  
  struct process_file *pf = get_file (fd);
  if (pf == NULL)
    return -1;
  
  lock_acquire (&filesys_lock);
  int bytes_written = file_write (pf->file, buffer, size);
  lock_release (&filesys_lock);
  
  return bytes_written;
}

/* Seek in a file */
static void
sys_seek (int fd, unsigned position)
{
  struct process_file *pf = get_file (fd);
  if (pf == NULL)
    return;
  
  lock_acquire (&filesys_lock);
  file_seek (pf->file, position);
  lock_release (&filesys_lock);
}

/* Tell position in a file */
static unsigned
sys_tell (int fd)
{
  struct process_file *pf = get_file (fd);
  if (pf == NULL)
    return 0;
  
  lock_acquire (&filesys_lock);
  unsigned position = file_tell (pf->file);
  lock_release (&filesys_lock);
  
  return position;
}

/* Close a file */
static void
sys_close (int fd)
{
  struct process_file *pf = get_file (fd);
  if (pf == NULL)
    return;
  
  lock_acquire (&filesys_lock);
  file_close (pf->file);
  lock_release (&filesys_lock);
  
  list_remove (&pf->elem);
  free (pf);
}

/* Get file by file descriptor */
static struct process_file *
get_file (int fd)
{
  struct thread *cur = thread_current ();
  struct list_elem *e;
  
  for (e = list_begin (&cur->file_name_list); e != list_end (&cur->file_name_list);
       e = list_next (e))
  {
    struct process_file *pf = list_entry (e, struct process_file, elem);
    if (pf->fd == fd)
      return pf;
  }
  
  return NULL;
}

/* Allocate a new file descriptor */
static int
allocate_fd (void)
{
  static int next_fd = 2;  /* 0 and 1 are reserved for stdin/stdout */
  return next_fd++;
}

/* Public exit function for use by other modules */
void
syscall_exit (int status)
{
  sys_exit (status);
}
