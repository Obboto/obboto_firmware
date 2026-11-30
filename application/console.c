#include "esp_console.h"
#include "console.h"
#include "system_manage.h"
#include "obboto_bsp_config.h"
#include "app_ota.h"
#include <string.h>
#include "app_ui.h"
#include "ws2812.h"
#include "es8388.h"
#include <time.h>
#include "app_music.h"
#include "file_download.h"
#include "app_crontab.h"
#include "olog.h"
#include "hammer.h"
#include "app_scene.h"
#include "esp_heap_caps.h"
#include "app_drop.h"
#include "obboto_bsp_config.h"

#include "alarm_interface.h"

static int factory_config(int argc, char **argv) {
    if (argc == 1) {
        printf("Backend endpoint: %s\n",
               get_server_url()[0] ? "configured" : "unset");
    } else if (argc == 2){
        set_factory_config(argv[1], strlen(argv[1]));
    }
    return 0;
}

static int version(int argc, char **argv) {
    printf("Obboto firmware version: %s\n", get_fw_version());
    return 0;
}

static int reboot(int argc, char **argv) {
    ui_clear();
    vTaskDelay(pdMS_TO_TICKS(100));
    esp_restart();
    return 0;
}

static int otastart(int argc, char **argv) {
    if (argc == 2) {
        printf("Requesting a firmware update\n");
        app_ota_start(argv[1]);
        return 0;
    }
    return -1;
}

static int blufiopen(int argc, char **argv) {
    extern esp_err_t app_blufi_open(void);
    app_blufi_open();
    return 0;
}

// static int ledshow(int argc, char **argv) {
//     // if (argc != 3) {
//     //     return -1;
//     // }
//     // uint8_t *buff = malloc(LED_NUMBERS * 3);
//     // int start = atoi(argv[1]);
//     // int end = atoi(argv[2]);
//     // if (start > LED_NUMBERS || start < 0 || end > LED_NUMBERS || end < 0 ) {
//     //     printf("error %d, %d\n", start, end);
//     //     return -2;
//     // }
//     // memset(buff, 0, LED_NUMBERS * 3);
//     // for (int i = start; i <= end; i++) {
//     //     buff[i * 3] = 5; // g
//     //     buff[i * 3 + 1] = 0; // r
//     //     buff[i * 3 + 2] = 0; // b
//     // }

//     // show_img_buf(buff);
//     // free(buff);
//     return 0;
// }

static int reset(int argc, char **argv) {
    extern void reset_handler(void);
    reset_handler();
    return 0;
}

// gifshow /sdcard/action/start/8.gif 1
static int gifshow(int argc, char **argv) {
    bool repeat = false;
    if (argc >= 2) {
        if (argc >= 3) {
            repeat = true;
        }
        ui_show_gif(argv[1], repeat, CLEAR_AFTER_SHOW);
    }
    return 0;
}

// musicplay /sdcard/MUSIC/daoxiang.mp3
static int musicplay(int argc, char **argv) {
    bool repeat = false;
    if (argc >= 2) {
        if (argc >= 3) {
            repeat = true;
        }
        if (argv[1][0] == '/') {
            app_music_play(argv[1], repeat, NULL);
        } else {
            app_music_play_online(argv[1], repeat, NULL);
        }
    }
    return 0;
}

static int date(int argc, char **argv) {
    time_t tt;
    time(&tt);
    struct tm *info = localtime(&tt);
    printf("%s\n", asctime(info));
    return 0;
}

static int brightness(int argc, char **argv) {
    if (argc >= 2) {
        uint8_t vv = atoi(argv[1]);
        ws2812_screen_set_brightness((uint8_t)vv);
        ws2812_logo_set_brightness((uint8_t)vv);
        set_user_data_by_key("brightness", &vv, sizeof(vv));
    }
    return 0;
}

static int volume(int argc, char **argv) {
    if (argc >= 2) {
        uint8_t vv = atoi(argv[1]);
        es8388_spkvol_set((uint8_t)vv);
        set_user_data_by_key("volume", &vv, sizeof(vv));
    }
    return 0;
}

static int download(int argc, char **argv) {
    download_info_t info = {0};

    if (argc >= 4) {
        strcpy(info.src_url, argv[1]);
        strcpy(info.dest_path, argv[2]);
        hex_string_to_hex_data(argv[3], info.src_md5);
        
        info.is_binary = true;
        info.force = true;

        file_download_by_info(&info);
    }
    return 0;
}

static int freeram(int argc, char **argv) {
    multi_heap_info_t info_internal;
    heap_caps_get_info(&info_internal, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);

    ESP_LOGI("test", "Internal Total: %d", info_internal.total_allocated_bytes + info_internal.total_free_bytes);
    ESP_LOGI("test", "Internal Allocated: %d", info_internal.total_allocated_bytes);
    ESP_LOGI("test", "Internal Free: %d", info_internal.total_free_bytes);

    //psram
    heap_caps_get_info(&info_internal, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);

    ESP_LOGI("test", "PSRAM Total: %d", info_internal.total_allocated_bytes + info_internal.total_free_bytes);
    ESP_LOGI("test", "PSRAM Allocated: %d", info_internal.total_allocated_bytes);
    ESP_LOGI("test", "PSRAM Free: %d", info_internal.total_free_bytes);

    return 0;
}

static void print_all_rtos_tasks(void)
{
    char *task_list_buffer = pvPortMalloc(1024);
    if (task_list_buffer == NULL) {
        ESP_LOGE("RTOS_TASK_INFO", "Failed to allocate memory for task list buffer");
        return;
    }

    // Print the task list header
    ESP_LOGI("RTOS_TASK_INFO", "Task Name\tStatus\tPrio\tHWM\tTask Num\tCore");

    // Get all task information as ASCII text
    vTaskList(task_list_buffer);

    // Print the task information
    ESP_LOGI("RTOS_TASK_INFO", "\n%s", task_list_buffer);

    vPortFree(task_list_buffer);
}

static int get_resource_version(int argc, char **argv)
{
    printf("%s\n", get_http_version());
    return 0;
}

static int set_resource_version(int argc, char **argv){
    if (argc != 2)
    {
        printf("get_resource_version argc != 2\n");
        return -1;
    }
    char resource_version[20] = {0};
    snprintf(resource_version, sizeof(resource_version), "%s", argv[1]);
    resource_version[19] = 0;
    set_http_version(resource_version);
    return 0;
}

static int change_boot_partition(int argc, char **argv){
    if (argc != 2)
    {
        printf("change_boot_partition argc != 2\n");
        return -1;
    }
    if (strcmp(argv[1], "factory") == 0)
    {
        boot_form_factory();
    }
    else if (strcmp(argv[1], "ota0") == 0)
    {
        boot_form_ota0();
    }
    return 0;
}

static int pir_test_func(int argc, char **argv){
    if (argc != 2)
    {
        printf("pir_test_fun argc != 2\n");
        return -1;
    }
    if (strcmp(argv[1], "1") == 0)
    {
        send_pir_mqtt_message(2,1,0,0);
    }
    else if (strcmp(argv[1], "2") == 0)
    {
        send_pir_mqtt_message(2,0,1,0);
    }
    else if (strcmp(argv[1], "3") == 0)
    {
        send_pir_mqtt_message(2,1,1,0);
    }
    return 0;
}

static int set_pir_sensitive(int argc, char **argv){
    if (argc != 3)
    {
        printf("pir_set_level argc != 3\n");
        return -1;
    }

    pir_adj_sensitive(atoi(argv[1]),atoi(argv[2]));
    return 0;
}

static int sd_check(int argc, char **argv) {
    // extern int check_fatfs_space(const char *path);
    // check_fatfs_space("/sdcard");
    extern void file_manerager_task(void *param);
    file_manerager_task(NULL);
    return 0;
}

static int add_drop(int argc, char **argv) {
    if (argc != 2)
    {
        printf("pir_test_fun argc != 2\n");
        return -1;
    }
    if (strcmp(argv[1], "0") == 0)
    {
        app_add_drop_msg("1231242134","/sdcard/cartoon/fun/BicepFlex.gif",NULL);
    }else if (strcmp(argv[1], "1") == 0)
    {
        app_add_drop_msg("1231242134","/sdcard/cartoon/fun/BicepFlex.gif","/sdcard/music/sleep/sleep_Fading.mp3");
    }else if (strcmp(argv[1], "2") == 0)
    {
        app_add_drop_msg("1231242134",NULL,"/sdcard/music/sleep/sleep_Fading.mp3");
    }
    return 0;
}

static int filedelete(int argc, char **argv) {
    char path[256] = {0};

    if (argc >= 2) {
        strcpy(path, argv[1]);
        file_delete_by_path(path);
    }
    return 0;
}

static int singaldownload(int argc, char **argv) {\
    if (argc >= 4) {
        download_single_resource(argv[2], argv[1], NULL, NULL, false);
    }
    return 0;
}

static int sdcardformat(int argc, char **argv) {
    close_other_mode();//Simulate a high-temperature shutdown of file reads
    sdcard_format();
    return 0;
} 


#include "esp_vfs_fat.h"
#include "dirent.h"


static int getfileinfo(int argc, char **argv) {
    FF_DIR dir;
    FILINFO fno;

    // if (argc == 2) {
    //     FILINFO fno;
    //     FRESULT fr = f_stat(argv[1], &fno);
    //     if (fr == FR_OK) {
    //         printf("File size: %lu bytes\n", (unsigned long)fno.fsize);
    //         printf("Date: %u/%u/%u\n", 
    //             (fno.fdate >> 9) + 1980,   // Year
    //             (fno.fdate >> 5) & 15,     // Month
    //             fno.fdate & 31);           // Day
    //         printf("Time: %u:%u:%u\n",
    //             fno.ftime >> 11,           // Hour
    //             (fno.ftime >> 5) & 63,     // Minute
    //             (fno.ftime & 31) * 2);     // Seconds (2-second resolution)
    //             return 0;
    //     }else{
    //         printf("file reason : %d\n",fr);
    //     }

    // }
    // return -1;

    if (argc == 2) {
        FRESULT result = f_opendir(&dir,argv[1]);
        if (result == FR_OK) {

            while ((result = f_readdir(&dir,&fno)) == FR_OK && fno.fname != NULL && fno.fname[0] != 0) {
                printf("Name:%s,D:%d,T:%d,%d B\n",fno.fname,fno.fdate,fno.ftime,fno.fsize);
            }
            f_closedir(&dir);
            return 0;
        }
    }
    return -1;
}

static int getfileindexlist(int argc, char **argv) {
    extern void print_file_index_list(void);
    print_file_index_list();
    return 0;
}

static int nvstest(int argc, char **argv) {
    device_info_t *dev_info = get_device_info();
    printf("deviceId: %s\n", dev_info->device_id);
    return 0;
}

static int ntctest(int argc, char **argv) {
    extern esp_err_t ntc_get_temperature(float* temperature);
    float temp = -1;
    ntc_get_temperature(&temp);
    printf("ntc_test:%.2f\n",temp);
    return 0;
}

static int record(int argc, char **argv) {
    extern void record_start(void);
    record_start();
    return 0;
}

static int recordplay(int argc, char **argv) {
    extern void record_play(void);
    record_play();
    return 0;
}

static int factoryaudio(int argc, char **argv) {
    extern void factory_audio_test(void);
    factory_audio_test();
    return 0;
}

static int factoryfpc(int argc, char **argv) {
    extern void ws2812_screen_clear(uint8_t color[3]);
    uint8_t color[3] = {255, 0, 0};
    ws2812_screen_clear(color);
    vTaskDelay(3*1000);
    color[0] = 0;
    color[1] = 255;
    ws2812_screen_clear(color);
    vTaskDelay(3*1000);
    color[1] = 0;
    color[2] = 255;
    ws2812_screen_clear(color);
    vTaskDelay(3*1000);
    color[2] = 0;
    ws2812_screen_clear(color);
    return 0;
}

static int showtime(int argc, char **argv) {
    OLOG_INFO("");  
    return 0;
}

static int settime(int argc, char **argv) {
    if (argc == 2) {
        // Set the system time
        struct timeval tv = {0};
        tv.tv_sec = atoi(argv[1]);
        settimeofday(&tv, NULL);
        OLOG_INFO("设置系统时间：%lld", (long long)tv.tv_sec);  
        return 0;
    }
    return -1;
}

static int settimezone(int argc, char **argv) {
    if (argc == 2) {
        extern void set_system_time(time_t timestamp_ms, const char *timezone);
        time_t now;
        time(&now);

        set_system_time(now,argv[1]);
        return 0;
    }
    return -1;
}

static int addalarm(int argc, char **argv) {
    // extern bool add_alarm(int pre_trigger_time_min , int trigger_time_min);
    if (argc == 2) {
        add_alarm(-1,atoi(argv[1]));
        return 0;
    }else if (argc == 3)
    {
        add_alarm(atoi(argv[1]),atoi(argv[2]));
        return 0;
    }
    
    return -1;
}

static int showalarm(int argc, char **argv) {
    show_alarm();    
    return 0;
}

esp_err_t console_init(int baud_rate) {
#define _CHECK_RESULT_OR_RETURN(value, expect, last_words) do { \
    if (value != expect) { \
        OLOG_ERROR("%s", last_words); \
        return value; \
    } \
} while(0)

    esp_console_repl_t *repl = NULL;
    esp_err_t ret;
    esp_console_repl_config_t repl_config = {
        .max_history_len = 5,             \
        .history_save_path = NULL,        \
        .task_stack_size = 4096,          \
        .task_priority = 2,               \
        .task_core_id = 0,                \
        .prompt = "obboto>",              \
        .max_cmdline_length = 512,        \
    };

    esp_console_register_help_command();

    esp_console_dev_uart_config_t hw_config = {
        .channel = 0,         \
        .baud_rate = baud_rate,  \
        .tx_gpio_num = DEBUG_UART_TX,    \
        .rx_gpio_num = DEBUG_UART_RX,    \
    };
    ret = esp_console_new_repl_uart(&hw_config, &repl_config, &repl);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "console init fail");

    ret = esp_console_start_repl(repl);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "console init fail");

    const esp_console_cmd_t cmd = {
        .command = "version",
        .help = "Get version of firmware",
        .hint = NULL,
        .func = &version,
    };
    ret = esp_console_cmd_register(&cmd);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add version cmd fail");

    const esp_console_cmd_t cmd_factory_config = {
        .command = "factory_config",
        .help = "factory_config",
        .hint = NULL,
        .func = &factory_config,
    };
    ret = esp_console_cmd_register(&cmd_factory_config);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add factory_config cmd fail");

    const esp_console_cmd_t cmd_reboot = {
        .command = "reboot",
        .help = "Reboot device",
        .hint = NULL,
        .func = &reboot,
    };
    ret = esp_console_cmd_register(&cmd_reboot);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add reboot cmd fail");

    const esp_console_cmd_t cmd_otastart = {
        .command = "otastart",
        .help = "Start ota task\nUsage: otastart <URL>",
        .hint = NULL,
        .func = &otastart,
    };
    ret = esp_console_cmd_register(&cmd_otastart);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add cmd_otastart cmd fail");

    // const esp_console_cmd_t cmd_ledshow = {
    //     .command = "ledshow",
    //     .help = "ledshow",
    //     .hint = NULL,
    //     .func = &ledshow,
    // };
    // ret = esp_console_cmd_register(&cmd_ledshow);
    // _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add cmd_ledshow cmd fail");

    const esp_console_cmd_t cmd_reset = {
        .command = "reset",
        .help = "Reset device",
        .hint = NULL,
        .func = &reset,
    };
    ret = esp_console_cmd_register(&cmd_reset);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add reset cmd fail");
    
    const esp_console_cmd_t cmd_gifshow = {
        .command = "gifshow",
        .help = "gifshow",
        .hint = NULL,
        .func = &gifshow,
    };
    ret = esp_console_cmd_register(&cmd_gifshow);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add gifshow cmd fail");

    const esp_console_cmd_t cmd_blufiopen = {
        .command = "blufiopen",
        .help = "blufiopen",
        .hint = NULL,
        .func = &blufiopen,
    };
    ret = esp_console_cmd_register(&cmd_blufiopen);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add blufiopen cmd fail");

    const esp_console_cmd_t cmd_date = {
        .command = "date",
        .help = "date",
        .hint = NULL,
        .func = &date,
    };
    ret = esp_console_cmd_register(&cmd_date);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add date cmd fail");

    const esp_console_cmd_t cmd_brightness = {
        .command = "brightness",
        .help = "brightness",
        .hint = NULL,
        .func = &brightness,
    };
    ret = esp_console_cmd_register(&cmd_brightness);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add brightness cmd fail");

    const esp_console_cmd_t cmd_volume = {
        .command = "volume",
        .help = "volume",
        .hint = NULL,
        .func = &volume,
    };
    ret = esp_console_cmd_register(&cmd_volume);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add volume cmd fail");

    const esp_console_cmd_t cmd_musicplay = {
        .command = "musicplay",
        .help = "musicplay",
        .hint = NULL,
        .func = &musicplay,
    };
    ret = esp_console_cmd_register(&cmd_musicplay);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add musicplay cmd fail");

    const esp_console_cmd_t cmd_download = {
        .command = "download",
        .help = "download <from> <dect> <md5>",
        .hint = NULL,
        .func = &download,
    };
    ret = esp_console_cmd_register(&cmd_download);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add download cmd fail");

    const esp_console_cmd_t cmd_freeram = {
        .command = "freeram",
        .help = "freeram",
        .hint = NULL,
        .func = &freeram,
    };
    ret = esp_console_cmd_register(&cmd_freeram);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add cmd_freeram cmd fail");

    const esp_console_cmd_t cmd_tasklist = {
        .command = "tasklist",
        .help = "tasklist",
        .hint = NULL,
        .func = &print_all_rtos_tasks,
    };
    ret = esp_console_cmd_register(&cmd_tasklist);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add cmd_tasklist cmd fail");

    const esp_console_cmd_t cmd_get_resource_version = {
        .command = "getresourceversion",
        .help = "get resource version",
        .hint = NULL,
        .func = &get_resource_version,
    };
    ret = esp_console_cmd_register(&cmd_get_resource_version);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add cmd_get_resource_version cmd fail");

    const esp_console_cmd_t cmd_set_resource_version = {
        .command = "setresourceversion",
        .help = "set resource version",
        .hint = NULL,
        .func = &set_resource_version,
    };
    ret = esp_console_cmd_register(&cmd_set_resource_version);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add cmd_set_resource_version cmd fail");

    const esp_console_cmd_t cmd_change_boot_partition = {
        .command = "changebootpartition",
        .help = "change boot partition",
        .hint = NULL,
        .func = &change_boot_partition
    };
    ret = esp_console_cmd_register(&cmd_change_boot_partition);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add cmd_change_boot_partition cmd fail");

    const esp_console_cmd_t cmd_icon_show = {
        .command = "iconshow",
        .help = "",
        .hint = NULL,
        .func = &ui_show_info_date,
    };
    ret = esp_console_cmd_register(&cmd_icon_show);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add cmd_icon_show cmd fail");

    const esp_console_cmd_t cmd_pir_test = {
        .command = "pirtest",
        .help = "",
        .hint = NULL,
        .func = &pir_test_func,
    };
    ret = esp_console_cmd_register(&cmd_pir_test);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add cmd_pir_test cmd fail");

    const esp_console_cmd_t cmd_pir_adj = {
        .command = "setpirsensitive",
        .help = "",
        .hint = NULL,
        .func = &set_pir_sensitive,
    };
    ret = esp_console_cmd_register(&cmd_pir_adj);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add cmd_pir_adj cmd fail");

    const esp_console_cmd_t cmd_sd_check = {
        .command = "sdcheck",
        .help = "",
        .hint = NULL,
        .func = sd_check,
    };
    ret = esp_console_cmd_register(&cmd_sd_check);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add cmd_sd_check cmd fail");

    const esp_console_cmd_t cmd_add_drop = {
        .command = "adddrop",
        .help = "",
        .hint = NULL,
        .func = add_drop,
    };
    ret = esp_console_cmd_register(&cmd_add_drop);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add cmd_add_drop cmd fail");

    const esp_console_cmd_t cmd_filedelete = {
        .command = "filedelete",
        .help = "filedelete <dir>",
        .hint = NULL,
        .func = &filedelete,
    };
    ret = esp_console_cmd_register(&cmd_filedelete);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add delete cmd fail");

    const esp_console_cmd_t cmd_singal_download = {
        .command = "singaldownload",
        .help = "singaldownload <from> <dect> <md5>",
        .hint = NULL,
        .func = &singaldownload,
    };
    ret = esp_console_cmd_register(&cmd_singal_download);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add cmd_singal_download cmd fail");

    const esp_console_cmd_t cmd_sdcardformat = {
        .command = "sdcardformat",
        .help = "format sdcard then remount it",
        .hint = NULL,
        .func = &sdcardformat,
    };
    ret = esp_console_cmd_register(&cmd_sdcardformat);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add sdcardformat cmd fail");


    const esp_console_cmd_t cmd_fileinfo = {
        .command = "fileinfo",
        .help = "get file info",
        .hint = NULL,
        .func = &getfileinfo,
    };
    ret = esp_console_cmd_register(&cmd_fileinfo);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add cmd_fileinfo cmd fail");

    const esp_console_cmd_t cmd_fileindexlist = {
        .command = "fileindexlist",
        .help = "get file index list",
        .hint = NULL,
        .func = &getfileindexlist,
    };
    ret = esp_console_cmd_register(&cmd_fileindexlist);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add cmd_fileindexlist cmd fail");

    const esp_console_cmd_t cmd_nvs_test = {
        .command = "nvs_test",
        .help = "nvs test interface",
        .hint = NULL,
        .func = &nvstest,
    };
    ret = esp_console_cmd_register(&cmd_nvs_test);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add cmd_nvs_test cmd fail");

    const esp_console_cmd_t cmd_ntc_test = {
        .command = "ntc_test",
        .help = "ntc test interface",
        .hint = NULL,
        .func = &ntctest,
    };
    ret = esp_console_cmd_register(&cmd_ntc_test);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add cmd_ntc_test cmd fail");

    const esp_console_cmd_t cmd_record_test = {
        .command = "record",
        .help = "start record",
        .hint = NULL,
        .func = &record,
    };
    ret = esp_console_cmd_register(&cmd_record_test);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add cmd_record_test cmd fail");

    const esp_console_cmd_t cmd_recordplay_test = {
        .command = "recordplay",
        .help = "start play record",
        .hint = NULL,
        .func = &recordplay,
    };
    ret = esp_console_cmd_register(&cmd_recordplay_test);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add cmd_recordplay_test cmd fail");

    const esp_console_cmd_t cmd_factory_audio_test = {
        .command = "factoryaudio",
        .help = "start factory audio test",
        .hint = NULL,
        .func = &factoryaudio,
    };
    ret = esp_console_cmd_register(&cmd_factory_audio_test);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add cmd_factory_audio_test cmd fail");

    const esp_console_cmd_t cmd_factory_fpc_test = {
        .command = "factoryfpc",
        .help = "start factory audio test",
        .hint = NULL,
        .func = &factoryfpc,
    };
    ret = esp_console_cmd_register(&cmd_factory_fpc_test);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add cmd_factory_fpc_test cmd fail");

    const esp_console_cmd_t cmd_show_time_dev = {
        .command = "showtime",
        .help = "output an empty log to show time",
        .hint = NULL,
        .func = &showtime,
    };
    ret = esp_console_cmd_register(&cmd_show_time_dev);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add cmd_show_time_dev cmd fail");

    const esp_console_cmd_t cmd_set_time_dev = {
        .command = "settime",
        .help = "set sys time to target timestamp",
        .hint = NULL,
        .func = &settime,
    };
    ret = esp_console_cmd_register(&cmd_set_time_dev);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add cmd_set_time_dev cmd fail");

    const esp_console_cmd_t cmd_set_timezone_test = {
        .command = "settimezone",
        .help = "",
        .hint = NULL,
        .func = &settimezone,
    };
    ret = esp_console_cmd_register(&cmd_set_timezone_test);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add cmd_set_timezone_test cmd fail");

    const esp_console_cmd_t cmd_add_alarm_dev = {
        .command = "addalarm",
        .help = "",
        .hint = NULL,
        .func = &addalarm,
    };
    ret = esp_console_cmd_register(&cmd_add_alarm_dev);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add cmd_add_alarm_dev cmd fail");

    const esp_console_cmd_t cmd_show_alarm_dev = {
        .command = "showalarm",
        .help = "",
        .hint = NULL,
        .func = &showalarm,
    };
    ret = esp_console_cmd_register(&cmd_show_alarm_dev);
    _CHECK_RESULT_OR_RETURN(ret, ESP_OK, "add cmd_show_alarm_dev cmd fail");

    OLOG_INFO("Console command init successful");
    return ESP_OK;
}