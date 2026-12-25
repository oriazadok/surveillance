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

static void errno_exit(const char *s) {
	perror(s);
	exit(EXIT_FAILURE);
}

static int xioctl(int fh, int request, void *arg) {
	int r;

	do {
		r = ioctl(fh, request, arg);
	} while (r == -1 && errno == EINTR);

	return r;
}


static void process_image(const void *p, int size) {
    static int count = 0;      /* keeps its value between calls */

    count++;

    if (count == frame_count) {            /* the last frame: camera has settled */
        FILE *f = fopen(OUT_FILE, "wb");
        if (f == NULL) {
            perror(OUT_FILE);
            return;
        }
        fwrite(p, size, 1, f);             /* the frame is already a JPEG */
        fclose(f);
        fprintf(stderr, "saved %s (%d bytes)\n", OUT_FILE, size);
    }
}

static int read_frame(void) {
	struct v4l2_buffer buf;

	CLEAR(buf);
	buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	buf.memory = V4L2_MEMORY_MMAP;

	// Take a full buffer from the driver (it tells us which one: buf.index)
	if (xioctl(fd, VIDIOC_DQBUF, &buf) == -1) {
		switch (errno) {
		case EAGAIN:
			return 0;

		default:
			errno_exit("VIDIOC_DQBUF");
		}
	}

	// Use the frame: it's at buffers[index].start, bytesused bytes long 
	process_image(buffers[buf.index].start, buf.bytesused);

	// Give the buffer back to the driver so it can be filled again
	if (xioctl(fd, VIDIOC_QBUF, &buf) == -1) {
		errno_exit("VIDIOC_QBUF");
	}

	// got a frame
	return 1;
}

static void mainloop(void) {
	unsigned int count;

	count = frame_count;

	// Take frame_count frames, one at a time
	while (count-- > 0) {

		// Keep trying until one frame is taken
		for (;;) {
			fd_set fds;
			struct timeval tv;
			int r;

			// Watch only the camera
			FD_ZERO(&fds);
			FD_SET(fd, &fds);

			/* Timeout. */
			tv.tv_sec = 2;
			tv.tv_usec = 0;

			// Sleep until a frame is ready (or timeout)
			r = select(fd + 1, &fds, NULL, NULL, &tv);

			if (r == -1) {

				//interrupted by a signal: wait again
				if (errno == EINTR) {
					continue;	
				}
				errno_exit("select");
			}

			// No frame for 2 seconds: camera stuck
			if (r == 0) {
				fprintf(stderr, "select timeout\n");
				exit(EXIT_FAILURE);
			}

			// Take the frame; 0 means not ready after all, so wait again
			if (read_frame()) {
				break;
			}
		}
	}
}

static void stop_capturing(camera_t *cam) {
	enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;

    if(cam->fd >= 0) {
        xioctl(cam->fd, VIDIOC_STREAMOFF, &type);
    }
}

static int start_capturing(camera_t *cam) {
	unsigned int i;
	enum v4l2_buf_type type;

	// Give all the empty buffers to the driver to fill 
	for (i = 0; i < cam->n_buffers; i++) {
		struct v4l2_buffer buf;

		CLEAR(buf);
		buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
		buf.memory = V4L2_MEMORY_MMAP;
		buf.index = i;

		if (xioctl(cam->fd, VIDIOC_QBUF, &buf) == -1) {
			return -1;
		}
	}

	//  Start the camera: frames now flow into the queued buffers
	type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	if (xioctl(cam->fd, VIDIOC_STREAMON, &type) == -1) {
		return -1;
	}

    return 0;
}

static void uninit_device(camera_t *cam) {
	unsigned int i;

    if(cam->buffers == NULL) {
        return;
    }

	for (i = 0; i < cam->n_buffers; ++i) {
        munmap(cam->buffers[i].start, cam->buffers[i].length);
	}

	free(cam->buffers);
    cam->buffers = NULL;
    cam->n_buffers = 0;
}

static int init_mmap(camera_t *cam) {
	struct v4l2_requestbuffers req;
    unsigned int i;

	// Ask the driver to create the frame buffers (driver allocates the memory)
	CLEAR(req);
	req.count = CAMERA_N_BUFFERS;
	req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	req.memory = V4L2_MEMORY_MMAP;

	if (xioctl(cam->fd, VIDIOC_REQBUFS, &req) == -1) {
		return -1;
	}

	// The driver may give fewer: we need at least 2
	if (req.count < 2) {
		errno = ENOMEM;
        return -1;
	}

	cam->buffers = calloc(req.count, sizeof(struct camera_buffer));
	if (!cam->buffers) {
		return -1;
	}

	// For each buffer: ask where it is, then map it into our memory 
	for (i = 0; i < req.count; i++) {
		struct v4l2_buffer buf;

		CLEAR(buf);
		buf.type        = V4L2_BUF_TYPE_VIDEO_CAPTURE;
		buf.memory      = V4L2_MEMORY_MMAP;
		buf.index       = i;

		if (xioctl(cam->fd, VIDIOC_QUERYBUF, &buf) == -1) {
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

		if (cam->buffers[i].start == MAP_FAILED) {
			return -1;
		}

        cam->n_buffers = i + 1;
	}

    return 0;
}

static int init_device(camera_t *cam) {
	struct v4l2_capability cap;
	struct v4l2_format fmt;

	// Ask the driver what this device is and what it can do
	if (xioctl(cam->fd, VIDIOC_QUERYCAP, &cap) == -1) {
		return -1;
	}

	// Make sure it can capture video 
    // and supports streaming (buffers + mmap)
	if (!(cap.capabilities & V4L2_CAP_VIDEO_CAPTURE) ||
        !(cap.capabilities & V4L2_CAP_STREAMING)) {
		errno = ENODEV;
        return -1;
	}

	// Ask for MJPEG frames at 1280x720 (each frame is a JPEG)
	CLEAR(fmt);
	fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	fmt.fmt.pix.width       = 1280;
	fmt.fmt.pix.height      = 720;
	fmt.fmt.pix.pixelformat = V4L2_PIX_FMT_MJPEG;   /* camera sends JPEG frames */
	fmt.fmt.pix.field       = V4L2_FIELD_ANY;

	if (xioctl(cam->fd, VIDIOC_S_FMT, &fmt) == -1) {
		return -1;
	}

    /* The driver may fall back to another format: we need MJPEG */
    if (fmt.fmt.pix.pixelformat != V4L2_PIX_FMT_MJPEG) {
        errno = EINVAL;
        return -1;
    }

    /* Create the frame buffers and map them into our memory */
    return init_mmap(cam);
}

static void close_device(camera_t *cam) {

    if(cam->fd >= 0) {
        close(cam->fd);
        cam->fd = -1;
    }
}

static int open_device(camera_t *cam) {
	cam->fd = open(CAMERA_DEV, O_RDWR | O_NONBLOCK);
	if (cam->fd == -1) {
		return -1;
	}
    return 0;
}


int camera_init(camera_t *cam) {

    int saved_errno;

    cam->fd = -1;
    cam->buffers = NULL;
    cam->n_buffers = 0;

    if(open_device(cam) == -1) {
        return -1;
    }

	if(init_device(cam) == -1) {
        goto fail;
    }

	if(start_capturing(cam) == -1) {
        goto fail;
    }

    return 0;

    fail:
        saved_errno = errno;
        camera_destroy(cam);
        errno = saved_errno;

        return -1;

}

int camera_capture(camera_t *cam, const char *path) {
    mainloop();
    return 0;
}

void camera_destroy(camera_t *cam) {

    if(cam == NULL) {
        return;
    }

    stop_capturing(cam);
	uninit_device(cam);
	close_device(cam);
}
