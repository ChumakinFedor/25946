#define _POSIX_C_SOURCE 200112L

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#define SOCKET_PATH "./socket"
#define MAX_CLIENTS 32

static volatile sig_atomic_t stopping = 0;

static void stop_server(int signo)
{
    (void)signo;
    stopping = 1;
}

static int nonblocking(int fd)
{
    int flags = fcntl(fd, F_GETFL);

    if (flags == -1) {
        return -1;
    }
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

static int write_all(const unsigned char *buffer, size_t length)
{
    while (length > 0) {
        ssize_t written;

        if (stopping) {
            return 0;
        }
        written = write(STDOUT_FILENO, buffer, length);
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

static void accept_client(struct pollfd *fds, struct timespec *connected_at)
{
    int client = accept(fds[0].fd, NULL, NULL);
    int slot;

    if (client == -1) {
        if (errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK) {
            perror("accept");
        }
        return;
    }
    if (nonblocking(client) == -1) {
        perror("fcntl client");
        close(client);
        return;
    }
    for (slot = 1; slot <= MAX_CLIENTS; ++slot) {
        if (fds[slot].fd == -1) {
            break;
        }
    }
    if (slot > MAX_CLIENTS) {
        fprintf(stderr, "Too many clients\n");
        close(client);
        return;
    }
    if (clock_gettime(CLOCK_MONOTONIC, &connected_at[slot]) == -1) {
        perror("clock_gettime");
        close(client);
        return;
    }

    fds[slot].fd = client;
    fds[slot].events = POLLIN;
    fds[slot].revents = 0;
    fprintf(stderr, "Client connected: fd=%d\n", client);
}

int main(void)
{
    struct sockaddr_un address = {0};
    struct sigaction action = {0};
    struct pollfd fds[MAX_CLIENTS + 1];
    struct timespec connected_at[MAX_CLIENTS + 1];
    unsigned char buffer[4096];
    int status = EXIT_SUCCESS;

    for (int i = 0; i <= MAX_CLIENTS; ++i) {
        fds[i].fd = -1;
        fds[i].events = POLLIN;
        fds[i].revents = 0;
    }

    action.sa_handler = stop_server;
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGINT, &action, NULL) == -1 ||
        sigaction(SIGTERM, &action, NULL) == -1) {
        perror("sigaction");
        return EXIT_FAILURE;
    }
    action.sa_handler = SIG_IGN;
    if (sigaction(SIGPIPE, &action, NULL) == -1) {
        perror("sigaction SIGPIPE");
        return EXIT_FAILURE;
    }

    fds[0].fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fds[0].fd == -1) {
        perror("socket");
        return EXIT_FAILURE;
    }
    address.sun_family = AF_UNIX;
    strcpy(address.sun_path, SOCKET_PATH);
    if (bind(fds[0].fd, (struct sockaddr *)&address, sizeof(address)) == -1) {
        perror("bind " SOCKET_PATH);
        close(fds[0].fd);
        return EXIT_FAILURE;
    }
    if (nonblocking(fds[0].fd) == -1 ||
        listen(fds[0].fd, MAX_CLIENTS) == -1) {
        perror("prepare listener");
        status = EXIT_FAILURE;
        goto cleanup;
    }
    fprintf(stderr, "Server ready on %s. Ctrl+C stops it.\n", SOCKET_PATH);

    while (!stopping) {
        int ready = poll(fds, MAX_CLIENTS + 1, 1000);

        if (ready == -1) {
            if (errno == EINTR) {
                continue;
            }
            perror("poll");
            status = EXIT_FAILURE;
            break;
        }
        if (fds[0].revents & (POLLERR | POLLHUP | POLLNVAL)) {
            fprintf(stderr, "Listening socket failed\n");
            status = EXIT_FAILURE;
            break;
        }
        if (fds[0].revents & POLLIN) {
            accept_client(fds, connected_at);
        }

        for (int i = 1; i <= MAX_CLIENTS && !stopping; ++i) {
            struct timespec disconnected_at;
            ssize_t length;

            if (fds[i].fd == -1 ||
                !(fds[i].revents & (POLLIN | POLLHUP | POLLERR | POLLNVAL))) {
                continue;
            }
            length = read(fds[i].fd, buffer, sizeof(buffer));
            if (length > 0) {
                for (ssize_t j = 0; j < length; ++j) {
                    buffer[j] = (unsigned char)toupper(buffer[j]);
                }
                if (write_all(buffer, (size_t)length) == -1) {
                    perror("write stdout");
                    status = EXIT_FAILURE;
                    goto cleanup;
                }
                continue;
            }
            if (length == -1 &&
                (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) {
                continue;
            }
            if (length == -1) {
                perror("read client");
            }
            if (clock_gettime(CLOCK_MONOTONIC, &disconnected_at) == -1) {
                perror("clock_gettime");
                fprintf(stderr, "Client disconnected: fd=%d\n", fds[i].fd);
            } else {
                double elapsed =
                    (double)(disconnected_at.tv_sec - connected_at[i].tv_sec) +
                    (disconnected_at.tv_nsec - connected_at[i].tv_nsec) / 1e9;

                fprintf(stderr, "Client disconnected: fd=%d, duration=%.3f s\n",
                        fds[i].fd, elapsed);
            }
            close(fds[i].fd);
            fds[i].fd = -1;
        }
    }

cleanup:
    for (int i = 0; i <= MAX_CLIENTS; ++i) {
        if (fds[i].fd != -1) {
            close(fds[i].fd);
        }
    }
    if (unlink(SOCKET_PATH) == -1) {
        perror("unlink " SOCKET_PATH);
        status = EXIT_FAILURE;
    }
    return status;
}
