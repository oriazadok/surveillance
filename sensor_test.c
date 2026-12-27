#include <stdio.h>
#include <unistd.h>

#include "sensor.h"


int main() {

    sensor_t sensor;
    double distance;

    sensor_init(&sensor, 0, 0);

    printf("start measuring\n");

    while(1) {
        
        distance = sensor_measure(&sensor);

        if(distance == SENSOR_ERR_NO_PULSE) {
            printf("sensor: no response\n");
        } else if(distance == SENSOR_ERR_GPIO) {
            perror("sensor: gpio");
        } else if(distance == SENSOR_OUT_OF_RANGE) {
            printf("distance: out of range\n");
        } else {
            printf("distance: %.1f cm\n", distance);
        }

        usleep(100000);
    }

    sensor_destroy(&sensor);

    return 0;
}
