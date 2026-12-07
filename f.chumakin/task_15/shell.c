
#include <stdio.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/wait.h>
#include "shell.h"

char *infile, *outfile, *appfile;
struct command cmds[MAXCMDS];
char bkgrnd;

static void redirect(char *file, int flags, int target)
{
    int fd = open(file, flags, 0644);

    if (fd == -1) {
        perror(file);
        _exit(1);
    }

    if (dup2(fd, target) == -1) {
        perror("dup2");
        _exit(1);
    }

    if (fd != target)
        close(fd);
}

int main(int argc, char *argv[])
{
    char line[1024], prompt[50];
    int ncmds, nread, i, status;
    pid_t pid, waited;

#ifdef DEBUG
    int j;
#endif

    (void)argc;
    sprintf(prompt, "[%.45s] ", argv[0]);

    while ((nread = promptline(prompt, line, sizeof(line))) > 0) {
        while (waitpid(-1, NULL, WNOHANG) > 0)
            ;

        ncmds = parseline(line);

        if (ncmds <= 0)
            continue;

#ifdef DEBUG
        for (i = 0; i < ncmds; i++) {
            for (j = 0; cmds[i].cmdargs[j] != NULL; j++)
                fprintf(stderr, "cmd[%d].cmdargs[%d] = %s\n",
                        i, j, cmds[i].cmdargs[j]);

            fprintf(stderr, "cmds[%d].cmdflag = %o\n",
                    i, (unsigned int)cmds[i].cmdflag);
        }

        if (infile)
            fprintf(stderr, "infile = %s\n", infile);

        if (outfile)
            fprintf(stderr, "outfile = %s\n", outfile);

        if (appfile)
            fprintf(stderr, "appfile = %s\n", appfile);

        fprintf(stderr, "bkgrnd = %d\n", (int)bkgrnd);
#endif

        for (i = 0; i < ncmds; i++)
            if (cmds[i].cmdflag & (INPIP | OUTPIP))
                break;

        if (i < ncmds) {
            fprintf(stderr, "Pipes are not implemented\n");
            continue;
        }

        for (i = 0; i < ncmds; i++) {
            pid = fork();

            if (pid == -1) {
                perror("fork");
                continue;
            }

            if (pid == 0) {
                if (i == 0 && infile)
                    redirect(infile, O_RDONLY, STDIN_FILENO);

                if (i == ncmds - 1 && outfile)
                    redirect(outfile, O_WRONLY | O_CREAT | O_TRUNC,
                             STDOUT_FILENO);

                if (i == ncmds - 1 && appfile)
                    redirect(appfile, O_WRONLY | O_CREAT | O_APPEND,
                             STDOUT_FILENO);

                execvp(cmds[i].cmdargs[0], cmds[i].cmdargs);

                perror(cmds[i].cmdargs[0]);
                _exit(127);
            }

            if (bkgrnd) {
                printf("[%ld]\n", (long)pid);
                fflush(stdout);
            } else {
                do {
                    waited = waitpid(pid, &status, 0);
                } while (waited == -1 && errno == EINTR);

                if (waited == -1)
                    perror("waitpid");

                else if (WIFEXITED(status) && WEXITSTATUS(status) != 0)
                    fprintf(stderr, "Command exited with status %d\n",
                            WEXITSTATUS(status));

                else if (WIFSIGNALED(status))
                    fprintf(stderr, "Command terminated by signal %d\n",
                            WTERMSIG(status));
            }
        }
    }

    return nread < 0 ? 1 : 0;
}

