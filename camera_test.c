#include <stdio.h>
#include "camera.h"

int main(void) {

	camera_t cam;

	if(camera_init(&cam) == -1) {
		perror("camera_init");
		return 1;
	}

	if(camera_capture(&cam, "snap.jpg") == -1) {
		perror("camera_capture");
	} else {
		printf("saved photo\n");
	}

	camera_destroy(&cam);
	
	return 0;
}
