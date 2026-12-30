#ifndef STCC_DESKTOP_INSTANCE_H
#define STCC_DESKTOP_INSTANCE_H

int stcc_platform_instance_acquire(void);
void stcc_platform_instance_release(void);
const char *stcc_platform_instance_error(void);

#endif
