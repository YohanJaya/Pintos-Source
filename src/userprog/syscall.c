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
static struct lock filesys_lock;  /* Synchronization for filesystem access */

/* Memory validation and access helpers */
static int get_user (const uint8_t *uaddr);
static bool put_user (uint8_t *udst, uint8_t byte);
static void check_valid_ptr (const void *ptr);
static void check_valid_buf (const void *buffer, unsigned size);
static void check_valid_str (const char *str);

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

/* Check if pointer is accessible from user space */
static void
check_valid_ptr (const void *ptr)
{
  /* Null pointer check */
  if (ptr == NULL)
    sys_exit (-1);
  
  /* Verify address is below kernel boundary */
  if (!is_user_vaddr (ptr))
    sys_exit (-1);
  
  /* Ensure page is mapped in process page directory */
  if (pagedir_get_page (thread_current ()->pagedir, ptr) == NULL)
    sys_exit (-1);
}

/* Verify buffer accessibility in user memory space */
static void
check_valid_buf (const void *buffer, unsigned size)
{
  /* Empty buffer is valid, skip validation */
  if (size == 0)
    return;
    
  /* Check for null buffer */
  if (buffer == NULL)
    sys_exit (-1);
  
  /* Verify start address is in user space */
  if (!is_user_vaddr (buffer))
    sys_exit (-1);
    
  char *start_ptr = (char *) buffer;
  char *end_ptr = start_ptr + size - 1;
  
  /* Detect address wraparound and kernel space overflow */
  if (end_ptr < start_ptr || !is_user_vaddr (end_ptr))
    sys_exit (-1);
  
  /* Validate both boundary addresses */
  check_valid_ptr (buffer);
  if (size > 1)
    check_valid_ptr (end_ptr);
}

/* Validate null-terminated string in user memory */
static void
check_valid_str (const char *str)
{
  /* Null string check */
  if (str == NULL)
    sys_exit (-1);
  
  /* Verify initial address is in user space */
  if (!is_user_vaddr (str))
    sys_exit (-1);
    
  const char *current_char = str;
  
  /* Iterate through string until null terminator */
  while (true)
  {
    /* Validate current character's address */
    if (!is_user_vaddr (current_char))
      sys_exit (-1);
    
    /* Check if page is mapped */
    if (pagedir_get_page (thread_current ()->pagedir, current_char) == NULL)
      sys_exit (-1);
    
    /* Safe to access character now */
    if (*current_char == '\0')
      break;
      
    current_char++;
  }
}

/* Handle system call interrupts */
static void
syscall_handler (struct intr_frame *f) 
{
  int *stack_ptr = (int *) f->esp;
  
  /* Verify stack pointer validity - must be able to read full integer */
  check_valid_ptr (stack_ptr);
  check_valid_ptr ((char *)stack_ptr + 3);  /* Validate last byte */
  
  int syscall_num = *stack_ptr;
  
  switch (syscall_num)
  {
    case SYS_HALT:
      sys_halt ();
      break;
      
    case SYS_EXIT:
      /* Validate the status argument */
      check_valid_ptr (stack_ptr + 1);
      check_valid_ptr ((char *)(stack_ptr + 1) + 3);
      sys_exit (*(stack_ptr + 1));
      break;
      
    case SYS_EXEC:
      /* Validate command line pointer and string */
      check_valid_ptr (stack_ptr + 1);
      check_valid_ptr ((char *)(stack_ptr + 1) + 3);
      check_valid_str ((char *) *(stack_ptr + 1));
      f->eax = sys_exec ((char *) *(stack_ptr + 1));
      break;
      
    case SYS_WAIT:
      /* Validate process ID argument */
      check_valid_ptr (stack_ptr + 1);
      check_valid_ptr ((char *)(stack_ptr + 1) + 3);
      f->eax = sys_wait (*(stack_ptr + 1));
      break;
      
    case SYS_CREATE:
      /* Validate filename and size arguments */
      check_valid_ptr (stack_ptr + 1);
      check_valid_ptr ((char *)(stack_ptr + 1) + 3);
      check_valid_ptr (stack_ptr + 2);
      check_valid_ptr ((char *)(stack_ptr + 2) + 3);
      check_valid_str ((char *) *(stack_ptr + 1));
      f->eax = sys_create ((char *) *(stack_ptr + 1), *(stack_ptr + 2));
      break;
      
    case SYS_REMOVE:
      /* Validate filename argument */
      check_valid_ptr (stack_ptr + 1);
      check_valid_ptr ((char *)(stack_ptr + 1) + 3);
      check_valid_str ((char *) *(stack_ptr + 1));
      f->eax = sys_remove ((char *) *(stack_ptr + 1));
      break;
      
    case SYS_OPEN:
      /* Validate filename argument */
      check_valid_ptr (stack_ptr + 1);
      check_valid_ptr ((char *)(stack_ptr + 1) + 3);
      check_valid_str ((char *) *(stack_ptr + 1));
      f->eax = sys_open ((char *) *(stack_ptr + 1));
      break;
      
    case SYS_FILESIZE:
      /* Validate file descriptor argument */
      check_valid_ptr (stack_ptr + 1);
      check_valid_ptr ((char *)(stack_ptr + 1) + 3);
      f->eax = sys_filesize (*(stack_ptr + 1));
      break;
      
    case SYS_READ:
      /* Validate fd, buffer pointer, and size arguments */
      check_valid_ptr (stack_ptr + 1);
      check_valid_ptr ((char *)(stack_ptr + 1) + 3);
      check_valid_ptr (stack_ptr + 2);
      check_valid_ptr ((char *)(stack_ptr + 2) + 3);
      check_valid_ptr (stack_ptr + 3);
      check_valid_ptr ((char *)(stack_ptr + 3) + 3);
      check_valid_buf ((void *) *(stack_ptr + 2), *(stack_ptr + 3));
      f->eax = sys_read (*(stack_ptr + 1), (void *) *(stack_ptr + 2), *(stack_ptr + 3));
      break;
      
    case SYS_WRITE:
      /* Validate fd, buffer pointer, and size arguments */
      check_valid_ptr (stack_ptr + 1);
      check_valid_ptr ((char *)(stack_ptr + 1) + 3);
      check_valid_ptr (stack_ptr + 2);
      check_valid_ptr ((char *)(stack_ptr + 2) + 3);
      check_valid_ptr (stack_ptr + 3);
      check_valid_ptr ((char *)(stack_ptr + 3) + 3);
      check_valid_buf ((void *) *(stack_ptr + 2), *(stack_ptr + 3));
      f->eax = sys_write (*(stack_ptr + 1), (void *) *(stack_ptr + 2), *(stack_ptr + 3));
      break;
      
    case SYS_SEEK:
      /* Validate fd and position arguments */
      check_valid_ptr (stack_ptr + 1);
      check_valid_ptr ((char *)(stack_ptr + 1) + 3);
      check_valid_ptr (stack_ptr + 2);
      check_valid_ptr ((char *)(stack_ptr + 2) + 3);
      sys_seek (*(stack_ptr + 1), *(stack_ptr + 2));
      break;
      
    case SYS_TELL:
      /* Validate file descriptor argument */
      check_valid_ptr (stack_ptr + 1);
      check_valid_ptr ((char *)(stack_ptr + 1) + 3);
      f->eax = sys_tell (*(stack_ptr + 1));
      break;
      
    case SYS_CLOSE:
      /* Validate file descriptor argument */
      check_valid_ptr (stack_ptr + 1);
      check_valid_ptr ((char *)(stack_ptr + 1) + 3);
      sys_close (*(stack_ptr + 1));
      break;
      
    default:
      /* Invalid syscall number */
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

/* Terminate current process with given status code */
static void
sys_exit (int status)
{
  struct thread *current_thread = thread_current ();
  
  /* Display exit message with process name and status */
  printf ("%s: exit(%d)\n", current_thread->name, status);
  
  /* Store status for parent to retrieve */
  if (current_thread->child_process != NULL)
  {
    current_thread->child_process->exit_status = status;
    current_thread->child_process->exited = true;
  }
  
  thread_exit ();
}

/* Launch new process from command line */
static pid_t
sys_exec (const char *cmd_line)
{
  lock_acquire (&filesys_lock);
  pid_t process_id = process_execute (cmd_line);
  lock_release (&filesys_lock);
  return process_id;
}

/* Wait for child process and retrieve exit status */
static int
sys_wait (pid_t pid)
{
  return process_wait (pid);
}

/* Create new file with specified initial size */
static bool
sys_create (const char *file, unsigned initial_size)
{
  /* Null filename is invalid */
  if (file == NULL)
    sys_exit (-1);
  
  lock_acquire (&filesys_lock);
  bool creation_success = filesys_create (file, initial_size);
  lock_release (&filesys_lock);
  
  return creation_success;
}

/* Delete file from filesystem */
static bool
sys_remove (const char *file)
{
  /* Null filename is invalid */
  if (file == NULL)
    sys_exit (-1);
  
  lock_acquire (&filesys_lock);
  bool removal_success = filesys_remove (file);
  lock_release (&filesys_lock);
  
  return removal_success;
}

/* Open file and return file descriptor */
static int
sys_open (const char *file)
{
  if (file == NULL)
    return -1;
  
  lock_acquire (&filesys_lock);
  struct file *opened_file = filesys_open (file);
  lock_release (&filesys_lock);
  
  /* File not found */
  if (opened_file == NULL)
    return -1;
  
  /* Allocate process file structure */
  struct process_file *proc_file = malloc (sizeof (struct process_file));
  if (proc_file == NULL)
  {
    file_close (opened_file);
    return -1;
  }
  
  /* Assign file and descriptor */
  proc_file->file = opened_file;
  proc_file->fd = allocate_fd ();
  
  /* Add to process file list */
  list_push_back (&thread_current ()->file_name_list, &proc_file->elem);
  
  return proc_file->fd;
}

/* Retrieve size of open file */
static int
sys_filesize (int fd)
{
  struct process_file *proc_file = get_file (fd);
  if (proc_file == NULL)
    return -1;
  
  lock_acquire (&filesys_lock);
  int file_len = file_length (proc_file->file);
  lock_release (&filesys_lock);
  
  return file_len;
}

/* Read data from file or stdin into buffer */
static int
sys_read (int fd, void *buffer, unsigned size)
{
  /* Handle standard input */
  if (fd == 0)
  {
    unsigned byte_idx;
    uint8_t *read_buf = (uint8_t *) buffer;
    for (byte_idx = 0; byte_idx < size; byte_idx++)
    {
      read_buf[byte_idx] = input_getc ();
    }
    return size;
  }
  
  /* Handle file read */
  struct process_file *proc_file = get_file (fd);
  if (proc_file == NULL)
    return -1;
  
  lock_acquire (&filesys_lock);
  int read_bytes = file_read (proc_file->file, buffer, size);
  lock_release (&filesys_lock);
  
  return read_bytes;
}

/* Write data from buffer to file or stdout */
static int
sys_write (int fd, const void *buffer, unsigned size)
{
  /* Handle standard output */
  if (fd == 1)
  {
    putbuf (buffer, size);
    return size;
  }
  
  /* Handle file write */
  struct process_file *proc_file = get_file (fd);
  if (proc_file == NULL)
    return -1;
  
  lock_acquire (&filesys_lock);
  int written_bytes = file_write (proc_file->file, buffer, size);
  lock_release (&filesys_lock);
  
  return written_bytes;
}

/* Change file position to specified offset */
static void
sys_seek (int fd, unsigned position)
{
  struct process_file *proc_file = get_file (fd);
  if (proc_file == NULL)
    return;
  
  lock_acquire (&filesys_lock);
  file_seek (proc_file->file, position);
  lock_release (&filesys_lock);
}

/* Get current position in file */
static unsigned
sys_tell (int fd)
{
  struct process_file *proc_file = get_file (fd);
  if (proc_file == NULL)
    return 0;
  
  lock_acquire (&filesys_lock);
  unsigned file_position = file_tell (proc_file->file);
  lock_release (&filesys_lock);
  
  return file_position;
}

/* Close file and release resources */
static void
sys_close (int fd)
{
  struct process_file *proc_file = get_file (fd);
  if (proc_file == NULL)
    return;
  
  lock_acquire (&filesys_lock);
  file_close (proc_file->file);
  lock_release (&filesys_lock);
  
  /* Remove from list and free memory */
  list_remove (&proc_file->elem);
  free (proc_file);
}

/* Find process file structure by descriptor */
static struct process_file *
get_file (int fd)
{
  struct thread *current_thread = thread_current ();
  struct list_elem *list_item;
  
  /* Search through process file list */
  for (list_item = list_begin (&current_thread->file_name_list); 
       list_item != list_end (&current_thread->file_name_list);
       list_item = list_next (list_item))
  {
    struct process_file *proc_file = list_entry (list_item, struct process_file, elem);
    if (proc_file->fd == fd)
      return proc_file;
  }
  
  return NULL;
}

/* Generate unique file descriptor */
static int
allocate_fd (void)
{
  static int fd_counter = 2;  /* Start after stdin(0) and stdout(1) */
  return fd_counter++;
}

/* Public exit function for use by other modules */
void
syscall_exit (int status)
{
  sys_exit (status);
}
