#include <stdio.h>
#include <ctype.h>
#include <string.h>
#include "shell.h"

static char delim[] = " \t|&<>;\n";

static char *blankskip(char *s)
{
    while (isspace((unsigned char)*s))
        s++;

    return s;
}

static char *word_end(char *s)
{
    char *end = strpbrk(s, delim);

    if (end == NULL)
        return s + strlen(s);

    if (isspace((unsigned char)*end))
        *end++ = '\0';

    return end;
}

int parseline(char *line)
{
    int ncmds = 0, nargs = 0, need_command = 0;
    char *s = line, op, **file;

    bkgrnd = 0;
    infile = outfile = appfile = NULL;

    memset(cmds, 0, sizeof(struct command) * MAXCMDS);

    while (*(s = blankskip(s))) {
        switch (*s) {

        case '<':
        case '>':
            op = *s;
            *s++ = '\0';

            if (op == '>' && *s == '>') {
                *s++ = '\0';
                file = &appfile;
            } else {
                file = op == '<' ? &infile : &outfile;
            }

            if ((op == '<' && infile) ||
                (op == '>' && (outfile || appfile)))
                goto syntax_error;

            s = blankskip(s);

            if (!*s || strchr(delim, *s))
                goto syntax_error;

            *file = s;
            s = word_end(s);

            if (nargs == 0)
                need_command = 1;

            break;

        case '|':
        case ';':
        case '&':
            if (nargs == 0)
                goto syntax_error;

            op = *s;
            *s++ = '\0';

            if (op == '|') {
                if (ncmds + 1 >= MAXCMDS)
                    goto syntax_error;

                cmds[ncmds].cmdflag |= OUTPIP;
                cmds[ncmds + 1].cmdflag |= INPIP;
            }

            if (op == '&')
                bkgrnd = 1;

            ncmds++;
            nargs = 0;
            need_command = (op == '|');

            break;

        default:
            if (ncmds >= MAXCMDS || nargs >= MAXARGS - 1)
                goto syntax_error;

            cmds[ncmds].cmdargs[nargs++] = s;
            cmds[ncmds].cmdargs[nargs] = NULL;

            s = word_end(s);
            need_command = 0;

            break;
        }
    }

    if (need_command)
        goto syntax_error;

    return ncmds + (nargs > 0);

syntax_error:
    fprintf(stderr, "syntax error\n");
    return -1;
}
