#include "file_index_storage_c_interface.h"
#include <stdio.h>
#include <string.h>
#include <assert.h>

// ESP-IDF logging
#include "esp_log.h"

static const char* TAG = "FILE_INDEX_TEST";

// Test basic operations
void test_basic_operations() {
    ESP_LOGI(TAG, "开始基本操作测试...");
    
    // Create storage with up to three units, five filenames per unit, and a 32-byte filename limit
    file_index_storage_handle_t storage = file_index_storage_create(3, 32, 5);
    assert(storage != NULL);
    
    // Check the initial state
    assert(file_index_storage_is_empty(storage) == true);
    assert(file_index_storage_get_count(storage) == 0);
    
    // Add some files
    assert(file_index_storage_add_file(storage, "file1.txt") == true);
    assert(file_index_storage_add_file(storage, "file2.txt") == true);
    assert(file_index_storage_add_file(storage, "file3.txt") == true);
    
    // Check the state
    assert(file_index_storage_is_empty(storage) == false);
    assert(file_index_storage_get_count(storage) == 3);
    
    // Remove files and verify FIFO ordering
    char filename[32];
    assert(file_index_storage_pop_file(storage, filename) == true);
    assert(strcmp(filename, "file1.txt") == 0);
    
    assert(file_index_storage_pop_file(storage, filename) == true);
    assert(strcmp(filename, "file2.txt") == 0);
    
    assert(file_index_storage_get_count(storage) == 1);
    
    assert(file_index_storage_pop_file(storage, filename) == true);
    assert(strcmp(filename, "file3.txt") == 0);
    
    // Storage should now be empty
    assert(file_index_storage_is_empty(storage) == true);
    assert(file_index_storage_get_count(storage) == 0);
    
    // Try removing a file from the empty queue
    assert(file_index_storage_pop_file(storage, filename) == false);
    
    file_index_storage_destroy(storage);
    ESP_LOGI(TAG, "基本操作测试通过！");
}

// Test unit boundaries
void test_unit_boundary() {
    ESP_LOGI(TAG, "开始单元边界测试...");
    
    // Create storage with two units that hold two filenames each
    file_index_storage_handle_t storage = file_index_storage_create(2, 16, 2);
    assert(storage != NULL);
    
    // Fill the first unit
    assert(file_index_storage_add_file(storage, "f1.txt") == true);
    assert(file_index_storage_add_file(storage, "f2.txt") == true);
    assert(file_index_storage_get_count(storage) == 2);
    
    // Add a third file to trigger allocation of another unit
    assert(file_index_storage_add_file(storage, "f3.txt") == true);
    assert(file_index_storage_get_count(storage) == 3);
    
    // Keep adding files
    assert(file_index_storage_add_file(storage, "f4.txt") == true);
    assert(file_index_storage_get_count(storage) == 4);
    
    // Adding a fifth file should fail because storage is full
    assert(file_index_storage_add_file(storage, "f5.txt") == false);
    assert(file_index_storage_get_count(storage) == 4);
    
    // Remove files and verify their order
    char filename[16];
    assert(file_index_storage_pop_file(storage, filename) == true);
    assert(strcmp(filename, "f1.txt") == 0);
    
    assert(file_index_storage_pop_file(storage, filename) == true);
    assert(strcmp(filename, "f2.txt") == 0);
    
    // Storage should now accept more files
    assert(file_index_storage_add_file(storage, "f5.txt") == true);
    assert(file_index_storage_get_count(storage) == 3);
    
    file_index_storage_destroy(storage);
    ESP_LOGI(TAG, "单元边界测试通过！");
}

// Test a large data set
void test_large_data() {
    ESP_LOGI(TAG, "开始大量数据测试...");
    
    // Create a larger storage instance
    file_index_storage_handle_t storage = file_index_storage_create(10, 20, 10);
    assert(storage != NULL);
    
    char filename[20];
    
    // Add a large number of files
    for (int i = 0; i < 50; i++) {
        snprintf(filename, sizeof(filename), "file_%03d.txt", i);
        bool result = file_index_storage_add_file(storage, filename);
        if (!result) {
            ESP_LOGI(TAG, "在第%d个文件时达到容量限制", i);
            break;
        }
    }
    
    uint32_t count = file_index_storage_get_count(storage);
    ESP_LOGI(TAG, "成功添加了%lu个文件", count);
    
    // Remove half of the files
    for (uint32_t i = 0; i < count / 2; i++) {
        assert(file_index_storage_pop_file(storage, filename) == true);
        char expected[20];
        snprintf(expected, sizeof(expected), "file_%03lu.txt", i);
        assert(strcmp(filename, expected) == 0);
    }
    
    ESP_LOGI(TAG, "剩余文件数量: %lu", file_index_storage_get_count(storage));
    
    file_index_storage_destroy(storage);
    ESP_LOGI(TAG, "大量数据测试通过！");
}

// Test error handling
void test_error_handling() {
    ESP_LOGI(TAG, "开始错误处理测试...");
    
    // Test a null pointer
    assert(file_index_storage_add_file(NULL, "test.txt") == false);
    assert(file_index_storage_pop_file(NULL, NULL) == false);
    assert(file_index_storage_get_count(NULL) == 0);
    assert(file_index_storage_is_empty(NULL) == true);
    
    // Test invalid parameters
    file_index_storage_handle_t storage = file_index_storage_create(1, 10, 1);
    assert(storage != NULL);
    
    assert(file_index_storage_add_file(storage, NULL) == false);
    
    char filename[10];
    assert(file_index_storage_pop_file(storage, NULL) == false);
    
    file_index_storage_destroy(storage);
    
    // Test repeated destruction
    file_index_storage_destroy(NULL);
    
    ESP_LOGI(TAG, "错误处理测试通过！");
}

// Main test function
void file_index_storage_run_tests() {
    ESP_LOGI(TAG, "=== 开始文件索引存储测试 ===");
    
    test_basic_operations();
    test_unit_boundary();
    test_large_data();
    test_error_handling();
    
    ESP_LOGI(TAG, "=== 所有测试通过！ ===");
}

// Performance test
void file_index_storage_performance_test() {
    ESP_LOGI(TAG, "=== 开始性能测试 ===");
    
    file_index_storage_handle_t storage = file_index_storage_create(20, 32, 20);
    assert(storage != NULL);
    
    char filename[32];
    const int test_count = 1000;
    
    // Measure insertion performance
    int64_t start_time = esp_timer_get_time();
    for (int i = 0; i < test_count; i++) {
        snprintf(filename, sizeof(filename), "perf_test_%d.txt", i);
        if (!file_index_storage_add_file(storage, filename)) {
            ESP_LOGI(TAG, "在第%d次添加时达到容量限制", i);
            break;
        }
    }
    int64_t add_time = esp_timer_get_time() - start_time;
    
    uint32_t actual_count = file_index_storage_get_count(storage);
    ESP_LOGI(TAG, "添加%lu个文件耗时: %lld微秒, 平均每个: %.2f微秒", 
             actual_count, add_time, (double)add_time / actual_count);
    
    // Measure removal performance
    start_time = esp_timer_get_time();
    uint32_t pop_count = 0;
    while (file_index_storage_pop_file(storage, filename)) {
        pop_count++;
    }
    int64_t pop_time = esp_timer_get_time() - start_time;
    
    ESP_LOGI(TAG, "取出%lu个文件耗时: %lld微秒, 平均每个: %.2f微秒", 
             pop_count, pop_time, (double)pop_time / pop_count);
    
    file_index_storage_destroy(storage);
    ESP_LOGI(TAG, "=== 性能测试完成 ===");
}

//Test first-unit behavior
void file_index_storage_first_unit_test() {
    file_index_storage_handle_t storage = file_index_storage_create(3, 20, 8);
    assert(storage != NULL);

    //Push six entries, then remove them
    char file_name[20];
    for (int i = 0; i < 6; i++)
    {
        memset(file_name,0,sizeof(file_name));
        sniprintf(file_name,sizeof(file_name),"file_%d.txt",i);
        assert(file_index_storage_add_file(storage,file_name) == true);
    }
    for (int i = 0; i < 6; i++)
    {
        char expect_file_name[20] = {0};
        memset(file_name,0,sizeof(file_name));
        sniprintf(expect_file_name,sizeof(expect_file_name),"file_%d.txt",i);
        assert(file_index_storage_pop_file(storage,file_name) == true);
        assert(strcmp(file_name,expect_file_name) == 0);
    }

    //Push and pop one entry, repeating six times
    for (int i = 0; i < 6; i++)
    {
        char filename[40] = {0};
        char expect_file_name[40] = {0};
        sniprintf(filename,sizeof(filename),"file_%d.txt",i);
        assert(file_index_storage_add_file(storage,filename) == true);
        assert(file_index_storage_pop_file(storage,expect_file_name) == true);
        assert(strcmp(filename,expect_file_name) == 0);
    }

    //Push and pop one entry, repeating 12 times
    for (int i = 0; i < 12; i++)
    {
        char filename[40] = {0};
        char expect_file_name[40] = {0};
        sniprintf(filename,sizeof(filename),"file_%d.txt",i);
        assert(file_index_storage_add_file(storage,filename) == true);
        assert(file_index_storage_pop_file(storage,expect_file_name) == true);
        assert(strcmp(filename,expect_file_name) == 0);
    }

    //Push and pop one entry, repeating 18 times
    for (int i = 0; i < 18; i++)
    {
        char filename[40] = {0};
        char expect_file_name[40] = {0};
        sniprintf(filename,sizeof(filename),"file_%d.txt",i);
        assert(file_index_storage_add_file(storage,filename) == true);
        assert(file_index_storage_pop_file(storage,expect_file_name) == true);
        assert(strcmp(filename,expect_file_name) == 0);
    }

    //Fill storage by adding many files
    char filename[20];
    for (int i = 0; i < 50; i++) {
        snprintf(filename, sizeof(filename), "file_%03d.txt", i);
        bool result = file_index_storage_add_file(storage, filename);
        if (!result) {
            ESP_LOGI(TAG, "在第%d个文件时达到容量限制", i);
            break;
        }
    }
    
    uint32_t count = file_index_storage_get_count(storage);
    ESP_LOGI(TAG, "成功添加了%lu个文件", count);
    
    // Remove all files
    for (uint32_t i = 0; i < count ; i++) {
        assert(file_index_storage_pop_file(storage, filename) == true);
        char expected[20];
        snprintf(expected, sizeof(expected), "file_%03lu.txt", i);
        assert(strcmp(filename, expected) == 0);
    }
    
    ESP_LOGI(TAG, "剩余文件数量: %lu", file_index_storage_get_count(storage));

    //Push and pop one entry, repeating six times
    for (int i = 0; i < 6; i++)
    {
        char filename[40] = {0};
        char expect_file_name[40] = {0};
        sniprintf(filename,sizeof(filename),"file_%d.txt",i);
        assert(file_index_storage_add_file(storage,filename) == true);
        assert(file_index_storage_pop_file(storage,expect_file_name) == true);
        assert(strcmp(filename,expect_file_name) == 0);
    }

    //Push and pop one entry, repeating 12 times
    for (int i = 0; i < 12; i++)
    {
        char filename[40] = {0};
        char expect_file_name[40] = {0};
        sniprintf(filename,sizeof(filename),"file_%d.txt",i);
        assert(file_index_storage_add_file(storage,filename) == true);
        assert(file_index_storage_pop_file(storage,expect_file_name) == true);
        assert(strcmp(filename,expect_file_name) == 0);
    }

    //Push and pop one entry, repeating 18 times
    for (int i = 0; i < 18; i++)
    {
        char filename[40] = {0};
        char expect_file_name[40] = {0};
        sniprintf(filename,sizeof(filename),"file_%d.txt",i);
        assert(file_index_storage_add_file(storage,filename) == true);
        assert(file_index_storage_pop_file(storage,expect_file_name) == true);
        assert(strcmp(filename,expect_file_name) == 0);
    }
    count = file_index_storage_get_count(storage);
    ESP_LOGI(TAG, "剩余%lu个文件", count);

    //Push 12 entries, half of capacity
    for (int i = 0; i < 12; i++)
    {
        char filename[20] = {0};
        sniprintf(filename,sizeof(filename),"file_%d.txt",i);
        assert(file_index_storage_add_file(storage,filename) == true);
    }
    count = file_index_storage_get_count(storage);
    ESP_LOGI(TAG, "剩余%lu个文件", count);

    //Pop six entries, half of the current count
    for (int i = 0; i < 6; i++)
    {
        char filename[20] = {0};
        char expect_file_name[20] = {0};
        sniprintf(expect_file_name,sizeof(filename),"file_%d.txt",i);
        assert(file_index_storage_pop_file(storage,filename) == true);
        assert(strcmp(filename,expect_file_name) == 0);
    }

    count = file_index_storage_get_count(storage);
    ESP_LOGI(TAG, "剩余%lu个文件", count);

    //Fill storage by adding many files
    for (int i = 0; i < 50; i++) {
        char filename[20] = {0};
        snprintf(filename, sizeof(filename), "file_%d.txt", 12+i);
        bool result = file_index_storage_add_file(storage, filename);
        if (!result) {
            ESP_LOGI(TAG, "在第%d个文件时达到容量限制", i);
            break;
        }
    }
    count = file_index_storage_get_count(storage);
    ESP_LOGI(TAG, "剩余%lu个文件", count);//Full capacity is unavailable until all entries in the first unit have been popped and its memory freed

    //Remove all entries and verify their order
    {
    char filename[20] = {0};
    int lastvalue = 0;
    while (file_index_storage_pop_file(storage,filename) == true)
    {
        int value = 0;
        sscanf(filename,"file_%d.txt",&value);
        // if (value < lastvalue )
        // {
        //     printf("test error%d");
        // }else{
        //     lastvalue = value;
        // }
        // printf("%s\n",filename);
        assert(value > lastvalue);
        lastvalue = value;
    }
    }
}

//Test memory handling