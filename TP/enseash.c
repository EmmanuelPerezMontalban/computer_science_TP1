#include <string.h>
#include <unistd.h>

#define WELCOME_MESSAGE "Welcome to ENSEA Tiny Shell.\nType 'exit' to quit.\n"
#define PROMPT      "enseash % "

static void print(const char *msg)
{
    write(STDOUT_FILENO, msg, strlen(msg));
}

int main(void)
{
    print(WELCOME_MESSAGE);
    print(PROMPT);
    return 0;
}
