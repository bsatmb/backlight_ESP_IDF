/* WiFi station Example

   This example code is in the Public Domain (or CC0 licensed, at your option.)

   Unless required by applicable law or agreed to in writing, this
   software is distributed on an "AS IS" BASIS, WITHOUT WARRANTIES OR
   CONDITIONS OF ANY KIND, either express or implied.
*/
#include <stdio.h>
#include <string.h>
#include <inttypes.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "freertos/queue.h"
#include "freertos/timers.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_err.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "errno.h"
#include "lwip/err.h"
#include "lwip/sys.h"
#include "lwip/ip4_addr.h"
#include "esp_ota_ops.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_app_format.h"
#include "lwip/sockets.h"
#include "esp_http_client.h"
#include "esp_flash_partitions.h"
#include "esp_partition.h"
#include "driver/gpio.h"
#include "esp_mac.h"
#include "protocol_examples_common.h"
#include "errno.h"
#include "mqtt_client.h"
#include "ld2410c.h"
#include "driver/rmt_tx.h"
#include "led_strip_encoder.h"


/* The examples use WiFi configuration that you can set via project configuration menu

   If you'd rather not, just change the below entries to strings with
   the config you want - ie #define EXAMPLE_WIFI_SSID "mywifissid"
*/
#define EXAMPLE_ESP_WIFI_SSID      "ASUS_30"
#define EXAMPLE_ESP_WIFI_PASS      "5532020319661"
#define EXAMPLE_ESP_MAXIMUM_RETRY  5
#define BUFFSIZE 1024
#define HASH_LEN 32 /* SHA-256 digest length */
#define MQTT_uri "mqtt://192.168.1.233:1883"
#define MQTT_adress "192.168.1.233"
#define MQTT_port 1883
//#define MQTT_transport tcp
#define MQTT_client_id "esp32_client"
#define MQTT_password "Bsa19668Pi"
#define MQTT_usename "bsatmb"
#define WIFI_CONNECTED_BIT BIT0
#define WIFI_FAIL_BIT      BIT1

#define QUEUE_MAX 20
#define ACTIVE HIGH
#define NOT_ACTIVE LOW
#define POWER_ON LOW 
#define POWER_OFF HIGH
#define LED_NUM 120
#define NUM_PROG 4
#define RADAR_SERIAL Serial1
#define BUTTON_ON 14   //pin кнопка подсветки
#define BUTTON_VENT 18  //pin вкл вытяжки
#define RMT_LED_STRIP_GPIO_NUM 19  //pin включение подсветки
#define RADAR_RX_PIN 32
#define RADAR_TX_PIN 33
#define DEBOUNCING 60000 //ms
#define BUTTON_ON 14   //pin кнопка подсветки
#define DISTANCE 100
#define MAX_NUM_PROC 1


#define RMT_LED_STRIP_RESOLUTION_HZ 10000000 // 10MHz resolution, 1 tick = 0.1us (led strip needs a high resolution)

#define EXAMPLE_LED_NUMBERS         120
#define EXAMPLE_CHASE_SPEED_MS      10

static const char *TAG_led = "example";

static EventGroupHandle_t s_wifi_event_group;

static const char *TAG = "wifi station";
static const char *TAG_MQTT = "MQTT_exampl";

static int s_retry_num = 0;
struct QMessage
{
   char event[20];
   int data;
} xMessage;

QueueHandle_t queue_handle;
SemaphoreHandle_t xSemMeas;

static void mqtt_app_start(void);

TimerHandle_t timerDebouncing;
void ledLineOff();
void ledLineOn();

void timerDebouncingFunc(TimerHandle_t xTimer) {
    ledLineOff();
}





static void event_handler(void* arg, esp_event_base_t event_base,
                                int32_t event_id, void* event_data)
{
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        if (s_retry_num < EXAMPLE_ESP_MAXIMUM_RETRY) {
            esp_wifi_connect();
            s_retry_num++;
            ESP_LOGI(TAG, "retry to connect to the AP");
        } else {
            xEventGroupSetBits(s_wifi_event_group, WIFI_FAIL_BIT);
        }
        ESP_LOGI(TAG,"connect to the AP fail");
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t* event = (ip_event_got_ip_t*) event_data;
        ESP_LOGI(TAG, "got ip:" IPSTR, IP2STR(&event->ip_info.ip));
        s_retry_num = 0;
        xEventGroupSetBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
        mqtt_app_start();
    }
}

void wifi_init_sta(void)
{
    s_wifi_event_group = xEventGroupCreate();

    ESP_ERROR_CHECK(esp_netif_init());

    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_t *my_wifi = esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    esp_event_handler_instance_t instance_any_id;
    esp_event_handler_instance_t instance_got_ip;
    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT,
                                                        ESP_EVENT_ANY_ID,
                                                        &event_handler,
                                                        NULL,
                                                        &instance_any_id));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT,
                                                        IP_EVENT_STA_GOT_IP,
                                                        &event_handler,
                                                        NULL,
                                                        &instance_got_ip));

    wifi_config_t wifi_config = {
        .sta = {
            .ssid = EXAMPLE_ESP_WIFI_SSID,
            .password = EXAMPLE_ESP_WIFI_PASS,
            /* Authmode threshold resets to WPA2 as default if password matches WPA2 standards (password len => 8).
             * If you want to connect the device to deprecated WEP/WPA networks, Please set the threshold value
             * to WIFI_AUTH_WEP/WIFI_AUTH_WPA_PSK and set the password with length and format matching to
             * WIFI_AUTH_WEP/WIFI_AUTH_WPA_PSK standards.
             */
            .threshold.authmode = WIFI_AUTH_WPA2_PSK,
            //.sae_pwe_h2e = ESP_WIFI_SAE_MODE,
            //.sae_h2e_identifier = EXAMPLE_H2E_IDENTIFIER,
        },
    };
    esp_netif_ip_info_t my_ip_info;
    if (esp_netif_dhcpc_stop(my_wifi) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to stop dhcp client");
        return;
    }
    IP4_ADDR(&my_ip_info.ip,192,168,1,246);
    IP4_ADDR(&my_ip_info.gw,192,168,1,1);
    IP4_ADDR(&my_ip_info.netmask,255,255,255,0);
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA) );
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config) );
    esp_netif_set_ip_info(my_wifi,&my_ip_info);
    
    ESP_ERROR_CHECK(esp_wifi_start() );

    ESP_LOGI(TAG, "wifi_init_sta finished.");

    /* Waiting until either the connection is established (WIFI_CONNECTED_BIT) or connection failed for the maximum
     * number of re-tries (WIFI_FAIL_BIT). The bits are set by event_handler() (see above) */
    EventBits_t bits = xEventGroupWaitBits(s_wifi_event_group,
            WIFI_CONNECTED_BIT | WIFI_FAIL_BIT,
            pdFALSE,
            pdFALSE,
            portMAX_DELAY);

    /* xEventGroupWaitBits() returns the bits before the call returned, hence we can test which event actually
     * happened. */
    if (bits & WIFI_CONNECTED_BIT) {
        ESP_LOGI(TAG, "connected to ap SSID:%s password:%s",
                 EXAMPLE_ESP_WIFI_SSID, EXAMPLE_ESP_WIFI_PASS);
    } else if (bits & WIFI_FAIL_BIT) {
        ESP_LOGI(TAG, "Failed to connect to SSID:%s, password:%s",
                 EXAMPLE_ESP_WIFI_SSID, EXAMPLE_ESP_WIFI_PASS);
    } else {
        ESP_LOGE(TAG, "UNEXPECTED EVENT");
    }
}



static const char *TAG_OTA = "native_ota_example";
/*an ota data write buffer ready to write to the flash*/
static char ota_write_data[BUFFSIZE + 1] = { 0 };

#define OTA_URL_SIZE 256

static void http_cleanup(esp_http_client_handle_t client)
{
    esp_http_client_close(client);
    esp_http_client_cleanup(client);
}

static void __attribute__((noreturn)) task_fatal_error(void)
{
    ESP_LOGE(TAG_OTA, "Exiting task due to fatal error...");
    (void)vTaskDelete(NULL);

    while (1) {
        ;
    }
}

static void print_sha256 (const uint8_t *image_hash, const char *label)
{
    char hash_print[HASH_LEN * 2 + 1];
    hash_print[HASH_LEN * 2] = 0;
    for (int i = 0; i < HASH_LEN; ++i) {
        sprintf(&hash_print[i * 2], "%02x", image_hash[i]);
    }
    ESP_LOGI(TAG_OTA, "%s: %s", label, hash_print);
}

static void infinite_loop(void)
{
    int i = 0;
    ESP_LOGI(TAG_OTA, "When a new firmware is available on the server, press the reset button to download it");
    while(1) {
        ESP_LOGI(TAG_OTA, "Waiting for a new firmware ... %d", ++i);
        vTaskDelay(2000 / portTICK_PERIOD_MS);
    }
}

void ota_task(void *pvParameter)
{
    ESP_LOGI(TAG_OTA, "OTA example app_main start");
    

    uint8_t sha_256[HASH_LEN] = { 0 };
    esp_partition_t partition;

    // get sha256 digest for the partition table
    partition.address   = ESP_PARTITION_TABLE_OFFSET;
    partition.size      = ESP_PARTITION_TABLE_MAX_LEN;
    partition.type      = ESP_PARTITION_TYPE_DATA;
    esp_partition_get_sha256(&partition, sha_256);
    print_sha256(sha_256, "SHA-256 for the partition table: ");

    // get sha256 digest for bootloader
    partition.address   = ESP_BOOTLOADER_OFFSET;
    partition.size      = ESP_PARTITION_TABLE_OFFSET;
    partition.type      = ESP_PARTITION_TYPE_APP;
    esp_partition_get_sha256(&partition, sha_256);
    print_sha256(sha_256, "SHA-256 for bootloader: ");

    // get sha256 digest for running partition
    esp_partition_get_sha256(esp_ota_get_running_partition(), sha_256);
    print_sha256(sha_256, "SHA-256 for current firmware: ");
    
    esp_err_t err;
    /* update handle : set by esp_ota_begin(), must be freed via esp_ota_end() */
    esp_ota_handle_t update_handle = 0 ;
    const esp_partition_t *update_partition = NULL;

    ESP_LOGI(TAG_OTA, "Starting OTA example task");

    const esp_partition_t *configured = esp_ota_get_boot_partition();
    const esp_partition_t *running = esp_ota_get_running_partition();

    if (configured != running) {
        ESP_LOGW(TAG_OTA, "Configured OTA boot partition at offset 0x%08"PRIx32", but running from offset 0x%08"PRIx32,
                 configured->address, running->address);
        ESP_LOGW(TAG_OTA, "(This can happen if either the OTA boot data or preferred boot image become corrupted somehow.)");
    }
    ESP_LOGI(TAG_OTA, "Running partition type %d subtype %d (offset 0x%08"PRIx32")",
             running->type, running->subtype, running->address);

    esp_http_client_config_t config = {
        .url ="http://192.168.1.233/OTA/BACKLIGHT_ESP_IDF.bin",
        //.cert_pem = (char *)server_cert_pem_start,
        .timeout_ms = 5000,
        .keep_alive_enable = true,
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL) {
        ESP_LOGE(TAG_OTA, "Failed to initialise HTTP connection");
        task_fatal_error();
    }
    err = esp_http_client_open(client, 0);
    if (err != ESP_OK) {
        ESP_LOGE(TAG_OTA, "Failed to open HTTP connection: %s", esp_err_to_name(err));
        esp_http_client_cleanup(client);
        task_fatal_error();
    }
    esp_http_client_fetch_headers(client);

    update_partition = esp_ota_get_next_update_partition(NULL);
    assert(update_partition != NULL);
    ESP_LOGI(TAG_OTA, "Writing to partition subtype %d at offset 0x%"PRIx32,
             update_partition->subtype, update_partition->address);

    int binary_file_length = 0;
    /*deal with all receive packet*/
    bool image_header_was_checked = false;
    while (1) {
        int data_read = esp_http_client_read(client, ota_write_data, BUFFSIZE);
        if (data_read < 0) {
            ESP_LOGE(TAG_OTA, "Error: SSL data read error");
            http_cleanup(client);
            task_fatal_error();
        } else if (data_read > 0) {
            if (image_header_was_checked == false) {
                esp_app_desc_t new_app_info;
                if (data_read > sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t) + sizeof(esp_app_desc_t)) {
                    // check current version with downloading
                    memcpy(&new_app_info, &ota_write_data[sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t)], sizeof(esp_app_desc_t));
                    ESP_LOGI(TAG_OTA, "New firmware version: %s", new_app_info.version);

                    esp_app_desc_t running_app_info;
                    if (esp_ota_get_partition_description(running, &running_app_info) == ESP_OK) {
                        ESP_LOGI(TAG_OTA, "Running firmware version: %s", running_app_info.version);
                    }

                    const esp_partition_t* last_invalid_app = esp_ota_get_last_invalid_partition();
                    esp_app_desc_t invalid_app_info;
                    if (esp_ota_get_partition_description(last_invalid_app, &invalid_app_info) == ESP_OK) {
                        ESP_LOGI(TAG_OTA, "Last invalid firmware version: %s", invalid_app_info.version);
                    }

                    // check current version with last invalid partition
                    if (last_invalid_app != NULL) {
                        if (memcmp(invalid_app_info.version, new_app_info.version, sizeof(new_app_info.version)) == 0) {
                            ESP_LOGW(TAG_OTA, "New version is the same as invalid version.");
                            ESP_LOGW(TAG_OTA, "Previously, there was an attempt to launch the firmware with %s version, but it failed.", invalid_app_info.version);
                            ESP_LOGW(TAG_OTA, "The firmware has been rolled back to the previous version.");
                            http_cleanup(client);
                            infinite_loop();
                        }
                    }

                    image_header_was_checked = true;

                    err = esp_ota_begin(update_partition, OTA_WITH_SEQUENTIAL_WRITES, &update_handle);
                    if (err != ESP_OK) {
                        ESP_LOGE(TAG_OTA, "esp_ota_begin failed (%s)", esp_err_to_name(err));
                        http_cleanup(client);
                        esp_ota_abort(update_handle);
                        task_fatal_error();
                    }
                    ESP_LOGI(TAG_OTA, "esp_ota_begin succeeded");
                } else {
                    ESP_LOGE(TAG_OTA, "received package is not fit len");
                    http_cleanup(client);
                    esp_ota_abort(update_handle);
                    task_fatal_error();
                }
            }
            err = esp_ota_write( update_handle, (const void *)ota_write_data, data_read);
            if (err != ESP_OK) {
                http_cleanup(client);
                esp_ota_abort(update_handle);
                task_fatal_error();
            }
            binary_file_length += data_read;
            ESP_LOGD(TAG_OTA, "Written image length %d", binary_file_length);
        } else if (data_read == 0) {
           /*
            * As esp_http_client_read never returns negative error code, we rely on
            * `errno` to check for underlying transport connectivity closure if any
            */
            if (errno == ECONNRESET || errno == ENOTCONN) {
                ESP_LOGE(TAG_OTA, "Connection closed, errno = %d", errno);
                break;
            }
            if (esp_http_client_is_complete_data_received(client) == true) {
                ESP_LOGI(TAG_OTA, "Connection closed");
                break;
            }
        }
    }
    ESP_LOGI(TAG_OTA, "Total Write binary data length: %d", binary_file_length);
    if (esp_http_client_is_complete_data_received(client) != true) {
        ESP_LOGE(TAG_OTA, "Error in receiving complete file");
        http_cleanup(client);
        esp_ota_abort(update_handle);
        task_fatal_error();
    }

    err = esp_ota_end(update_handle);
    if (err != ESP_OK) {
        if (err == ESP_ERR_OTA_VALIDATE_FAILED) {
            ESP_LOGE(TAG_OTA, "Image validation failed, image is corrupted");
        } else {
            ESP_LOGE(TAG_OTA, "esp_ota_end failed (%s)!", esp_err_to_name(err));
        }
        http_cleanup(client);
        task_fatal_error();
    }

    err = esp_ota_set_boot_partition(update_partition);
    if (err != ESP_OK) {
        ESP_LOGE(TAG_OTA, "esp_ota_set_boot_partition failed (%s)!", esp_err_to_name(err));
        http_cleanup(client);
        task_fatal_error();
    }
    ESP_LOGI(TAG_OTA, "Prepare to restart system!");
    esp_restart();
    return ;
}

//MQTT begin--------------------------------------------
static esp_mqtt_client_handle_t mqtt_client = NULL;
static void mqtt_event_handler(void *handler_args, esp_event_base_t base, int32_t event_id, void *event_data)
{
    ESP_LOGD(TAG_MQTT, "Event dispatched from event loop base=%s, event_id=%" PRIi32 "", base, event_id);
    esp_mqtt_event_handle_t event = event_data;
    esp_mqtt_client_handle_t client = event->client;
    struct QMessage messageQ;
    memset(messageQ.event, 0, sizeof(messageQ.event));
    //int msg_id;
    switch ((esp_mqtt_event_id_t)event_id) {
    case MQTT_EVENT_CONNECTED:
        const esp_partition_t *running = esp_ota_get_running_partition();
        esp_ota_img_states_t ota_state;
        esp_err_t error_mqtt = esp_ota_get_state_partition(running, &ota_state);
        if (error_mqtt == ESP_OK) {
            if (ota_state == ESP_OTA_IMG_PENDING_VERIFY) {
                // run diagnostic function ...
                    ESP_LOGI(TAG, "Diagnostics completed successfully! Continuing execution ...");
                    esp_ota_mark_app_valid_cancel_rollback();
                }
            }
        ESP_LOGI(TAG_MQTT, "MQTT_EVENT_CONNECTED");
        //msg_id = esp_mqtt_client_publish(client, "/topic/qos1", "data_3", 0, 1, 0);
        //ESP_LOGI(TAG_MQTT, "sent publish successful, msg_id=%d", msg_id);
        

        //esp_mqtt_client_subscribe(client, "Dom1/Rest/Lamp5", 0);
        //esp_mqtt_client_subscribe(client, "Dom1/Kitchen/OTA", 0);
        esp_mqtt_client_subscribe(client, "Dom1/Kitchen/OTA", 0);
        esp_mqtt_client_subscribe(client, "Dom1/Kitchen/Backlight", 0);
        esp_mqtt_client_subscribe(client, "Dom1/Kitchen/Numprog", 0);
        esp_mqtt_client_subscribe(client, "Dom1/Kitchen/Test", 0);

        /*esp_mqtt_client_subscribe(client, "Dom1/Bath/Lamp1", 0);
        esp_mqtt_client_subscribe(client, "Dom1/Bath/Lamp2", 0);
        esp_mqtt_client_subscribe(client, "Dom1/Bath/Fan", 0);
        esp_mqtt_client_subscribe(client, "Dom1/OTA", 0);*/

        //msg_id = esp_mqtt_client_unsubscribe(client, "/topic/qos1");
        //ESP_LOGI(TAG_MQTT, "sent unsubscribe successful, msg_id=%d", msg_id);
        break;
    case MQTT_EVENT_DISCONNECTED:
        ESP_LOGI(TAG_MQTT, "MQTT_EVENT_DISCONNECTED");
        break;

    case MQTT_EVENT_SUBSCRIBED:
        ESP_LOGI(TAG_MQTT, "MQTT_EVENT_SUBSCRIBED, msg_id=%d", event->msg_id);
        //msg_id = esp_mqtt_client_publish(client, "/topic/qos0", "data", 0, 0, 0);
        //ESP_LOGI(TAG_MQTT, "sent publish successful, msg_id=%d", msg_id);
        break;
    case MQTT_EVENT_UNSUBSCRIBED:
        ESP_LOGI(TAG_MQTT, "MQTT_EVENT_UNSUBSCRIBED, msg_id=%d", event->msg_id);
        break;
    case MQTT_EVENT_PUBLISHED:
        ESP_LOGI(TAG_MQTT, "MQTT_EVENT_PUBLISHED, msg_id=%d", event->msg_id);
        break;
    case MQTT_EVENT_DATA:
        ESP_LOGI(TAG_MQTT, "MQTT_EVENT_DATA");
        char buf[5] = {0};
        printf("TOPIC=%.*s\r\n", event->topic_len, event->topic);
        printf("TOPIC=%d\r\n", event->topic_len);
        printf("DATA=%.*s\r\n", event->data_len, event->data);

        strncpy(messageQ.event, event->topic, event->topic_len);
        strncpy(buf, event->data, event->data_len);
        printf("TOPIC=%.*s\r\n", strlen(messageQ.event), messageQ.event);
        printf("DATA=%.*s\r\n", strlen(buf), buf);

        
        sscanf(buf,"%d", &messageQ.data);
        printf("TOPIC=%d\r\n", messageQ.data);
        if(strcmp(messageQ.event,"Dom1/Kitchen/OTA")==0) {
                xTaskCreate(&ota_task, "ota_example_task", 8192, NULL, 6, NULL);
        } else {
            if (strcmp(messageQ.event, "Dom1/Kitchen/Power")==0) {
                if (messageQ.data == 0) {
                    ledLineOff();
                } else {
                    xTimerReset(timerDebouncing, 0);
                    ledLineOn();
                    
                }
            };
        }
        //xTaskCreate(&ota_task, "ota_example_task", 8192, NULL, 7, NULL);
        //xQueueSendToBack(queue_handle,&messageQ, 0);
        break;
    case MQTT_EVENT_ERROR:
        ESP_LOGI(TAG_MQTT, "MQTT_EVENT_ERROR");
        break;
    default:
        ESP_LOGI(TAG_MQTT, "Other event id:%d", event->event_id);
        break;
    }
}

static void mqtt_app_start(void) {
    esp_mqtt_client_config_t mqtt_cfg = {
        .broker.address.uri = MQTT_uri, // Change to your MQTT broker address
        //.broker.address.hostname = MQTT_adress,
        //.broker.address.port = MQTT_port,                  // Default MQTT TCP port
        //.broker.address.transport = MQTT_transport,
        .credentials.client_id = MQTT_client_id,
        .credentials.username = MQTT_usename,         // Uncomment if authentication is needed
        .credentials.authentication.password = MQTT_password,
    };

    mqtt_client = esp_mqtt_client_init(&mqtt_cfg);
    esp_mqtt_client_register_event(mqtt_client, ESP_EVENT_ANY_ID, mqtt_event_handler, NULL);
    esp_mqtt_client_start(mqtt_client);
}
//MQTT end---------------------------------------------

//LED strip--------------------------------------------
static uint8_t led_strip_pixels[EXAMPLE_LED_NUMBERS * 4];


void ledStripFill(uint8_t yyy){
    memset(led_strip_pixels, yyy, sizeof(led_strip_pixels));
}
rmt_channel_handle_t led_chan = NULL;
rmt_encoder_handle_t led_encoder = NULL;
rmt_transmit_config_t tx_config = {
        .loop_count = 0, // no transfer loop
    };

void led_strip_on(uint8_t xxx) {
    
    ledStripFill(0);
    switch (xxx) {
        case 1:
            for (int jj = 0; jj < 250; jj+=5) {
                for (int ii = 0; ii < EXAMPLE_LED_NUMBERS * 4; ii+=4) {
                    led_strip_pixels[ii] = jj;
                    led_strip_pixels[ii+1] = jj;
                    led_strip_pixels[ii+2] =jj;
                    led_strip_pixels[ii+3] =jj;
                }
                ESP_ERROR_CHECK(rmt_transmit(led_chan, led_encoder, led_strip_pixels, sizeof(led_strip_pixels), &tx_config));
                ESP_ERROR_CHECK(rmt_tx_wait_all_done(led_chan, portMAX_DELAY));
                vTaskDelay(pdMS_TO_TICKS(20));
            }
            break;
        case 2:
            for (int ii = 0; ii < EXAMPLE_LED_NUMBERS * 4/2; ii+=4) {
                led_strip_pixels[ii] = 250;
                led_strip_pixels[ii+1] = 250;
                led_strip_pixels[ii+2] = 250;
                led_strip_pixels[ii+3] = 250;
                led_strip_pixels[EXAMPLE_LED_NUMBERS*4 - ii-4] = 250;
                led_strip_pixels[EXAMPLE_LED_NUMBERS*4 - ii-4 + 1] = 250;
                led_strip_pixels[EXAMPLE_LED_NUMBERS*4 - ii-4 + 2] = 250;
                led_strip_pixels[EXAMPLE_LED_NUMBERS*4 - ii-4 + 3] = 250;
                ESP_ERROR_CHECK(rmt_transmit(led_chan, led_encoder, led_strip_pixels, sizeof(led_strip_pixels), &tx_config));
                ESP_ERROR_CHECK(rmt_tx_wait_all_done(led_chan, portMAX_DELAY));
                vTaskDelay(pdMS_TO_TICKS(20));
            }
            break;
        case 3:
            for (int ii = 0; ii < EXAMPLE_LED_NUMBERS * 4/2; ii+=4) {
                    led_strip_pixels[EXAMPLE_LED_NUMBERS * 4/2-1-3-ii] = 250;
                    led_strip_pixels[EXAMPLE_LED_NUMBERS * 4/2-1-2-ii] = 250;
                    led_strip_pixels[EXAMPLE_LED_NUMBERS * 4/2-1-1-ii] =250;
                    led_strip_pixels[EXAMPLE_LED_NUMBERS * 4/2-1-ii] =250;
                    led_strip_pixels[EXAMPLE_LED_NUMBERS * 4/2+ii] = 250;
                    led_strip_pixels[EXAMPLE_LED_NUMBERS * 4/2+1+ii] = 250;
                    led_strip_pixels[EXAMPLE_LED_NUMBERS * 4/2+2+ii] =250;
                    led_strip_pixels[EXAMPLE_LED_NUMBERS * 4/2+3+ii] =250;
                }
                ESP_ERROR_CHECK(rmt_transmit(led_chan, led_encoder, led_strip_pixels, sizeof(led_strip_pixels), &tx_config));
                ESP_ERROR_CHECK(rmt_tx_wait_all_done(led_chan, portMAX_DELAY));
                vTaskDelay(pdMS_TO_TICKS(20));
            break;
        case 4:
            for (int ii = 0; ii < EXAMPLE_LED_NUMBERS * 4; ii+=4) {
                    led_strip_pixels[ii] = rand() % 255 +1;
                    led_strip_pixels[ii+1] = rand() % 255 +1;
                    led_strip_pixels[ii+2] = rand() % 255 +1;
                    led_strip_pixels[ii+3] = rand() % 255 +1;
                    ESP_ERROR_CHECK(rmt_transmit(led_chan, led_encoder, led_strip_pixels, sizeof(led_strip_pixels), &tx_config));
                    ESP_ERROR_CHECK(rmt_tx_wait_all_done(led_chan, portMAX_DELAY));
                    vTaskDelay(pdMS_TO_TICKS(20));
                }
                ledStripFill(250);
                ESP_ERROR_CHECK(rmt_transmit(led_chan, led_encoder, led_strip_pixels, sizeof(led_strip_pixels), &tx_config));
                ESP_ERROR_CHECK(rmt_tx_wait_all_done(led_chan, portMAX_DELAY));
                vTaskDelay(pdMS_TO_TICKS(20));
            break;
        case 5:
            for (int ii = 0; ii < 100; ii++) {
                for (int jj = 0; jj < EXAMPLE_LED_NUMBERS * 4; jj+=4) {
                    led_strip_pixels[jj] = rand() % 255 +1;
                    led_strip_pixels[jj+1] = rand() % 255 +1;
                    led_strip_pixels[jj+2] = rand() % 255 +1;
                    led_strip_pixels[jj+3] = rand() % 255 +1;
                }
                ESP_ERROR_CHECK(rmt_transmit(led_chan, led_encoder, led_strip_pixels, sizeof(led_strip_pixels), &tx_config));
                ESP_ERROR_CHECK(rmt_tx_wait_all_done(led_chan, portMAX_DELAY));
                vTaskDelay(pdMS_TO_TICKS(20));
            }
            ledStripFill(250);
            ESP_ERROR_CHECK(rmt_transmit(led_chan, led_encoder, led_strip_pixels, sizeof(led_strip_pixels), &tx_config));
            ESP_ERROR_CHECK(rmt_tx_wait_all_done(led_chan, portMAX_DELAY));
            vTaskDelay(pdMS_TO_TICKS(20));
            break;    
        default:
                for (int ii = 0; ii < EXAMPLE_LED_NUMBERS * 4; ii+=4) {
                    led_strip_pixels[ii] = 255;
                    led_strip_pixels[ii+1] = 255;
                    led_strip_pixels[ii+2] =255;
                    led_strip_pixels[ii+3] =255;
                }
                ESP_ERROR_CHECK(rmt_transmit(led_chan, led_encoder, led_strip_pixels, sizeof(led_strip_pixels), &tx_config));
                ESP_ERROR_CHECK(rmt_tx_wait_all_done(led_chan, portMAX_DELAY));
                vTaskDelay(pdMS_TO_TICKS(30));
            break;
    }
    
    
}

void led_strip_off(uint8_t xxx) {
    
    ledStripFill(250);
    switch (xxx) {
        case 1:
            for (int jj = 250; jj >= 0; jj-=5) {
                for (int ii = 0; ii < EXAMPLE_LED_NUMBERS * 4; ii+=4) {
                    led_strip_pixels[ii] = jj;
                    led_strip_pixels[ii+1] = jj;
                    led_strip_pixels[ii+2] =jj;
                    led_strip_pixels[ii+3] =jj;
                }
                ESP_ERROR_CHECK(rmt_transmit(led_chan, led_encoder, led_strip_pixels, sizeof(led_strip_pixels), &tx_config));
                ESP_ERROR_CHECK(rmt_tx_wait_all_done(led_chan, portMAX_DELAY));
                vTaskDelay(pdMS_TO_TICKS(20));
            }
            break;
        case 2:
            for (int ii = 0; ii < EXAMPLE_LED_NUMBERS * 4/2; ii+=4) {
                led_strip_pixels[ii] = 0;
                led_strip_pixels[ii+1] = 0;
                led_strip_pixels[ii+2] = 0;
                led_strip_pixels[ii+3] = 0;
                led_strip_pixels[EXAMPLE_LED_NUMBERS*4 - ii-4] = 0;
                led_strip_pixels[EXAMPLE_LED_NUMBERS*4 - ii-4 + 1] = 0;
                led_strip_pixels[EXAMPLE_LED_NUMBERS*4 - ii-4 + 2] = 0;
                led_strip_pixels[EXAMPLE_LED_NUMBERS*4 - ii-4 + 3] = 0;
                ESP_ERROR_CHECK(rmt_transmit(led_chan, led_encoder, led_strip_pixels, sizeof(led_strip_pixels), &tx_config));
                ESP_ERROR_CHECK(rmt_tx_wait_all_done(led_chan, portMAX_DELAY));
                vTaskDelay(pdMS_TO_TICKS(20));
            }
            break;
        case 3:
            for (int ii = 0; ii < EXAMPLE_LED_NUMBERS * 4/2; ii+=4) {
                    led_strip_pixels[EXAMPLE_LED_NUMBERS * 4/2-1-3-ii] = 0;
                    led_strip_pixels[EXAMPLE_LED_NUMBERS * 4/2-1-2-ii] = 0;
                    led_strip_pixels[EXAMPLE_LED_NUMBERS * 4/2-1-1-ii] = 0;
                    led_strip_pixels[EXAMPLE_LED_NUMBERS * 4/2-1-ii] = 0;
                    led_strip_pixels[EXAMPLE_LED_NUMBERS * 4/2+ii] = 0;
                    led_strip_pixels[EXAMPLE_LED_NUMBERS * 4/2+1+ii] = 0;
                    led_strip_pixels[EXAMPLE_LED_NUMBERS * 4/2+2+ii] = 0;
                    led_strip_pixels[EXAMPLE_LED_NUMBERS * 4/2+3+ii] = 0;
                }
                ESP_ERROR_CHECK(rmt_transmit(led_chan, led_encoder, led_strip_pixels, sizeof(led_strip_pixels), &tx_config));
                ESP_ERROR_CHECK(rmt_tx_wait_all_done(led_chan, portMAX_DELAY));
                vTaskDelay(pdMS_TO_TICKS(20));
            break;
        case 4:
            for (int ii = 0; ii < EXAMPLE_LED_NUMBERS * 4; ii+=4) {
                led_strip_pixels[ii] = 0;
                led_strip_pixels[ii+1] = 0;
                led_strip_pixels[ii+2] = 0;
                led_strip_pixels[ii+3] = 0;
                ESP_ERROR_CHECK(rmt_transmit(led_chan, led_encoder, led_strip_pixels, sizeof(led_strip_pixels), &tx_config));
                ESP_ERROR_CHECK(rmt_tx_wait_all_done(led_chan, portMAX_DELAY));
                vTaskDelay(pdMS_TO_TICKS(20));
            }
            break;
        case 5:
            for (int ii = 0; ii < 100; ii++) {
                for (int jj = 0; jj < EXAMPLE_LED_NUMBERS * 4; jj+=4) {
                    led_strip_pixels[jj] = rand() % 255 +1;
                    led_strip_pixels[jj+1] = rand() % 255 +1;
                    led_strip_pixels[jj+2] = rand() % 255 +1;
                    led_strip_pixels[jj+3] = rand() % 255 +1;
                }
                ESP_ERROR_CHECK(rmt_transmit(led_chan, led_encoder, led_strip_pixels, sizeof(led_strip_pixels), &tx_config));
                ESP_ERROR_CHECK(rmt_tx_wait_all_done(led_chan, portMAX_DELAY));
                vTaskDelay(pdMS_TO_TICKS(20));
            }
            ledStripFill(0);
            ESP_ERROR_CHECK(rmt_transmit(led_chan, led_encoder, led_strip_pixels, sizeof(led_strip_pixels), &tx_config));
            ESP_ERROR_CHECK(rmt_tx_wait_all_done(led_chan, portMAX_DELAY));
            vTaskDelay(pdMS_TO_TICKS(20));
            break;
        default:
            for (int ii = 0; ii < EXAMPLE_LED_NUMBERS * 4; ii+=4) {
                    led_strip_pixels[ii] = 0;
                    led_strip_pixels[ii+1] = 0;
                    led_strip_pixels[ii+2] = 0;
                    led_strip_pixels[ii+3] = 0;
                }
                ESP_ERROR_CHECK(rmt_transmit(led_chan, led_encoder, led_strip_pixels, sizeof(led_strip_pixels), &tx_config));
                ESP_ERROR_CHECK(rmt_tx_wait_all_done(led_chan, portMAX_DELAY));
                vTaskDelay(pdMS_TO_TICKS(30));
            break;
    }
    
    
}
//LED strip end----------------------------------------

void ledLineOn() {
    led_strip_on(rand() % MAX_NUM_PROC+1);
}
void ledLineOff() {
    led_strip_off(rand() % MAX_NUM_PROC+1);
}









void app_main(void)
{
    //Initialize NVS
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
      ESP_ERROR_CHECK(nvs_flash_erase());
      ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);


    if (CONFIG_LOG_MAXIMUM_LEVEL > CONFIG_LOG_DEFAULT_LEVEL) {
        /* If you only want to open more logs in the wifi module, you need to make the max level greater than the default level,
         * and call esp_log_level_set() before esp_wifi_init() to improve the log level of the wifi module. */
        esp_log_level_set("wifi", CONFIG_LOG_MAXIMUM_LEVEL);
    }

    ESP_LOGI(TAG, "ESP_WIFI_MODE_STA");
    wifi_init_sta();

    //Timers-------------------------
    timerDebouncing = xTimerCreate("TimerDebouncing", DEBOUNCING/portTICK_PERIOD_MS, pdFALSE, (void*)0, timerDebouncingFunc);
    

    //GPIO---------------------------------------------------------------------
    //GPIO---------------------------------------------------------------------
    //HLK_LD2410----------------------------------------------------------------
    ld2410c_config_t config = {
        .uart_num = 2,
        .tx_pin = RADAR_TX_PIN,
        .rx_pin = RADAR_RX_PIN,
        .baud_rate = LD2410C_DEFAULT_BAUD,  // 256000
        .max_move_gate = 8,      // Maximum detection range for moving targets
        .max_still_gate = 8,     // Maximum detection range for stationary targets
        .timeout_seconds = 5,    // Unoccupied timeout
        .engineering_mode = false
    };
    esp_err_t ret_ld2410 = ld2410c_init(&config);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to initialize LD2410C: %s", esp_err_to_name(ret_ld2410));
        return;
    }
    ESP_LOGI(TAG, "LD2410C initialized successfully");
    ESP_LOGI(TAG, "Waiting for sensor data...");
    vTaskDelay(pdMS_TO_TICKS(2000));
    ld2410c_data_t data;
    
    ESP_LOGI(TAG_led, "Create RMT TX channel");
    rmt_tx_channel_config_t tx_chan_config = {
        .clk_src = RMT_CLK_SRC_DEFAULT, // select source clock
        .gpio_num = RMT_LED_STRIP_GPIO_NUM,
        .mem_block_symbols = 64, // increase the block size can make the LED less flickering
        .resolution_hz = RMT_LED_STRIP_RESOLUTION_HZ,
        .trans_queue_depth = 4, // set the number of transactions that can be pending in the background
    };
    ESP_ERROR_CHECK(rmt_new_tx_channel(&tx_chan_config, &led_chan));

    ESP_LOGI(TAG_led, "Install led strip encoder");
    const led_strip_encoder_config_t encoder_config = {
        .resolution = RMT_LED_STRIP_RESOLUTION_HZ,
    };
    ESP_ERROR_CHECK(rmt_new_led_strip_encoder(&encoder_config, &led_encoder));

    ESP_LOGI(TAG_led, "Enable RMT TX channel");
    ESP_ERROR_CHECK(rmt_enable(led_chan));
    for (int jj =0; jj < 4; jj++) {
        ledStripFill(0);
        for (int ii = 0; ii < EXAMPLE_LED_NUMBERS*4; ii+=4) {
            led_strip_pixels[ii+jj] = 255;
        }
        ESP_ERROR_CHECK(rmt_transmit(led_chan, led_encoder, led_strip_pixels, sizeof(led_strip_pixels), &tx_config));
        ESP_ERROR_CHECK(rmt_tx_wait_all_done(led_chan, portMAX_DELAY));
        vTaskDelay(pdMS_TO_TICKS(1000));

    }
    ledStripFill(0);
    ESP_ERROR_CHECK(rmt_transmit(led_chan, led_encoder, led_strip_pixels, sizeof(led_strip_pixels), &tx_config));
    ESP_ERROR_CHECK(rmt_tx_wait_all_done(led_chan, portMAX_DELAY));
    
    //HLK_LD2410----------------------------------------------------------------
   while (1) {
        // Check connection status
        if (!ld2410c_is_connected(10)) {
            ESP_LOGW(TAG, "Sensor disconnected or not responding");
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }

        // Read sensor data
        
        ret = ld2410c_get_data(&data);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "Failed to get data: %s", esp_err_to_name(ret));
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }

        // Display results
        if (data.presence_detected) {
            ESP_LOGI(TAG, "=== PRESENCE DETECTED ===");

            if (data.moving_target) {
                ESP_LOGI(TAG, "  Moving target: %d cm (energy: %d)",
                         data.moving_distance, data.moving_energy);
                         if (data.moving_distance < DISTANCE) {
                            if (xTimerIsTimerActive(timerDebouncing) == pdFALSE) {
                                xTimerStart(timerDebouncing, 0);
                                ledLineOn();
                                
                            } else {
                                xTimerReset(timerDebouncing, 0);
                                
                            } 
                            
                         }
            }

            if (data.stationary_target) {
                ESP_LOGI(TAG, "  Stationary target: %d cm (energy: %d)",
                         data.stationary_distance, data.stationary_energy);
                         if (data.moving_distance < DISTANCE) {
                            if (xTimerIsTimerActive(timerDebouncing) == pdFALSE) {
                                xTimerStart(timerDebouncing, 0);
                                ledLineOn();
                                
                            } else {
                                xTimerReset(timerDebouncing, 0);
                            } 
                            
                         }

            }

            ESP_LOGI(TAG, "  Detection distance: %d cm", data.detection_distance);
        } else {
            ESP_LOGI(TAG, "No presence detected");
        }

        // Update every second
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    esp_restart();
    
}
