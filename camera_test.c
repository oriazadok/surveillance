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

#define DEV_NAME "/dev/video0"
#define OUT_FILE "snap.jpg"

#define CLEAR(x) memset(&(x), 0, sizeof(x))


struct buffer {
	void   *start;
	size_t  length;
};

static int              fd = -1;
static struct buffer    *buffers;
static unsigned int     n_buffers;
static int              frame_count = 10;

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

static void stop_capturing(void) {
	enum v4l2_buf_type type;

	type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	if (xioctl(fd, VIDIOC_STREAMOFF, &type) == -1) {
		errno_exit("VIDIOC_STREAMOFF");
	}
}

static void start_capturing(void) {
	unsigned int i;
	enum v4l2_buf_type type;

	// Give all the empty buffers to the driver to fill 
	for (i = 0; i < n_buffers; ++i) {
		struct v4l2_buffer buf;

		CLEAR(buf);
		buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
		buf.memory = V4L2_MEMORY_MMAP;
		buf.index = i;

		if (xioctl(fd, VIDIOC_QBUF, &buf) == -1) {
			errno_exit("VIDIOC_QBUF");
		}
	}

	//  Start the camera: frames now flow into the queued buffers
	type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	if (xioctl(fd, VIDIOC_STREAMON, &type) == -1) {
		errno_exit("VIDIOC_STREAMON");
	}
}

static void uninit_device(void) {
	unsigned int i;
	for (i = 0; i < n_buffers; ++i) {
		if (munmap(buffers[i].start, buffers[i].length) == -1) {
			errno_exit("munmap");
		}
	}

	free(buffers);
}

static void init_mmap(void) {
	struct v4l2_requestbuffers req;

	// Ask the driver to create 4 frame buffers (driver allocates the memory)
	CLEAR(req);
	req.count = 4;
	req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	req.memory = V4L2_MEMORY_MMAP;

	if (xioctl(fd, VIDIOC_REQBUFS, &req) == -1) {
		errno_exit("VIDIOC_REQBUFS");
	}

	// The driver may give fewer: we need at least 2
	if (req.count < 2) {
		fprintf(stderr, "Insufficient buffer memory on %s\n", DEV_NAME);
		exit(EXIT_FAILURE);
	}

	buffers = calloc(req.count, sizeof(struct buffer));
	if (!buffers) {
		errno_exit("calloc");
	}

	// For each buffer: ask where it is, then map it into our memory 
	for (n_buffers = 0; n_buffers < req.count; ++n_buffers) {
		struct v4l2_buffer buf;

		CLEAR(buf);
		buf.type        = V4L2_BUF_TYPE_VIDEO_CAPTURE;
		buf.memory      = V4L2_MEMORY_MMAP;
		buf.index       = n_buffers;

		if (xioctl(fd, VIDIOC_QUERYBUF, &buf) == -1) {
			errno_exit("VIDIOC_QUERYBUF");
		}

		// Map it: we see the same memory the camera writes to (no copy)
		buffers[n_buffers].length = buf.length;
		buffers[n_buffers].start =
			mmap(NULL /* start anywhere */,
				buf.length,
				PROT_READ | PROT_WRITE /* required */,
				MAP_SHARED /* recommended */,
				fd, buf.m.offset);

		if (buffers[n_buffers].start == MAP_FAILED) {
			errno_exit("mmap");
		}
	}
}

static void init_device(void) {
	struct v4l2_capability cap;
	struct v4l2_format fmt;

	// Ask the driver what this device is and what it can do
	if (xioctl(fd, VIDIOC_QUERYCAP, &cap) == -1) {
		if (errno == EINVAL) {
			fprintf(stderr, "%s is no V4L2 device\n", DEV_NAME);
			exit(EXIT_FAILURE);
		} else {
			errno_exit("VIDIOC_QUERYCAP");
		}
	}

	// Make sure it can capture video
	if (!(cap.capabilities & V4L2_CAP_VIDEO_CAPTURE)) {
		fprintf(stderr, "%s is no video capture device\n", DEV_NAME);
		exit(EXIT_FAILURE);
	}

	// Make sure it supports streaming (buffers + mmap)
	if (!(cap.capabilities & V4L2_CAP_STREAMING)) {
		fprintf(stderr, "%s does not support streaming i/o\n", DEV_NAME);
		exit(EXIT_FAILURE);
	}

	// Ask for MJPEG frames at 1280x720 (each frame is a JPEG)
	CLEAR(fmt);
	fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	fmt.fmt.pix.width       = 1280;
	fmt.fmt.pix.height      = 720;
	fmt.fmt.pix.pixelformat = V4L2_PIX_FMT_MJPEG;   /* camera sends JPEG frames */
	fmt.fmt.pix.field       = V4L2_FIELD_ANY;

	if (xioctl(fd, VIDIOC_S_FMT, &fmt) == -1) {
		errno_exit("VIDIOC_S_FMT");
	}

	/* VIDIOC_S_FMT may change width and height: show what we got */
	fprintf(stderr, "format: %ux%u\n", fmt.fmt.pix.width, fmt.fmt.pix.height);

	init_mmap();
}

static void close_device(void) {
	if (close(fd) == -1) {
		errno_exit("close");
	}

	fd = -1;
}

static void open_device(void) {
	fd = open(DEV_NAME, O_RDWR | O_NONBLOCK);
	if (fd == -1) {
		errno_exit(DEV_NAME);
	}
}

int main(void) {
	open_device();
	init_device();
	start_capturing();
	mainloop();
	stop_capturing();
	uninit_device();
	close_device();
	return 0;
}
