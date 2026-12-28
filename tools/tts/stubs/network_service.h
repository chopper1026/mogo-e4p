#include <stdbool.h>
typedef struct {bool active;} network_lease_t;
#define NETWORK_USE_TTS_WIFI 1
int network_service_acquire(int use,network_lease_t *lease);
bool network_service_wait_ready_cancelable(network_lease_t *lease,unsigned timeout,bool (*cb)(void));
void network_service_release(network_lease_t *lease);
