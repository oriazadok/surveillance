#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <time.h>
#include <sys/stat.h>
#include <errno.h>
#include <signal.h>
#include <pthread.h>

#include "sensor.h"
#include "camera.h"

#define PHOTO_DIR "/root/surveillance_photos"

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

    while(running) {
        
        distance = sensor_measure(&sensor);
        printf("distance: %.1f cm\n", distance);

        if(0 <= distance && distance < 100.0) {
            pthread_mutex_lock(&lock);
            triggered = 1;
            pthread_cond_signal(&cond);
            pthread_mutex_unlock(&lock);

            sleep(10);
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
        } else {
            printf("saved photo\n");
        }
    }

    return NULL;
}

int main() {

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = signal_handler;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);


    if(sensor_init(&sensor, 0, 0) == -1) {
        perror("sensor_init");
        return 1;
    }
    if(camera_init(&cam) == -1) {
		perror("camera_init");
        sensor_destroy(&sensor);
		return 1;
	}

    /* Create the photo folder (fine if it already exists) */
    if (mkdir(PHOTO_DIR, 0755) == -1 && errno != EEXIST) {
        perror(PHOTO_DIR);
        return 1;
    }
        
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
    
    
    sensor_destroy(&sensor);
	camera_destroy(&cam);

    return 0;
    
}