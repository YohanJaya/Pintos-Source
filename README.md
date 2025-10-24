Here is a **README.md** file draft for your repository Pintos-Source (GitHub url: `https://github.com/YohanJaya/Pintos-Source.git`) that includes:

* a summary of the project
* key folders & how to build/run
* major C source files and their main functions with brief description of what each does
* important notes & “what to do” section for your lab
  You can copy this into your repo and modify details as you like.

---

```markdown
# Pintos-Source  
Repository for Pintos Labs (undergraduate OS project) maintained by Yohan Jaya  
Fork / variation of the original Pintos OS from Stanford/Johns Hopkins.  
This version includes modifications for the user-programs & file‐system labs.

## Overview  
Pintos is a teaching operating system for x86 architecture. It runs on QEMU/Bochs/VMWare and allows you to explore OS concepts like threads, user programs, file system, virtual memory.  
The lab you are currently working on (User Programs) requires you to:  
- Load user executables (ELF binaries)  
- Set up user address space & stack  
- Handle system calls from user programs  
- Provide simple file system access  
- Prevent user programs from crashing the kernel  

## Repository Structure  
```

src/
threads/        — thread and scheduling subsystem
userprog/       — code for user process loading & execution
process.c
syscall.c
…
filesys/        — file system code
…
Makefile, etc.

````

## Build & Run Instructions  
1. Navigate to the project folder for the part you’re working on (e.g., `src/userprog/build`).  
2. Create / format a file-system disk:  
   ```bash
   pintos-mkdisk filesys.dsk --filesys-size=2
````

3. Copy example user programs into the file system:

   ```bash
   pintos -p ../../examples/halt -a halt -- -q
   pintos -p ../../examples/echo -a echo -- -q
   pintos -p ../../examples/cat  -a cat  -- -q
   ```
4. Run a program:

   ```bash
   pintos -- run halt
   pintos -- run echo
   ```

   Note: If you pass additional arguments (e.g., `echo x`), you must implement argument-stack setup; otherwise kernel will panic.

## Source Files & Key Functions

Here are the major C files you’ll be working with and their primary functions:

### `userprog/process.c`

* `process_execute(const char *file_name)` — creates a new thread for a user program, given its command line (executable + args).
* `start_process(void *file_name_)` — thread function that loads the user program into memory (`load()`), sets up its stack & user context, then jumps to user mode.
* `process_wait(tid_t child_tid)` — waits for a child process to finish and returns its exit status (lab task).
* `process_exit(void)` — cleans up current process’s resources: page directory, address space, etc.
* `process_activate(void)` — sets up current thread’s page table and kernel stack when switching threads.
* `load(const char *file_name, void (**eip)(void), void **esp)` — reads ELF binary, loads program segments, calls `setup_stack()` to initialize user stack.
* `setup_stack(void **esp)` — allocates and maps a zero-page at the top of user virtual memory and sets `*esp` to PHYS_BASE. (In lab you will modify this to push program arguments.)

### `userprog/syscall.c`

* (You will implement) `syscall_init()` — register system call handler.
* `syscall_handler(struct intr_frame *)` — dispatch system calls based on numbers passed in `eax`.
* System call functions: `halt()`, `exit(int status)`, `exec(const char *cmd_line)`, `wait(tid_t)`, `create(const char *file, unsigned initial_size)`, `remove(const char *file)`, `open(const char *file)`, `filesize(int fd)`, `read(int fd, void *buffer, unsigned size)`, `write(int fd, const void *buffer, unsigned size)`, `seek(int fd, unsigned position)`, `tell(int fd)`, `close(int fd)`.
* You must also implement safe user‐pointer validation (checking that pointers passed from user mode are valid, within user address space, mapped in page table) and ensure kernel is protected from invalid user input.

### `filesys/free-map.c` / `filesys/filesys.c` / `filesys/file.c` / `filesys/directory.c`

* `free_map_open()` — opens the free‐map file for the file system, setting up free space tracking.
* `filesys_create(const char *name, off_t initial_size, bool is_dir)` — create a file or directory.
* `filesys_open(const char *name)` — open a file by name and return a `struct file *`.
* `file_read()`, `file_write()`, `file_close()` — read from, write to, and close open file descriptors.
* `dir_lookup()`, `dir_create()`, `dir_remove()` etc. — directory operations (if your lab extends to directories).
* Important: you must use locks (e.g., `struct lock filesys_lock`) to synchronise file system operations across threads.

### `threads/thread.c`, `threads/synch.c`

* `thread_create()`, `thread_exit()`, `thread_yield()`, `schedule()` — core thread and scheduling functions.
* `sema_down()`, `sema_up()`, `lock_acquire()`, `lock_release()` — synchronization primitives you will use in system-call implementation.

## Lab Tasks – What Should You Do

Here’s a checklist of what you should implement in this lab:

* [ ] Modify `process_execute()` so that it parses out the executable name correctly (so `file_name` doesn’t contain arguments).
* [ ] Extend `load()`/`setup_stack()` so that command-line arguments are pushed properly on the user stack (so user program sees `argc`/`argv`).
* [ ] Implement system calls in `syscall.c`: starting with `halt()`, `exit()`, `write()` (console), then `exec()` & `wait()`, then the rest (`open`, `read`, `close`, etc.).
* [ ] Validate pointers passed by user programs, to avoid illegal memory access.
* [ ] Manage exit statuses and parent-child relationships: `process_wait()` must work correctly.
* [ ] Ensure file system operations (create, remove, open, read, write, close) work reliably and are thread-safe.
* [ ] Run and pass the automated tests: e.g. `make check` in `src/userprog/build`.
* [ ] Document your assumptions, special cases, error handling decisions.

## Important Considerations & Tips

* Do **not** allow user programs to crash the kernel. Use `thread_exit()` when terminating user processes on error.
* Use `ASSERT()` where appropriate in kernel code, but when validating user input use your own checks and handle gracefully.
* Always `file_close()` any `struct file *` you open.
* In argument parsing, be cautious about stack alignment (ensure word boundary alignment, pad if necessary).
* After loading the user program and argument stack setup, remember to free any temporary resources.
* You can test your system calls interactively: e.g. add a simple test program in `examples/` that prints something, writes to a file, etc.

## Contact & Credits

* Maintainer: Yohan Jaya
* Based on original Pintos by Ben Pfaff (Stanford) and modifications by Ryan Huang (Johns Hopkins)
* License: See `LICENSE` in the upstream Pintos repository.

---

## Appendix: Quick Reference of Functions

Below is a condensed list of key functions and their roles (many are lab-tasks for you to extend):

| File                                     | Function             | Role                                     |
| ---------------------------------------- | -------------------- | ---------------------------------------- |
| `process_execute()`                      | create process       | Launch user program thread               |
| `start_process()`                        | thread function      | Load user binary & jump to user mode     |
| `load()`                                 | ELF loader           | Load program segments, setup stack       |
| `setup_stack()`                          | stack init           | Create user stack & set esp              |
| `process_wait()`                         | wait for child       | Return exit status (to implement)        |
| `process_exit()`                         | cleanup              | Destroy address space & switch page dirs |
| `syscall_init()`                         | syscall registration | Setup interrupt handler for syscalls     |
| `syscall_handler()`                      | dispatch syscalls    | Route syscall numbers to handlers        |
| `halt()`, `exit()`, `exec()`, `wait()`   | system calls         | Core process management                  |
| `open()`, `read()`, `write()`, `close()` | file I/O syscalls    | User-level file operations               |
| `filesys_create()`                       | create file          | File system interface                    |
| `file_read()`, `file_write()`            | perform I/O          | Read/write data blocks                   |
| `lock_acquire()`, `lock_release()`       | synchronization      | Protect shared resources                 |

---

## Final Word

This lab is a major checkpoint in your OS course: you will **bridge the gap between kernel threads and full user programs**.
Take your time to understand the mechanisms, write clean code, test thoroughly, and document your assumptions.
With the above roadmap and reference, you’ve got a solid foundation to complete the lab successfully.

Good luck — you’re building something real! 🎉

````

---

**How to use this README file:**

1. Copy the markdown text above into a file named `README.md` at the root of your repository.  
2. Edit any parts that differ in your version: e.g., lab number, course name, additional modifications you made.  
3. Add more details as you implement parts of the lab (e.g., linking to system call tests you created).  
4. Commit and push:  
   ```bash
   git add README.md
   git commit -m "Add detailed README"
   git push
````

If you like, I can also auto-generate a more detailed **function-by-function list** for *every single C file* in your `src/userprog/` and `src/filesys/` directory, reflecting your repo’s current state. Do you want me to do that?
