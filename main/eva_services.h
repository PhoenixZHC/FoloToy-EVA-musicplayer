#pragma once
#include "eva_online.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include <stdatomic.h>
extern SemaphoreHandle_t eva_mutex;
extern atomic_bool cancelled;
unsigned eva_worker_stack(void);
void eva_lock(void);
void eva_unlock(void);
esp_err_t eva_network_init(void);
esp_err_t eva_network_run(eva_action_t a);
void eva_network_tick(void);
esp_err_t eva_music_run(eva_action_t a);
void eva_music_tick(void);
bool eva_media_deferred(void);
void eva_release_music(void);
esp_err_t eva_find_stations(eva_action_t a);
void eva_fm_tick(void);
void eva_stop_radio(void);
esp_err_t eva_put(const char *key, const void *data, size_t size);
esp_err_t eva_read(const char *key, void *data, size_t size);
bool eva_get(const char *key, void *data, size_t size);
