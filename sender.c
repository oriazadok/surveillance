#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <stdint.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#include "sender.h"

/* Send all len bytes of data: loops because one send() may send only part */
static int send_data(int fd, const void *data, size_t len) {
    const char *p = data;

    while (len > 0) {
        ssize_t n = send(fd, p, len, MSG_NOSIGNAL);
        if (n == -1) {
            if (errno == EINTR) {
                continue;               /* interrupted by a signal: try again */
            }
            return -1;
        }
        p   += n;                       /* skip what was sent */
        len -= n;                       /* less left to send */
    }
    return 0;
}

/* Connect, send size + photo, wait for 'K'. The caller closes fd. */
static int send_over_socket(int fd, const char *ip, int port, int timeout_sec,
                            const char *data, size_t size) {
    struct sockaddr_in addr;
    struct timeval tv = { timeout_sec, 0 };
    uint32_t net_size;
    char reply;
    ssize_t n;

    // The phone's address
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port   = htons(port);
    if (inet_pton(AF_INET, ip, &addr.sin_addr) != 1) {
        errno = EINVAL;                       /* not a valid IP string */
        return -1;
    }

    // Timeouts: connect/send and recv never wait more than timeout_sec
    if (setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv)) == -1) {
        return -1;
    }
    if (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) == -1) {
        return -1;
    }

    // Connect to the phone
    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) == -1) {
        return -1;
    }

    // Send the size (4 bytes, big-endian), then the photo
    net_size = htonl((uint32_t)size);
    if (send_data(fd, &net_size, sizeof(net_size)) == -1) {
        return -1;
    }
    if (send_data(fd, data, size) == -1) {
        return -1;
    }

    // Wait for the phone's 'K'
    n = recv(fd, &reply, 1, 0);
    if (n == -1) {
        return -1;
    }
    if (n == 0 || reply != SENDER_ACK_BYTE) {
        return -1;
    }

    return 0;
}

/* Load the whole photo file into a memory buffer, so it can be sent.
 * On success, *data points to the buffer (the caller frees it) and *size is its length. */
static int load_photo(const char *path, char **data, size_t *size) {
    struct stat st;
    FILE *f;
    char *buf;

    // Ask the file system for the file size
    if(stat(path, &st) == -1) {
        return -1;
    }

    // An empty file is not a photo
    if(st.st_size == 0) {
        errno = EINVAL;
        return -1;
    }

    // Open for reading, binary
    f = fopen(path, "rb");
    if(f == NULL) {
        return -1;
    }

    // Memory for the whole file
    buf = malloc(st.st_size);
    if(buf == NULL) {
        fclose(f);
        return -1;
    }

    // Read the whole file into the buffer
    if(fread(buf, 1, st.st_size, f) != (size_t)st.st_size) {
        free(buf);
        fclose(f);
        return -1;
    }

    fclose(f);
    *data = buf;
    *size = st.st_size;
    return 0;
}

int send_image(const char *ip, int port, int timeout_sec, const char *path) {
    char *data;
    size_t size;
    int fd;
    int ret;

    // Load the photo from SD card into a buffer
    if (load_photo(path, &data, &size) == -1) {
        return -1;
    }

    // Create the socket
    fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd == -1) {
        free(data);
        return -1;
    }

    // Do the network part, then clean up once
    ret = send_over_socket(fd, ip, port, timeout_sec, data, size);

    close(fd);
    free(data);
    return ret;
}
