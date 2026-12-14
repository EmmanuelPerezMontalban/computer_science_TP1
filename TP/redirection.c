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
#define OPEN_IN_ERROR    "enseash: cannot open input file\n"
#define OPEN_OUT_ERROR   "enseash: cannot open output file\n"
#define DUP_ERROR_MSG    "enseash: dup2 failed\n"
#define CLOSE_ERROR_MSG  "enseash: close failed\n"
#define SYNTAX_ERROR_MSG "enseash: syntax error near unexpected token\n"

#define EXIT_CMD         "exit"
#define REDIR_IN_CMD     "<"
#define REDIR_OUT_CMD    ">"
#define FILE_PERMISSIONS 0644

#define MS_PER_SEC       1000L
#define NS_PER_MS        1000000L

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
// Strips redirection tokens and places actual command arguments in clean_args.
// Returns the count of clean command arguments, or -1 on syntax error.
static int extract_redirections(char **args, char **clean_args,
                                const char **input_file, const char **output_file) {
    int clean_count = 0;
    *input_file = NULL;
    *output_file = NULL;

    for (int i = 0; args[i] != NULL; i++) {
        if (strncmp(args[i], REDIR_IN_CMD, sizeof(REDIR_IN_CMD)) == 0) {
            if (args[i + 1] == NULL) {
                print_error(SYNTAX_ERROR_MSG);
                return -1;
            }
            *input_file = args[++i];
        } else if (strncmp(args[i], REDIR_OUT_CMD, sizeof(REDIR_OUT_CMD)) == 0) {
            if (args[i + 1] == NULL) {
                print_error(SYNTAX_ERROR_MSG);
                return -1;
            }
            *output_file = args[++i];
        } else {
            clean_args[clean_count++] = args[i];
        }
    }
    clean_args[clean_count] = NULL;

    return clean_count;
}

// Applies stdin/stdout redirections in the child process using dup2.
static void apply_redirections(const char *input_file, const char *output_file) {
    if (input_file != NULL) {
        int fd_in = open(input_file, O_RDONLY);
        if (fd_in < 0) {
            print_error(OPEN_IN_ERROR);
            exit(EXIT_FAILURE);
        }
        if (dup2(fd_in, STDIN_FILENO) == -1) {
            print_error(DUP_ERROR_MSG);
            close(fd_in);
            exit(EXIT_FAILURE);
        }
        if (close(fd_in) == -1) {
            print_error(CLOSE_ERROR_MSG);
            exit(EXIT_FAILURE);
        }
    }

    if (output_file != NULL) {
        int fd_out = open(output_file, O_WRONLY | O_CREAT | O_TRUNC, FILE_PERMISSIONS);
        if (fd_out < 0) {
            print_error(OPEN_OUT_ERROR);
            exit(EXIT_FAILURE);
        }
        if (dup2(fd_out, STDOUT_FILENO) == -1) {
            print_error(DUP_ERROR_MSG);
            close(fd_out);
            exit(EXIT_FAILURE);
        }
        if (close(fd_out) == -1) {
            print_error(CLOSE_ERROR_MSG);
            exit(EXIT_FAILURE);
        }
    }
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

// Executes a command with arguments and redirections in a child process,
// tracks its status and measures its elapsed execution time.
static int execute_command(char **args, const char *input_file,
                           const char *output_file, long *elapsed_ms) {
    struct timespec start_time, end_time;

    if (clock_gettime(CLOCK_MONOTONIC, &start_time) == -1) {
        print_error(CLOCK_ERROR_MSG);
        return -1;
    }

    pid_t pid = fork();
    if (pid < 0) {
        print_error(FORK_ERROR_MSG);
        return -1;
    }

    if (pid == 0) {
        // Child process apply redirections then execute
        apply_redirections(input_file, output_file);
        execvp(args[0], args);
        print_error(EXEC_ERROR_MSG);
        exit(EXIT_FAILURE);
    }

    // Parent process wait for child to complete
    int status = 0;
    if (waitpid(pid, &status, 0) == -1) {
        print_error(WAIT_ERROR_MSG);
        return -1;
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
    char *clean_args[MAX_ARG_COUNT];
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

        // Extract < and > redirections
        const char *input_file = NULL;
        const char *output_file = NULL;
        int extract_redirections_flag = extract_redirections(args, clean_args, &input_file, &output_file);

        if (extract_redirections_flag <= 0) { //check for an error and manage it as we want 
            continue; //in this case we decided to continue but we could add and error handle routing here
        }

        status = execute_command(clean_args, input_file, output_file, &elapsed_ms);
    }

    return EXIT_SUCCESS;
}