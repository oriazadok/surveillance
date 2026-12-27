#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <dirent.h>
#include <time.h>
#include <sys/stat.h>
#include <stdint.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <errno.h>
#include <signal.h>
#include <pthread.h>
#include <syslog.h>

#include "sensor.h"
#include "camera.h"

#define CLOSE_READINGS_NEEDED 3

#define PHOTO_DIR "/root/surveillance_photos"

#define SEND_ACK_BYTE 'K'

#define CONFIG_FILE "surveillance.conf"

typedef struct {
    char   phone_ip[64];
    int    phone_port;
    double alert_distance_cm;
    int    cooldown_sec;
    int    ack_timeout_sec;
    int    max_photos;
} config_t;

static config_t config = {
    .phone_ip          = "10.0.0.10",
    .phone_port        = 8456,
    .alert_distance_cm = 100.0,
    .cooldown_sec      = 10,
    .ack_timeout_sec   = 5,
    .max_photos        = 100,
};

static sensor_t sensor;
static camera_t cam;

static int running = 1;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cond = PTHREAD_COND_INITIALIZER;
static int triggered;


static void signal_handler(int sig) {
    (void)sig;
    running = 0;
}

static void delete_oldest_photos(void) {
    DIR *dir;
    struct dirent *entry;
    char oldest[256];
    char path[300];
    int count;

    while(1) {
        dir = opendir(PHOTO_DIR);
        if(dir == NULL) {
            perror(PHOTO_DIR);
            return;
        }

        // Count the photos and find the oldest one
        count = 0;
        oldest[0] = '\0';
        while((entry = readdir(dir)) != NULL) {
            if(strstr(entry->d_name, ".jpg") == NULL) {
                continue;                       // not a photo (".", "..", others)
            }
            count++;
            if(oldest[0] == '\0' || strcmp(entry->d_name, oldest) < 0) {
                snprintf(oldest, sizeof(oldest), "%s", entry->d_name);
            }
        }
        closedir(dir);

        // Within the limit: done
        if(count <= config.max_photos) {
            return;
        }

        // Over the limit: delete the oldest and check again
        snprintf(path, sizeof(path), PHOTO_DIR "/%s", oldest);
        if(unlink(path) == -1) {
            perror(path);
            return;
        }
    }
}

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

static int send_over_socket(int fd, const char *ip, int port, const char *data, size_t size) {
    struct sockaddr_in addr;
    struct timeval tv = { config.ack_timeout_sec, 0 };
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

    // Timeouts: connect/send and recv never wait more than ack_timeout_sec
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
    if (n == 0 || reply != SEND_ACK_BYTE) {
        return -1;
    }

    return 0;
}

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

static int send_image(const char *ip, int port, const char *path) {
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
    ret = send_over_socket(fd, ip, port, data, size);

    close(fd);
    free(data);
    return ret;
}

static void make_photo_path(char *path, size_t size) {
    time_t now = time(NULL);          /* seconds since 1970 */
    struct tm tm;

    localtime_r(&now, &tm);           /* convert to date fields */
    snprintf(path, size, PHOTO_DIR "/%04d%02d%02d_%02d%02d%02d.jpg",
            tm.tm_year + 1900,       /* years since 1900 */
            tm.tm_mon + 1,           /* months are 0-11 */
            tm.tm_mday,
            tm.tm_hour, tm.tm_min, tm.tm_sec);
}

void* sensor_thread(void *arg) {

    double distance;
    int close_count = 0;

    while(running) {
        
        distance = sensor_measure(&sensor);
        printf("distance: %.1f cm\n", distance);

        // Count close readings in a row; any other reading resets the count
        if(0 <= distance && distance < config.alert_distance_cm) {
            close_count++;
        } else {
            close_count = 0;
        }

        if(close_count >= CLOSE_READINGS_NEEDED) {
            close_count = 0;

            pthread_mutex_lock(&lock);
            triggered = 1;
            pthread_cond_signal(&cond);
            pthread_mutex_unlock(&lock);

            sleep(config.cooldown_sec);
        }

        usleep(100000);
    }

    pthread_mutex_lock(&lock);
    pthread_cond_signal(&cond);
    pthread_mutex_unlock(&lock);

    return NULL;
}

void* camera_thread(void *arg) {

    char path[64] = { 0 };


    while(running) {

        pthread_mutex_lock(&lock);
        while (!triggered && running) {
            pthread_cond_wait(&cond, &lock);
        }
        triggered = 0;
        pthread_mutex_unlock(&lock);

        if(!running) {
            break;
        }

        make_photo_path(path, sizeof(path));
        if(camera_capture(&cam, path) == -1) {
            perror("camera_capture");
            continue;
        } else {
            printf("saved photo\n");
            delete_oldest_photos();
        }

        if (send_image(config.phone_ip, config.phone_port, path) == 0) {
            printf("OK %s\n", path);
            syslog(LOG_INFO, "OK %s", path);
    
        } else {
            perror("send_image");
            sleep(5);                                       /* FR-09: one retry */
            if (send_image(config.phone_ip, config.phone_port, path) == 0) {
                printf("OK %s\n", path);
                syslog(LOG_INFO, "OK %s", path);
            } else {
                perror("send_image");
                printf("FAILED %s\n", path);
                syslog(LOG_ERR,  "FAILED %s", path);
            }
        }
    }

    return NULL;
}

static int load_config(const char *path) {
    FILE *f;
    char line[256];
    char key[64];
    char value[64];

    f = fopen(path, "r");
    if(f == NULL) {
        return -1;
    }

    // Read the file line by line
    while(fgets(line, sizeof(line), f) != NULL) {

        // Skip comments and empty lines
        if(line[0] == '#' || line[0] == '\n') {
            continue;
        }

        // Split "key = value" into two strings
        if(sscanf(line, " %63[^= ] = %63s", key, value) != 2) {
            printf("config: bad line: %s", line);
            continue;
        }

        // Put the value in the matching setting
        if(strcmp(key, "phone_ip") == 0) {
            snprintf(config.phone_ip, sizeof(config.phone_ip), "%s", value);
        } else if(strcmp(key, "phone_port") == 0) {
            config.phone_port = atoi(value);
        } else if(strcmp(key, "alert_distance_cm") == 0) {
            config.alert_distance_cm = atof(value);
        } else if(strcmp(key, "cooldown_sec") == 0) {
            config.cooldown_sec = atoi(value);
        } else if(strcmp(key, "ack_timeout_sec") == 0) {
            config.ack_timeout_sec = atoi(value);
        } else if(strcmp(key, "max_photos") == 0) {
            config.max_photos = atoi(value);
        } else {
            printf("config: unknown key: %s\n", key);
        }
    }

    fclose(f);
    return 0;
}

int main() {

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = signal_handler;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    // Read the settings (keep the defaults if the file is missing)
    if(load_config(CONFIG_FILE) == -1) {
        perror(CONFIG_FILE);
        printf("using default settings\n");
    }
    printf("phone %s:%d, alert < %.0f cm, cooldown %d s\n",
           config.phone_ip, config.phone_port,
           config.alert_distance_cm, config.cooldown_sec);

    // Create the photo folder (fine if it already exists)
    if (mkdir(PHOTO_DIR, 0755) == -1 && errno != EEXIST) {
        perror(PHOTO_DIR);
        return 1;
    }

    if(sensor_init(&sensor, 0, 0) == -1) {
        perror("sensor_init");
        return 1;
    }
    if(camera_init(&cam) == -1) {
		perror("camera_init");
        sensor_destroy(&sensor);
		return 1;
	}

    openlog("surveillance", LOG_PID, LOG_LOCAL0);   // once, at start
        
    pthread_t sensor_tid, camera_tid;
    if(pthread_create(&sensor_tid, NULL, sensor_thread, NULL) != 0) {
        perror("pthread_create");
        exit(1);
    }

    if(pthread_create(&camera_tid, NULL, camera_thread, NULL) != 0) {
        perror("pthread_create");
        exit(1);
    }

    pthread_join(sensor_tid, NULL);
    pthread_join(camera_tid, NULL);
    
    closelog();                                      // once, at exit
    sensor_destroy(&sensor);
	camera_destroy(&cam);

    return 0;
    
}