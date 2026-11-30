#include "app_music.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "es8388.h"
#include "esp_http_client.h"
#include "freertos/ringbuf.h"
#include "olog.h"
#include "esp_crt_bundle.h"

#define DR_MP3_ONLY_MP3
#define DR_MP3_IMPLEMENTATION
#define DR_MP3_NO_STDIO
#include "dr_mp3.h"

#define MUSIC_VOLUME_DEFAULT 5

typedef struct {
    char music_path[256];
    bool repeat;
    int flag; // 0-play sdcard, 1-play http, 2-stop, 0xFF-delete
    music_callback cb;
} music_info_t;

static drmp3_int16 _pcm_buffer[2*1024];
static uint8_t _rb_buff[6*1024];
static TaskHandle_t _app_task_handle = NULL;
static TaskHandle_t _http_task_handle = NULL;
static QueueHandle_t _music_queue = NULL;
static QueueHandle_t _http_queue = NULL;
static StaticRingbuffer_t static_ringbuffer;
static RingbufHandle_t _ringbuf;
static drmp3 mp3;
static bool _is_playing = false;

static size_t _file_on_read(void* pUserData, void* pBufferOut, size_t bytesToRead)
{
    return fread(pBufferOut, 1, bytesToRead, (FILE*)pUserData);
}

static size_t _http_on_read(void* pUserData, void* pBufferOut, size_t bytesToRead)
{
    size_t item_size = 0;
    uint8_t *buffp = (uint8_t *)xRingbufferReceive(_ringbuf, &item_size, pdMS_TO_TICKS(1000));
    if (buffp != NULL) {
        memcpy(pBufferOut, buffp, item_size);
        vRingbufferReturnItem(_ringbuf, buffp);
        return item_size;
    }
    return 0;
}

static drmp3_bool32 _on_seek(void* pUserData, int offset, drmp3_seek_origin origin)
{
    return 0;
}

void app_music_play(const char *sdcard_path, bool repeat, music_callback cb) {
    if (_app_task_handle == NULL) {
        OLOG_ERROR("app music not init");
        return;
    }
    music_info_t temp;
    memset(temp.music_path, '\0', sizeof(temp.music_path));
    strcpy(temp.music_path, sdcard_path);
    temp.repeat = repeat;
    temp.flag = 0;
    temp.cb = cb;
    xQueueSend(_music_queue, &temp, 0);
}

void app_music_play_online(const char* url, bool repeat, music_callback cb) {
    if (_app_task_handle == NULL) {
        OLOG_ERROR("app music not init");
        return;
    }
    music_info_t temp;
    memset(temp.music_path, '\0', sizeof(temp.music_path));
    strcpy(temp.music_path, url);
    temp.repeat = repeat;
    temp.flag = 1;
    temp.cb = cb;
    xQueueSend(_music_queue, &temp, 0);
}

void app_music_stop(void) {
    if (_app_task_handle == NULL) {
        OLOG_ERROR("app music not init");
        return;
    }
    music_info_t temp;
    temp.flag = 2;
    temp.cb = NULL;
    xQueueSend(_music_queue, &temp, 0);
}

static esp_err_t http_event_handler(esp_http_client_event_t *evt) {
    music_info_t music_info;
    if (xQueueReceive(_http_queue, &music_info, 0) == pdTRUE) {
            OLOG_WARN("http music close");
            esp_http_client_close(evt->client);
            xQueueSend(_http_queue, &music_info, 0);
            return ESP_FAIL;
    }
    switch (evt->event_id) {
        case HTTP_EVENT_ON_DATA:
            // OLOG_INFO("push %d", evt->data_len);
            xRingbufferSend(_ringbuf, evt->data, evt->data_len, portMAX_DELAY);
            break;
        default:
            break;
    }
    return ESP_OK;
}

static void reset_ringbuf(void) {
    uint8_t *buffp = NULL;
    size_t item_size = 0;
    while (1) {
        buffp = (uint8_t *)xRingbufferReceive(_ringbuf, &item_size, 0);
        if (buffp == NULL || item_size == 0) {
            return;
        }
        vRingbufferReturnItem(_ringbuf, buffp);
    } 
}

static void _http_music_task(void *param) {
    music_info_t music_info;
    while (1) {
        if (xQueueReceive(_http_queue, &music_info, portMAX_DELAY) == pdTRUE) {
            if (music_info.flag == 1) {
                OLOG_WARN("http music start");
                esp_http_client_config_t config = {
                    .url = music_info.music_path,
                    .method = HTTP_METHOD_GET,
                    .crt_bundle_attach = esp_crt_bundle_attach,
                };
                esp_http_client_handle_t client = esp_http_client_init(&config);
                esp_err_t err = esp_http_client_open(client, 0);
                if (err != ESP_OK) {
                    OLOG_ERROR("Failed to open HTTP connection: %s", esp_err_to_name(err));
                    esp_http_client_cleanup(client);
                    continue;
                }

                int content_length = esp_http_client_fetch_headers(client);
                if (content_length < 0) {
                    OLOG_ERROR("HTTP client fetch headers failed");
                    esp_http_client_cleanup(client);
                    continue;
                }
                
                reset_ringbuf();

                char buffer[1024];
                int data_read;
                while ((data_read = esp_http_client_read(client, buffer, sizeof(buffer))) > 0) {
                    if (uxQueueSpacesAvailable(_http_queue) < 10) {
                        OLOG_WARN("http music close");
                        esp_http_client_close(client);
                        break;
                    }
                    if (xRingbufferSend(_ringbuf, buffer, data_read, pdMS_TO_TICKS(1000)) != pdTRUE) {
                        OLOG_INFO("fail");
                        break;
                    }
                    // vTaskDelay(pdMS_TO_TICKS(3));
                }
                esp_http_client_cleanup(client);
                OLOG_WARN("http music end");
            } else if (music_info.flag == 2) {
                continue;
            } else if (music_info.flag == 0xFF) {
                _http_task_handle = NULL;
                vTaskDelete(NULL);
                return;
            }
        }
    }
}

static void _app_music_task(void) {
    music_info_t music_info;
    music_info_t music_info_backup;
    bool has_interrupt = false;

    while (1) {
        if (has_interrupt || xQueueReceive(_music_queue, &music_info, portMAX_DELAY) == pdTRUE) {
            music_info_t *music_info_p = &music_info;

            if (has_interrupt) {
                has_interrupt = false;
                music_info_p = &music_info_backup;
            }
            // OLOG_INFO (" music_info_p->flag %d", music_info_p->flag);

            if (music_info_p->flag == 2) {
                xQueueSend(_http_queue, music_info_p, 0);
                es8388_set_voice_mute(true);
                i2s_trx_stop();
                vTaskDelay(100);
                i2s_trx_start();
                continue;
            } else if (music_info_p->flag == 0xFF) {
                es8388_set_voice_mute(true);
                i2s_trx_stop();
                vTaskDelay(100);
                i2s_trx_start();
                _app_task_handle = NULL;
                vTaskDelete(NULL);
                return;
            } else if (music_info_p->flag == 1) {
                OLOG_WARN("Start play %s", music_info_p->music_path);
                bool valid = false;
                esp_http_client_config_t config = {
                    .url = music_info_p->music_path,
                    .crt_bundle_attach = esp_crt_bundle_attach,
                };
                esp_http_client_handle_t client = esp_http_client_init(&config);
                esp_err_t err = esp_http_client_open(client, 0);
                if (err == ESP_OK) {
                    valid = true;
                }
                esp_http_client_close(client);
                esp_http_client_cleanup(client);
                if (!valid) {
                    OLOG_INFO("Can't fetch %s", music_info_p->music_path);
                    continue;
                }
                
                es8388_set_voice_mute(false);
                _is_playing = true;
                
                do {
                    xQueueSend(_http_queue, music_info_p, 0);
                    vTaskDelay(pdMS_TO_TICKS(100));

                    drmp3_init(&mp3, _http_on_read, _on_seek, NULL, NULL);
                    drmp3_uint64 framesRead = 0;
                    drmp3_uint64 total = 0;
                    int count = 0;
                    do {
                        framesRead = drmp3_read_pcm_frames_s16(&mp3, DRMP3_COUNTOF(_pcm_buffer) / mp3.channels, _pcm_buffer);
                        if (framesRead == 0) {
                            break;
                        }
                        total += framesRead;
                        size_t bytes_written = framesRead * 2 * 2;
                        if (i2s_tx_write(_pcm_buffer, bytes_written) != bytes_written) {
                            OLOG_ERROR("i2s err");
                            break;
                        }
                        vTaskDelay(pdMS_TO_TICKS(1));
                        if (xQueueReceive(_music_queue, &music_info_backup, 0) == pdTRUE) {
                            OLOG_WARN("has_interrupt");
                            has_interrupt = true;
                            break;
                        }
                    } while(framesRead != 0);
                    drmp3_uninit(&mp3);
                } while (music_info_p->repeat && !has_interrupt);

                reset_ringbuf();
                es8388_set_voice_mute(true);
                i2s_trx_stop();
                vTaskDelay(100);
                i2s_trx_start();
                if (music_info_p->cb != NULL) {
                    music_info_p->cb();
                }

                OLOG_WARN("end...");
                _is_playing = false;

            } else if (music_info_p->flag == 0) {
                OLOG_WARN("Start play %s, %d", music_info_p->music_path, (uint32_t)time(NULL));
                es8388_set_voice_mute(false);
                FILE *f = fopen(music_info_p->music_path, "r");
                if (f == NULL) {
                    OLOG_INFO("Can't open %s", music_info_p->music_path);
                    continue;
                }
                _is_playing = true;

                do {
                    int res = drmp3_init(&mp3, _file_on_read, _on_seek, f, NULL);
                    drmp3_uint64 framesRead = 0;
                    drmp3_uint64 total = 0;
                    if (res == 0 || mp3.channels == 0) {
                        OLOG_WARN("%s has broken, %d, %d", music_info_p->music_path, res, mp3.channels);
                        break;
                    }
                    do {
                        framesRead = drmp3_read_pcm_frames_s16(&mp3, DRMP3_COUNTOF(_pcm_buffer) / mp3.channels, _pcm_buffer);
                        total += framesRead;
                        size_t bytes_written = framesRead * 2 * 2;
                        if (i2s_tx_write(_pcm_buffer, bytes_written) != bytes_written) {
                            OLOG_ERROR("i2s err");
                            break;
                        }
                        vTaskDelay(pdMS_TO_TICKS(1));
                        if (xQueueReceive(_music_queue, &music_info_backup, 0) == pdTRUE) {
                            OLOG_WARN("has_interrupt");
                            has_interrupt = true;
                            break;
                        }
                    } while(framesRead != 0);
                    drmp3_uninit(&mp3);
                    fseek(f, 0, SEEK_SET);
                } while (music_info_p->repeat && !has_interrupt);

                fclose(f);
                es8388_set_voice_mute(true);
                i2s_trx_stop();
                vTaskDelay(100);
                i2s_trx_start();
                if (music_info_p->cb != NULL) {
                    music_info_p->cb();
                }

                OLOG_WARN("end...");
                _is_playing = false;
            }
        }

        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

uint8_t *rx_buffer = NULL;
uint32_t rx_buffer_len = 0;

static TaskHandle_t recode_task_handle = NULL;
static void record_task(void *param) {
    TickType_t start_time = xTaskGetTickCount();
    while ((xTaskGetTickCount() - start_time) < 5*1000) {
        rx_buffer_len += i2s_rx_read(rx_buffer+rx_buffer_len , 256);
        if (rx_buffer_len > 1*1024*1024 - 256) {
            printf("record error reason: run out of memory\n");
            rx_buffer_len = 0;
            break;
        }
    }

    printf("record done\n");

    i2s_trx_stop();
    vTaskDelay(100);
    i2s_trx_start();

    recode_task_handle = NULL;
    vTaskDelete(NULL);
}

void record_start(void) {
    if (rx_buffer == NULL) {
        rx_buffer = (uint8_t *)heap_caps_malloc(1*1024*1024 , MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    memset(rx_buffer,0,1*1024*1024);
    if(recode_task_handle == NULL)
        xTaskCreate(record_task,"record_task",4*1024,NULL,7,&recode_task_handle);
}

static TaskHandle_t recode_play_task_handle = NULL;
static void record_play_task(void *param) {
    const uint8_t *tx_buffer = rx_buffer;
    uint32_t tx_offset = 0;

    es8388_set_voice_mute(false);

    while (rx_buffer_len != 0)
    {
        if (rx_buffer_len > 256) {
            if(i2s_tx_write(tx_buffer + tx_offset, 256) != 256) {
                printf("tx trans error\n");
                break;
            }
            tx_offset += 256;
            rx_buffer_len -= 256;
        }else {
            if(i2s_tx_write(tx_buffer + tx_offset, rx_buffer_len) != rx_buffer_len) {
                printf("tx trans error\n");
                break;
            }
            tx_buffer += rx_buffer_len;
            rx_buffer_len -= rx_buffer_len;
        }
    }

    printf("play record done\n");
    
    i2s_trx_stop();
    vTaskDelay(100);
    i2s_trx_start();
    es8388_set_voice_mute(true);

    recode_play_task_handle = NULL;
    vTaskDelete(NULL);
}

void record_play(void) {
    if (rx_buffer_len == 0) {
        return;
    }
    if (recode_play_task_handle == NULL)
    {
        xTaskCreate(record_play_task,"record_play_task",4*1024,NULL,7,&recode_play_task_handle);
    }
}

static TaskHandle_t factory_audio_handle = NULL;
static void factory_audio_task(void *param) {
    es8388_spkvol_set(25);
    app_music_play("/sdcard/music/meditation/Breathing.mp3", false, NULL);
    vTaskDelay(pdMS_TO_TICKS(100));

    if (rx_buffer == NULL) {
        rx_buffer = (uint8_t *)heap_caps_malloc(1*1024*1024 , MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    memset(rx_buffer,0,1*1024*1024);
    TickType_t start_time = xTaskGetTickCount();
    while ((xTaskGetTickCount() - start_time) < 5*1000) {
        rx_buffer_len += i2s_rx_read(rx_buffer+rx_buffer_len , 256);
        if (rx_buffer_len > 1*1024*1024 - 256) {
            printf("record error reason: run out of memory\n");
            rx_buffer_len = 0;
            break;
        }
    }
    printf("record done\n");
    app_music_stop();

    // while (eTaskGetState(_app_task_handle) != eSuspended) {
    //     vTaskDelay(pdMS_TO_TICKS(10));
    // }
    vTaskDelay(pdMS_TO_TICKS(1000));

    const uint8_t *tx_buffer = rx_buffer;
    uint32_t tx_offset = 0;
    es8388_set_voice_mute(false);
    while (rx_buffer_len != 0)
    {
        if (rx_buffer_len > 256) {
            if(i2s_tx_write(tx_buffer + tx_offset, 256) != 256) {
                printf("tx trans error\n");
                break;
            }
            tx_offset += 256;
            rx_buffer_len -= 256;
        }else {
            if(i2s_tx_write(tx_buffer + tx_offset, rx_buffer_len) != rx_buffer_len) {
                printf("tx trans error\n");
                break;
            }
            tx_buffer += rx_buffer_len;
            rx_buffer_len -= rx_buffer_len;
        }
    }
    printf("play record done\n");
    es8388_spkvol_set(15);
    
    i2s_trx_stop();
    vTaskDelay(100);
    i2s_trx_start();
    es8388_set_voice_mute(true);


    factory_audio_handle = NULL;
    vTaskDelete(NULL);
}

void factory_audio_test(void){
    if (recode_play_task_handle == NULL)
    {
        xTaskCreate(factory_audio_task,"factory_audio_task",4*1024,NULL,7,&factory_audio_handle);
    }
}

void app_music_init() {
    uint8_t value = 0;
    int len = 0;
    if (get_user_data_by_key("volume", &value, &len) == ESP_OK) {
        OLOG_INFO("volume %d", value);
        es8388_spkvol_set(value);
    } else {
        OLOG_INFO("volume default %d", MUSIC_VOLUME_DEFAULT);   // default
        es8388_spkvol_set(MUSIC_VOLUME_DEFAULT);
    }

    if (_music_queue == NULL) {
        _music_queue = xQueueCreate(10, sizeof(music_info_t));
    }
    if (_http_queue == NULL) {
        _http_queue = xQueueCreate(10, sizeof(music_info_t));
    }

    _ringbuf = xRingbufferCreateStatic(sizeof(_rb_buff), RINGBUF_TYPE_NOSPLIT, _rb_buff, &static_ringbuffer);
    if (_ringbuf == NULL) {
        OLOG_ERROR("ringbuf fail");
        return;
    }

    if (_app_task_handle == NULL) {
        const int app_task_size = 1024 * 20;
        StackType_t *task_stack = heap_caps_malloc(app_task_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        StaticTask_t *task_tcb = heap_caps_malloc(sizeof(StaticTask_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        _app_task_handle = xTaskCreateStaticPinnedToCore(_app_music_task, "app_music", app_task_size, NULL, 10, task_stack, task_tcb, 0);
        if (_app_task_handle == NULL) {
            OLOG_ERROR("app_music_init fail");
            return;
        }
    }
    if (_http_task_handle == NULL) {
        const int play_task_size = 1024 * 6;
        StackType_t *task_stack = heap_caps_malloc(play_task_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        StaticTask_t *task_tcb = heap_caps_malloc(sizeof(StaticTask_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        _http_task_handle = xTaskCreateStaticPinnedToCore(_http_music_task, "play_music", play_task_size, NULL, 12, task_stack, task_tcb, 0);
        if (_http_task_handle == NULL) {
            OLOG_ERROR("app_music_init fail");
            return;
        }
    }

    OLOG_INFO("app_music_init succ");
}

void app_music_deinit(void) {
    if (_app_task_handle == NULL) {
        OLOG_INFO("app music not init");
        return;
    }
    music_info_t temp;
    temp.flag = 0xFF;
    xQueueSend(_music_queue, &temp, 0);
    xQueueSend(_http_queue, &temp, 0);
}

bool is_playing_music(void) {
    return _is_playing;
}
