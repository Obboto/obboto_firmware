#include "olog.h"
#include <time.h>
#include <stdio.h>
#include <stdint.h>
#include "hammer.h"

#include <string.h>
#include <stdlib.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>
#include "esp_timer.h"

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

#include "submit_status.h"
#include "errno.h"

// Logging configuration
#define LOG_DIR "/sdcard/logs/"
#define LOG_WRITER_TASK_STACK_SIZE 4096
#define LOG_WRITER_TASK_PRIORITY (tskIDLE_PRIORITY + 2)
#define LOG_MAX_FILE_SIZE (128 * 1024)
#define LOG_RETENTION_DAYS 7

// Logging state
typedef struct {
    QueueHandle_t message_queue;
    TaskHandle_t writer_task;
    SemaphoreHandle_t file_mutex;  // File operation mutex
    FILE *log_fd;
    char current_filename[LOG_MAX_FILENAME_LEN];
    esp_timer_handle_t daily_timer;
    volatile bool writer_running;
    volatile bool system_healthy;
    uint8_t no_log_flag;
    log_performance_stats_t stats;
} log_system_t;

static log_system_t g_log_sys = {0};

// Configuration
static const log_queue_config_t default_config = {
    .queue_size = LOG_QUEUE_SIZE,
    .batch_size = LOG_BATCH_SIZE,
    .flush_interval_ms = LOG_FLUSH_INTERVAL_MS,
    .max_file_size = LOG_MAX_FILE_SIZE,
    .drop_policy = LOG_QUEUE_POLICY_DROP_OLDEST
};

// Helper functions
static const char* extract_filename(const char* filepath) {
    const char* filename = strrchr(filepath, '/');
    if (filename) return filename + 1;
    return filepath;
}

static void format_log_timestamp(char* buffer, size_t size, struct timeval timestamp) {
    struct tm tm_info;
    localtime_r(&timestamp.tv_sec, &tm_info);
    
    snprintf(buffer, size, "%04d-%02d-%02d %02d:%02d:%02d.%06d",
             tm_info.tm_year + 1900, tm_info.tm_mon + 1, tm_info.tm_mday,
             tm_info.tm_hour, tm_info.tm_min, tm_info.tm_sec, timestamp.tv_usec);
}

static const char* level_to_string(ulog_level_t level) {
    switch (level) {
        case ULOG_DEBUG_LEVEL:   return "D";
        case ULOG_INFO_LEVEL:    return "I";
        case ULOG_WARNING_LEVEL: return "W";
        case ULOG_ERROR_LEVEL:   return "E";
        default:                 return "UNKNOWN";
    }
}

// Thread-safe file operations
static FILE* safe_fopen(const char* filename, const char* mode) {
    if (xSemaphoreTake(g_log_sys.file_mutex, pdMS_TO_TICKS(1000)) != pdTRUE) {
        return NULL;
    }
    
    FILE* fp = fopen(filename, mode);
    xSemaphoreGive(g_log_sys.file_mutex);
    // Avoid calling the logger while holding the mutex to prevent deadlocks
    if (fp) {
        printf("safe_fopen %s success\n", filename);
    } else {
        printf("safe_fopen %s failed\n", filename);
    }
    return fp;
}

static int safe_fclose(FILE* fp) {
    if (!fp) return -2;
    
    if (xSemaphoreTake(g_log_sys.file_mutex, pdMS_TO_TICKS(1000)) != pdTRUE) {
        return -1;
    }
    
    fflush(fp);
    fsync(fileno(fp));
    int ret = fclose(fp);
    
    xSemaphoreGive(g_log_sys.file_mutex);
    
    // Avoid calling the logger while holding the mutex to prevent deadlocks
    printf("safe_fclose %s, result: %d\n", g_log_sys.current_filename, ret);
    return ret;
}

// Error handling
static void handle_error(log_error_t error) {
    g_log_sys.stats.last_error_time = time(NULL);
    switch (error) {
        case LOG_ERROR_QUEUE_FULL:
            g_log_sys.stats.queue_full_count++;
            break;
        case LOG_ERROR_FILE_OPEN:
        case LOG_ERROR_FILE_WRITE:
            g_log_sys.stats.file_error_count++;
            break;
        default:
            break;
    }
    g_log_sys.system_healthy = false;
}

// Handle a full queue
static bool handle_queue_full(log_queue_msg_t *msg) {
    log_queue_msg_t dummy;
    if (xQueueReceive(g_log_sys.message_queue, &dummy, 0) == pdTRUE) {
        g_log_sys.stats.dropped_messages++;
        return xQueueSend(g_log_sys.message_queue, msg, 0) == pdTRUE;
    }
    return false;
}

// Write to the file in batches
static void batch_write_to_file(log_queue_msg_t *messages, int count) {
    if (count <= 0) return;
    
    // Use a stack buffer to avoid sharing it across threads
    char write_buffer[LOG_WRITE_BUFFER_SIZE];
    size_t total_len = 0;
    
    for (int i = 0; i < count; i++) {
        log_queue_msg_t *msg = &messages[i];
        char timestamp[32];
        format_log_timestamp(timestamp, sizeof(timestamp), msg->timestamp);
        
        int len = snprintf(write_buffer + total_len, 
                          sizeof(write_buffer) - total_len,
                          "%s [%s] %s:%d %s\n",
                          timestamp, level_to_string(msg->level),
                          msg->file_name, msg->line, msg->message);
        
        // Check the snprintf result and buffer boundaries
        if (len > 0 && len < (sizeof(write_buffer) - total_len) && (total_len + len) < sizeof(write_buffer)) {
            total_len += len;
        } else {
            // Stop appending messages if the buffer is full or formatting fails
            break;
        }
    }
    
    if (total_len > 0) {
        if (xSemaphoreTake(g_log_sys.file_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            // Recheck the file pointer while holding the mutex
            if (g_log_sys.log_fd != NULL) {
                size_t written = fwrite(write_buffer, 1, total_len, g_log_sys.log_fd);
                if (written == total_len) {
                    g_log_sys.stats.batch_write_count++;
                } else {
                    handle_error(LOG_ERROR_FILE_WRITE);
                }
            }
            xSemaphoreGive(g_log_sys.file_mutex);
        }
    }
}

// Log writer task
static void log_writer_task(void *pvParameters) {
    TickType_t last_flush = xTaskGetTickCount();
    log_queue_msg_t log_buffer = {0};
    char timestamp[32];
    
    while (g_log_sys.writer_running) {      
        // Receive messages in batches
        if (xQueueReceive(g_log_sys.message_queue, &log_buffer, pdMS_TO_TICKS(1000)) == pdTRUE) {
            if (xSemaphoreTake(g_log_sys.file_mutex, pdMS_TO_TICKS(1000)) == pdTRUE){   
                TickType_t now = xTaskGetTickCount();
                if(g_log_sys.log_fd){
                    format_log_timestamp(timestamp, sizeof(timestamp), log_buffer.timestamp);
                    fprintf(g_log_sys.log_fd,"%s [%s] %s:%d %s\n", timestamp, level_to_string(log_buffer.level), log_buffer.file_name, log_buffer.line, log_buffer.message);
                    while (xQueueReceive(g_log_sys.message_queue, &log_buffer, 0) == pdTRUE){
                        format_log_timestamp(timestamp, sizeof(timestamp), log_buffer.timestamp);
                        fprintf(g_log_sys.log_fd,"%s [%s] %s:%d %s\n", timestamp, level_to_string(log_buffer.level), log_buffer.file_name, log_buffer.line, log_buffer.message);
                        if (xTaskGetTickCount() - now > pdMS_TO_TICKS(1 * 1000))
                        {
                            break;
                        }
                    }
                }
                xSemaphoreGive(g_log_sys.file_mutex);
            }else{
                vTaskDelay(pdMS_TO_TICKS(10));//Yield so the task that holds the mutex can release it
            }
        }
        
        // Flush periodically
        TickType_t now = xTaskGetTickCount();
        if ((now - last_flush) >= pdMS_TO_TICKS(default_config.flush_interval_ms)) {
                g_log_sys.stats.last_flush_time = esp_timer_get_time();
                // Hold the mutex for the full file operation to prevent races
                if (xSemaphoreTake(g_log_sys.file_mutex, pdMS_TO_TICKS(1000)) == pdTRUE) {
                    // Flush the current file first
                    if (g_log_sys.log_fd) {
                        if(fclose(g_log_sys.log_fd) == 0)
                            g_log_sys.log_fd = NULL;
                    }
                    
                    // Check the file size and rotate if needed
                    struct stat st;
                    if (stat(g_log_sys.current_filename, &st) == 0 && st.st_size > LOG_MAX_FILE_SIZE) {
                        if (strcmp(g_log_sys.current_filename,LOG_DIR"init_log.txt") == 0) {//Provisioning generated too many error messages
                            remove(LOG_DIR"init_log.txt");
                        }else {                  
                            // Rename the file
                            struct timeval tv;
                            gettimeofday(&tv, NULL);
                            struct tm tm_now;
                            localtime_r(&tv.tv_sec, &tm_now);
                            
                            char new_name[LOG_MAX_FILENAME_LEN];
                            snprintf(new_name, sizeof(new_name), LOG_DIR"%04d-%02d-%02d-%02d%02d.txt",
                                    tm_now.tm_year + 1900, tm_now.tm_mon + 1, tm_now.tm_mday,
                                    tm_now.tm_hour, tm_now.tm_min);
                            
                            if (rename(g_log_sys.current_filename, new_name) == 0) {
                                if(is_net_connected() == true) {
                                    #ifdef ENABLE_UP_LOG_FILE
                                    net_upload_log_file(new_name);
                                    #endif
                                }else{
                                    //The network outage generated too many error messages
                                    remove(new_name);
                                }
                            }
                        }
                    }
                    // Reopen the file
                    g_log_sys.log_fd = fopen(g_log_sys.current_filename, "a");
                    
                    xSemaphoreGive(g_log_sys.file_mutex);
                }else{
                    vTaskDelay(pdMS_TO_TICKS(10));//Yield so the task that holds the mutex can release it
                }
                
            last_flush = now;
        }
    }
    
    // Handle the remaining messages
    if(xSemaphoreTake(g_log_sys.file_mutex, portMAX_DELAY) == pdTRUE){
        if (g_log_sys.log_fd == NULL) {
            if((g_log_sys.log_fd = fopen(g_log_sys.current_filename,"a")) == NULL){
                xSemaphoreGive(g_log_sys.file_mutex);
                vTaskDelete(NULL);
            }
        }
        while (xQueueReceive(g_log_sys.message_queue, &log_buffer, 0) == pdTRUE) {
            fwrite(log_buffer.message,1,strlen(log_buffer.message),g_log_sys.log_fd);
        }
        fclose(g_log_sys.log_fd);
        xSemaphoreGive(g_log_sys.file_mutex);
    }
    
    vTaskDelete(NULL);
}

// Log message handler
static void log_msg_handler(ulog_level_t severity, const char *file_name, int line, char *msg) {
    // Console output in a simpler format
    struct timeval tv;
    gettimeofday(&tv, NULL);

    char timestamp[32];
    format_log_timestamp(timestamp, sizeof(timestamp), tv);
    file_name = extract_filename(file_name);
    printf("%s [%s] %s:%d %s\n", timestamp, level_to_string(severity), file_name, line, msg);
#ifdef ENABLE_LOG_2_FILE
    // Handle the log queue
    if (!g_log_sys.writer_running || !g_log_sys.message_queue) {
        return;
    }
    
    log_queue_msg_t log_msg = {
        .level = severity,
        .timestamp = tv,
        .line = (uint16_t)line,
        .msg_len = 0
    };
    
    // Copy the filename and message
    strncpy(log_msg.file_name, file_name, sizeof(log_msg.file_name) - 1);
    log_msg.file_name[sizeof(log_msg.file_name) - 1] = '\0';
    
    strncpy(log_msg.message, msg, sizeof(log_msg.message) - 1);
    log_msg.message[sizeof(log_msg.message) - 1] = '\0';
    log_msg.msg_len = strlen(log_msg.message);
    
    // Send to the queue
    if (xQueueSend(g_log_sys.message_queue, &log_msg, 0) != pdTRUE) {
        if (!handle_queue_full(&log_msg)) {
            handle_error(LOG_ERROR_QUEUE_FULL);
        }
    } else {
        g_log_sys.stats.total_messages++;
    }
#endif
}

// Delete expired logs
static void delete_expired_logs(void) {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    time_t now = tv.tv_sec;
    
    DIR *dir = opendir(LOG_DIR);
    if (!dir) return;
    
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (entry->d_type == DT_REG && strstr(entry->d_name, ".txt")) {
            int y, m, d;
            if (sscanf(entry->d_name, "%04d-%02d-%02d", &y, &m, &d) == 3) {
                struct tm tm_file = {.tm_year = y - 1900, .tm_mon = m - 1, .tm_mday = d};
                time_t file_time = mktime(&tm_file);
                
                if ((now - file_time) > LOG_RETENTION_DAYS * 86400) {
                    char full_path[128];
                    snprintf(full_path, sizeof(full_path), LOG_DIR"%s", entry->d_name);
                    
                    if (strcmp(g_log_sys.current_filename, full_path) != 0) {
                        if (unlink(full_path) == 0) {
                            OLOG_INFO("Deleted expired log: %s", entry->d_name);
                        }
                    }
                }
            }
        }
    }
    closedir(dir);
}

static void upload_vaild_log(void){
    struct timeval tv;
    gettimeofday(&tv, NULL);
    time_t now = tv.tv_sec;
    
    DIR *dir = opendir(LOG_DIR);
    if (!dir) return;
    
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        if (entry->d_type == DT_REG && strstr(entry->d_name, ".txt")) {
            int y, m, d;
            if (sscanf(entry->d_name, "%04d-%02d-%02d", &y, &m, &d) == 3) {
                struct tm tm_file = {.tm_year = y - 1900, .tm_mon = m - 1, .tm_mday = d};
                time_t file_time = mktime(&tm_file);
                
                if ((now - file_time) < LOG_RETENTION_DAYS * 86400 && (now - file_time) > 1 * 86400 ) {
                    char full_path[128];
                    snprintf(full_path, sizeof(full_path), LOG_DIR"%s", entry->d_name);
                    OLOG_INFO("upload log_file: %s", entry->d_name);
                    net_upload_log_file(full_path);
                }
            }
        }
    }
    closedir(dir);    
}

static void daily_timer_cb(void *arg) {
    delete_expired_logs();

    struct timeval tv;
    gettimeofday(&tv, NULL);
    struct tm tm_now;
    localtime_r(&tv.tv_sec, &tm_now);

    uint64_t us_to_midnight = (86400L - (tm_now.tm_hour * 3600 + tm_now.tm_min * 60 + tm_now.tm_sec)) * 1000000ULL;
    if (us_to_midnight == 0 || us_to_midnight > 86400ULL * 1000000) {
        goto FAILD;
    }

    // Hold the mutex while switching files
    if (xSemaphoreTake(g_log_sys.file_mutex, pdMS_TO_TICKS(1000)) == pdTRUE) {
        if (g_log_sys.log_fd) {
            if(fclose(g_log_sys.log_fd) == 0){
                g_log_sys.log_fd = NULL;
                #ifdef ENABLE_UP_LOG_FILE
                printf("daily_timer_cb upload %s\n",g_log_sys.current_filename);
                net_upload_log_file(g_log_sys.current_filename);
                #endif     
            }else{
                xSemaphoreGive(g_log_sys.file_mutex);
                goto FAILD;
            }
        }else{
            printf("daily_timer_cb g_log_sys.log_fd is NULL\n");
            xSemaphoreGive(g_log_sys.file_mutex);
            goto FAILD;   
        }
        
        snprintf(g_log_sys.current_filename, sizeof(g_log_sys.current_filename),
                 LOG_DIR"%04d-%02d-%02d.txt",
                 tm_now.tm_year + 1900, tm_now.tm_mon + 1, tm_now.tm_mday);

        g_log_sys.log_fd = fopen(g_log_sys.current_filename, "a");
        if (g_log_sys.log_fd == NULL) {
            xSemaphoreGive(g_log_sys.file_mutex);
            goto FAILD;
        }

        xSemaphoreGive(g_log_sys.file_mutex);
    }else{
       goto FAILD;
    }
    printf("daily_timer_cb success after %lld s\n",us_to_midnight/1000/1000);
    esp_timer_start_once(g_log_sys.daily_timer,us_to_midnight);
    return;

FAILD:
    printf("daily_timer_cb faild retry after 1S\n");
    esp_timer_start_once(g_log_sys.daily_timer,1 * 1000 * 1000);
}


// System self-check
static void log_self_test(void) {
    extern size_t calculate_folder_size(const char *folder_path);
    size_t folder_size = calculate_folder_size(LOG_DIR);
    // Check the size of the log directory
    if (folder_size > 10 * 1024 * 1024) {
        g_log_sys.no_log_flag = 1;
    }

    OLOG_INFO("Log Folder size:%d",folder_size);
    
    // Check for the file that disables logging
    FILE *no_log = fopen("/sdcard/NoLog.txt", "r");
    if (no_log) {
        g_log_sys.no_log_flag = 2;
        fclose(no_log);
    }
    
    struct stat st;
    // Check the initialization log size
    if (stat(LOG_DIR"init_log.txt", &st) == 0 && st.st_size > 30 * 1024) {
        g_log_sys.no_log_flag = 3;
        if(unlink(LOG_DIR"init_log.txt") == 0)
            printf("init_log.txt deleted log system will resume after roboot\n");
    }
}

// Public API implementation
void olog_init(void) {
    ulog_init();
    ulog_subscribe(log_msg_handler, ULOG_INFO_LEVEL);
}

void olog_uninit(void) {
    ulog_unsubscribe(log_msg_handler);
}

void log_file_init(void) {
#ifdef ENABLE_LOG_2_FILE
    log_self_test();
    if (g_log_sys.no_log_flag) {
        OLOG_ERROR("Log system disabled, reason: %d", g_log_sys.no_log_flag);
        return;
    }
    
    // Create the log directory
    if (mkdir(LOG_DIR, 0777) != 0 && errno != EEXIST) {
        OLOG_ERROR("Failed to create log directory");
        return;
    }
    
    // Create the mutex
    g_log_sys.file_mutex = xSemaphoreCreateMutex();
    if (!g_log_sys.file_mutex) {
        OLOG_ERROR("Failed to create file mutex");
        return;
    }
    
    // Create the message queue
    g_log_sys.message_queue = xQueueCreate(default_config.queue_size, sizeof(log_queue_msg_t));
    if (!g_log_sys.message_queue) {
        vSemaphoreDelete(g_log_sys.file_mutex);
        OLOG_ERROR("Failed to create message queue");
        return;
    }

    // Open the initial log file
    snprintf(g_log_sys.current_filename, sizeof(g_log_sys.current_filename), LOG_DIR"init_log.txt");
    if((g_log_sys.log_fd = safe_fopen(g_log_sys.current_filename, "a")) == NULL){
        printf("Log system initialized faild\n");
        return;
    }
    
    // Start the writer task
    g_log_sys.writer_running = true;
    if (xTaskCreate(log_writer_task, "log_writer", LOG_WRITER_TASK_STACK_SIZE / sizeof(StackType_t),
                    NULL, LOG_WRITER_TASK_PRIORITY, &g_log_sys.writer_task) != pdPASS) {
        g_log_sys.writer_running = false;
        vQueueDelete(g_log_sys.message_queue);
        vSemaphoreDelete(g_log_sys.file_mutex);
        OLOG_ERROR("Failed to create writer task");
        return;
    }
         
    g_log_sys.system_healthy = true;
    printf("Log system initialized successfully\n");

    // OLOG_INFO("Log system initialized successfully");
    // if (g_log_sys.log_fd == NULL)
    // {
    //     OLOG_ERROR("Log system initialized faild");
    // }
    
#endif
}

void log_file_deinit(void) {
#ifdef ENABLE_LOG_2_FILE
    g_log_sys.writer_running = false;
    
    // Stop the timer
    if (g_log_sys.daily_timer) {
        xTimerStop(g_log_sys.daily_timer, 0);
        xTimerDelete(g_log_sys.daily_timer, 0);
        g_log_sys.daily_timer = NULL;
    }
    
    // Wait for the task to exit
    if (g_log_sys.writer_task) {
        vTaskDelay(pdMS_TO_TICKS(500));
        g_log_sys.writer_task = NULL;
    }
    
    // Release resources
    if (g_log_sys.message_queue) {
        vQueueDelete(g_log_sys.message_queue);
        g_log_sys.message_queue = NULL;
    }
    
    // Close the file directly because the task has stopped and safe_fclose is unnecessary
    if (g_log_sys.log_fd) {
        fflush(g_log_sys.log_fd);
        fsync(fileno(g_log_sys.log_fd));
        fclose(g_log_sys.log_fd);
        g_log_sys.log_fd = NULL;
    }
    
    if (g_log_sys.file_mutex) {
        vSemaphoreDelete(g_log_sys.file_mutex);
        g_log_sys.file_mutex = NULL;
    }
    
    memset(&g_log_sys, 0, sizeof(g_log_sys));
    OLOG_INFO("Log system shutdown completed");
#endif
}

void log_init_timer_after_ntp(void) {
#ifdef ENABLE_LOG_2_FILE
    if (g_log_sys.no_log_flag) {
        // Create the file that explains why logging is disabled
        FILE *f = fopen(LOG_DIR"nolog_reason.txt", "w");
        if (f) {
            fprintf(f, "Log disabled, reason: %d\n", g_log_sys.no_log_flag);
            fclose(f);
            #ifdef ENABLE_UP_LOG_FILE
            net_upload_log_file(LOG_DIR"nolog_reason.txt");
            #endif
            if(g_log_sys.no_log_flag == 1) {
                delete_expired_logs();

                extern size_t calculate_folder_size(const char *folder_path);
                size_t folder_size = calculate_folder_size(LOG_DIR);
                // Check the size of the log directory
                if (folder_size < 10 * 1024 * 1024) {//Reboot immediately after a successful deletion
                    int *ptr = NULL;
                    *ptr = 42;  // Dereference a null pointer to trigger a crash
                }
            }
        }
        return;
    }
    
    struct timeval tv;
    gettimeofday(&tv, NULL);
    struct tm tm_now;
    localtime_r(&tv.tv_sec, &tm_now);
    
    delete_expired_logs();
    upload_vaild_log();

    char daily_filename[LOG_MAX_FILENAME_LEN];
    snprintf(daily_filename, sizeof(daily_filename), LOG_DIR"%04d-%02d-%02d.txt",tm_now.tm_year + 1900, tm_now.tm_mon + 1, tm_now.tm_mday);
    
    // Process the initialization log file
    if (xSemaphoreTake(g_log_sys.file_mutex, pdMS_TO_TICKS(1000)) == pdTRUE){
        if(g_log_sys.log_fd && fclose(g_log_sys.log_fd) == 0 &&
          (g_log_sys.log_fd = fopen(g_log_sys.current_filename,"r")) != NULL){
            FILE *f = fopen(daily_filename,"a");
            if (f) {
                char line_buffer[256];
                if (fseek(g_log_sys.log_fd, 0, SEEK_SET) == 0) {  // Use fseek instead of rewind
                    for (int i = 0; i < 50 && fgets(line_buffer, sizeof(line_buffer), g_log_sys.log_fd); i++) {
                        olog_struct_t *log = (olog_struct_t *)line_buffer;
                        if (log->log_level[1] == 'I') {//Parse log entries into a struct so fields can be read by position without searching
                            if (fputs(line_buffer, f) == EOF) {
                                printf("Failed to write error log to %s\n", daily_filename);
                                break;
                            }
                        }
                    }
                }
                fclose(f);
            }

            // Close the file directly to avoid calling safe_fclose while holding the lock
            if(fclose(g_log_sys.log_fd) == 0){
                g_log_sys.log_fd = NULL;
                if(unlink(g_log_sys.current_filename) == 0)
                    printf("del %s\n", g_log_sys.current_filename);
                strcpy(g_log_sys.current_filename, daily_filename);
                g_log_sys.log_fd = fopen(g_log_sys.current_filename, "a");
            }else
                printf("close init log faild\n");
        }else
            OLOG_ERROR("g_log_sys.log_fd is not existed!");
        xSemaphoreGive(g_log_sys.file_mutex);
    }else
        OLOG_ERROR("xSemaphoreTake faild");
    
    if(g_log_sys.log_fd == NULL){
        printf("g_log_sys.log_fd is NULL try again now\n");
        g_log_sys.log_fd = safe_fopen(g_log_sys.current_filename, "a");
        strcpy(g_log_sys.current_filename, daily_filename);
    }
    
    // Create the daily timer
    if (!g_log_sys.daily_timer) {
        // Calculate the time until midnight
        uint64_t us_to_midnight = (86400L - (tm_now.tm_hour * 3600 + tm_now.tm_min * 60 + tm_now.tm_sec)) * 1000000ULL;
        if (us_to_midnight == 0 || us_to_midnight > 86400ULL * 1000000) {
            us_to_midnight = 1 * 1000 * 1000; // Retry after one second
        }

        esp_timer_create_args_t timer_config = {
            .arg = NULL,
            .name = "daily_log",
            .dispatch_method = ESP_TIMER_TASK,
            .callback = daily_timer_cb
        };

        if(esp_timer_create(&timer_config, &g_log_sys.daily_timer) == ESP_OK && 
           esp_timer_start_once(g_log_sys.daily_timer, us_to_midnight) == ESP_OK){
            OLOG_INFO("log sys daily timer init success next triger time %lld", us_to_midnight);
        }else{
            //Error handling
            OLOG_ERROR("log sys daily timer init faild");
        }
    }
#endif
}

// Status query API
bool log_system_is_healthy(void) {
    return g_log_sys.system_healthy;
}

void log_get_performance_stats(log_performance_stats_t *stats) {
    if (stats) {
        memcpy(stats, &g_log_sys.stats, sizeof(log_performance_stats_t));
    }
}

void log_configure_queue(const log_queue_config_t *config) {
    // Update the supported configuration parameters at runtime
    if (config) {
        // Changes to settings such as queue size take effect after a reboot
        OLOG_WARN("Runtime configuration change not fully supported");
    }
}

void log_emergency_flush(void) {
    if (g_log_sys.log_fd && g_log_sys.file_mutex) {
        if (xSemaphoreTake(g_log_sys.file_mutex, pdMS_TO_TICKS(1000)) == pdTRUE) {
            fflush(g_log_sys.log_fd);
            fsync(fileno(g_log_sys.log_fd));
            xSemaphoreGive(g_log_sys.file_mutex);
        }
    }
}