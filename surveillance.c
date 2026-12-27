#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <dirent.h>
#include <time.h>
#include <sys/stat.h>
#include <errno.h>
#include <signal.h>
#include <pthread.h>
#include <syslog.h>

#include "config.h"
#include "sensor.h"
#include "camera.h"
#include "sender.h"

#define CLOSE_READINGS_NEEDED 3

#define PHOTO_DIR "/root/surveillance_photos"

static config_t config;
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

        if (send_image(config.phone_ip, config.phone_port, config.ack_timeout_sec, path) == 0) {
            printf("OK %s\n", path);
            syslog(LOG_INFO, "OK %s", path);
    
        } else {
            perror("send_image");
            sleep(5);                                       /* FR-09: one retry */
            if (send_image(config.phone_ip, config.phone_port, config.ack_timeout_sec, path) == 0) {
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

int main(int argc, char *argv[]) {

    const char *config_path = CONFIG_DEFAULT_FILE;

    // "-c <path>"" chooses another config file
    if(argc == 3 && strcmp(argv[1], "-c") == 0) {
        config_path = argv[2];
    }

    // Built-in defaults first, then the file overrides them
    config_defaults(&config);
    if(config_load(&config, config_path) == -1) {
        perror(config_path);
        printf("using default settings\n");
    }

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = signal_handler;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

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
