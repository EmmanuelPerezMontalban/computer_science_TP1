#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>

#define WELCOME_MSG "Welcome to ENSEA Tiny Shell.\nType 'exit' to quit.\n"
#define PROMPT      "enseash % "
#define EXIT_MSG    "Bye bye...\n"
#define EXEC_ERROR  "Command not found\n"
#define BUFFER_SIZE 128

static void print(const char *msg) {
    write(STDOUT_FILENO, msg, strlen(msg));
}

//execute function returns the status of the command
static int execute(const char *command) {
    pid_t pid = fork();
    if (pid == -1) {
        print("fork failed\n");
        return 0;
    }
    if (pid == 0) {  //if pid is equals 0 we are in the child
        execlp(command, command, (char *)NULL);
        print(EXEC_ERROR); // note: be more precise, use errorno
        exit(EXIT_FAILURE);
    }
    int status;
    waitpid(pid, &status, 0);
    return status;
}


int main(void) {
    char command[BUFFER_SIZE];
    char prompt[BUFFER_SIZE];
    ssize_t n;
    int status = 0;
    int first = 1;  // 1 until the first command has been executed


    print(WELCOME_MSG);

    while (1) {

        if (first) { 
            print(PROMPT);
        } else if (WIFEXITED(status)) {
            snprintf(prompt, BUFFER_SIZE, "enseash [exit:%d] %% ", WEXITSTATUS(status));
            print(prompt);
        } else if (WIFSIGNALED(status)) {
            snprintf(prompt, BUFFER_SIZE, "enseash [sign:%d] %% ", WTERMSIG(status));
            print(prompt);
        }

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
        //execute the command and keep its status
        status = execute(command);
        first = 0;
    }
    return 0;
}