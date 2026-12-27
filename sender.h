#ifndef SENDER_H
#define SENDER_H

#define SENDER_ACK_BYTE 'K'     // the phone's "photo received" reply

/**
 * Sends a JPEG file to the phone and waits for its 'K'.
 * Protocol: 4-byte size (network byte order), then the JPEG bytes.
 * timeout_sec limits connect, send and the wait for 'K'.
 * Returns 0 on success, -1 on failure (errno is set).
 */
int send_image(const char *ip, int port, int timeout_sec, const char *path);

#endif
