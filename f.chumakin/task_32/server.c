#define _POSIX_C_SOURCE 200112L

#include <aio.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#define SOCKET_PATH "./socket"
#define MAX_CLIENTS 16
#define MESSAGE_COUNT 3

struct client {
    int fd;
    int pending;
    struct aiocb request;
    unsigned char byte;
    size_t message_index;
    uintmax_t converted[MESSAGE_COUNT];
    uintmax_t conversion_ns;
};

static volatile sig_atomic_t stopping = 0;

static void stop_server(int signo)
{
    (void)signo;
    stopping = 1;
}

static int arm_read(struct client *client)
{
    memset(&client->request, 0, sizeof(client->request));
    client->request.aio_fildes = client->fd;
    client->request.aio_buf = &client->byte;
    client->request.aio_nbytes = 1;
    client->request.aio_sigevent.sigev_notify = SIGEV_SIGNAL;
    client->request.aio_sigevent.sigev_signo = SIGUSR1;

    if (aio_read(&client->request) == -1) {
        return -1;
    }
    client->pending = 1;
    return 0;
}

static int convert_byte(struct client *client)
{
    struct timespec start;
    struct timespec end;
    unsigned char original = client->byte;

    if (clock_gettime(CLOCK_MONOTONIC, &start) == -1) {
        return -1;
    }
    client->byte = (unsigned char)toupper(original);
    if (clock_gettime(CLOCK_MONOTONIC, &end) == -1) {
        return -1;
    }
    client->conversion_ns += (uintmax_t)(
        (intmax_t)(end.tv_sec - start.tv_sec) * 1000000000 +
        end.tv_nsec - start.tv_nsec);

    if (client->message_index < MESSAGE_COUNT) {
        if (original == '\n') {
            ++client->message_index;
        } else if (original != client->byte) {
            ++client->converted[client->message_index];
        }
    }
    return 0;
}

static void send_report(const struct client *client)
{
    char report[128];
    int length = snprintf(report, sizeof(report),
                          "%" PRIuMAX ", %" PRIuMAX ", %" PRIuMAX "\n"
                          "%" PRIuMAX "\n",
                          client->converted[0], client->converted[1],
                          client->converted[2], client->conversion_ns);

    if (length < 0 || (size_t)length >= sizeof(report)) {
        fprintf(stderr, "Could not format client report\n");
        return;
    }
    for (size_t sent = 0; sent < (size_t)length && !stopping;) {
        ssize_t written = write(client->fd, report + sent, (size_t)length - sent);

        if (written == -1 && errno == EINTR) {
            continue;
        }
        if (written <= 0) {
            if (written == -1 && errno != EPIPE && errno != ECONNRESET &&
                errno != ENOTCONN) {
                perror("write report");
            }
            return;
        }
        sent += (size_t)written;
    }
}

static void close_client(struct client *client)
{
    if (client->fd == -1) {
        return;
    }
    if (client->pending) {
        const struct aiocb *requests[] = {&client->request};

        /* Wake a blocked socket read before waiting for cancellation. */
        shutdown(client->fd, SHUT_RDWR);
        aio_cancel(client->fd, &client->request);
        while (aio_error(&client->request) == EINPROGRESS) {
            aio_suspend(requests, 1, NULL);
        }
        aio_return(&client->request);
        client->pending = 0;
    }
    close(client->fd);
    client->fd = -1;
}

static int accept_client(int listener, struct client *clients)
{
    int fd = accept(listener, NULL, NULL);
    int flags;
    int slot;

    if (fd == -1) {
        if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
            return 0;
        }
        return -1;
    }
    flags = fcntl(fd, F_GETFL);
    if (flags == -1 || fcntl(fd, F_SETFL, flags & ~O_NONBLOCK) == -1) {
        perror("fcntl client");
        close(fd);
        return 0;
    }
    for (slot = 0; slot < MAX_CLIENTS; ++slot) {
        if (clients[slot].fd == -1) {
            break;
        }
    }
    if (slot == MAX_CLIENTS) {
        fprintf(stderr, "Too many clients\n");
        close(fd);
        return 0;
    }
    clients[slot] = (struct client){.fd = fd};
    fprintf(stderr, "Client connected: slot=%d fd=%d\n", slot, fd);
    return 0;
}

int main(void)
{
    struct client clients[MAX_CLIENTS] = {0};
    struct sockaddr_un address = {0};
    struct sigaction action = {0};
    sigset_t notifications;
    int listener;
    int flags;
    int status = EXIT_SUCCESS;

    for (int i = 0; i < MAX_CLIENTS; ++i) {
        clients[i].fd = -1;
    }
    sigemptyset(&notifications);
    sigaddset(&notifications, SIGUSR1);
    if (sigprocmask(SIG_BLOCK, &notifications, NULL) == -1) {
        perror("sigprocmask");
        return EXIT_FAILURE;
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

    listener = socket(AF_UNIX, SOCK_STREAM, 0);
    if (listener == -1) {
        perror("socket");
        return EXIT_FAILURE;
    }
    address.sun_family = AF_UNIX;
    strcpy(address.sun_path, SOCKET_PATH);
    if (bind(listener, (struct sockaddr *)&address, sizeof(address)) == -1) {
        perror("bind " SOCKET_PATH);
        close(listener);
        return EXIT_FAILURE;
    }
    flags = fcntl(listener, F_GETFL);
    if (flags == -1 ||
        fcntl(listener, F_SETFL, flags | O_NONBLOCK) == -1 ||
        listen(listener, MAX_CLIENTS) == -1) {
        perror("prepare listener");
        status = EXIT_FAILURE;
        goto cleanup;
    }
    fprintf(stderr, "AIO server ready on %s. Ctrl+C stops it.\n", SOCKET_PATH);

    while (!stopping) {
        struct timespec timeout = {0, 10000000};

        if (accept_client(listener, clients) == -1) {
            perror("accept");
            status = EXIT_FAILURE;
            break;
        }
        for (int i = 0; i < MAX_CLIENTS && !stopping; ++i) {
            struct client *client = &clients[i];

            if (client->fd == -1) {
                continue;
            }
            if (client->pending) {
                int error = aio_error(&client->request);
                ssize_t length;

                if (error == EINPROGRESS) {
                    continue;
                }
                length = aio_return(&client->request);
                client->pending = 0;
                if (error == EAGAIN || error == EINTR) {
                    continue;
                }
                if (error != 0 || length <= 0) {
                    if (error != 0) {
                        fprintf(stderr, "aio read: %s\n", strerror(error));
                    } else if (length == 0) {
                        send_report(client);
                    }
                    fprintf(stderr, "Client disconnected: slot=%d\n", i);
                    close_client(client);
                    continue;
                }

                if (convert_byte(client) == -1) {
                    perror("clock_gettime");
                    status = EXIT_FAILURE;
                    goto cleanup;
                }
                do {
                    length = write(STDOUT_FILENO, &client->byte, 1);
                } while (length == -1 && errno == EINTR && !stopping);
                if (length != 1 && !stopping) {
                    perror("write stdout");
                    status = EXIT_FAILURE;
                    goto cleanup;
                }
            }
            if (!stopping && arm_read(client) == -1 && errno != EAGAIN) {
                perror("aio_read");
                close_client(client);
            }
        }

        /* AIO completion wakes us; the timeout also lets us accept new clients. */
        if (!stopping && sigtimedwait(&notifications, NULL, &timeout) == -1 &&
            errno != EINTR && errno != EAGAIN) {
            perror("sigtimedwait");
            status = EXIT_FAILURE;
            break;
        }
    }

cleanup:
    for (int i = 0; i < MAX_CLIENTS; ++i) {
        close_client(&clients[i]);
    }
    close(listener);
    if (unlink(SOCKET_PATH) == -1) {
        perror("unlink " SOCKET_PATH);
        status = EXIT_FAILURE;
    }
    return status;
}
