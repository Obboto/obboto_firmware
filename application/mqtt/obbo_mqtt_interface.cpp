#include "obbo_mqtt_interface.h"

#include <memory>

#include <sys/time.h>
#include "esp_log.h"
#include "cJSON.h"

#include "hammer.h"
#include "olog.h"
#include "system_manage.h"
#include "update_token.h"
#include "file_mangement.h"
#include "file_download.h"

#include "logo_led.h"
#include "ws2812.h"
#include "es8388.h"

#include "app_ota.h"
#include "app_music.h"
#include "app_timer.h"
#include "app_ui.h"
#include "app_scene.h"
#include "app_show_time.h"
#include "alarm_interface.h"
#include "app_ui_music.h"

#include "obbo_mqtt_manager.h"
#include "mqtt_topic.h"

extern "C" {
// Callback function type
// typedef void (*mqtt_instruct_cb_t)(void);
// static mqtt_instruct_cb_t mqtt_instruct_callback = NULL;

//TODO: The local time is inaccurate
//The msg_id is not a timestamp on some topics
static int calculate_net_delay_ms(const char *server_time) {
    time_t now;
    struct timeval tv;

    gettimeofday(&tv, NULL); // Seconds plus microseconds
    long long local_time_ms = (long long)tv.tv_sec * 1000 + tv.tv_usec / 1000;

    char *endptr;
    long long server_time_ms = strtoll(server_time, &endptr, 10);
    if (*endptr != '\0') {
        OLOG_INFO("%s转换失败：输入字符串不是一个有效的整数。\n",server_time);
        return 0;
    }
    OLOG_INFO("local_time:%lld network_time:%lld",local_time_ms,server_time_ms);
    OLOG_INFO("network dalay time:%lld",local_time_ms-server_time_ms);
}

static void mqtt_report_result(const char *topic , const cJSON *msg_id){
    if (cJSON_IsString(msg_id) == false)
    {
        OLOG_ERROR("msg_id is not string!");
        return;
    }
    
    char report_buffer[128];
    snprintf(report_buffer,sizeof(report_buffer),"{\"messageId\":\"%s\",\"method\":\"reported\",\"payload\":{\"code\":0,\"msg\":\"%d\"}}",cJSON_GetStringValue(msg_id),calculate_net_delay_ms(cJSON_GetStringValue(msg_id)));
    obbo_mqtt_manager::get_instance().publish(topic, report_buffer);
}

static std::shared_ptr<std::string> convert_mqtt_path_to_fs_path(const char* mqtt_path) {
    if(mqtt_path == nullptr) return nullptr;

    auto fs_path = std::make_shared<std::string>("/sdcard" + std::string(mqtt_path));
    OLOG_INFO("Convert path: %s -> %s", mqtt_path, fs_path->c_str());
    return fs_path;
}


static void topic_action_invoke_callback(const char *context, int context_len) {
    static bool is_time_synced = false;

    // Allocate on the heap instead of the stack
    if (context == nullptr || context == 0){
        return;
    }
    auto context_buffer = std::make_shared<std::string>(context,context_len);
    cJSON *j_root = cJSON_Parse(context_buffer->c_str());
    if (j_root == NULL) {
        // Keep only the basic error details
        OLOG_ERROR("JSON解析错误");
        return;
    }

    cJSON *j_msg_id = cJSON_GetObjectItem(j_root, "messageId");

    calculate_net_delay_ms(cJSON_GetStringValue(j_msg_id));

    //parse json
    {
    // {"actionIdentifier":"stop","input":{},"messageId":"1737304734569","method":"invoke","module":"default"}
    // {"actionIdentifier":"play","input":{"action":"2.gif","mode":0,"brightness":3},"messageId":"1737304601960","method":"invoke","module":"default"}
    // mode 0-single 1-repeat brightness-{2|3|4|5}
    cJSON *j_action = cJSON_GetObjectItem(j_root, "actionIdentifier");
    cJSON *j_input = cJSON_GetObjectItem(j_root, "input");
    // cJSON *j_msg_id = cJSON_GetObjectItem(j_root, "messageId");
    cJSON *j_method = cJSON_GetObjectItem(j_root, "method");
    // cJSON *j_module = cJSON_GetObjectItem(j_root, "module");

    if (j_method != NULL && j_action != NULL && cJSON_IsString(j_method) && cJSON_IsString(j_action)) {
        const char *method = cJSON_GetStringValue(j_method);
        const char *action = cJSON_GetStringValue(j_action);
        
        if (strcmp("play", action) == 0 && j_input != NULL) {
            cJSON *j_gif = cJSON_GetObjectItem(j_input, "action");
            cJSON *j_mode = cJSON_GetObjectItem(j_input, "mode");
            cJSON *j_brightness = cJSON_GetObjectItem(j_input, "brightness");
            if (j_gif != NULL && j_mode != NULL && j_brightness != NULL && cJSON_IsString(j_gif)) {
                const char *gif = cJSON_GetStringValue(j_gif);
                int mode = j_mode->valueint;
                int brightness = j_brightness->valueint;
                auto path_ptr = convert_mqtt_path_to_fs_path(gif);
                const char* path = path_ptr->c_str();
                OLOG_INFO("play %s, mode %d, brightness %d", path, mode, brightness);
                ws2812_screen_set_brightness(brightness);
                ws2812_logo_set_brightness(brightness);
                if (!is_in_scene()) {
                    if (sd_file_exists(path)) {
                        file_type_e file_type = file_management_get_file_type(path);
                        if (file_type == file_type_gif) {
                            ui_show_gif_with_time(path, (mode == 1) ? true : false, CLEAR_AFTER_SHOW);
                        } else if(file_type == file_type_png) {
                            ui_show_png(path);
                        }
                    } else {
                        download_single_resource(path, NULL, NULL, NULL , true);
                    }
                    
                }
            }
        }  else if (strcmp("instruct", action) == 0 && j_input != NULL) {
            // Check whether the MQTT response timer is still running
            if (!app_timer_is_active(TIMER_MQTT_RESPONSE)) {
                OLOG_INFO("MQTT响应超时，忽略动画指令");
                app_timer_stop(TIMER_MQTT_RESPONSE);
                return;  // Return before displaying any animation
            }

            // A running timer indicates the response arrived within five seconds. Continue as usual.
            app_timer_stop(TIMER_MQTT_RESPONSE);
            
            // Parse the command payload
            // {"actionIdentifier":"instruct","input":{"eye":"/cartoon/general/3008.gif","mouth":"/cartoon/general/4022.gif","cartoon":"/cartoon/background/bg.gif","sound":null},"messageId":"1747965354276","method":"invoke","module":"default"}
            cJSON *j_eye = cJSON_GetObjectItem(j_input, "eye");
            cJSON *j_mouth = cJSON_GetObjectItem(j_input, "mouth");
            cJSON *j_cartoon = cJSON_GetObjectItem(j_input, "cartoon");
            cJSON *j_sound = cJSON_GetObjectItem(j_input, "sound");
            
            // Save the current animation, if any, so it can resume afterward
            bool has_animation_playing = is_showing_gif();
            if (has_animation_playing) {
                ui_save_current_gif();
            }
            
            // Render the animation using the eye, mouth, and cartoon parameters
            std::shared_ptr<std::string> fs_eye_path_ptr = nullptr;
            std::shared_ptr<std::string> fs_mouth_path_ptr = nullptr;
            std::shared_ptr<std::string> fs_cartoon_path_ptr = nullptr;
            const char *fs_eye_path = NULL;
            const char *fs_mouth_path = NULL;
            const char *fs_cartoon_path = NULL;
            
            // Resolve the eye path when provided
            if (j_eye != NULL && cJSON_IsString(j_eye) && j_eye->valuestring != NULL) {
                fs_eye_path_ptr = convert_mqtt_path_to_fs_path(j_eye->valuestring);
                fs_eye_path = fs_eye_path_ptr->c_str();
            }
            
            // Resolve the mouth path when provided
            if (j_mouth != NULL && cJSON_IsString(j_mouth) && j_mouth->valuestring != NULL) {
                fs_mouth_path_ptr = convert_mqtt_path_to_fs_path(j_mouth->valuestring);
                fs_mouth_path = fs_mouth_path_ptr->c_str();

            }
            
            // Resolve the cartoon path when provided. The background file may be missing.
            if (j_cartoon != NULL && cJSON_IsString(j_cartoon) && j_cartoon->valuestring != NULL) {
                fs_cartoon_path_ptr = convert_mqtt_path_to_fs_path(j_cartoon->valuestring);
                fs_cartoon_path = fs_cartoon_path_ptr->c_str();

            }
            
            // Composite the eye, mouth, and background animations
            if (fs_eye_path != NULL && fs_mouth_path != NULL) {
                // At least one of the eye or mouth parameters is present
                OLOG_INFO("显示合成表情动画: eye=%s, mouth=%s, cartoon=%s", 
                            fs_eye_path ? fs_eye_path : "NULL", 
                            fs_mouth_path ? fs_mouth_path : "NULL",
                            fs_cartoon_path ? fs_cartoon_path : "NULL");
                    
                if (!is_in_scene()) {
                    // app_show_time_pause();
                    // Arguments are eyes, mouth, background, and an unused fourth argument (NULL)
                    ui_show_composite_gifs(fs_eye_path, fs_mouth_path, fs_cartoon_path, NULL, false, (ui_callback)ui_restore_saved_gif);
                }
            }
            
            // Play the sound if provided
            if (j_sound != NULL && cJSON_IsString(j_sound) && j_sound->valuestring != NULL) {
                auto fs_sound_path_ptr = convert_mqtt_path_to_fs_path(j_sound->valuestring);
                const char *fs_sound_path = fs_sound_path_ptr->c_str();
                
                if (fs_sound_path != NULL) {
                    OLOG_INFO("播放表情音效: %s", fs_sound_path);
                    
                    if (!is_in_scene()) {
                        // Read the current volume
                        uint8_t volume = 15; // Default volume
                        uint32_t data_size = sizeof(volume);
                        get_user_data_by_key("volume", &volume, &data_size);
                        
                        // Play the sound effect
                        es8388_spkvol_set(volume);
                        app_music_play(fs_sound_path, false, NULL);
                    }
                    
                }
            }
        } else if (strcmp("stop", action) == 0) {
            ui_clear();
        } else if (strcmp("playMusic", action) == 0 && j_input != NULL) {
            cJSON *j_url = cJSON_GetObjectItem(j_input, "url");
            cJSON *j_path = cJSON_GetObjectItem(j_input, "action");
            cJSON *j_volume = cJSON_GetObjectItem(j_input, "volume");
            cJSON *j_mode = cJSON_GetObjectItem(j_input, "mode");
            if ((j_url != NULL || j_path != NULL) && j_volume != NULL && cJSON_IsString(j_path) && cJSON_IsString(j_url)) {
                uint8_t volume = j_volume->valueint;
                int repeat = false;
                if (j_mode != NULL && j_mode->valueint == 1) {
                    repeat = true;
                }
                if (j_path != NULL) {
                    const char *music = cJSON_GetStringValue(j_path);
                    auto path_ptr = convert_mqtt_path_to_fs_path(music);
                    const char *path = path_ptr->c_str();
                    if (!is_in_scene()) {
                        es8388_spkvol_set(volume);
                        set_user_data_by_key("volume", &volume, sizeof(volume));
                        app_music_play(path, repeat, NULL);
                    }
                } else if (j_url != NULL) {
                    const char *url = cJSON_GetStringValue(j_url);
                    if (!is_in_scene()) {
                        es8388_spkvol_set(volume);
                        set_user_data_by_key("volume", &volume, sizeof(volume));
                        app_music_play_online(url, repeat, NULL);
                    }
                }
            }
        } else if (strcmp("stopMusic", action) == 0) {
            app_music_stop();
        } else if (strcmp("upgrade", action) == 0 && j_input != NULL) {
            cJSON *j_url = cJSON_GetObjectItem(j_input, "url");
            // cJSON *j_md5 = cJSON_GetObjectItem(j_input, "signature");
            if (j_url != NULL && cJSON_IsString(j_url)) {
                const char *url = cJSON_GetStringValue(j_url);
                app_ota_start(url);
            } 
        } else if (strcmp("startSleep", action) == 0 && j_input != NULL) {
            cJSON *mode = cJSON_GetObjectItem(j_input, "mode");
            ui_list_t ui_list = {0};
            music_list_t music_list = {0};
            ui_list.repeat = false;
            music_list.repeat = false;
            if (mode != NULL && cJSON_IsNumber(mode) && mode->valueint == 1) {
                ui_list.repeat = true;
                music_list.repeat = true;
            }
            cJSON *action = cJSON_GetObjectItem(j_input, "action");
            if (action != NULL && cJSON_IsArray(action)) {
                int action_size = cJSON_GetArraySize(action);
                ui_list.gifs_num = action_size;
                for (int i = 0; i < action_size; i++) {
                    cJSON *item = cJSON_GetArrayItem(action, i);
                    if (cJSON_IsObject(item)) {
                        cJSON *actionPath = cJSON_GetObjectItem(item, "action");
                        cJSON *duration = cJSON_GetObjectItem(item, "duration");
                        cJSON *brightness = cJSON_GetObjectItem(item, "brightness");
                        if (actionPath != NULL && cJSON_IsString(actionPath) && (actionPath->valuestring != NULL) &&
                            cJSON_IsNumber(duration) &&
                            cJSON_IsNumber(brightness)) {
                            // Convert the path with the helper
                            auto path_ptr = convert_mqtt_path_to_fs_path(actionPath->valuestring);
                            const char *path = path_ptr->c_str();
                            strncpy(ui_list.gifs[i].path, path, sizeof(ui_list.gifs[i].path) - 1);
                            ui_list.gifs[i].brightness = brightness->valueint;
                            ui_list.gifs[i].interval_s = duration->valueint;
                        }
                    }
                }
                ui_list.cb = NULL;
                ui_show_list(&ui_list);
                
            }
            
            cJSON *sound = cJSON_GetObjectItem(j_input, "sound");
            if (sound != NULL && cJSON_IsArray(sound)) {
                int array_size = cJSON_GetArraySize(sound);
                music_list.musics_num = array_size;
                for (int i = 0; i < array_size; i++) {
                    cJSON *item = cJSON_GetArrayItem(sound, i);
                    if (cJSON_IsObject(item)) {
                        cJSON *actionPath = cJSON_GetObjectItem(item, "action");
                        cJSON *actionUrl = cJSON_GetObjectItem(item, "url");
                        cJSON *duration = cJSON_GetObjectItem(item, "duration");
                        cJSON *volume = cJSON_GetObjectItem(item, "volume");
                        if (cJSON_IsNumber(duration) && cJSON_IsNumber(volume)) {
                            if (actionPath != NULL && cJSON_IsString(actionPath) && (actionPath->valuestring != NULL)) {
                                auto path_ptr = convert_mqtt_path_to_fs_path(actionPath->valuestring);
                                const char *path = path_ptr->c_str();
                                strncpy(music_list.musics[i].path, path, sizeof(music_list.musics[i].path) - 1);
                            } else if (actionUrl != NULL && cJSON_IsString(actionUrl) && (actionUrl->valuestring != NULL)) {
                                strncpy(music_list.musics[i].path, actionUrl->valuestring, 
                                        sizeof(music_list.musics[i].path) - 1);
                            }
                            music_list.musics[i].volume = volume->valueint;
                            music_list.musics[i].interval_s = duration->valueint;
                        }
                    }
                }
                music_list.cb = NULL;
                music_play_list(&music_list);
            }
            set_in_scene(scene_sleep);
            mqtt_report_result("thing/action/invoke/reply",j_msg_id);
        } else if (strcmp("exitSleep", action) == 0 && j_input != NULL) {
            ui_show_list_stop();
            music_play_list_stop();
            unset_in_scene();

            mqtt_report_result("thing/action/invoke/reply",j_msg_id);
        } else if (strcmp("startFocus", action) == 0 && j_input != NULL) {
            // Create the GIF and music playlist configuration
            ui_list_t ui_list = {0};
            music_list_t music_list = {0};
            
            // Loop the playlist by default
            ui_list.repeat = true;
            music_list.repeat = true;
            
            // Process the GIF animation
            cJSON *action_array = cJSON_GetObjectItem(j_input, "action");
            if (action_array != NULL && cJSON_IsArray(action_array)) {
                int action_size = cJSON_GetArraySize(action_array);
                ui_list.gifs_num = action_size > SCENE_GIF_MAX ? SCENE_GIF_MAX : action_size;
                
                for (int i = 0; i < ui_list.gifs_num; i++) {
                    cJSON *item = cJSON_GetArrayItem(action_array, i);
                    if (cJSON_IsObject(item)) {
                        cJSON *actionPath = cJSON_GetObjectItem(item, "action");
                        cJSON *duration = cJSON_GetObjectItem(item, "duration");
                        
                        if (actionPath != NULL && cJSON_IsString(actionPath) && (actionPath->valuestring != NULL) && 
                            duration != NULL && cJSON_IsNumber(duration)) {
                            // Convert the path with the helper
                            auto path_ptr = convert_mqtt_path_to_fs_path(actionPath->valuestring);
                            const char *path = path_ptr->c_str();
                            if (path != NULL) {
                                strncpy(ui_list.gifs[i].path, path, sizeof(ui_list.gifs[i].path) - 1);
                                ui_list.gifs[i].path[sizeof(ui_list.gifs[i].path) - 1] = '\0';
                                
                                // Set the default brightness to 3
                                ui_list.gifs[i].brightness = 5;
                                // Convert milliseconds to seconds
                                ui_list.gifs[i].interval_s = duration->valueint / 1000;
                            }
                        }
                    }
                }
            }
            
            // Process the music
            cJSON *sound_array = cJSON_GetObjectItem(j_input, "sound");
            if (sound_array != NULL && cJSON_IsArray(sound_array)) {
                int sound_size = cJSON_GetArraySize(sound_array);
                music_list.musics_num = sound_size > SCENE_MUSIC_MAX ? SCENE_MUSIC_MAX : sound_size;
                
                for (int i = 0; i < music_list.musics_num; i++) {
                    cJSON *item = cJSON_GetArrayItem(sound_array, i);
                    if (cJSON_IsObject(item)) {
                        cJSON *actionPath = cJSON_GetObjectItem(item, "action");
                        cJSON *duration = cJSON_GetObjectItem(item, "duration");
                        cJSON *volume = cJSON_GetObjectItem(item, "volume");
                        
                        if (duration != NULL && cJSON_IsNumber(duration) && 
                            volume != NULL && cJSON_IsNumber(volume)) {
                            // Resolve the music path. Some entries omit action.
                            if (actionPath != NULL && cJSON_IsString(actionPath) && (actionPath->valuestring != NULL)) {
                                auto path_ptr = convert_mqtt_path_to_fs_path(actionPath->valuestring);
                                const char *path = path_ptr->c_str();
                                if (path != NULL) {
                                    strncpy(music_list.musics[i].path, path, sizeof(music_list.musics[i].path) - 1);
                                    music_list.musics[i].path[sizeof(music_list.musics[i].path) - 1] = '\0';
                                }
                            } else {
                                // Use a silent audio file by default when action is absent
                                strncpy(music_list.musics[i].path, "/sdcard/music/silence.mp3", sizeof(music_list.musics[i].path) - 1);
                            }
                            
                            // Set the volume
                            music_list.musics[i].volume = volume->valueint;
                            // Convert milliseconds to seconds
                            music_list.musics[i].interval_s = duration->valueint / 1000;
                        }
                    }
                }
            }
            
            // Set the scene completion callback
            ui_list.cb = NULL;
            music_list.cb = NULL;
            
            // Stop other activities and start the scene
            // if (is_showing_gif_list()) {
            //     ui_show_list_stop();
            // }
            // if (is_playing_music_list()) {
            //     music_play_list_stop();
            // }
            
            // Start the scene
            if (ui_list.gifs_num > 0 && music_list.musics_num > 0) {
                set_in_scene(scene_focus);
                ui_show_list(&ui_list);
                music_play_list(&music_list);
            }

            mqtt_report_result("thing/action/invoke/reply",j_msg_id);
        } else if (strcmp("exitFocus", action) == 0 && j_input != NULL) {
            if (is_showing_gif_list()) {
                ui_show_list_stop();
            }
            if (is_playing_music_list()) {
                music_play_list_stop();
            }
            // if (app_show_time_is_enabled()) {
            //     app_show_time_resume();
            // }
            // if (app_ui_weather_is_enabled()) {
            //     app_ui_weather_resume();
            // }
            unset_in_scene();

            mqtt_report_result("thing/action/invoke/reply",j_msg_id);
        } else if (strcmp("creation", action) == 0 && j_input != NULL) {
            cJSON *j_id = cJSON_GetObjectItem(j_input, "id");
            cJSON *j_path = cJSON_GetObjectItem(j_input, "path");
            cJSON *j_url = cJSON_GetObjectItem(j_input, "url");
            cJSON *j_signature = cJSON_GetObjectItem(j_input, "signature");
            
            if (j_path != NULL && j_url != NULL && j_signature != NULL && 
                cJSON_IsString(j_path) && cJSON_IsString(j_url) && cJSON_IsString(j_signature)) {
                
                const char *path = cJSON_GetStringValue(j_path);
                const char *url = cJSON_GetStringValue(j_url);
                const char *signature = cJSON_GetStringValue(j_signature);
                char id_str[32];
                if (j_id != NULL && cJSON_IsNumber(j_id)) {
                    snprintf(id_str, sizeof(id_str), "%lld", (long long)j_id->valuedouble);
                } else {
                    id_str[0] = '\0';
                }
                
                // Get the filename
                const char *filename = o_basename(url);
                
                // Build the full path
                char full_path[256] = {0};
                snprintf(full_path, sizeof(full_path)-1, SDCARD_MOUNT_POINT"%s/%s", path, filename);
                OLOG_INFO("下载请求: path=%s, url=%s, md5=%s, id=%s", full_path, url, signature, id_str);
                
                // Download the resource file
                esp_err_t ret = download_single_resource(full_path, url, signature, id_str , false);
                if (ret != ESP_OK) {
                    OLOG_ERROR("下载失败: %s", esp_err_to_name(ret));
                }
            } else {
                OLOG_ERROR("缺少creation参数");
            }
        }
        else if (strcmp("light", action) == 0 && j_input != NULL) {
            cJSON *j_switch = cJSON_GetObjectItem(j_input, "switch");
            cJSON *j_type = cJSON_GetObjectItem(j_input, "type");
            
            if (j_switch != NULL && cJSON_IsNumber(j_switch)) {
                uint8_t switch_value = j_switch->valueint;
                uint8_t type_value = 0;
                
                if (j_type != NULL && cJSON_IsNumber(j_type)) {
                    type_value = j_type->valueint;
                }
                OLOG_INFO("灯光控制: switch=%d, type=%d", switch_value, type_value);
                if (switch_value == 1 && type_value == 0) {
                    logo_led_on(COLOR_WHITE);
                }else if (switch_value == 0 && type_value == 0) {
                    logo_led_off();
                }else if (switch_value == 1 && type_value == 1) {
                    logo_led_flow_rainbow(3, 0);
                }else if (switch_value == 0 && type_value == 1) {
                    logo_led_flow_stop();
                }
            } else {
                OLOG_ERROR("灯光控制参数错误");
            }
        }
    }
    }

    cJSON_Delete(j_root);
}

static void topic_property_down_callback(const char *context, int context_len) {
    // color
    // action
    // music
    static bool is_time_synced = false;

    // Allocate on the heap instead of the stack
    if (context == nullptr || context == 0){
        return;
    }
    auto context_buffer = std::make_shared<std::string>(context,context_len);
    cJSON *j_root = cJSON_Parse(context_buffer->c_str());
    if (j_root == NULL) {
        // Keep only the basic error details
        OLOG_ERROR("JSON解析错误");
        return;
    }

    cJSON *j_msg_id = cJSON_GetObjectItem(j_root, "messageId");

    calculate_net_delay_ms(cJSON_GetStringValue(j_msg_id));
    
    // parse json
    {
        // {"messageId":"3c1b421257eb456ba367c1323073f37e","method":"setDesired","property":{"default":{"action":{"value":{"mode":0,"brightness":2},"time":1737386462293}}}}
        cJSON *j_property = cJSON_GetObjectItem(j_root, "property");
        cJSON *j_default = NULL;
        
        // Accept both formats, with or without the property field
        if (j_property != NULL) {
            j_default = cJSON_GetObjectItem(j_property, "default");
        } else {
            j_default = cJSON_GetObjectItem(j_root, "default");
        }
        
        if (j_default != NULL) {
            // Handle the pir property
            cJSON *j_pir = cJSON_GetObjectItem(j_default, "pir");
            if (j_pir != NULL) {
                cJSON *j_value = cJSON_GetObjectItem(j_pir, "value");
                if (j_value != NULL && cJSON_IsNumber(j_value)) {
                    uint8_t pir_value = (uint8_t)j_value->valueint;
                    app_hmi_set_interactive(pir_value);
                }
            }

            //Handle the interactive property
            cJSON *j_interactive = cJSON_GetObjectItem(j_default, "interactive");
            if (j_interactive != NULL) {
                cJSON *j_value = cJSON_GetObjectItem(j_interactive, "value");
                if (j_value != NULL && cJSON_IsObject(j_value)) {
                    cJSON *j_progress = cJSON_GetObjectItem(j_value, "progress");
                    cJSON *j_interactive_value = cJSON_GetObjectItem(j_value, "value");
                    
                    if (j_interactive_value != NULL && cJSON_IsNumber(j_interactive_value)) {
                        uint8_t interactive_value = (uint8_t)j_interactive_value->valueint;
                        switch (interactive_value)
                        {
                        case 1:
                            app_hmi_set_pir_level(PIR_LEVEL_LOW);
                            break;
                        case 2:
                            app_hmi_set_pir_level(PIR_LEVEL_MEDIUM);
                            break;
                        case 3:
                            app_hmi_set_pir_level(PIR_LEVEL_HIGH);
                            break;
                        
                        default:
                            OLOG_ERROR("无效的PIR交互等级: %d", interactive_value);
                            break;
                        }
                    } else {
                        OLOG_ERROR("interactive数据中缺少有效的value字段");
                    }
                } else {
                    OLOG_ERROR("interactive数据格式无效，期望value为对象");
                }
            }

            //Handle the action property
            cJSON *j_action = cJSON_GetObjectItem(j_default, "action");
            if (j_action != NULL) {
                cJSON *j_value = cJSON_GetObjectItem(j_action, "value");
                cJSON *j_time = cJSON_GetObjectItem(j_action, "time");

                // if (is_time_synced == false && j_time != NULL && cJSON_IsNumber(j_time)){
                //     time_t timestamp = (time_t)j_time->valuedouble;
                //     is_time_synced = true;
                // }

                if (j_value != NULL) {
                    cJSON *j_brightness = cJSON_GetObjectItem(j_value, "brightness");
                    cJSON *j_volume = cJSON_GetObjectItem(j_value, "volume");
                    if (j_brightness != NULL) {
                        uint8_t brightness = j_brightness->valueint;
                        ws2812_screen_set_brightness(brightness);
                        ws2812_logo_set_brightness(brightness);
                        set_user_data_by_key("brightness", &brightness, sizeof(brightness));
                        OLOG_INFO("set brightness %d", brightness);
                    }
                    if (j_volume != NULL) {
                        uint8_t volume = (j_volume->valueint == 0 ? 0 : (j_volume->valueint / 3.0));
                        es8388_spkvol_set(volume);
                        set_user_data_by_key("volume", &volume, sizeof(volume));
                        OLOG_INFO("set volume %d", volume);
                    }
                }
            }
            //Process alarm data
            //{"messageId":"1faf99f85bff4214bbe26a8f74324252","method":"set","property":{"default":{"alarm":{"value":{"status":1,"instrut":{"time":"23:29","repeat":1,"sound":"Monnlit Groove","mode":1}},"time":1744166834249}}}}
            cJSON *j_alarm = cJSON_GetObjectItem(j_default, "alarm");
            if (j_alarm != NULL) {
                cJSON *j_value = cJSON_GetObjectItem(j_alarm, "value");
                if (j_value != NULL) {
                    cJSON *j_status = cJSON_GetObjectItem(j_value, "status");
                    if (j_status != NULL && cJSON_IsNumber(j_status)) {
                        cJSON *j_instrut = cJSON_GetObjectItem(j_value, "instrut");
                        if (j_instrut != NULL) {
                            cJSON *j_time = cJSON_GetObjectItem(j_instrut, "time");
                            cJSON *j_repeat = cJSON_GetObjectItem(j_instrut, "repeat");
                            cJSON *j_sound = cJSON_GetObjectItem(j_instrut, "sound");
                            cJSON *j_mode = cJSON_GetObjectItem(j_instrut, "mode");
                            cJSON *j_light = cJSON_GetObjectItem(j_instrut, "light");
                            if (j_time && j_repeat && j_sound && j_mode && j_light) {
                                if (cJSON_IsString(j_time) && cJSON_IsString(j_sound)) {
                                    // Parse the time
                                    const char *time_str = cJSON_GetStringValue(j_time);
                                    int hours = 0, minutes = 0;
                                    if (sscanf(time_str, "%d:%d", &hours, &minutes) == 2) {
                                        // Calculate the total number of minutes
                                        int trigger_time = hours * 60 + minutes;
                                        // Parse the music path
                                        const char *sound_name = cJSON_GetStringValue(j_sound);
                                        // Default parameters
                                        uint8_t light = 0; // Enable lighting by default
                                        uint8_t mode = 0;     // Disable snooze by default
                                        uint8_t volume = 20;  // Default volume is 20
                                        int repeat_days = 0xFF;//everyday
                                        int pre_trigger_time = -1;
                                        if (j_light != NULL && cJSON_IsNumber(j_light)) {
                                            light = j_light->valueint;
                                        }
                                        // Convert and copy the path
                                        auto music_path_ptr = convert_mqtt_path_to_fs_path(sound_name);
                                        const char *music_path = music_path_ptr->c_str();                          // Parse the mode parameter
                                        if (j_mode != NULL && cJSON_IsNumber(j_mode)) {
                                            mode = j_mode->valueint;
                                        }
                                        cJSON *j_pretrigger_time = cJSON_GetObjectItem(j_instrut, "pre_trigger");
                                        if (light == 1) {
                                            if (j_pretrigger_time != NULL && cJSON_IsNumber(j_pretrigger_time)) {
                                                pre_trigger_time = j_pretrigger_time->valueint;
                                            }else {
                                                pre_trigger_time = trigger_time-6 >= 0 ? trigger_time-6 : 24*60-6+trigger_time;
                                            }
                                        }
                                        cJSON *j_repeat = cJSON_GetObjectItem(j_instrut, "repeat_days");
                                        if (j_repeat != NULL && cJSON_IsNumber(j_repeat)) {
                                            repeat_days = j_repeat->valueint;
                                        }
                                        cJSON *j_volume = cJSON_GetObjectItem(j_instrut, "volume");
                                        if (j_volume != NULL && cJSON_IsNumber(j_volume)) {
                                            volume = j_volume->valueint;
                                        }  
                                        if (j_status->valueint == 0) { //delete all alarm 
                                            OLOG_INFO("取消闹钟");
                                            app_alarm_DelAlarm_all(); 
                                        } else if (j_status->valueint == 1) {//delete all alarm then add new one
                                            app_alarm_DelAlarm_all();
                                            app_alarm_AddAlarm(pre_trigger_time,trigger_time,volume,repeat_days,music_path,mode);
                                        } else if (j_status->valueint == 2) { //delete alarm by trigger_time
                                            app_alarm_DelAlarm(trigger_time);
                                        } else if (j_status->valueint == 3) { //add alarm by trigger_time
                                            app_alarm_AddAlarm(pre_trigger_time,trigger_time,volume,repeat_days,music_path,mode);
                                        }
                                    }
                                }
                            } 
                        }
                        mqtt_report_result("thing/property/down/reply",j_msg_id);
                    }
                }
            }


            // {"messageId": "1743475670131", "property": { "default": { "appModel": { "value": { "type": 1 }, "time": 1742798989000 } } }, "method": "set"}
            cJSON *j_app_model = cJSON_GetObjectItem(j_default, "appModel");
            if (j_app_model != NULL) {
                cJSON *j_value = cJSON_GetObjectItem(j_app_model, "value");
                cJSON *j_time = cJSON_GetObjectItem(j_app_model, "time");
                
                if (j_value != NULL) {
                    cJSON *j_type = cJSON_GetObjectItem(j_value, "type");
                    if (j_type != NULL && cJSON_IsNumber(j_type)) {
                        //0 = disabled, 1 = clock display, 2 = meditation, 3 = SYNC mode
                        //Display the time and weather
                        if (j_type->valueint == 1) {
                            cJSON *j_time_type = cJSON_GetObjectItem(j_value, "timeStyle");
                            if (j_time_type != NULL && cJSON_IsNumber(j_time_type)) {
                                ui_set_time_style((ui_time_style_t)j_time_type->valueint);
                            }
                            cJSON *j_weather = cJSON_GetObjectItem(j_value, "displayWeather");
                            ws2812_screen_set_brightness(5);
                            // app_show_time_init();
                            ui_show_time_open();

                            if (j_weather != NULL && cJSON_IsNumber(j_weather)) {
                                if (j_weather->valueint == 1) {
                                    // app_ui_weather_start();
                                    ui_show_weather_open();
                                }else{
                                    // app_ui_weather_stop();
                                    ui_show_weather_close();
                                }
                            }
                            if(set_user_data_by_key("app_model", &j_type->valueint, sizeof(j_type->valueint)) != ESP_OK) {
                                OLOG_ERROR("设置app_model失败");
                            }
                        }else if(j_type->valueint == 2) {//meditation
                            // {"messageId":"38d69177448b4ad7a9d6f72848bcdeae","method":"set","property":{"default":{"appModel":{"value":{"type":2,"instruct":{"sound":"/music/meditation/EchoesofSerenity.mp3","cartoon":"/cartoon/meditation/meditation_3.gif","volume":15,"brightness":3,"continousPlayTime":2520,"startTime":1744078184}},"time":1744078184792}}}}
                            cJSON *j_instruct = cJSON_GetObjectItem(j_value, "instruct");   
                            if(j_instruct != NULL) {
                                cJSON *j_sound = cJSON_GetObjectItem(j_instruct, "sound");
                                cJSON *j_cartoon = cJSON_GetObjectItem(j_instruct, "cartoon");
                                cJSON *j_volume = cJSON_GetObjectItem(j_instruct, "volume");
                                cJSON *j_brightness = cJSON_GetObjectItem(j_instruct, "brightness");
                                cJSON *j_continousPlayTime = cJSON_GetObjectItem(j_instruct, "continousPlayTime");
                                
                                // Convert the MQTT path to a filesystem path
                                const char* mqtt_sound_path = cJSON_GetStringValue(j_sound);
                                const char* mqtt_cartoon_path = cJSON_GetStringValue(j_cartoon);

                                // Check whether the path is valid
                                if (mqtt_sound_path == NULL || mqtt_cartoon_path == NULL) {
                                    OLOG_ERROR("无效的路径: sound=%s, cartoon=%s", 
                                              mqtt_sound_path ? mqtt_sound_path : "NULL", 
                                              mqtt_cartoon_path ? mqtt_cartoon_path : "NULL");
                                    return;
                                }

                                // Convert the path
                                auto fs_sound_path_ptr = convert_mqtt_path_to_fs_path(mqtt_sound_path);
                                auto fs_cartoon_path_ptr = convert_mqtt_path_to_fs_path(mqtt_cartoon_path);
                                const char* fs_sound_path = fs_sound_path_ptr->c_str();
                                const char* fs_cartoon_path = fs_cartoon_path_ptr->c_str();
                                OLOG_INFO("fs_sound_path: %s, fs_cartoon_path: %s", fs_sound_path, fs_cartoon_path);

                                // Prepare the UI playlist
                                ui_list_t ui_list = {0};
                                ui_list.repeat = false;
                                ui_list.gifs_num = 1;
                                strncpy(ui_list.gifs[0].path, fs_cartoon_path, sizeof(ui_list.gifs[0].path) - 1);
                                ui_list.gifs[0].path[sizeof(ui_list.gifs[0].path) - 1] = '\0';
                                ui_list.gifs[0].brightness = cJSON_GetObjectItem(j_instruct, "brightness")->valueint;

                                // Prepare the music playlist
                                music_list_t music_list = {0};
                                music_list.repeat = false;
                                music_list.musics_num = 1;
                                strncpy(music_list.musics[0].path, fs_sound_path, sizeof(music_list.musics[0].path) - 1);
                                music_list.musics[0].path[sizeof(music_list.musics[0].path) - 1] = '\0';
                                music_list.musics[0].volume = cJSON_GetObjectItem(j_instruct, "volume")->valueint;

                                cJSON *continousPlayTime = cJSON_GetObjectItem(j_instruct, "continousPlayTime");
                                if (cJSON_IsString(continousPlayTime)) {
                                    ui_list.gifs[0].interval_s = atoi(continousPlayTime->valuestring);
                                    music_list.musics[0].interval_s = atoi(continousPlayTime->valuestring);
                                    // Log the converted paths for inspection
                                    ESP_LOGI("app_mqtt", "转换字符串 continousPlayTime: %s 为整数: %d", 
                                             continousPlayTime->valuestring, ui_list.gifs[0].interval_s);
                                } else if (cJSON_IsNumber(continousPlayTime)) {
                                    ui_list.gifs[0].interval_s = continousPlayTime->valueint;
                                    music_list.musics[0].interval_s = continousPlayTime->valueint;
                                }

                                // Set the callback and start playback
                                music_list.cb = ui_clear;
                                ui_list.cb = ui_clear;

                                // vTaskDelay(pdMS_TO_TICKS(100));
                                set_in_scene(scene_meditation);
                                // vTaskDelay(pdMS_TO_TICKS(100));
                                OLOG_INFO("播放音乐%s和gif%s", music_list.musics[0].path, ui_list.gifs[0].path);
                                music_play_list(&music_list);
                                ui_show_list(&ui_list);
                            }
                                
                            if(set_user_data_by_key("app_model", &j_type->valueint, sizeof(j_type->valueint)) != ESP_OK) {
                                OLOG_ERROR("设置app_model失败");
                            }
                        }else if(j_type->valueint == 3) { 
                            set_in_scene(scene_sync_music);
                            // if (app_show_time_is_enabled()) {
                            //     app_show_time_pause();
                            // }
                            // if (app_ui_weather_is_enabled()) {
                            //     app_ui_weather_pause();
                            // }
                            if (is_showing_gif()) {
                                ui_clear();
                            }
                            app_ui_music_start();
                            if(set_user_data_by_key("app_model", &j_type->valueint, sizeof(j_type->valueint)) != ESP_OK) {
                                OLOG_ERROR("设置app_model失败");
                            }
                        }else if(j_type->valueint == 0) {
                            uint8_t app_model = 0;
                            uint32_t data_size = sizeof(app_model);        
                            // Check that the read succeeded first
                            esp_err_t err = get_user_data_by_key("app_model", &app_model, &data_size);
                            if (err != ESP_OK) {
                                OLOG_ERROR("获取app_model失败，错误码: %d", err);
                                // Give app_model a safe default
                                app_model = 0;
                            }
                            
                            if(app_model == 1) {
                                ESP_LOGI("app_mqtt", "关闭时间显示");
                                ui_show_time_close();
                                ui_show_weather_close();
                            }else if(app_model == 2) {
                                ui_show_list_stop();
                                music_play_list_stop();
                                ui_clear();
                                vTaskDelay(pdMS_TO_TICKS(100));
                                unset_in_scene();
                                vTaskDelay(pdMS_TO_TICKS(100));
                                OLOG_INFO("关闭音乐和gif");
                            }else if(app_model == 3) {
                                app_ui_music_deinit();
                                unset_in_scene();
                                vTaskDelay(pdMS_TO_TICKS(100));
                                ui_clear();
                                vTaskDelay(pdMS_TO_TICKS(100));
                            }
                            
                            if(set_user_data_by_key("app_model", &j_type->valueint, sizeof(j_type->valueint)) != ESP_OK) {
                                OLOG_ERROR("设置app_model失败");
                            }
                        }
                        
                        mqtt_report_result("thing/property/down/reply",j_msg_id);
                    }
                }
            }

            //Handle timezone settings
            // {"messageId": "1743475670131", "property": { "default": { "timeZone": { "value": "UTC +08:00", "time": 1742798989000 } } }, "method": "set"}
            cJSON *j_timezone = cJSON_GetObjectItem(j_default, "timeZone");
            if (j_timezone != NULL) {
                cJSON *j_value = cJSON_GetObjectItem(j_timezone, "value");
                cJSON *j_time = cJSON_GetObjectItem(j_timezone, "time");
                
                if (j_value != NULL && cJSON_IsString(j_value)) {
                    const char *timezone_str = cJSON_GetStringValue(j_value);
                    time_t timestamp = 0;
                    
                    // Read the timestamp
                    if (j_time != NULL && cJSON_IsNumber(j_time)) {
                        timestamp = (time_t)j_time->valuedouble;
                    } else {
                        // Use the current system time if no timestamp was provided
                        timestamp = get_system_time_ms();
                    }
                    
                    // Set the system timezone and time
                    set_system_time(timestamp, timezone_str);
                    
                    // Save the timezone settings to NVS
                    esp_err_t ret = set_user_data_by_key("timezone", (void*)timezone_str, strlen(timezone_str) + 1);
                    if (ret == ESP_OK) {
                        OLOG_INFO("时区设置成功: %s, 时间戳: %lld", timezone_str, (long long)timestamp);
                    } else {
                        OLOG_ERROR("保存时区设置失败: %s", esp_err_to_name(ret));
                    }
                    
                    // Refresh the display immediately if the clock is visible
                    if (ui_show_time_status()) {
                        // struct timeval tv;
                        // gettimeofday(&tv, NULL);
                        // struct tm *tm_info = localtime(&tv.tv_sec);
                        
                        // char time_str[6];
                        // snprintf(time_str, sizeof(time_str), "%02d:%02d", 
                        //          tm_info->tm_hour, tm_info->tm_min);
                        // ui_set_time(time_str, COLOR_WHITE);
                    }
                } else {
                    OLOG_ERROR("无效的时区格式");
                }
            }
        }
    }
    
    cJSON_Delete(j_root);
}


void obbo_mqtt_start(void) {
    if (get_device_mqtt_url()[0] == '\0' || get_token()[0] == '\0') {
        return;
    }
    const device_info_t *device_info = get_device_info();
    char client_id[256];
    snprintf(client_id, sizeof(client_id), "iot/%s/%s", device_info->product_id, device_info->device_id);

    esp_mqtt_client_config_t mqtt_cfg = {};
    mqtt_cfg.broker.address.hostname = get_device_mqtt_url();
    mqtt_cfg.broker.address.port = get_device_mqtt_port();
    mqtt_cfg.broker.address.transport = MQTT_TRANSPORT_OVER_TCP;
    mqtt_cfg.credentials.username = device_info->device_id;
    mqtt_cfg.credentials.client_id = client_id;
    mqtt_cfg.credentials.set_null_client_id = false;
    mqtt_cfg.credentials.authentication.password = get_token();
    mqtt_cfg.task.stack_size = 8192;
    mqtt_cfg.buffer.size = 4096;
    mqtt_cfg.buffer.out_size = 4096;
	
    static mqtt_topic action_invoke(std::string("/") + device_info->product_id + "/" + device_info->device_id + "/" + "thing/action/invoke" , topic_action_invoke_callback , obbo_mqtt_manager::get_instance());
    static mqtt_topic property_down(std::string("/") + device_info->product_id + "/" + device_info->device_id + "/" + "thing/property/down" , topic_property_down_callback , obbo_mqtt_manager::get_instance());

    obbo_mqtt_manager::get_instance().config(mqtt_cfg);
    obbo_mqtt_manager::get_instance().connect();
}

int obbo_mqtt_publish(const char *topic, const char*data) {
    return obbo_mqtt_manager::get_instance().publish(topic , data);
}

}