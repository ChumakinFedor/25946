#include <stdio.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>
#include "shell.h"

int promptline(char *prompt, char *line, int sizline)
{
    int n = 0, overflow = 0;
    char ch;
    ssize_t count;

    write(STDOUT_FILENO, prompt, strlen(prompt));

    for (;;) {
        count = read(STDIN_FILENO, &ch, 1);

        if (count == 0)
            break;

        if (count < 0) {
            if (errno == EINTR)
                continue;

            perror("read");
            return -1;
        }

        if (ch == '\n') {
            if (!overflow && n > 0 && line[n - 1] == '\\') {
                line[n - 1] = ' ';
                continue;
            }

            break;
        }

        if (n < sizline - 1)
            line[n++] = ch;
        else
            overflow = 1;
    }

    if (overflow) {
        fprintf(stderr, "line too long\n");
        line[0] = '\0';
        return 1;
    }

    line[n] = '\0';

    return n == 0 && count == 0 ? 0 : n + 1;
}
