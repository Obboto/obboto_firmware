// obboto log - Optimized queue-based logging system
#pragma once
#include "ulog.h"
#include <stdbool.h>
#include <stdint.h>
#include <time.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ENABLE_LOG_2_FILE
#define ENABLE_UP_LOG_FILE

// Logging macros
#define OLOG_DEBUG(...) ulog_message(ULOG_DEBUG_LEVEL, __FILE__, __LINE__, __VA_ARGS__)
#define OLOG_INFO(...) ulog_message(ULOG_INFO_LEVEL, __FILE__, __LINE__, __VA_ARGS__)
#define OLOG_WARN(...) ulog_message(ULOG_WARNING_LEVEL, __FILE__, __LINE__, __VA_ARGS__)
#define OLOG_ERROR(...) ulog_message(ULOG_ERROR_LEVEL, __FILE__, __LINE__, __VA_ARGS__)

// System configuration constants
#define LOG_QUEUE_SIZE 32
#define LOG_BATCH_SIZE 8
#define LOG_BUFFER_SIZE (128)
#define LOG_WRITE_BUFFER_SIZE 4096
#define LOG_FLUSH_INTERVAL_MS 5000
#define LOG_MAX_FILENAME_LEN 64

// Error types
typedef enum {
    LOG_OK = 0,
    LOG_ERROR_QUEUE_FULL,
    LOG_ERROR_FILE_OPEN,
    LOG_ERROR_FILE_WRITE,
    LOG_ERROR_MEMORY,
    LOG_ERROR_TASK_CREATE
} log_error_t;

// Queue policies
typedef enum {
    LOG_QUEUE_POLICY_DROP_OLDEST,
    LOG_QUEUE_POLICY_DROP_NEWEST,
    LOG_QUEUE_POLICY_BLOCK_CALLER
} log_queue_policy_t;

typedef struct __attribute__((packed)){
    char time_year       [5];
    char time_month      [3];
    char time_day        [3];
    char time_hour       [3];
    char time_minute     [3];
    char time_second     [3];
    char time_millisecond[7];

    char log_level[4];
    char log_load[LOG_BUFFER_SIZE-31];
}olog_struct_t;

// Log message structure
typedef struct {
    ulog_level_t level;
    struct timeval timestamp;
    uint16_t msg_len;
    uint16_t line;
    char file_name[32];
    char message[LOG_BUFFER_SIZE];
} log_queue_msg_t;

// Queue configuration
typedef struct {
    uint16_t queue_size;
    uint16_t batch_size;
    uint32_t flush_interval_ms;
    uint32_t max_file_size;
    log_queue_policy_t drop_policy;
} log_queue_config_t;

// Performance statistics
typedef struct {
    uint32_t total_messages;
    uint32_t dropped_messages;
    uint32_t queue_full_count;
    uint32_t batch_write_count;
    uint32_t avg_queue_usage;
    uint64_t last_flush_time;
    uint32_t file_error_count;
    time_t last_error_time;
} log_performance_stats_t;

// Core API
void olog_init(void);
void olog_uninit(void);
void log_file_init(void);
void log_file_deinit(void);
void log_init_timer_after_ntp(void);

// Status query API
bool log_system_is_healthy(void);
void log_get_performance_stats(log_performance_stats_t *stats);
void log_configure_queue(const log_queue_config_t *config);
void log_emergency_flush(void);

#ifdef __cplusplus
}
#endif
