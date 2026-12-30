#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <dirent.h>
#include <time.h>
#include <errno.h>
#include <sys/stat.h>

#include "photos.h"

int photos_init(void) {

    // Create the folders (fine if they already exist)
    if(mkdir(PHOTOS_BASE_DIR, 0755) == -1 && errno != EEXIST) {
        return -1;
    }
    if(mkdir(PHOTO_DIR, 0755) == -1 && errno != EEXIST) {
        return -1;
    }

    return 0;
}

void photos_make_path(char *path, size_t size) {
    time_t now = time(NULL);          // seconds since 1970
    struct tm tm;

    localtime_r(&now, &tm);           // convert to date fields (local time)
    snprintf(path, size, PHOTO_DIR "/%04d%02d%02d_%02d%02d%02d.jpg",
             tm.tm_year + 1900,       // years since 1900
             tm.tm_mon + 1,           // months are 0-11
             tm.tm_mday,
             tm.tm_hour, tm.tm_min, tm.tm_sec);
}

void photos_delete_oldest(int max_photos) {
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
        if(count <= max_photos) {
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

