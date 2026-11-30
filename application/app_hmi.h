#pragma once

#include "esp_err.h"
#include "obboto_bsp_config.h"

#ifdef __cplusplus
extern "C" {
#endif

// Interaction control commands
typedef enum {
    INTERACTIVE_CMD_DISABLE = 0,
    INTERACTIVE_CMD_ENABLE = 1
} interactive_cmd_t;

// Interaction control message structure
typedef struct {
    interactive_cmd_t cmd;
} interactive_msg_t;

// PIR interaction levels
typedef enum {
    PIR_LEVEL_LOW = 1,      // Low
    PIR_LEVEL_MEDIUM = 2,   // Medium (default)
    PIR_LEVEL_HIGH = 3,     // High
    PIR_LEVEL_MAX
} pir_interaction_level_t;

// Function declarations
void app_hmi_init(int factory_version);

/**
 * @brief Set the interaction state
 * @param state Interaction state (0 = disabled, 1 = enabled)
 */
void app_hmi_set_interactive(uint8_t state);

/**
 * @brief Set the delay state
 * @param state Delay state (0 = disabled, 1 = enabled)
 */
void app_hmi_set_delay_state(bool state);

/**
 * @brief Send a GIF path
 * @param path GIF path
 * @return Whether the path was sent successfully
 */
esp_err_t app_hmi_send_gif_path(const char* path);

/**
 * @brief Set the PIR interaction level
 * @param level PIR interaction level (0 = low, 1 = medium, 2 = high)
 * @return Whether the update succeeded
 */
bool app_hmi_set_pir_level(pir_interaction_level_t level);

/**
 * @brief Get the current PIR interaction level
 * @return Current PIR interaction level
 */
pir_interaction_level_t app_hmi_get_pir_level(void);
void pir_adj_sensitive(int sensitive_level,int pir_num);

#ifdef __cplusplus
}
#endif
