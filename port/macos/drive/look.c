/* port/macos/drive/look.c: lets driven.py read the memory of the running game. It is a library of its own, put into the
   loader's process with DYLD_INSERT_LIBRARIES. At load time begin() starts a thread on the socket named by
   HALO2_PORT_MACOS_LOOK. Reader.read sends a game address and a size, four bytes each. The reply is a four-byte
   count followed by the bytes. A request over 1 MiB or an incomplete memory read gets just a zero count.
   Nothing is written into the game. */
#include <fcntl.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include "../pass/guest_bias.h"

#define SIZE_MOST (1u << 20)

/* A stream socket can split either half of the exchange across several calls. */
static int transfer_all(int client, void *bytes, size_t size, int writing)
{
    for (char *at = bytes; size;) {
        ssize_t n = writing ? write(client, at, size) : read(client, at, size);
        if (n <= 0)
            return 0;
        at += n;
        size -= (size_t)n;
    }
    return 1;
}

static void *answer(void *listener)
{
    static char reply[4 + SIZE_MOST];
    for (;;) {
        int on = 1, client = accept((int)(intptr_t)listener, NULL, NULL);
        if (client < 0)
            return NULL;
        /* Losing the reader during a write must not stop the game with SIGPIPE. */
        setsockopt(client, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
        for (uint32_t question[2]; transfer_all(client, question, sizeof(question), 0);) {
            mach_vm_size_t got = 0;
            uint32_t size = question[1];
            /* The base supplies the high bits. A Mach read can fail safely on unmapped game memory. */
            if (size > SIZE_MOST ||
                mach_vm_read_overwrite(mach_task_self(), GUEST_BIAS | question[0], size,
                                       (mach_vm_address_t)(reply + 4), &got) != KERN_SUCCESS || got != size)
                size = 0;
            memcpy(reply, &size, 4);
            if (!transfer_all(client, reply, 4 + size, 1))
                break;
        }
        close(client);
    }
}

__attribute__((constructor)) static void begin(void)
{
    const char *path = getenv("HALO2_PORT_MACOS_LOOK");
    struct sockaddr_un endpoint = { .sun_family = AF_UNIX };
    pthread_t thread;
    int listen_fd;
    if (!path || strlen(path) >= sizeof(endpoint.sun_path))
        return;
    strcpy(endpoint.sun_path, path);
    unlink(path);
    listen_fd = socket(AF_UNIX, SOCK_STREAM, 0);
    /* Close the listener on exec so a restarted loader (host/window.c) inherits no unanswered socket. */
    if (listen_fd < 0 || fcntl(listen_fd, F_SETFD, FD_CLOEXEC) ||
        bind(listen_fd, (struct sockaddr *)&endpoint, sizeof(endpoint)) || listen(listen_fd, 1) ||
        pthread_create(&thread, NULL, answer, (void *)(intptr_t)listen_fd))
        return;
    pthread_detach(thread);
}
