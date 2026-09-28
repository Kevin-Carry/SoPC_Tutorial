//This is for app
//Rename to Blink.h
#include <linux/ioctl.h>
#define MAGIC_NUM 'd'
#define IOCTL_ON_LED _IOW(MAGIC_NUM, 0, char)
#define IOCTL_STOP_LED _IOW(MAGIC_NUM, 1, char)
#define DEVICE_FILE_NAME "/dev/blink_Dev"
