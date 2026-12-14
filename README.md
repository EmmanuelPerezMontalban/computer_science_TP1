# Synthesys Practical Work: Ensea in the Shell (`enseash`)

**Institution:** ENSEA – 2nd Year Computer Science Major  
**Subject:** Operating Systems & Systems Programming  
**Supervisors:** C. BARÈS, N. PAPAZOGLOU  
**Authors:** Emmanuel PEREZ MONTALBAN & Edoardo RIGAMONTI  
**Repository:** [computer_science_TP1](https://github.com/EmmanuelPerezMontalban/computer_science_TP1)

---

## 1. Project Overview

The objective of this practical work is to design and implement a tiny UNIX command-line interpreter (micro-shell) named **`enseash`** in C. 

The shell implements a standard **REPL** (Read-Eval-Print Loop) architecture capable of:
- Executing standard binaries and system commands.
- Handling end-of-file (`<Ctrl+D>`) and built-in commands (`exit`).
- Reporting exit codes and termination signals.
- Measuring real-time execution duration using POSIX monotonic clocks.
- Executing commands with arbitrary arguments.
- Performing input and output redirections (`<` and `>`) via file descriptors and system call manipulation.
- Connecting two commands with a pipe (`|`).

---

## 2. Design Choices & Compliance with Guidelines

In strict accordance with the lab guidelines and evaluation grid:
- **No `printf`**: Only direct, unbuffered POSIX `write()` calls are used to avoid buffer discrepancies with `read()`.
- **String safety**: All string manipulations rely on safe, bounded functions from `<string.h>` (`strnlen`, `strncmp`, `snprintf`).
- **Zero Magic Numbers**: All buffer sizes, file modes, delimiters, and conversion factors are named constants (`#define`).
- **Comprehensive Syscall Error Handling**: Every single system call (`fork`, `execvp`, `waitpid`, `open`, `dup2`, `close`, `clock_gettime`, `read`, `write`) checks its return value.
- **Strict Compilation**: The code compiles warning-free under `-Wall -Wextra -Werror`.
- **Modular Code**: Functionality is cleanly separated into modular functions following the Single Responsibility and DRY (Don't Repeat Yourself) principles.

---

## 3. Project Structure & Question Progression

The work was carried out incrementally, with one dedicated source file per step:

| Step | Source File | Description |
| :--- | :--- | :--- |
| **Question 1** | `welcome_message.c` | Displays welcome message and basic prompt `enseash % ` |
| **Question 2** | `read_command.c` | Implements the REPL loop and launches single commands with `fork()` + `execlp()` |
| **Question 3** | `read_command.c` | Adds clean shell exit with `exit` command and `<Ctrl+D>` (EOF) |
| **Question 4** | `return_code.c` | Displays child exit code `[exit:code]` or termination signal `[sign:sig]` |
| **Question 5** | `execution_time.c` | Measures execution duration in milliseconds using `clock_gettime()` |
| **Question 6** | `complex_command.c` | Adds argument parsing and execution with `execvp()` |
| **Question 7** | `redirection.c` | Implements standard I/O redirection using `<` and `>` via `dup2()` |
| **Question 8** | `pipe.c` | Connects two commands with a pipe `\|` using `pipe()` and `dup2()` |

---

## 4. Implementation Details by Question

### Question 1: Welcome Message & Simple Prompt
- **Implementation**: The welcome banner (`Welcome to ENSEA Tiny Shell.\nType 'exit' to quit.\n`) and prompt (`enseash % `) are output using the POSIX `write()` system call to `STDOUT_FILENO`.
- **System calls**: `write`.

### Question 2 & 3: Command Execution & Shell Termination
- **Implementation**:
  - The shell reads user input into a buffer using `read(STDIN_FILENO, buffer, size)`.
  - The trailing newline character `\n` is stripped.
  - A new process is spawned with `fork()`. The child executes the binary using `execlp()`, and the parent synchronizes via `waitpid()`.
  - Shell termination is handled when the user types `exit` or when `read()` returns `0` (EOF caused by `<Ctrl+D>`), outputting `Bye bye...\n` before exiting.
- **System calls**: `read`, `fork`, `execlp`, `waitpid`, `write`, `exit`.

### Question 4: Display Return Code and Signal in Prompt
- **Implementation**:
  - The parent captures the child's status from `waitpid(&status)`.
  - Using POSIX macros:
    - If `WIFEXITED(status)` is true, the exit status is extracted with `WEXITSTATUS(status)` and formatted as `[exit:X]`.
    - If `WIFSIGNALED(status)` is true, the termination signal number is extracted with `WTERMSIG(status)` and formatted as `[sign:Y]`.
- **System calls / Macros**: `waitpid`, `WIFEXITED`, `WEXITSTATUS`, `WIFSIGNALED`, `WTERMSIG`.

### Question 5: Execution Time Measurement
- **Implementation**:
  - The monotonic clock `clock_gettime(CLOCK_MONOTONIC, &start)` is called right before `fork()`.
  - Immediately upon return of `waitpid()`, `clock_gettime(..., &end)` is called.
  - The elapsed time is computed in milliseconds:
    $$\Delta t = (t_{end}.\text{sec} - t_{start}.\text{sec}) \times 1000 + \frac{t_{end}.\text{nsec} - t_{start}.\text{nsec}}{10^6}$$
  - The prompt is dynamically updated: `enseash [exit:0|10ms] % `.
- **System calls**: `clock_gettime`.

### Question 6: Complex Commands with Arguments
- **Implementation**:
  - The input line is tokenized into an argument vector `char *args[]` using `strtok_r()` with space and tab delimiters (`" \t\n\r"`).
  - The argument array is terminated with a `NULL` pointer.
  - Replaced `execlp()` with `execvp(args[0], args)` to dynamically pass the arguments to the executable.
- **System calls**: `execvp`.

### Question 7: Redirections to `stdin` (`<`) and `stdout` (`>`)
- **Implementation**:
  - The argument vector is scanned before execution:
    - If `<` is detected, the following token is stored as the input redirection file.
    - If `>` is detected, the following token is stored as the output redirection file.
    - Redirection tokens are removed from `clean_args` so that `execvp()` only receives valid binary arguments.
  - In the child process:
    - For `<`: opens file with `open(path, O_RDONLY)` and redirects to `STDIN_FILENO` using `dup2()`.
    - For `>`: opens/creates file with `open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644)` and redirects to `STDOUT_FILENO` using `dup2()`.
    - Unused file descriptors are closed with `close()`.
- **System calls**: `open`, `dup2`, `close`, `execvp`.

### Question 8: Pipe Redirection (`|`)
- **Implementation**:
  - The argument vector is split at the `|` token by `parse_pipeline()`: the token is replaced by `NULL`, which gives two separate argument vectors.
  - Each side is passed to `extract_redirections()`, so `<` and `>` can still be used on both sides of the pipe (e.g. `cat < in.txt | sort > out.txt`).
  - Each command is stored in a `struct command` (clean arguments, input file, output file).
  - A pipe is created with `pipe(pipe_fd)`, then two children are forked by `spawn_command()`:
    - the first child redirects its `stdout` to the write end `pipe_fd[1]` with `dup2()`;
    - the second child redirects its `stdin` to the read end `pipe_fd[0]` with `dup2()`.
  - Each child closes the end of the pipe it does not use, and the parent closes both ends. This is required: the reader only receives end-of-file when no process holds the write end open anymore; otherwise it would wait forever.
  - The parent waits for both children with `waitpid()`. The measured time covers the whole pipeline and, as in bash, the status shown in the prompt is the one of the last command.
  - Only one pipe per line is supported: `ls |`, `| wc` or a second `|` are reported as syntax errors.
- **System calls**: `pipe`, `fork`, `dup2`, `close`, `execvp`, `waitpid`.

---

## 5. Compilation & Execution

### Compilation
Compile any step with strict compiler flags:
```bash
gcc -Wall -Wextra -Werror -o enseash pipe.c
```

Replace `pipe.c` with the file of the step you want to build (for example `redirection.c` for Question 7).

### Execution
Run the shell from a Linux terminal (or WSL):
```bash
./enseash
```

Example session:
```
Welcome to ENSEA Tiny Shell.
Type 'exit' to quit.
enseash % ls > filelist.txt
enseash [exit:0|1ms] % wc -l < filelist.txt
44
enseash [exit:0|4ms] % ls | wc -l
44
enseash [exit:0|5ms] % exit
Bye bye...
```