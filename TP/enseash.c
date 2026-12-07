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

//print function
static void print(const char *msg) {
    write(STDOUT_FILENO, msg, strlen(msg));
}

//execute function
static void execute(const char *command) {
    pid_t pid = fork();
    if (pid == -1) {
        print("fork failed\n");
        return;
    }
    if (pid == 0) {
        execlp(command, command, (char *)NULL);
        print(EXEC_ERROR);
        exit(EXIT_FAILURE);
    }
    int status;
    waitpid(pid, &status, 0);
}


int main(void) {
    char command[BUFFER_SIZE];
    ssize_t n;
    
    print(WELCOME_MSG);

    while (1) {
        // print the prompt and wait for a new command
        print(PROMPT);
        
        //read the command entered by the user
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
        //execute the command
        execute(command);
    }
    return 0;
}