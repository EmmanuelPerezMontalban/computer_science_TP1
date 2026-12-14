#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>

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

#define EXIT_CMD         "exit"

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


//Parses the raw input line into NULL-terminated arguments vector.
//Returns the number of parsed arguments.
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


//Computes execution duration in milliseconds between two timestamps.
static long compute_elapsed_ms(struct timespec start, struct timespec end) {
    long seconds = (long)(end.tv_sec - start.tv_sec);
    long nanoseconds = end.tv_nsec - start.tv_nsec;
    return (seconds * MS_PER_SEC) + (nanoseconds / NS_PER_MS);
}


//Formats the prompt buffer based on the exit code/signal and duration
//of the last executed command.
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

//Executes a command with arguments in a child process, tracks its status
//and measures its elapsed execution time.
static int execute_command(char **args, long *elapsed_ms) {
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
        //Child process replace image with requested binary 
        execvp(args[0], args);
        print_error(EXEC_ERROR_MSG);
        exit(EXIT_FAILURE);
    }
    //Parent process wait for the child to finish 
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
        if (bytes_read == 0) { //detect ctrl+D
            print_message(EXIT_MSG);
            break;
        }
        input_line[bytes_read] = '\0';

        // Parse tokens into argument array 
        int argc = parse_arguments(input_line, args, MAX_ARG_COUNT);
        if (argc == 0) {
            //Empty input 
            continue;
        }

        //Exit command (sizeof includes the final '\0', so "exitx" does not match)
        if (strncmp(args[0], EXIT_CMD, sizeof(EXIT_CMD)) == 0) {
            print_message(EXIT_MSG);
            break;
        }

        status = execute_command(args, &elapsed_ms);
    }

    return EXIT_SUCCESS;
}