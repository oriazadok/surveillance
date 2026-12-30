#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <sys/time.h>
#include <sys/mman.h>
#include <sys/ioctl.h>

#include <linux/videodev2.h>

#include "camera.h"

#define CLEAR(x) memset(&(x), 0, sizeof(x))

// ioctl that retries when interrupted by a signal (EINTR)
static int xioctl(int fh, int request, void *arg) {
	int r;

	do {
		r = ioctl(fh, request, arg);
	} while (r == -1 && errno == EINTR);

	return r;
}

// Write one frame (already a JPEG) to a file
static int save_frame(const char *path, const void *p, size_t size) {
    FILE *f = fopen(path, "wb");
    int saved_errno;

    if(f == NULL) {
        return -1;
    }

    if(fwrite(p, size, 1, f) != 1) {
        saved_errno = errno;
        fclose(f);
        errno = saved_errno;
        return -1;
    }

    return fclose(f);
}

// Take one filled buffer from the driver (DQBUF)
static int take_frame(camera_t *cam, struct v4l2_buffer *buf) {
    CLEAR(*buf);
    buf->type   = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    buf->memory = V4L2_MEMORY_MMAP;
    return xioctl(cam->fd, VIDIOC_DQBUF, buf);
}

// Throw away the frames already waiting, so the next one is new
static int flush_frames(camera_t *cam) {
    struct v4l2_buffer buf;

    while(take_frame(cam, &buf) == 0) {
        if(xioctl(cam->fd, VIDIOC_QBUF, &buf) == -1) {
            return -1;
        }
    }

    return (errno == EAGAIN) ? 0 : -1;   /* EAGAIN = queue is empty */
}

// Sleep until a frame is ready (select), at most 2 s
static int wait_frame(camera_t *cam) {
    fd_set fds;
    struct timeval tv;
    int r;

    // Wait until one frame is ready
    // (retry if interrupted by a signal)
    for(;;) {

        // Watch only the camera
        FD_ZERO(&fds);
        FD_SET(cam->fd, &fds);

        // Timeout 2 s
        tv.tv_sec = 2;
        tv.tv_usec = 0;

        // Sleep until a frame is ready (or timeout)
        r = select(cam->fd + 1, &fds, NULL, NULL, &tv);

        // Interrupted by a signal: wait again
        if(r == -1 && errno == EINTR) {
            continue;
        }

        if(r == -1) {
            return -1;
        }

        if(r == 0) {
	    // No frame for 2 s
            errno = ETIMEDOUT;
            return -1;
        }

        return 0;
    }
}

// Stop the camera (safe if it never started)
static void stop_capturing(camera_t *cam) {
	enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;

    if(cam->fd >= 0) {
        xioctl(cam->fd, VIDIOC_STREAMOFF, &type);
    }
}

// Give all the buffers to the driver (QBUF) and start the stream (STREAMON)
static int start_capturing(camera_t *cam) {
	unsigned int i;
	enum v4l2_buf_type type;

	// Give all the empty buffers to the driver to fill
	for(i = 0; i < cam->n_buffers; i++) {
		struct v4l2_buffer buf;

		CLEAR(buf);
		buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
		buf.memory = V4L2_MEMORY_MMAP;
		buf.index = i;

		if(xioctl(cam->fd, VIDIOC_QBUF, &buf) == -1) {
			return -1;
		}
	}

	// Start the camera: frames now flow into the queued buffers
	type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	if(xioctl(cam->fd, VIDIOC_STREAMON, &type) == -1) {
		return -1;
	}

	return 0;
}

// Unmap the buffers and free their array (safe if none were created)
static void uninit_device(camera_t *cam) {
	unsigned int i;

    if(cam->buffers == NULL) {
        return;
    }

    for(i = 0; i < cam->n_buffers; i++) {
        munmap(cam->buffers[i].start, cam->buffers[i].length);
    }

    free(cam->buffers);
    cam->buffers = NULL;
    cam->n_buffers = 0;
}

// Ask the driver for the frame buffers and map each one into our memory (no copy)
static int init_mmap(camera_t *cam) {
	struct v4l2_requestbuffers req;
    unsigned int i;

	// Ask the driver to create the frame buffers (driver allocates the memory)
	CLEAR(req);
	req.count = CAMERA_N_BUFFERS;
	req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	req.memory = V4L2_MEMORY_MMAP;

	if(xioctl(cam->fd, VIDIOC_REQBUFS, &req) == -1) {
		return -1;
	}

	// The driver may give fewer: we need at least 2
	if(req.count < 2) {
		errno = ENOMEM;
        return -1;
	}

	cam->buffers = calloc(req.count, sizeof(struct camera_buffer));
	if(!cam->buffers) {
		return -1;
	}

	// For each buffer: ask where it is, then map it into our memory
	for(i = 0; i < req.count; i++) {
		struct v4l2_buffer buf;

		CLEAR(buf);
		buf.type        = V4L2_BUF_TYPE_VIDEO_CAPTURE;
		buf.memory      = V4L2_MEMORY_MMAP;
		buf.index       = i;

		if(xioctl(cam->fd, VIDIOC_QUERYBUF, &buf) == -1) {
			return -1;
		}

		// Map it: we see the same memory the camera writes to (no copy)
		cam->buffers[i].length = buf.length;
		cam->buffers[i].start =
			mmap(NULL /* start anywhere */,
				buf.length,
				PROT_READ | PROT_WRITE /* required */,
				MAP_SHARED /* recommended */,
				cam->fd, buf.m.offset);

		if(cam->buffers[i].start == MAP_FAILED) {
			return -1;
		}

        cam->n_buffers = i + 1;
	}

    return 0;
}

// Check the camera can stream video, set MJPEG 1280x720, then call init_mmap
static int init_device(camera_t *cam) {
	struct v4l2_capability cap;
	struct v4l2_format fmt;

	// Ask the driver what this device is and what it can do
	if(xioctl(cam->fd, VIDIOC_QUERYCAP, &cap) == -1) {
		return -1;
	}

	// Make sure it can capture video and supports streaming (buffers + mmap)
	if(!(cap.capabilities & V4L2_CAP_VIDEO_CAPTURE) ||
       !(cap.capabilities & V4L2_CAP_STREAMING)) {
		errno = ENODEV;
        return -1;
	}

	// Ask for MJPEG frames at 1280x720 (each frame is a JPEG)
	CLEAR(fmt);
	fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	fmt.fmt.pix.width       = CAMERA_WIDTH;
	fmt.fmt.pix.height      = CAMERA_HEIGHT;
	fmt.fmt.pix.pixelformat = V4L2_PIX_FMT_MJPEG;
	fmt.fmt.pix.field       = V4L2_FIELD_ANY;

	if(xioctl(cam->fd, VIDIOC_S_FMT, &fmt) == -1) {
		return -1;
	}

    // The driver may fall back to another format: we need MJPEG
    if(fmt.fmt.pix.pixelformat != V4L2_PIX_FMT_MJPEG) {
        errno = EINVAL;
        return -1;
    }

    // Create the frame buffers and map them into our memory
    return init_mmap(cam);
}

// Close the camera device (safe if it is not open)
static void close_device(camera_t *cam) {
    if(cam->fd >= 0) {
        close(cam->fd);
        cam->fd = -1;
    }
}

// Open the camera device; the fd is used for every later step (ioctl, mmap, select)
static int open_device(camera_t *cam) {
	cam->fd = open(CAMERA_DEV, O_RDWR | O_NONBLOCK);
	if(cam->fd == -1) {
		return -1;
	}
    return 0;
}

// Clean up after a failed init, keeping the errno of the failure
static void init_failed(camera_t *cam) {
    int saved_errno = errno;
    camera_destroy(cam);
    errno = saved_errno;
}

int camera_init(camera_t *cam) {

    unsigned int i;

    cam->fd = -1;
    cam->buffers = NULL;
    cam->n_buffers = 0;

    if(open_device(cam) == -1) {
        return -1;
    }

	if(init_device(cam) == -1) {
        init_failed(cam);
        return -1;
    }

	if(start_capturing(cam) == -1) {
        init_failed(cam);
        return -1;
    }

    // Skip the first frames so exposure and colors settle
    for(i = 0; i < CAMERA_FRAME_COUNT; i++) {
        struct v4l2_buffer buf;

        // Wait for a frame
        if(wait_frame(cam) == -1) {
            init_failed(cam);
            return -1;
        }

        // Take it (DQBUF)
        if(take_frame(cam, &buf) == -1) {
            init_failed(cam);
            return -1;
        }

        // Give it right back
        if(xioctl(cam->fd, VIDIOC_QBUF, &buf) == -1) {
            init_failed(cam);
            return -1;
        }
    }

    return 0;
}

int camera_capture(camera_t *cam, const char *path) {
    struct v4l2_buffer buf;
    int ret, saved_errno;

    // Throw away old frames
    if(flush_frames(cam) == -1) {
        return -1;
    }

    // Wait for a new frame and take it
    for(;;) {
        if(wait_frame(cam) == -1) {
            return -1;
        }
        if(take_frame(cam, &buf) == 0) {
            break;
        }
        if(errno != EAGAIN) {
            return -1;
        }
    }

    // Save it, then give the buffer back
    ret = save_frame(path, cam->buffers[buf.index].start, buf.bytesused);
    saved_errno = errno;
    if(xioctl(cam->fd, VIDIOC_QBUF, &buf) == -1 && ret == 0) {
        return -1;
    }
    errno = saved_errno;

    return ret;
}

void camera_destroy(camera_t *cam) {

    if(cam == NULL) {
        return;
    }

    stop_capturing(cam);
	uninit_device(cam);
	close_device(cam);
}
