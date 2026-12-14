#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <fcntl.h>

#define BUFFER_SIZE      256
#define PROMPT_SIZE      128
#define MAX_ARG_COUNT    64
#define MAX_PIPE_CMDS    2          // "cmd1 | cmd2": one pipe at most
#define ARG_DELIMITERS   " \t\n\r"

#define WELCOME_MSG      "Welcome to ENSEA Tiny Shell.\nType 'exit' to quit.\n"
#define DEFAULT_PROMPT   "enseash % "
#define PROMPT_EXIT      "enseash [exit:%d|%ldms] %% "
#define PROMPT_SIGN      "enseash [sign:%d|%ldms] %% "
#define EXIT_MSG         "Bye bye...\n"
#define EXEC_ERROR_MSG   "enseash: command not found\n"
#define FORK_ERROR_MSG   "enseash: fork failed\n"
#define WAIT_ERROR_MSG   "enseash: waitpid failed\n"
#define CLOCK_ERROR_MSG  "enseash: clock_gettime failed\n"
#define READ_ERROR_MSG   "enseash: read failed\n"
#define PIPE_ERROR_MSG   "enseash: pipe failed\n"
#define OPEN_IN_ERROR    "enseash: cannot open input file\n"
#define OPEN_OUT_ERROR   "enseash: cannot open output file\n"
#define DUP_ERROR_MSG    "enseash: dup2 failed\n"
#define CLOSE_ERROR_MSG  "enseash: close failed\n"
#define SYNTAX_ERROR_MSG "enseash: syntax error near unexpected token\n"

#define EXIT_CMD         "exit"
#define REDIR_IN_CMD     "<"
#define REDIR_OUT_CMD    ">"
#define PIPE_CMD         "|"
#define FILE_PERMISSIONS 0644

#define PIPE_READ        0          // index of the read end in the pipe() array
#define PIPE_WRITE       1          // index of the write end
#define NO_FD            -1         // "keep the shell's stdin/stdout"

#define MS_PER_SEC       1000L
#define NS_PER_MS        1000000L

// One command of the line, ready to be executed.
// With a pipe, the line holds two of them.
struct command {
    char *args[MAX_ARG_COUNT];      // arguments without the redirections
    const char *input_file;         // file given after '<', or NULL
    const char *output_file;        // file given after '>', or NULL
};

static void print_message(const char *msg) {
    if (msg == NULL) {
        return;
    }
    size_t length = strnlen(msg, BUFFER_SIZE);
    ssize_t written = write(STDOUT_FILENO, msg, length);
    (void)written;
}

static void print_error(const char *msg) {
    if (msg == NULL) {
        return;
    }
    size_t length = strnlen(msg, BUFFER_SIZE);
    ssize_t written = write(STDERR_FILENO, msg, length);
    (void)written;
}

// Parses the raw input line into NULL-terminated arguments vector.
// Returns the number of parsed arguments.
static int parse_arguments(char *line, char **args, int max_args) {
    int arg_count = 0;
    char *saveptr = NULL;
    char *token = strtok_r(line, ARG_DELIMITERS, &saveptr);

    while (token != NULL && arg_count < max_args - 1) {
        args[arg_count++] = token;
        token = strtok_r(NULL, ARG_DELIMITERS, &saveptr);
    }
    args[arg_count] = NULL;

    return arg_count;
}

// Extracts '<' and '>' redirection targets from parsed arguments.
// Strips redirection tokens and places actual command arguments in cmd->args.
// Returns the count of clean command arguments, or -1 on syntax error.
static int extract_redirections(char **args, struct command *cmd) {
    int clean_count = 0;
    cmd->input_file = NULL;
    cmd->output_file = NULL;

    for (int i = 0; args[i] != NULL; i++) {
        if (strncmp(args[i], REDIR_IN_CMD, sizeof(REDIR_IN_CMD)) == 0) {
            if (args[i + 1] == NULL) {
                return -1;
            }
            cmd->input_file = args[++i];
        } else if (strncmp(args[i], REDIR_OUT_CMD, sizeof(REDIR_OUT_CMD)) == 0) {
            if (args[i + 1] == NULL) {
                return -1;
            }
            cmd->output_file = args[++i];
        } else {
            cmd->args[clean_count++] = args[i];
        }
    }
    cmd->args[clean_count] = NULL;

    return clean_count;
}

// Splits the arguments at '|' and extracts the redirections of each part.
// Example: {"ls", "-l", "|", "wc", "-l", NULL}
//          -> cmds[0].args = {"ls", "-l"}, cmds[1].args = {"wc", "-l"}
// Returns the number of commands (1 or 2), or -1 on syntax error
// (more than one pipe, or nothing on one side of the '|').
static int parse_pipeline(char **args, struct command *cmds) {
    int cmd_count = 0;
    char **start = args;            // first word of the current command

    for (int i = 0; ; i++) {
        int at_pipe = (args[i] != NULL
                       && strncmp(args[i], PIPE_CMD, sizeof(PIPE_CMD)) == 0);
        if (args[i] != NULL && !at_pipe) {
            continue;               // still inside the current command
        }
        // End of a command: either a '|' or the end of the line
        if (cmd_count == MAX_PIPE_CMDS) {
            return -1;
        }
        args[i] = NULL;             // cut args here: start now ends at i
        if (extract_redirections(start, &cmds[cmd_count]) <= 0) {
            return -1;              // e.g. "| wc" or "ls |"
        }
        cmd_count++;
        if (!at_pipe) {
            break;                  // that was the end of the line
        }
        start = &args[i + 1];
    }
    return cmd_count;
}

// Redirects old_fd onto new_fd (STDIN_FILENO or STDOUT_FILENO) and closes
// old_fd, which is not needed any more. Exits the child on failure.
static void redirect_fd(int old_fd, int new_fd) {
    if (dup2(old_fd, new_fd) == -1) {
        print_error(DUP_ERROR_MSG);
        exit(EXIT_FAILURE);
    }
    if (close(old_fd) == -1) {
        print_error(CLOSE_ERROR_MSG);
        exit(EXIT_FAILURE);
    }
}

// Applies stdin/stdout redirections in the child process using dup2.
static void apply_redirections(const struct command *cmd) {
    if (cmd->input_file != NULL) {
        int fd_in = open(cmd->input_file, O_RDONLY);
        if (fd_in < 0) {
            print_error(OPEN_IN_ERROR);
            exit(EXIT_FAILURE);
        }
        redirect_fd(fd_in, STDIN_FILENO);
    }

    if (cmd->output_file != NULL) {
        int fd_out = open(cmd->output_file, O_WRONLY | O_CREAT | O_TRUNC, FILE_PERMISSIONS);
        if (fd_out < 0) {
            print_error(OPEN_OUT_ERROR);
            exit(EXIT_FAILURE);
        }
        redirect_fd(fd_out, STDOUT_FILENO);
    }
}

// Forks a child that runs cmd.
// in_fd / out_fd: pipe ends to use as stdin / stdout (NO_FD = keep the shell's).
// unused_fd: the other end of the pipe, that this child must close.
// Returns the child's pid, or -1 if fork failed.
static pid_t spawn_command(const struct command *cmd, int in_fd, int out_fd, int unused_fd) {
    pid_t pid = fork();
    if (pid < 0) {
        print_error(FORK_ERROR_MSG);
        return -1;
    }

    if (pid == 0) {
        // Child process: plug the pipe, then the files, then execute
        if (unused_fd != NO_FD) {
            close(unused_fd);
        }
        if (in_fd != NO_FD) {
            redirect_fd(in_fd, STDIN_FILENO);
        }
        if (out_fd != NO_FD) {
            redirect_fd(out_fd, STDOUT_FILENO);
        }
        apply_redirections(cmd);    // '<' and '>' win over the pipe
        execvp(cmd->args[0], cmd->args);
        print_error(EXEC_ERROR_MSG);
        exit(EXIT_FAILURE);
    }
    return pid;
}

// Computes execution duration in milliseconds between two timestamps.
static long compute_elapsed_ms(struct timespec start, struct timespec end) {
    long seconds = (long)(end.tv_sec - start.tv_sec);
    long nanoseconds = end.tv_nsec - start.tv_nsec;
    return (seconds * MS_PER_SEC) + (nanoseconds / NS_PER_MS);
}

// Formats the prompt buffer based on the exit code/signal and duration
// of the last executed command.
static void update_prompt(char *prompt, size_t prompt_size, int status, long elapsed_ms) {
    if (status == -1) {
        strncpy(prompt, DEFAULT_PROMPT, prompt_size - 1);
        prompt[prompt_size - 1] = '\0';
        return;
    }

    if (WIFEXITED(status)) {
        snprintf(prompt, prompt_size, PROMPT_EXIT,
                 WEXITSTATUS(status), elapsed_ms);
    } else if (WIFSIGNALED(status)) {
        snprintf(prompt, prompt_size, PROMPT_SIGN,
                 WTERMSIG(status), elapsed_ms);
    } else {
        strncpy(prompt, DEFAULT_PROMPT, prompt_size - 1);
        prompt[prompt_size - 1] = '\0';
    }
}

// Executes one command, or two commands linked by a pipe, waits for them
// and measures the elapsed time. Like bash, the status of a pipeline is
// the status of its last command.
// Returns that status, or -1 on failure.
static int execute_command(const struct command *cmds, int cmd_count, long *elapsed_ms) {
    struct timespec start_time, end_time;
    pid_t pids[MAX_PIPE_CMDS];
    int proc_count = 0;

    if (clock_gettime(CLOCK_MONOTONIC, &start_time) == -1) {
        print_error(CLOCK_ERROR_MSG);
        return -1;
    }

    if (cmd_count == 1) {
        pids[proc_count] = spawn_command(&cmds[0], NO_FD, NO_FD, NO_FD);
        if (pids[proc_count] != -1) {
            proc_count++;
        }
    } else {
        // cmd1 stdout -> pipe_fd[PIPE_WRITE] ==> pipe_fd[PIPE_READ] -> cmd2 stdin
        int pipe_fd[2];
        if (pipe(pipe_fd) == -1) {
            print_error(PIPE_ERROR_MSG);
            return -1;
        }
        pids[proc_count] = spawn_command(&cmds[0], NO_FD, pipe_fd[PIPE_WRITE], pipe_fd[PIPE_READ]);
        if (pids[proc_count] != -1) {
            proc_count++;
        }
        pids[proc_count] = spawn_command(&cmds[1], pipe_fd[PIPE_READ], NO_FD, pipe_fd[PIPE_WRITE]);
        if (pids[proc_count] != -1) {
            proc_count++;
        }
        // The shell must close both ends: as long as a write end is open
        // somewhere, the reader never gets end-of-file and waits forever.
        close(pipe_fd[PIPE_READ]);
        close(pipe_fd[PIPE_WRITE]);
    }

    if (proc_count < cmd_count) {
        // a fork failed: still wait for the child that did start
        for (int i = 0; i < proc_count; i++) {
            waitpid(pids[i], NULL, 0);
        }
        return -1;
    }

    // Parent process: wait for every child; keep the status of the last one
    int status = 0;
    for (int i = 0; i < proc_count; i++) {
        if (waitpid(pids[i], &status, 0) == -1) {
            print_error(WAIT_ERROR_MSG);
            return -1;
        }
    }

    if (clock_gettime(CLOCK_MONOTONIC, &end_time) == -1) {
        print_error(CLOCK_ERROR_MSG);
        return -1;
    }

    *elapsed_ms = compute_elapsed_ms(start_time, end_time);
    return status;
}

int main(void) {
    char input_line[BUFFER_SIZE];
    char prompt[PROMPT_SIZE] = DEFAULT_PROMPT;
    char *args[MAX_ARG_COUNT];
    struct command cmds[MAX_PIPE_CMDS];
    int status = -1;
    long elapsed_ms = 0;

    print_message(WELCOME_MSG);

    while (1) {
        update_prompt(prompt, sizeof(prompt), status, elapsed_ms);
        print_message(prompt);

        ssize_t bytes_read = read(STDIN_FILENO, input_line, sizeof(input_line) - 1);
        if (bytes_read < 0) {
            print_error(READ_ERROR_MSG);
            break;
        }
        if (bytes_read == 0) { // detect ctrl+D
            print_message(EXIT_MSG);
            break;
        }
        input_line[bytes_read] = '\0';

        // Parse tokens into argument array
        int argc = parse_arguments(input_line, args, MAX_ARG_COUNT);
        if (argc == 0) {
            continue;
        }

        // Exit command
        if (strncmp(args[0], EXIT_CMD, sizeof(EXIT_CMD)) == 0) {
            print_message(EXIT_MSG);
            break;
        }

        // Split at '|' and extract < and > redirections of each command
        int cmd_count = parse_pipeline(args, cmds);
        if (cmd_count == -1) {
            print_error(SYNTAX_ERROR_MSG);
            status = -1;      // no command was run: show the default prompt
            continue;
        }

        status = execute_command(cmds, cmd_count, &elapsed_ms);
    }

    return EXIT_SUCCESS;
}