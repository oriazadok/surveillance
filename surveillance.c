#include <stdio.h>
#include <unistd.h>
#include <pthread.h>

#include "sensor.h"
#include "camera.h"

sensor_t sensor;
camera_t cam;


void* sensor_thread(void *arg) {

    double cm;

    while(1) {
        
        cm = sensor_measure(&sensor);

        printf("distance: %.1f cm\n", cm);

        usleep(10000);
    }

    return NULL;
}

void* camera_thread(void *arg) {


    while(1) {
        if(camera_capture(&cam, "snap.jpg") == -1) {
            perror("camera_capture");
        } else {
            printf("saved photo\n");
        }
    }

    return NULL;
}

int main() {
    sensor_init(&sensor, 0, 0);
    if(camera_init(&cam) == -1) {
		perror("camera_init");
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


    // while()


    pthread_join(sensor_tid, NULL);
    pthread_join(camera_tid, NULL);
    
    
    sensor_destroy(&sensor);
	camera_destroy(&cam);

    return 0;
    
}