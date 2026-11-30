#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <sys/stat.h>
#include <unistd.h>

// Mock ESP-IDF logging
#define ESP_LOGI(tag, format, ...) printf("[INFO] %s: " format "\n", tag, ##__VA_ARGS__)
#define ESP_LOGE(tag, format, ...) printf("[ERROR] %s: " format "\n", tag, ##__VA_ARGS__)

// Mock ESP memory allocation
void* heap_caps_malloc(size_t size, uint32_t caps) {
    return malloc(size);
}

void heap_caps_free(void* ptr) {
    free(ptr);
}

#define MALLOC_CAP_SPIRAM 0

// Include the test code
#include "file_index_interface.h"

static const char* TAG_FILE_INDEX = "FILE_INDEX_TEST";

#define TEST_FOLDER "./test_files"
#define TEST_FOLDER_SIZE 1024 * 1024  // 1MB
#define MAX_DELETE_FILES 5

bool create_test_directory() {
    struct stat st = {0};
    if (stat(TEST_FOLDER, &st) == -1) {
        if (mkdir(TEST_FOLDER, 0700) != 0) {
            perror("mkdir");
            return false;
        }
    }
    return true;
}

bool create_test_file(const char* filename, size_t size) {
    char full_path[256];
    snprintf(full_path, sizeof(full_path), "%s/%s", TEST_FOLDER, filename);
    
    FILE* file = fopen(full_path, "w");
    if (!file) {
        perror("fopen");
        return false;
    }
    
    // Write the specified amount of data
    for (size_t i = 0; i < size; i++) {
        fputc('A' + (i % 26), file);
    }
    
    fclose(file);
    return true;
}

void delete_test_file(const char* filename) {
    char full_path[256];
    snprintf(full_path, sizeof(full_path), "%s/%s", TEST_FOLDER, filename);
    unlink(full_path);
}

void cleanup_test_directory() {
    system("rm -rf " TEST_FOLDER);
}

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
        printf("添加文件 %d: %s\n", i, full_path);
        bool result = file_index_add_new_file(index, full_path);
        printf("结果: %s\n", result ? "成功" : "失败");
        assert(result == true);
    }
    
    ESP_LOGI(TAG_FILE_INDEX, "存储集成测试完成！");
    
    file_index_destroy(index);
    
    // Clean up the test files
    for (int i = 0; i < 8; i++) {
        snprintf(filename, sizeof(filename), "storage_test_%d.txt", i);
        delete_test_file(filename);
    }
    
    cleanup_test_directory();
}

int main() {
    printf("开始 file_index 简单测试...\n");
    test_storage_integration();
    printf("所有测试完成！\n");
    return 0;
}