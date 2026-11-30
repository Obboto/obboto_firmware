#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

#include "app_drop.h"
#include "app_scene.h"
#include "app_ui.h"
#include "app_music.h"
#include "logo_led.h"
#include "olog.h"



#define MSG_LIST_LEN_MAX 3

static QueueHandle_t drop_msg_queue = NULL;
static drop_msg_t msg_list[MSG_LIST_LEN_MAX] = {0};

void app_drop_msg_init(void) {
    drop_msg_queue = drop_msg_queue == NULL ? xQueueCreate(MSG_LIST_LEN_MAX, sizeof(drop_msg_t)) : drop_msg_queue;
}

bool app_add_drop_msg(const char *msg_id , const char *gif_path , const char *music_path) {
    if (uxQueueSpacesAvailable(drop_msg_queue) == 0){
        OLOG_WARN("drop msg list is full can not add more msg");
        return false;
    }else{
        drop_msg_t temp = {0};
        if(msg_id != NULL) strcpy(temp.msg_id,msg_id);
        if(gif_path != NULL) strcpy(temp.gif_path,gif_path);
        if(music_path != NULL) strcpy(temp.music_path,music_path);
        if(xQueueSend(drop_msg_queue,&temp,pdMS_TO_TICKS(10)) == pdTRUE) {
            extern void app_hmi_set_interactive(uint8_t state);
            app_hmi_set_interactive(0);
            set_in_scene(scene_drop);
            return true;
        }else{
            OLOG_ERROR("drop_msg_queue send msg faild");
            return false;
        }
    }
}

static void show_drop_msg_task(void *param) {
    TaskHandle_t *self_handle = (TaskHandle_t *)param;
    drop_msg_t temp = {0};
    while (xQueueReceive(drop_msg_queue,&temp,pdMS_TO_TICKS(10)) == pdTRUE) {
        if(temp.gif_path != NULL) ui_show_gif(temp.gif_path,false,NULL);
        if (temp.music_path != NULL) app_music_play(temp.music_path,false,NULL);
        vTaskDelay(pdMS_TO_TICKS(100));
        if(in_which_scene().front_mode != scene_none) {//when device enter scene should not show scene anymore
            goto CLEAN;
        }
        while (is_showing_gif() == true || is_playing_music() == true) {
            vTaskDelay(pdMS_TO_TICKS(10));
        }
        memset(&temp,0,sizeof(drop_msg_t));
    }
    exit_bg_scene(scene_drop);
    OLOG_INFO("show drop msg done");
CLEAN:
    extern void app_hmi_set_interactive(uint8_t state);
    app_hmi_set_interactive(1);
    OLOG_INFO("exit drop msg task");
    *self_handle = NULL;
    vTaskDelete(NULL);
}

void app_show_drop_msg(void){
    static TaskHandle_t show_drop_task_handle = NULL;
    scene_mode_t device_mode = in_which_scene();
    if (device_mode.front_mode == scene_none && device_mode.background_mode[0] != scene_drop) {
        OLOG_INFO("msg box is empty or device is in scene now not allow show drop msg");
        return;
    }
    
    if (show_drop_task_handle == NULL) {
        if(xTaskCreate(show_drop_msg_task, "show_drop_msg_task", 4*1024, &show_drop_task_handle, 7, &show_drop_task_handle) == pdPASS){
            OLOG_INFO("begin show drop msg");
        }else{
            OLOG_ERROR("create show drop task faild");
        }
    }
}
