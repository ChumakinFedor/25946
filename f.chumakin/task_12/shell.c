#include <stdio.h>
#include "shell.h"

char *infile, *outfile, *appfile;
struct command cmds[MAXCMDS];
char bkgrnd;

int main(int argc, char *argv[])
{
    char line[1024], prompt[50];
    int ncmds, nread;

#ifdef DEBUG
    int i, j;
#endif

    (void)argc;

    sprintf(prompt, "[%.45s] ", argv[0]);

    while ((nread = promptline(prompt, line, sizeof(line))) > 0) {
        ncmds = parseline(line);

        if (ncmds <= 0)
            continue;

#ifdef DEBUG
        for (i = 0; i < ncmds; i++) {
            for (j = 0; cmds[i].cmdargs[j] != NULL; j++) {
                fprintf(stderr,
                        "cmd[%d].cmdargs[%d] = %s\n",
                        i, j, cmds[i].cmdargs[j]);
            }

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

        /* FORK AND EXECUTE: task 13 */
    }

    return nread < 0 ? 1 : 0;
}
