#include <stdbool.h>
#include <stdint.h>

#define TAG "volume"

#include "lisa_log.h"
#include "lisa_kv.h"
#include "kv.h"
#include "pdk_player_comm.h"
#include "service_volume.h"

#define DEFAULT_VOLUME 50

void service_volume_set(int volume);

static int service_volume_clamp(int volume)
{
    if (volume < SERVICE_VOLUME_MIN) {
        return SERVICE_VOLUME_MIN;
    }
    if (volume > SERVICE_VOLUME_MAX) {
        return SERVICE_VOLUME_MAX;
    }

    return volume;
}

void service_volume_init(void)
{
    int volume = DEFAULT_VOLUME;
    lisa_kv_get_int(KV_KEY_USER_VOLUME, &volume);
    service_volume_set(volume);

    LOGI("Volume service initialized");
}

void service_volume_set(int volume)
{
    volume = service_volume_clamp(volume);

    lisa_kv_set_int(KV_KEY_USER_VOLUME, volume);
    pdk_player_set_system_volume(volume);

    LOGI("Volume set to %d", volume);
}

int service_volume_get(void)
{
    int volume = DEFAULT_VOLUME;

    if (lisa_kv_get_int(KV_KEY_USER_VOLUME, &volume) != 0) {
        volume = DEFAULT_VOLUME;
    }

    return service_volume_clamp(volume);
}

int service_volume_max_get(void)
{
    return SERVICE_VOLUME_MAX;
}

void service_volume_adjust(int delta)
{
    int current_vol = service_volume_get();
    int target_vol = current_vol + delta;

    service_volume_set(target_vol);
}
