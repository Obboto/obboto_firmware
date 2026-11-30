#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "file_index_storage_test.c"
#include "file_index/file_index_test.c"

// Declare the test functions
void file_index_storage_run_tests();
void file_index_storage_performance_test();
void file_index_storage_first_unit_test();
void file_index_run_tests();

// Test task
void test_task(void *pvParameters) {
    ESP_LOGI(TAG, "文件索引存储测试开始...");
    
    // Wait for the system to stabilize
    vTaskDelay(pdMS_TO_TICKS(1000));
    
    // Run the file_index_storage tests
    file_index_storage_run_tests();
    file_index_storage_performance_test();
    file_index_storage_first_unit_test();
    
    ESP_LOGI(TAG, "file_index_storage测试完成，开始file_index测试...");
    
    // Run the file_index tests
    file_index_run_tests();
    
    ESP_LOGI(TAG, "所有测试完成！");
    
    // Delete the task
    vTaskDelete(NULL);
}

// Start the tests from main.c
void start_file_index_storage_test() {
    xTaskCreate(test_task, "file_index_test", 16384, NULL, 5, NULL);  // Increase the stack size to run more tests
}

// Uncomment the code below to run the tests on their own
/*
void app_main() {
    start_file_index_storage_test();
}
*/