#include "eva_directory.h"
#include <string.h>
#include <strings.h>
#include <ctype.h>
static const eva_place_t cities[] = {
#include "eva_cities.inc"
};
int eva_city_find(const char *key, const eva_place_t **places, int limit) {
    int count = 0;
    for (unsigned i = 0; i < sizeof(cities) / sizeof(*cities); i++) {
        if (strcasecmp(key, cities[i].key))
            continue;
        if (places && count < limit)
            places[count] = &cities[i];
        count++;
    }
    return count;
}
int eva_m3u(char *data, const char *city, eva_station_t *out) {
    bool more;
    return eva_m3u_page(data, city, out, &more);
}
bool eva_http_ok(int status) { return status >= 200 && status < 300; }
bool eva_station_valid(const eva_station_t *s) {
    if (!s || !s->name[0] || !memchr(s->name, 0, sizeof(s->name)) || !memchr(s->city, 0, sizeof(s->city)) ||
        !memchr(s->url, 0, sizeof(s->url)) || s->uuid[36])
        return false;
    for (int i = 0; i < 36; i++) {
        bool dash = i == 8 || i == 13 || i == 18 || i == 23;
        if (dash ? s->uuid[i] != '-' : !isxdigit((unsigned char)s->uuid[i]))
            return false;
    }
    if (strncmp(s->url, "http://", 7) && strncmp(s->url, "https://", 8))
        return false;
    if (strpbrk(s->url, " \r\n\t") || strstr(s->url, "@"))
        return false;
    for (const char *p = s->url; *p; p++)
        if (*p == '.' && (!strncasecmp(p, ".m3u", 4) || !strncasecmp(p, ".pls", 4)))
            return false;
    return true;
}
int eva_m3u_page(char *data, const char *city, eva_station_t *out, bool *more) {
    unsigned rows = 0;
    *more = false;
    char *save = NULL, *id = NULL, *name = NULL;
    int count = 0;
    if (!data || !city || strlen(city) >= sizeof(out->city) || !out)
        return 0;
    for (char *s = strtok_r(data, "\r\n", &save); s; s = strtok_r(NULL, "\r\n", &save)) {
        if (!strncmp(s, "#RADIOBROWSERUUID:", 18)) {
            if (++rows > 6) {
                *more = true;
                break;
            }
            id = s + 18;
            name = NULL;
            continue;
        }
        if (!strncmp(s, "#EXTINF:", 8)) {
            name = strchr(s, ',');
            if (name)
                name++;
            continue;
        }
        if (*s == '#')
            continue;
        if (count < 6 && id && name && strlen(id) == 36 && strlen(s) < sizeof(out->url) &&
            strlen(name) < sizeof(out->name)) {
            eva_station_t *t = out + count;
            memset(t, 0, sizeof(*t));
            strcpy(t->uuid, id);
            strcpy(t->name, name);
            strcpy(t->url, s);
            strcpy(t->city, city);
            bool ok = eva_station_valid(t);
            for (int i = 0; i < count; i++)
                if (!strcmp(t->uuid, out[i].uuid) || !strcmp(t->url, out[i].url))
                    ok = false;
            if (ok)
                count++;
        }
        id = name = NULL;
    }
    return count;
}
