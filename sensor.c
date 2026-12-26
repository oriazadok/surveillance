#include <unistd.h>
#include <time.h>
#include <errno.h>
#include "sensor.h"

static long elapsed_us(const struct timespec *a, const struct timespec *b) {
    return (b->tv_sec - a->tv_sec) * 1000000L      /* seconds difference → µs */
        + (b->tv_nsec - a->tv_nsec) / 1000L;      /* nanoseconds difference → µs */
}

int sensor_init(sensor_t *s, unsigned int trig_line, unsigned int echo_line) {

    s->chip = NULL;
    s->trig = NULL;
    s->echo = NULL;

    int saved_errno;

    unsigned int trig = trig_line ? trig_line : TRIG_GPIO;
    unsigned int echo = echo_line ? echo_line : ECHO_GPIO;

    s->chip = gpiod_chip_open(CHIP);
    if(s->chip == NULL) {
        return -1;
    }

    s->trig = gpiod_chip_get_line(s->chip, trig);
    s->echo = gpiod_chip_get_line(s->chip, echo);
    if(s->trig == NULL || s->echo == NULL) {
        goto close_chip;
    }

    if(gpiod_line_request_output(s->trig, "Trig", 0) < 0) {
        goto close_chip;
    } 

    if(gpiod_line_request_input(s->echo, "Echo") < 0) {
        goto close_trig;
    } 

    return 0;

    close_trig:
        saved_errno = errno;
        gpiod_line_release(s->trig);
        errno = saved_errno;
    
    close_chip:
        saved_errno = errno;
        gpiod_chip_close(s->chip);
        errno = saved_errno;
        
        s->chip = NULL;
        s->trig = NULL;
        s->echo = NULL;

    return -1;
}

double sensor_measure(sensor_t *s) {

    struct timespec wait_start, start, end;
    int value;

    // Trigger pulse
    if(gpiod_line_set_value(s->trig, 1) < 0) {
        return SENSOR_ERR_GPIO;
    }
    usleep(10);
    if(gpiod_line_set_value(s->trig, 0) < 0) {
        return SENSOR_ERR_GPIO;
    }

    // The sensor now sends 8 beeps by itself
    
    // We wait the 8 beeps to finish 
    // and this is the start of the measure
    clock_gettime(CLOCK_MONOTONIC, &wait_start);
    do {
        value = gpiod_line_get_value(s->echo);
        if(value < 0) {
            return SENSOR_ERR_GPIO;
        }
        clock_gettime(CLOCK_MONOTONIC, &start);

        if(elapsed_us(&wait_start, &start) > SENSOR_TIMEOUT_US) {
            return SENSOR_ERR_NO_PULSE;
        }

    } while(value == 0);

    // Wait for the returned Echo
    // and this is the end of the measure
    do {
        value = gpiod_line_get_value(s->echo);
        if(value < 0) {
            return SENSOR_ERR_GPIO;
        }
        clock_gettime(CLOCK_MONOTONIC, &end);

        if(elapsed_us(&start, &end) > SENSOR_TIMEOUT_US) {
            return SENSOR_OUT_OF_RANGE;
        }

    } while(value == 1);

    // Calculate the distance
    long time_passed = elapsed_us(&start, &end);
    double distance_cm = time_passed / 58.0;

    // Above the sensor's range: reflections, not a real distance
    if(distance_cm > SENSOR_MAX_CM) {
        return SENSOR_OUT_OF_RANGE;
    }

    return distance_cm;
}

void sensor_destroy(sensor_t *s) {

    if(s == NULL) {
        return;
    }

    if(s->trig != NULL) {
        gpiod_line_release(s->trig);
        s->trig = NULL;
    }

    if(s->echo != NULL) {
        gpiod_line_release(s->echo);
        s->echo = NULL;
    }
    
    if(s->chip != NULL) {
        gpiod_chip_close(s->chip);
        s->chip = NULL;
    }
}
