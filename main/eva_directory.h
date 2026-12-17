#pragma once
#include <stdint.h>
#include <stdbool.h>
typedef struct {
    const char *key, *name, *province;
} eva_place_t;
typedef struct {
    char uuid[37], name[96], city[24], url[384];
} eva_station_t;
int eva_city_find(const char *key, const eva_place_t **places, int limit);
int eva_m3u_page(char *data, const char *city, eva_station_t *out, bool *more);
int eva_m3u(char *data, const char *city, eva_station_t *out);
bool eva_http_ok(int status);
bool eva_station_valid(const eva_station_t *s);
