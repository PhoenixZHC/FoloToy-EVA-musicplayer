#include "eva_services.h"
#include "bounded_http.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "esp_http_server.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_sntp.h"
#include "esp_log.h"
#include "cJSON.h"
#include <string.h>
#include <time.h>
#include "freertos/task.h"
#include "esp_timer.h"
#include "esp_random.h"
#include "lwip/sockets.h"
static esp_netif_t *ap_netif;
static atomic_bool up, auto_join, ap_ready, ap_open, scanning;
static bool low_latency;
static unsigned power_retry;
static atomic_int disconnect_reason;
static httpd_handle_t http;
static wifi_config_t candidate;
static int64_t reconnect_at;
static unsigned attempts;
static bool time_started;
static const char *TAG = "eva_network";

bool eva_connected(void) { return atomic_load(&up); }
int eva_rssi(void) {
    wifi_ap_record_t info;
    return esp_wifi_sta_get_ap_info(&info) == ESP_OK ? info.rssi : 0;
}
static void event(void *ctx, esp_event_base_t base, int32_t id, void *arg) {
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        up = true;
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        up = false;
        disconnect_reason = ((wifi_event_sta_disconnected_t *)arg)->reason;
    }
}
esp_err_t eva_network_init(void) {
    esp_err_t e = esp_netif_init();
    if (e != ESP_OK)
        return e;
    if ((e = esp_event_loop_create_default()) != ESP_OK)
        return e;
    ap_netif = esp_netif_create_default_wifi_ap();
    if (!esp_netif_create_default_wifi_sta() || !ap_netif)
        return ESP_ERR_NO_MEM;
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    if ((e = esp_wifi_init(&init)) != ESP_OK || (e = esp_wifi_set_storage(WIFI_STORAGE_RAM)) != ESP_OK ||
        (e = esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, event, NULL)) != ESP_OK ||
        (e = esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, event, NULL)) != ESP_OK ||
        (e = esp_wifi_set_mode(WIFI_MODE_STA)) != ESP_OK || (e = esp_wifi_start()) != ESP_OK)
        return e;
    setenv("TZ", "CST-8", 1);
    tzset();
    wifi_config_t config = {0};
    if (eva_get("wifi", &config, sizeof(config)) && config.sta.ssid[0]) {
        e = esp_wifi_set_config(WIFI_IF_STA, &config);
        if (e == ESP_OK) {
            auto_join = true;
            reconnect_at = esp_timer_get_time() + 5000000;
            e = esp_wifi_connect();
        }
    }
    memset(&config, 0, sizeof(config));
    return e;
}
// APSTA 下 HTTP 服务也会监听路由器侧接口，只接收连到设备热点的请求。
static esp_err_t hotspot_only(httpd_handle_t server, int fd) {
    struct sockaddr_storage local;
    socklen_t size = sizeof(local);
    esp_netif_ip_info_t info;
    if (getsockname(fd, (struct sockaddr *)&local, &size) != 0 ||
        esp_netif_get_ip_info(ap_netif, &info) != ESP_OK)
        return ESP_FAIL;
    if (local.ss_family == AF_INET)
        return ((struct sockaddr_in *)&local)->sin_addr.s_addr == info.ip.addr ? ESP_OK : ESP_FAIL;
#if CONFIG_LWIP_IPV6
    if (local.ss_family == AF_INET6) {
        const uint8_t *ip = ((struct sockaddr_in6 *)&local)->sin6_addr.s6_addr;
        static const uint8_t mapped[12] = {[10] = 255, [11] = 255};
        if (!memcmp(ip, mapped, 12) && !memcmp(ip + 12, &info.ip.addr, 4))
            return ESP_OK;
    }
#endif
    return ESP_FAIL;
}
static esp_err_t page(httpd_req_t *r) {
    extern const char html[] asm("_binary_eva_setup_html_start");
    return httpd_resp_sendstr(r, html);
}
static esp_err_t submit(httpd_req_t *r) {
    char buf[640] = {0}, content[48];
    if (!r->content_len || r->content_len >= sizeof(buf) ||
        httpd_req_get_hdr_value_str(r, "Content-Type", content, sizeof(content)) != ESP_OK ||
        strcmp(content, "application/json"))
        return httpd_resp_send_err(r, HTTPD_400_BAD_REQUEST, "invalid");
    int used = 0;
    while (used < r->content_len) {
        int n = httpd_req_recv(r, buf + used, r->content_len - used);
        if (n <= 0)
            return ESP_FAIL;
        used += n;
    }
    cJSON *body = cJSON_Parse(buf), *ssid = cJSON_GetObjectItemCaseSensitive(body, "ssid"),
          *pass = cJSON_GetObjectItemCaseSensitive(body, "password");
    bool ok = cJSON_IsString(ssid) && cJSON_IsString(pass) && *ssid->valuestring &&
              strlen(ssid->valuestring) <= 32 &&
              (!*pass->valuestring || (strlen(pass->valuestring) >= 8 && strlen(pass->valuestring) <= 63));
    if (ok) {
        eva_lock();
        ok = ui.page == HOTSPOT && !ap_ready;
        if (ok) {
            strcpy(ui.ssid, ssid->valuestring);
            strcpy(ui.password, pass->valuestring);
            ap_ready = true;
        }
        eva_unlock();
    }
    cJSON_Delete(body);
    memset(buf, 0, sizeof(buf));
    return ok ? httpd_resp_sendstr(r, "OK") : httpd_resp_send_err(r, HTTPD_400_BAD_REQUEST, "invalid");
}
static esp_err_t close_ap(void) {
    esp_err_t server = http ? httpd_stop(http) : ESP_OK;
    if (server == ESP_OK)
        http = NULL;
    ap_ready = false;
    esp_err_t mode = esp_wifi_set_mode(WIFI_MODE_STA);
    ap_open = mode != ESP_OK || server != ESP_OK;
    eva_lock();
    memset(ui.ap_password, 0, sizeof(ui.ap_password));
    eva_unlock();
    if (mode != ESP_OK)
        ESP_LOGE(TAG, "restore station mode: %d", mode);
    return mode != ESP_OK ? mode : server;
}
static esp_err_t start_ap(void) {
    if (ap_open) {
        esp_err_t cleanup = close_ap();
        if (cleanup != ESP_OK)
            return cleanup;
    }
    uint8_t mac[6];
    esp_err_t e = esp_wifi_get_mac(WIFI_IF_STA, mac);
    if (e != ESP_OK)
        return e;
    wifi_config_t c = {0};
    c.ap.max_connection = 1;
    c.ap.channel = 1;
    c.ap.authmode = WIFI_AUTH_WPA2_PSK;
    snprintf((char *)c.ap.password, sizeof(c.ap.password), "%08u", (unsigned)(esp_random() % 100000000U));
    snprintf((char *)c.ap.ssid, sizeof(c.ap.ssid), "EVA-PLAYER-%02X%02X", mac[4], mac[5]);
    if ((e = esp_wifi_set_mode(WIFI_MODE_APSTA)) != ESP_OK)
        return e;
    ap_open = true;
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.stack_size = 5120;
    cfg.open_fn = hotspot_only;
    cfg.recv_wait_timeout = 4;
    httpd_uri_t root = {.uri = "/", .method = HTTP_GET, .handler = page};
    httpd_uri_t post = {.uri = "/connect", .method = HTTP_POST, .handler = submit};
    if ((e = esp_wifi_set_config(WIFI_IF_AP, &c)) != ESP_OK || (e = httpd_start(&http, &cfg)) != ESP_OK ||
        (e = httpd_register_uri_handler(http, &root)) != ESP_OK ||
        (e = httpd_register_uri_handler(http, &post)) != ESP_OK) {
        esp_err_t cleanup = close_ap();
        return cleanup == ESP_OK ? e : cleanup;
    }
    eva_lock();
    strcpy(ui.ap_name, (char *)c.ap.ssid);
    strcpy(ui.ap_password, (char *)c.ap.password);
    eva_unlock();
    return ESP_OK;
}
static esp_err_t connect_user(void) {
    eva_lock();
    memset(&candidate, 0, sizeof(candidate));
    memcpy(candidate.sta.ssid, ui.ssid, strlen(ui.ssid));
    strcpy((char *)candidate.sta.password, ui.password);
    eva_unlock();
    if (ap_open) {
        esp_err_t close_error = close_ap();
        if (close_error != ESP_OK) {
            memset(&candidate, 0, sizeof(candidate));
            return close_error;
        }
    }
    auto_join = false;
    if (up) {
        esp_wifi_disconnect();
        for (int i = 0; i < 30 && up; i++)
            vTaskDelay(pdMS_TO_TICKS(50));
    } else
        esp_wifi_disconnect();
    vTaskDelay(pdMS_TO_TICKS(80));
    up = false;
    disconnect_reason = 0;
    esp_err_t e = esp_wifi_set_config(WIFI_IF_STA, &candidate);
    if (e == ESP_OK)
        e = esp_wifi_connect();
    if (e == ESP_OK) {
        for (int i = 0; i < 150 && !cancelled && !up && !disconnect_reason; i++)
            vTaskDelay(pdMS_TO_TICKS(100));
        if (!up || cancelled)
            e = disconnect_reason == WIFI_REASON_AUTH_FAIL ||
                        disconnect_reason == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT
                    ? ESP_ERR_INVALID_ARG
                    : ESP_ERR_TIMEOUT;
    }
    if (e == ESP_OK) {
        if (eva_put("wifi", &candidate, sizeof(candidate)) != ESP_OK)
            e = EVA_WIFI_UNSAVED;
        auto_join = true;
    } else {
        esp_wifi_disconnect();
        if (eva_get("wifi", &candidate, sizeof(candidate)) &&
            esp_wifi_set_config(WIFI_IF_STA, &candidate) == ESP_OK)
            auto_join = true;
    }
    memset(&candidate, 0, sizeof(candidate));
    return e;
}
static int probe(const char *url) {
    esp_http_client_config_t cfg = {.url = url,
                                    .timeout_ms = 4500,
                                    .crt_bundle_attach = esp_crt_bundle_attach,
                                    .buffer_size = 1024,
                                    .user_agent = "FoloToy-EVA/2.0",
                                    .disable_auto_redirect = true};
    esp_http_client_handle_t h = esp_http_client_init(&cfg);
    if (!h)
        return -1;
    int status = -1;
    int64_t deadline = esp_timer_get_time() + 5000000;
    if (esp_http_client_open(h, 0) == ESP_OK && bounded_http_start(h, deadline) == ESP_OK &&
        esp_http_client_fetch_headers(h) >= 0)
        status = esp_http_client_get_status_code(h);
    bounded_http_stop(h);
    esp_http_client_cleanup(h);
    return status;
}
esp_err_t eva_network_run(eva_action_t action) {
    if (action == AP)
        return start_ap();
    if (action == AP_CLOSE)
        return close_ap();
    if (action == JOIN)
        return connect_user();
    if (action == CHECK) {
        const char *urls[] = {"https://www.baidu.com/", "https://music.163.com/", "https://y.qq.com/",
                              "https://de1.api.radio-browser.info/json/stats"};
        eva_lock();
        memset(ui.checks, 0, sizeof(ui.checks));
        eva_unlock();
        if (!eva_connected())
            return ESP_ERR_INVALID_STATE;
        for (int i = 0; i < 4 && eva_connected() && !cancelled; i++) {
            int status = probe(urls[i]);
            if (i == 3 && !eva_http_ok(status) && !cancelled && eva_connected())
                status = probe("https://de2.api.radio-browser.info/json/stats");
            eva_lock();
            ui.checks[i] = status;
            eva_unlock();
        }
        return ESP_OK;
    }
    scanning = true;
    esp_err_t e = esp_wifi_scan_start(NULL, true);
    if (e == ESP_ERR_WIFI_STATE && !up && !cancelled) {
        esp_wifi_disconnect();
        vTaskDelay(pdMS_TO_TICKS(160));
        e = esp_wifi_scan_start(NULL, true);
    }
    scanning = false;
    if (e != ESP_OK)
        return e;
    wifi_ap_record_t *ap = calloc(16, sizeof(*ap));
    uint16_t n = 16;
    if (!ap) {
        esp_wifi_clear_ap_list();
        return ESP_ERR_NO_MEM;
    }
    if (e == ESP_OK)
        e = esp_wifi_scan_get_ap_records(&n, ap);
    if (e == ESP_OK && !cancelled) {
        eva_lock();
        ui.ssid_count = 0;
        for (int i = 0; i < n; i++) {
            if (!ap[i].ssid[0])
                continue;
            eva_ap_t *row = &ui.aps[ui.ssid_count++];
            memcpy(row->name, ap[i].ssid, 32);
            row->name[32] = 0;
            row->open = ap[i].authmode == WIFI_AUTH_OPEN;
        }
        eva_unlock();
    }
    free(ap);
    return e;
}
void eva_network_tick(void) {
    ui.clock_ready = time(NULL) > 1700000000;
    bool want = (ui.playing && !ui.paused) || ui.switching || eva_job_active();
    if (up && want != low_latency && (!power_retry || (int32_t)(ui.now - power_retry) >= 0)) {
        esp_err_t e = esp_wifi_set_ps(want ? WIFI_PS_NONE : WIFI_PS_MIN_MODEM);
        if (e == ESP_OK) {
            low_latency = want;
            power_retry = 0;
        } else {
            ESP_LOGW(TAG, "power save mode: %d", e);
            power_retry = ui.now + 2000;
        }
    }
    if (up && !time_started) {
        esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
        esp_sntp_setservername(0, "ntp.aliyun.com");
        esp_sntp_init();
        time_started = true;
    }
    if (up) {
        attempts = 0;
        reconnect_at = 0;
    }
    if (!up && auto_join && !scanning && !ap_open && esp_timer_get_time() >= reconnect_at) {
        if (attempts < 5)
            attempts++;
        reconnect_at = esp_timer_get_time() + attempts * 3000000LL;
        esp_err_t err = esp_wifi_connect();
        if (err != ESP_OK && err != ESP_ERR_WIFI_CONN)
            ESP_LOGW(TAG, "reconnect: %d", err);
    }
    if (ap_open && ui.page != HOTSPOT && !eva_job_active() &&
        !(ui.page == NOTICE && ui.retry == AP_CLOSE)) {
        ui.parent = NETWORK;
        ui.retry = AP_CLOSE;
        if (eva_job(AP_CLOSE))
            eva_goto(WAITING, 0);
    } else if (ui.page == HOTSPOT && !eva_job_active() && (ap_ready || ui.now - ui.changed > 300000)) {
        ui.parent = NETWORK;
        ui.retry = ap_ready ? JOIN : AP_CLOSE;
        if (eva_job(ui.retry))
            eva_goto(WAITING, 0);
    }
}
