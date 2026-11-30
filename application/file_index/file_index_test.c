#include "file_index_interface.h"
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <sys/stat.h>
#include <unistd.h>

// ESP-IDF logging
#include "esp_log.h"
#include "esp_timer.h"

static const char* TAG_FILE_INDEX = "FILE_INDEX_TEST";

// Test folder path
#define TEST_FOLDER "/sdcard/test_files"
#define TEST_FOLDER_SIZE 1024 * 1024  // 1MB
#define MAX_DELETE_FILES 5

// Helper to create the test directory
bool create_test_directory() {
    struct stat st = {0};
    if (stat(TEST_FOLDER, &st) == -1) {
        if (mkdir(TEST_FOLDER, 0755) != 0) {
            ESP_LOGE(TAG_FILE_INDEX, "无法创建测试目录: %s", TEST_FOLDER);
            return false;
        }
    }
    return true;
}

// Helper to create a test file
bool create_test_file(const char* filename, size_t size) {
    char full_path[256];
    snprintf(full_path, sizeof(full_path), "%s/%s", TEST_FOLDER, filename);
    
    FILE* file = fopen(full_path, "w");
    if (!file) {
        ESP_LOGE(TAG_FILE_INDEX, "无法创建测试文件: %s", full_path);
        return false;
    }
    
    // Write the specified amount of data
    for (size_t i = 0; i < size; i++) {
        fputc('A' + (i % 26), file);
    }
    
    fclose(file);
    ESP_LOGI(TAG_FILE_INDEX, "创建测试文件: %s (大小: %zu字节)", full_path, size);
    return true;
}

// Helper to delete a test file
void delete_test_file(const char* filename) {
    char full_path[256];
    snprintf(full_path, sizeof(full_path), "%s/%s", TEST_FOLDER, filename);
    unlink(full_path);
}

// Helper to clean up the test directory
void cleanup_test_directory() {
    // Delete the test files
    delete_test_file("test1.txt");
    delete_test_file("test2.txt");
    delete_test_file("test3.txt");
    delete_test_file("large_file.txt");
    delete_test_file("small_file.txt");
    
    // Remove the directory
    rmdir(TEST_FOLDER);
}

// Test the constructors
void test_file_index_constructors() {
    ESP_LOGI(TAG_FILE_INDEX, "开始构造函数测试...");
    
    // Test the constructor with all parameters
    file_index_handle_t index1 = file_index_create(TEST_FOLDER, TEST_FOLDER_SIZE, MAX_DELETE_FILES, 10, 64, 8);
    assert(index1 != NULL);
    file_index_destroy(index1);
    
    // Test the simplified constructor
    file_index_handle_t index2 = file_index_create_simple(TEST_FOLDER, TEST_FOLDER_SIZE, MAX_DELETE_FILES);
    assert(index2 != NULL);
    file_index_destroy(index2);
    
    // Test the basic constructor
    file_index_handle_t index3 = file_index_create_basic(TEST_FOLDER, TEST_FOLDER_SIZE);
    assert(index3 != NULL);
    file_index_destroy(index3);
    
    ESP_LOGI(TAG_FILE_INDEX, "构造函数测试通过！");
}

// Test basic operations
void test_file_index_basic_operations() {
    ESP_LOGI(TAG_FILE_INDEX, "开始基本操作测试...");
    
    // Create the test directory and files
    assert(create_test_directory() == true);
    assert(create_test_file("test1.txt", 100) == true);
    assert(create_test_file("test2.txt", 200) == true);
    
    // Create a file_index instance
    file_index_handle_t index = file_index_create_basic(TEST_FOLDER, TEST_FOLDER_SIZE);
    assert(index != NULL);
    
    // Test the new getters
    assert(file_index_get_total_space(index) == TEST_FOLDER_SIZE);
    assert(file_index_get_used_space(index) == 0);  // The initial value should be zero
    assert(file_index_get_available_space(index) == TEST_FOLDER_SIZE);
    assert(file_index_get_max_delete_files(index) == 10);  // Default value
    assert(strcmp(file_index_get_folder_path(index), TEST_FOLDER) == 0);
    assert(file_index_get_file_count(index) == 0);
    assert(file_index_is_storage_empty(index) == true);
    assert(file_index_is_storage_valid(index) == true);
    
    // Test require_add_new_file
    assert(file_index_require_add_new_file(index, 100) == true);  // There should be enough space
    assert(file_index_require_add_new_file(index, TEST_FOLDER_SIZE + 1) == false);  // This exceeds capacity
    
    // Test add_new_file
    char full_path1[256], full_path2[256];
    snprintf(full_path1, sizeof(full_path1), "%s/test1.txt", TEST_FOLDER);
    snprintf(full_path2, sizeof(full_path2), "%s/test2.txt", TEST_FOLDER);
    
    assert(file_index_add_new_file(index, full_path1) == true);
    // Verify the state changes
    assert(file_index_get_file_count(index) == 1);
    assert(file_index_is_storage_empty(index) == false);
    assert(file_index_get_used_space(index) == 100);
    assert(file_index_get_available_space(index) == TEST_FOLDER_SIZE - 100);
    
    assert(file_index_add_new_file(index, full_path2) == true);
    // Verify the state changes
    assert(file_index_get_file_count(index) == 2);
    assert(file_index_get_used_space(index) == 300);  // 100 + 200
    
    // Attempt to add a file at a nonexistent path
    assert(file_index_add_new_file(index, "/invalid/path/file.txt") == false);
    
    file_index_destroy(index);
    cleanup_test_directory();
    
    ESP_LOGI(TAG_FILE_INDEX, "基本操作测试通过！");
}

// Test file management
void test_file_management() {
    ESP_LOGI(TAG_FILE_INDEX, "开始文件管理测试...");
    
    // Create the test directory and files
    assert(create_test_directory() == true);
    
    // Create a small file_index to test deletions
    file_index_handle_t index = file_index_create(TEST_FOLDER, 500, 3, 5, 32, 4);  // Capacity of 500 bytes
    assert(index != NULL);
    
    // Create multiple test files
    assert(create_test_file("file1.txt", 100) == true);
    assert(create_test_file("file2.txt", 150) == true);
    assert(create_test_file("file3.txt", 200) == true);
    assert(create_test_file("file4.txt", 100) == true);
    
    char full_path[256];
    
    // Add the files to the index
    snprintf(full_path, sizeof(full_path), "%s/file1.txt", TEST_FOLDER);
    assert(file_index_add_new_file(index, full_path) == true);
    
    snprintf(full_path, sizeof(full_path), "%s/file2.txt", TEST_FOLDER);
    assert(file_index_add_new_file(index, full_path) == true);
    
    snprintf(full_path, sizeof(full_path), "%s/file3.txt", TEST_FOLDER);
    assert(file_index_add_new_file(index, full_path) == true);
    
    // Storage should now be almost full (100 + 150 + 200 = 450 bytes)
    // Adding another file should trigger deletion of an older file
    snprintf(full_path, sizeof(full_path), "%s/file4.txt", TEST_FOLDER);
    assert(file_index_require_add_new_file(index, 100) == true);  // Deleting older files should make room
    assert(file_index_add_new_file(index, full_path) == true);
    
    file_index_destroy(index);
    cleanup_test_directory();
    
    ESP_LOGI(TAG_FILE_INDEX, "文件管理测试通过！");
}

// Test error handling
void test_file_index_error_handling() {
    ESP_LOGI(TAG_FILE_INDEX, "开始错误处理测试...");
    
    // Test a null pointer
    assert(file_index_require_add_new_file(NULL, 100) == false);
    assert(file_index_add_new_file(NULL, "test.txt") == false);
    
    // Test an invalid path
    file_index_handle_t index = file_index_create_basic("/invalid/path", 1024);
    if (index != NULL) {
        // If creation succeeds, test adding an invalid file
        assert(file_index_add_new_file(index, "/invalid/path/nonexistent.txt") == false);
        file_index_destroy(index);
    }
    
    // Test repeated destruction
    file_index_destroy(NULL);
    
    ESP_LOGI(TAG_FILE_INDEX, "错误处理测试通过！");
}

// Test storage integration
void test_storage_integration() {
    ESP_LOGI(TAG_FILE_INDEX, "开始存储集成测试...");
    
    assert(create_test_directory() == true);
    
    // Create a small storage instance to test unit boundaries
    file_index_handle_t index = file_index_create(TEST_FOLDER, 2048, 10, 4, 32, 2);  // Four units holding two files each, for eight files total
    assert(index != NULL);
    
    char filename[32];
    char full_path[256];
    
    // Create and add multiple files to exercise storage unit allocation
    for (int i = 0; i < 8; i++) {
        snprintf(filename, sizeof(filename), "storage_test_%d.txt", i);
        assert(create_test_file(filename, 50) == true);
        
        snprintf(full_path, sizeof(full_path), "%s/%s", TEST_FOLDER, filename);
        assert(file_index_add_new_file(index, full_path) == true);
    }
    
    file_index_destroy(index);
    
    // Clean up the test files
    for (int i = 0; i < 8; i++) {
        snprintf(filename, sizeof(filename), "storage_test_%d.txt", i);
        delete_test_file(filename);
    }
    
    cleanup_test_directory();
    
    ESP_LOGI(TAG_FILE_INDEX, "存储集成测试通过！");
}

#include <dirent.h>
#include <sys/stat.h>
// Performance test
void test_performance() {
    ESP_LOGI(TAG_FILE_INDEX, "开始性能测试...");
    
    assert(create_test_directory() == true);

    const char * folder_name = "/sdcard/sorts_file";
    
    file_index_handle_t index = file_index_create(folder_name, 1024*1024*100, 50, 200, 64, 32);//10K, allow 50 deletions, 20 groups of 10 each
    assert(index != NULL);
    
    const int test_count = 100;
    char filename[64];
    char full_path[256];
    
    // Create a test file
    // for (int i = 0; i < test_count; i++) {
    //     snprintf(filename, sizeof(filename), "perf_test_%03d.txt", i);
    //     create_test_file(filename, 50);
    // }
    
    // Measure insertion performance
    int64_t start_time = esp_timer_get_time();
    // for (int i = 0; i < test_count; i++) {
    //     snprintf(filename, sizeof(filename), "perf_test_%03d.txt", i);
    //     snprintf(full_path, sizeof(full_path), "%s/%s", TEST_FOLDER, filename);
        
    //     if (!file_index_require_add_new_file(index, 50)) {
    //         ESP_LOGI(TAG_FILE_INDEX, "Insufficient space for file %d", i);
    //         break;
    //     }
        
    //     if (!file_index_add_new_file(index, full_path)) {
    //         ESP_LOGI(TAG_FILE_INDEX, "Could not add file %d", i);
    //         break;
    //     }
    // }

    int nums = 0;

    DIR *dir = opendir(folder_name);
    if (!dir) {
       ESP_LOGI(TAG_FILE_INDEX,"Failed to open dir: %s", folder_name);
        return 0;
    }

    struct dirent *entry;
    struct stat st;
    char fullpath[256];

    while ((entry = readdir(dir)) != NULL) {
        snprintf(fullpath, sizeof(fullpath)-1, "%s/%s", folder_name, entry->d_name);
        // printf("%s\n",fullpath);

        // Skip . and ..
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;

        // if (stat(fullpath, &st) == 0) {
        //     if (S_ISREG(st.st_mode)) {
        //         if (!file_index_require_add_new_file(index, 0)) {
        //             ESP_LOGI(TAG_FILE_INDEX, "Insufficient space for file %s", entry->d_name);
        //             break;
        //         }
                
        //         if (!file_index_add_new_file_info(index, fullpath , (long long)st.st_mtime , st.st_size)) {
        //             ESP_LOGI(TAG_FILE_INDEX, "Could not add file %s", entry->d_name);
        //             break;
        //         }
        //         nums++;
        //     }
        // }
        if (!file_index_require_add_new_file(index, 0)) {
            ESP_LOGI(TAG_FILE_INDEX, "在%s文件时空间不足", entry->d_name);
            break;
        }
        
        if (!file_index_add_new_file_info(index, fullpath , 0 , 0)) {
            ESP_LOGI(TAG_FILE_INDEX, "在%s文件时添加失败", entry->d_name);
            break;
        }
        nums++;
    }

    closedir(dir);
    int64_t add_time = esp_timer_get_time() - start_time;
    
    ESP_LOGI(TAG_FILE_INDEX, "添加%d个文件耗时: %lld微秒, 平均每个: %.2f微秒",  nums, add_time, (double)add_time / nums);

    start_time = esp_timer_get_time();
    file_index_load_all_file_info(index);
    add_time = esp_timer_get_time() - start_time;
    
    ESP_LOGI(TAG_FILE_INDEX, "加载文件耗时: %lld微秒", add_time);


    start_time = esp_timer_get_time();
    file_index_sort(index);
    add_time = esp_timer_get_time() - start_time;
    
    ESP_LOGI(TAG_FILE_INDEX, "排序%d个文件耗时: %lld微秒, 平均每个: %.2f微秒", nums, add_time, (double)add_time / nums);

    // vTaskDelay(5*1000);



    // file_index_print_all_file_info(index);
    
    // file_index_destroy(index);
    
    // Clean up the test files
    // for (int i = 0; i < test_count; i++) {
    //     snprintf(filename, sizeof(filename), "perf_test_%03d.txt", i);
    //     delete_test_file(filename);
    // }
    
    // cleanup_test_directory();
    
    ESP_LOGI(TAG_FILE_INDEX, "性能测试完成！");
}

// Test the new interfaces
void test_new_interfaces() {
    ESP_LOGI(TAG_FILE_INDEX, "开始新接口测试...");
    
    assert(create_test_directory() == true);
    
    // Test different constructor configurations
    file_index_handle_t index1 = file_index_create(TEST_FOLDER, 2048, 3, 5, 32, 4);
    assert(index1 != NULL);
    assert(file_index_get_total_space(index1) == 2048);
    assert(file_index_get_max_delete_files(index1) == 3);
    assert(file_index_get_storage_unit_count(index1) == 0);  // Start with no units
    file_index_destroy(index1);
    
    // Test storage unit allocation
    file_index_handle_t index2 = file_index_create(TEST_FOLDER, 1024, 5, 4, 32, 2);  // Four units holding two files each, for eight files total
    assert(index2 != NULL);
    
    // Create and add test files
    char filename[32];
    char full_path[256];
    
    for (int i = 0; i < 7; i++) {  // Adding seven files should allocate four units
        snprintf(filename, sizeof(filename), "unit_test_%d.txt", i);
        assert(create_test_file(filename, 30) == true);
        
        snprintf(full_path, sizeof(full_path), "%s/%s", TEST_FOLDER, filename);
        assert(file_index_add_new_file(index2, full_path) == true);
        
        // Verify the file count
        assert(file_index_get_file_count(index2) == (uint32_t)(i + 1));
        assert(file_index_get_used_space(index2) == (uint32_t)(30 * (i + 1)));
    }
    
    // Verify that seven files at two per unit require four units
    assert(file_index_get_storage_unit_count(index2) == 4);
    assert(file_index_is_storage_empty(index2) == false);
    
    ESP_LOGI(TAG_FILE_INDEX, "文件数量: %lu, 单元数量: %u, 已用空间: %lu", 
             file_index_get_file_count(index2), 
             file_index_get_storage_unit_count(index2),
             file_index_get_used_space(index2));
    
    file_index_destroy(index2);
    
    // Clean up the test files
    for (int i = 0; i < 7; i++) {
        snprintf(filename, sizeof(filename), "unit_test_%d.txt", i);
        delete_test_file(filename);
    }
    
    cleanup_test_directory();
    
    ESP_LOGI(TAG_FILE_INDEX, "新接口测试通过！");
}

// Test null-pointer handling
void test_null_pointer_handling() {
    ESP_LOGI(TAG_FILE_INDEX, "开始NULL指针处理测试...");
    
    // Test null-pointer handling for all new interfaces
    assert(file_index_get_used_space(NULL) == 0);
    assert(file_index_get_total_space(NULL) == 0);
    assert(file_index_get_available_space(NULL) == 0);
    assert(file_index_get_max_delete_files(NULL) == 0);
    assert(file_index_get_folder_path(NULL) == NULL);
    assert(file_index_get_file_count(NULL) == 0);
    assert(file_index_is_storage_empty(NULL) == true);
    assert(file_index_get_storage_unit_count(NULL) == 0);
    assert(file_index_is_storage_valid(NULL) == false);
    
    ESP_LOGI(TAG_FILE_INDEX, "NULL指针处理测试通过！");
}

// Main test function
void file_index_run_tests() {
    ESP_LOGI(TAG_FILE_INDEX, "=== 开始file_index测试 ===");
    
    // test_file_index_constructors();
    // test_file_index_basic_operations();
    // test_file_management();
    // test_file_index_error_handling();
    // test_storage_integration();
    // test_new_interfaces();
    // test_null_pointer_handling();
    test_performance();
    
    // ESP_LOGI(TAG_FILE_INDEX, "=== All file_index tests passed! ===");
}