#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "config.h"

void config_defaults(config_t *cfg) {
    snprintf(cfg->phone_ip, sizeof(cfg->phone_ip), "%s", "172.20.10.10");
    cfg->phone_port        = 8456;
    cfg->alert_distance_cm = 100.0;
    cfg->cooldown_sec      = 10;
    cfg->ack_timeout_sec   = 5;
    cfg->max_photos        = 100;
}

int config_load(config_t *cfg, const char *path) {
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

        // Split "key = value" into two strings; skip bad lines
        if(sscanf(line, " %63[^= ] = %63s", key, value) != 2) {
            continue;
        }

        // Put the value in the matching setting; unknown keys are skipped
        if(strcmp(key, "phone_ip") == 0) {
            snprintf(cfg->phone_ip, sizeof(cfg->phone_ip), "%s", value);
        } else if(strcmp(key, "phone_port") == 0) {
            cfg->phone_port = atoi(value);
        } else if(strcmp(key, "alert_distance_cm") == 0) {
            cfg->alert_distance_cm = atof(value);
        } else if(strcmp(key, "cooldown_sec") == 0) {
            cfg->cooldown_sec = atoi(value);
        } else if(strcmp(key, "ack_timeout_sec") == 0) {
            cfg->ack_timeout_sec = atoi(value);
        } else if(strcmp(key, "max_photos") == 0) {
            cfg->max_photos = atoi(value);
        }
    }

    fclose(f);
    return 0;
}
