#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <time.h>
#include <signal.h>
#include <pthread.h>
#include <syslog.h>

#include "config.h"
#include "photos.h"
#include "sensor.h"
#include "camera.h"
#include "sender.h"

#define WATCHDOG_TIMEOUT_SEC 20         // a thread silent this long is stuck
#define CLOSE_READINGS_NEEDED 3         // close readings in a row for an alert

// Set to 0 by SIGINT / SIGTERM: every loop stops
static int running = 1;

// Settings and devices
static config_t config;
static sensor_t sensor;
static camera_t cam;

// Threads
static pthread_t sensor_tid;
static pthread_t camera_tid;
static int sensor_alive;            // 1 while sensor_tid is a running thread
static int camera_alive;            // 1 while camera_tid is a running thread

// Alert: the sensor thread sets triggered, the camera thread waits on cond
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cond = PTHREAD_COND_INITIALIZER;
static int triggered;

// Watchdog: last "I'm alive" time of each thread (protected by beat_lock)
static pthread_mutex_t beat_lock = PTHREAD_MUTEX_INITIALIZER;
static time_t sensor_beat;
static time_t camera_beat;
static int camera_busy;             // 1 while the camera thread handles an alert

static void signal_handler(int sig) {
    (void)sig;
    running = 0;
}

// Seconds since boot
static time_t now_sec(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec;
}

// A thread calls this to say "I'm alive"
static void heartbeat(time_t *beat) {
    pthread_mutex_lock(&beat_lock);
    *beat = now_sec();
    pthread_mutex_unlock(&beat_lock);
}

// Mark the camera thread as working (1) or idle (0) for the watchdog
static void set_camera_busy(int busy) {
    pthread_mutex_lock(&beat_lock);
    camera_busy = busy;
    camera_beat = now_sec();
    pthread_mutex_unlock(&beat_lock);
}

// Take a photo, keep the newest max_photos, send it to the phone (one retry)
static void handle_alert(void) {
    char path[64] = { 0 };

    // Capture the photo, then keep at most max_photos
    photos_make_path(path, sizeof(path));
    if(camera_capture(&cam, path) == -1) {
        perror("camera_capture");
        return;
    }
    photos_delete_oldest(config.max_photos);

    // Send it to the phone
    heartbeat(&camera_beat);
    if(send_image(config.phone_ip, config.phone_port, config.ack_timeout_sec, path) == 0) {
        syslog(LOG_INFO, "OK %s", path);
        return;
    }

    // Failed to send, wait (the app or Wi-Fi may be restarting) and try once more
    sleep(5);
    heartbeat(&camera_beat);
    if(send_image(config.phone_ip, config.phone_port, config.ack_timeout_sec, path) == 0) {
        syslog(LOG_INFO, "OK %s", path);
    } else {
        syslog(LOG_ERR, "FAILED %s", path);
    }
}

// Cleanup handler: if the thread is cancelled while holding the lock, release it
static void unlock_mutex(void *arg) {
    pthread_mutex_unlock((pthread_mutex_t *)arg);
}

///////////////////////////
// Threads
///////////////////////////

// Measure every ~100 ms; 3 close readings in a row raise an alert
static void* sensor_thread(void *arg) {

    double distance;
    int close_count = 0;

    while(running) {

        heartbeat(&sensor_beat);

        distance = sensor_measure(&sensor);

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

	        // Cooldown in 1 s steps, still beating
            for(int i = 0; i < config.cooldown_sec; i++) {
                sleep(1);
                heartbeat(&sensor_beat);
            }
        }

        usleep(100000);
    }

    // Wake the camera thread, so it sees running == 0 and exits
    pthread_mutex_lock(&lock);
    pthread_cond_signal(&cond);
    pthread_mutex_unlock(&lock);

    return NULL;
}

// Wait for an alert, then take and send the photo
static void* camera_thread(void *arg) {

    while(running) {

        pthread_mutex_lock(&lock);
	    pthread_cleanup_push(unlock_mutex, &lock);
	// Loop: cond_wait can return even without an alert, so check triggered again
        while(!triggered && running) {
            pthread_cond_wait(&cond, &lock);
        }
        triggered = 0;
	    pthread_cleanup_pop(1); // 1 = run it now: unlock

	    // Shutting down: leave now, so no false alert (photo) is sent
        if(!running) {
            break;
        }

	    // Working: the watchdog watches until we are idle again
        set_camera_busy(1);
        handle_alert();
        set_camera_busy(0);
    }

    return NULL;
}

///////////////////////////
// Watchdog
///////////////////////////

// Watchdog: stop the stuck sensor thread, reset the sensor, start a new thread.
// Returns 0 on success, -1 if the sensor or the thread cannot be restarted.
static int restart_sensor_thread(void) {
    pthread_cancel(sensor_tid);
    pthread_join(sensor_tid, NULL);
    sensor_alive = 0;

    sensor_destroy(&sensor);
    if(sensor_init(&sensor) == -1) {
        return -1;
    }

    heartbeat(&sensor_beat);            // the new thread starts "alive"
    if(pthread_create(&sensor_tid, NULL, sensor_thread, NULL) != 0) {
        return -1;
    }
    sensor_alive = 1;
    return 0;
}

// Watchdog: stop the stuck camera thread, reset the camera, start a new thread.
// Returns 0 on success, -1 if the camera or the thread cannot be restarted.
static int restart_camera_thread(void) {
    pthread_cancel(camera_tid);
    pthread_join(camera_tid, NULL);     // if it held the lock, unlock_mutex released it
    camera_alive = 0;

    camera_destroy(&cam);
    if(camera_init(&cam) == -1) {
        return -1;
    }
    
    set_camera_busy(0);
    if(pthread_create(&camera_tid, NULL, camera_thread, NULL) != 0) {
        return -1;
    }
    camera_alive = 1;
    return 0;
}

// Watchdog check: returns 0 if all is fine (or a thread was restarted), -1 if a restart failed
static int watchdog_check(void) {
    time_t now = now_sec();
    time_t sensor_age;
    time_t camera_age;
    int busy;

    // Read the heartbeats
    pthread_mutex_lock(&beat_lock);
    sensor_age = now - sensor_beat;
    camera_age = now - camera_beat;
    busy = camera_busy;
    pthread_mutex_unlock(&beat_lock);

    // Sensor thread: it should beat every ~100 ms
    if(sensor_age > WATCHDOG_TIMEOUT_SEC) {
        syslog(LOG_WARNING, "watchdog: sensor thread stuck, restarting");
        if(restart_sensor_thread() == -1) {
            return -1;
        }
    }

    // Camera thread: only watched while it handles an alert
    if(busy && camera_age > WATCHDOG_TIMEOUT_SEC) {
        syslog(LOG_WARNING, "watchdog: camera thread stuck, restarting");
        if(restart_camera_thread() == -1) {
            return -1;
        }
    }

    return 0;
}

int main(int argc, char *argv[]) {

    const char *config_path = CONFIG_DEFAULT_FILE;

    // "-c <path>" chooses another config file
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

    // Create the data folders (fine if they already exist)
    if(photos_init() == -1) {
        perror(PHOTO_DIR);
        return 1;
    }

    if(sensor_init(&sensor) == -1) {
        perror("sensor_init");
        return 1;
    }

    if(camera_init(&cam) == -1) {
		perror("camera_init");
        sensor_destroy(&sensor);
		return 1;
	}

    openlog("surveillance", LOG_PID, LOG_LOCAL0);   // once, at start
        
    // Both threads start "alive"
    sensor_beat = now_sec();
    camera_beat = now_sec();

    if(pthread_create(&sensor_tid, NULL, sensor_thread, NULL) != 0) {
        perror("pthread_create");
        exit(1);
    }
    sensor_alive = 1;

    if(pthread_create(&camera_tid, NULL, camera_thread, NULL) != 0) {
        perror("pthread_create");
        exit(1);
    }
    camera_alive = 1;

    // Watchdog: check the threads every second until Ctrl-C / SIGTERM
    int exit_code = 0;
    while(running) {
        sleep(1);
        if(watchdog_check() == -1) {
            // A thread restart failed: exit, monit restarts the program
            exit_code = 1;
            break;
        }
    }

    // Shutdown: stop the threads that are still running
    if(sensor_alive) {
        pthread_cancel(sensor_tid);
        pthread_join(sensor_tid, NULL);
    }
    if(camera_alive) {
        pthread_cancel(camera_tid);
        pthread_join(camera_tid, NULL);
    }
    
    // Clean up
    closelog();                                      
    sensor_destroy(&sensor);
	camera_destroy(&cam);

    return exit_code;
}
