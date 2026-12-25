#ifndef CAMERA_H
#define CAMERA_H

#include <stddef.h>

#define CAMERA_DEV "/dev/video0"
#define CAMERA_WIDTH 1280
#define CAMERA_HEIGHT 720

#define CAMERA_N_BUFFERS 4
#define CAMERA_FRAME_COUNT 10

struct camera_buffer {
	void   *start;
	size_t  length;
};

typedef struct {
    int                     fd;
    struct camera_buffer   *buffers;
    unsigned int            n_buffers;
} camera_t;

/**
 * Opens the camera, sets MJPEG and starts streaming.
 * Returns 0 on success, -1 on failure (errno is set).
 */
int camera_init(camera_t *cam);

/**
 * Saves the newest frame as a JPEG file to path.
 * Returns 0 on success, -1 on failure (errno is set).
 */
int camera_capture(camera_t *cam, const char *path);

/**
 * Stops streaming and closes the camera.
 * Safe to call after a failed init.
 */
void camera_destroy(camera_t *cam);

#endif