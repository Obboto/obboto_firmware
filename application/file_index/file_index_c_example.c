/**
 * Example of the file_index C API
 * Demonstrates how to use the file_index API from C
 */

#include "file_index_interface.h"
#include <stdio.h>
#include <stdlib.h>

int main() {
    // Example 1. Create a file_index with all parameters.
    printf("=== 示例1: 创建file_index对象（完整参数） ===\n");
    file_index_handle_t handle1 = file_index_create("/sdcard/music", 
                                                    1024*1024*10,  // 10MB
                                                    5,             // Delete at most five files
                                                    128,           // Group capacity
                                                    64,            // Maximum filename length
                                                    32);           // Unit capacity
    
    if (handle1 != NULL) {
        printf("file_index对象创建成功\n");
        
        // Check whether a new file can be added
        uint32_t file_size = 1024 * 100; // 100KB
        if (file_index_require_add_new_file(handle1, file_size)) {
            printf("可以添加大小为%u字节的文件\n", file_size);
            
            // Add a new file
            const char* new_file = "/sdcard/music/song1.mp3";
            if (file_index_add_new_file(handle1, new_file)) {
                printf("成功添加文件: %s\n", new_file);
            } else {
                printf("添加文件失败: %s\n", new_file);
            }
        } else {
            printf("无法添加大小为%u字节的文件\n", file_size);
        }
        
        // Destroy the object
        file_index_destroy(handle1);
        printf("file_index对象已销毁\n");
    } else {
        printf("file_index对象创建失败\n");
    }
    
    printf("\n");
    
    // Example 2. Create a file_index with a simplified set of parameters.
    printf("=== 示例2: 创建file_index对象（简化参数） ===\n");
    file_index_handle_t handle2 = file_index_create_simple("/sdcard/images", 
                                                           1024*1024*5,  // 5MB
                                                           3);           // Delete at most three files
    
    if (handle2 != NULL) {
        printf("file_index对象创建成功（简化版本）\n");
        
        // Test adding multiple files
        const char* files[] = {
            "/sdcard/images/photo1.jpg",
            "/sdcard/images/photo2.png",
            "/sdcard/images/photo3.gif"
        };
        
        for (int i = 0; i < 3; i++) {
            if (file_index_add_new_file(handle2, files[i])) {
                printf("成功添加文件: %s\n", files[i]);
            } else {
                printf("添加文件失败: %s\n", files[i]);
            }
        }
        
        file_index_destroy(handle2);
        printf("file_index对象已销毁\n");
    } else {
        printf("file_index对象创建失败\n");
    }
    
    printf("\n");
    
    // Example 3. Create a file_index with the basic parameters.
    printf("=== 示例3: 创建file_index对象（基础参数） ===\n");
    file_index_handle_t handle3 = file_index_create_basic("/sdcard/documents", 
                                                          1024*1024*2);  // 2MB
    
    if (handle3 != NULL) {
        printf("file_index对象创建成功（基础版本）\n");
        file_index_destroy(handle3);
        printf("file_index对象已销毁\n");
    } else {
        printf("file_index对象创建失败\n");
    }
    
    printf("\n");
    
    // Example 4. Test error handling.
    printf("=== 示例4: 错误处理测试 ===\n");
    
    // Test a null pointer
    file_index_handle_t null_handle = file_index_create_basic(NULL, 1024);
    if (null_handle == NULL) {
        printf("正确处理了NULL路径参数\n");
    }
    
    // Test an invalid handle
    bool result = file_index_add_new_file(NULL, "test.txt");
    if (!result) {
        printf("正确处理了NULL句柄\n");
    }
    
    // Test a null filename
    file_index_handle_t valid_handle = file_index_create_basic("/tmp", 1024);
    if (valid_handle != NULL) {
        result = file_index_add_new_file(valid_handle, NULL);
        if (!result) {
            printf("正确处理了NULL文件名\n");
        }
        file_index_destroy(valid_handle);
    }
    
    printf("\n所有测试完成！\n");
    return 0;
}