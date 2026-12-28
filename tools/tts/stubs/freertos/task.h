#include <unistd.h>
int create_task(void (*fn)(void*),void *arg);
#define xTaskCreate(fn,name,stack,arg,priority,handle) create_task(fn,arg)
#define xTaskCreatePinnedToCoreWithCaps(fn,name,stack,arg,priority,handle,cpu,caps) create_task(fn,arg)
#define vTaskDelay(ms) usleep(50)
#define vTaskDelete(handle) ((void)0)
#define xTaskCreateWithCaps(fn,name,stack,arg,priority,handle,caps) create_task(fn,arg)
#define vTaskDeleteWithCaps(handle) ((void)0)
