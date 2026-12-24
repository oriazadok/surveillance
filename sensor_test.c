#include <stdio.h>
#include <unistd.h>

#include "sensor.h"


int main() {

    sensor_t sensor;
    double cm;

    sensor_init(&sensor, 0, 0);

    printf("start measuring\n");

    while(1) {
        
        cm = sensor_measure(&sensor);

        printf("distance: %.1f cm\n", cm);

        usleep(10000);
    }

    sensor_destroy(&sensor);

    return 0;
}