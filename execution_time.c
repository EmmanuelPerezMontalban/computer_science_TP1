#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>

#define WELCOME_MSG "Welcome to ENSEA Tiny Shell.\nType 'exit' to quit.\n"
#define EXIT_MSG    "Bye bye...\n"
#define EXEC_ERROR  "Command not found\n"
#define BUFFER_SIZE 128

static void print(const char *msg) {
    write(STDOUT_FILENO, msg, strlen(msg));
}

static int execute(const char *command, long *elapsed_ms) {
    struct timespec start, end;
    
    clock_gettime(CLOCK_MONOTONIC, &start); //start timer

    pid_t pid = fork();
    if (pid == -1) {
        print("fork failed\n");
        return -1;
    }
    if (pid == 0) {
        execlp(command, command, (char *)NULL);
        print(EXEC_ERROR);
        exit(EXIT_FAILURE);
    }

    int status;
    waitpid(pid, &status, 0);

    
    clock_gettime(CLOCK_MONOTONIC, &end); //Stop timer immediately after the child finishes 

    //express the time in ms
    *elapsed_ms = (end.tv_sec - start.tv_sec) * 1000 + 
                  (end.tv_nsec - start.tv_nsec) / 1000000;

    return status;
}

int main(void) {
    char command[BUFFER_SIZE];
    char prompt[BUFFER_SIZE] = "enseash % ";
    ssize_t n;
    int status = -1;
    long elapsed_ms = 0;

    print(WELCOME_MSG);

    while (1) {
        // Stop timer immediately after the child finishes 
        if (status != -1) {
            if (WIFEXITED(status)) {
                snprintf(prompt, sizeof(prompt), "enseash [exit:%d|%ldms] %% ", WEXITSTATUS(status), elapsed_ms);
            } else if (WIFSIGNALED(status)) {
                snprintf(prompt, sizeof(prompt), "enseash [sign:%d|%ldms] %% ", WTERMSIG(status), elapsed_ms);
            }
        }

        print(prompt);
        n = read(STDIN_FILENO, command, BUFFER_SIZE - 1);
        if (n <= 0) {
            print(EXIT_MSG);
            break;
        }

        command[n] = '\0';
        if (command[n - 1] == '\n') {
            command[n - 1] = '\0';
        }
        if (command[0] == '\0') {
            continue;
        }
        if (strcmp(command, "exit") == 0) {
            print(EXIT_MSG);
            break;
        }

        status = execute(command, &elapsed_ms);
    }

    return 0;
}