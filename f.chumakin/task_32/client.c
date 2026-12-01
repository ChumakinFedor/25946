#define _POSIX_C_SOURCE 200112L

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#define SOCKET_PATH "./socket"

static int write_all(int fd, const char *buffer, size_t length)
{
    while (length > 0) {
        ssize_t written = write(fd, buffer, length);

        if (written == -1 && errno == EINTR) {
            continue;
        }
        if (written <= 0) {
            if (written == 0) {
                errno = EIO;
            }
            return -1;
        }
        buffer += written;
        length -= (size_t)written;
    }
    return 0;
}

static int print_report(int fd, const char *mode)
{
    char report[128];
    size_t used = 0;
    char *time_line;
    char *end;
    int printed;

    while (used < sizeof(report) - 1) {
        ssize_t length = read(fd, report + used, sizeof(report) - 1 - used);

        if (length == -1 && errno == EINTR) {
            continue;
        }
        if (length == -1) {
            perror("read report");
            return -1;
        }
        if (length == 0) {
            break;
        }
        used += (size_t)length;
    }
    report[used] = '\0';
    time_line = strchr(report, '\n');
    end = time_line ? strchr(time_line + 1, '\n') : NULL;
    if (!end || end[1] != '\0') {
        fprintf(stderr, "Incomplete report from server\n");
        return -1;
    }
    *time_line++ = '\0';
    *end = '\0';

    if (strcmp(mode, "count") == 0) {
        printed = puts(report);
    } else {
        printed = printf("Conversion time: %s ns\n", time_line);
    }
    if (printed < 0 || fflush(stdout) == EOF) {
        perror("stdout");
        return -1;
    }
    return 0;
}

int main(int argc, char *argv[])
{
    const char *messages[] = {
        "hello from client",
        "this is a test message",
        "asynchronous io is awesome"
    };
    const char *name = argc >= 2 ? argv[1] : "Client";
    const char *mode = argc >= 3 ? argv[2] : NULL;
    struct sockaddr_un address = {0};
    struct sigaction action = {0};
    int socket_fd;
    int status = EXIT_SUCCESS;

    if (argc > 3 || (mode && strcmp(mode, "count") != 0 &&
                     strcmp(mode, "time") != 0)) {
        fprintf(stderr, "Usage: %s [name [count|time]]\n", argv[0]);
        return EXIT_FAILURE;
    }
    action.sa_handler = SIG_IGN;
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGPIPE, &action, NULL) == -1) {
        perror("sigaction");
        return EXIT_FAILURE;
    }
    socket_fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (socket_fd == -1) {
        perror("socket");
        return EXIT_FAILURE;
    }
    address.sun_family = AF_UNIX;
    strcpy(address.sun_path, SOCKET_PATH);
    if (connect(socket_fd, (struct sockaddr *)&address, sizeof(address)) == -1) {
        perror("connect " SOCKET_PATH);
        close(socket_fd);
        return EXIT_FAILURE;
    }

    for (size_t i = 0; i < sizeof(messages) / sizeof(messages[0]); ++i) {
        struct timespec delay = {0, 500000000};

        if (i > 0) {
            while (nanosleep(&delay, &delay) == -1) {
                if (errno != EINTR) {
                    perror("nanosleep");
                    status = EXIT_FAILURE;
                    goto cleanup;
                }
            }
        }
        if (write_all(socket_fd, "[", 1) == -1 ||
            write_all(socket_fd, name, strlen(name)) == -1 ||
            write_all(socket_fd, "] ", 2) == -1 ||
            write_all(socket_fd, messages[i], strlen(messages[i])) == -1 ||
            write_all(socket_fd, "\n", 1) == -1) {
            perror("write");
            status = EXIT_FAILURE;
            break;
        }
    }

    if (status == EXIT_SUCCESS && mode) {
        if (shutdown(socket_fd, SHUT_WR) == -1) {
            perror("shutdown");
            status = EXIT_FAILURE;
        } else if (print_report(socket_fd, mode) == -1) {
            status = EXIT_FAILURE;
        }
    }

cleanup:
    if (close(socket_fd) == -1) {
        perror("close");
        status = EXIT_FAILURE;
    }
    return status;
}
