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

int main(int argc, char *argv[])
{
    const char *messages[] = {
        "hello from client",
        "this is a test message",
        "asynchronous io is awesome"
    };
    const char *name = argc == 2 ? argv[1] : "Client";
    struct sockaddr_un address = {0};
    struct sigaction action = {0};
    int socket_fd;
    int status = EXIT_SUCCESS;

    if (argc > 2) {
        fprintf(stderr, "Usage: %s [name]\n", argv[0]);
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

cleanup:
    if (close(socket_fd) == -1) {
        perror("close");
        status = EXIT_FAILURE;
    }
    return status;
}
