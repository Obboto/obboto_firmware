# 文件索引存储模块 (File Index Storage)

## 概述

这是一个基于循环队列的文件索引存储模块，专为ESP32设计，用于高效管理文件名索引。该模块采用C++实现核心逻辑，并提供C语言接口以便在ESP-IDF项目中使用。

## 特性

- **循环队列设计**：FIFO（先进先出）方式管理文件名
- **动态内存管理**：根据数据量自动分配和释放内存单元
- **内存优化**：使用SPIRAM存储大量数据
- **C/C++混合**：C++核心 + C接口，兼容性好
- **线程安全考虑**：适合在FreeRTOS环境中使用

## 架构设计

### 核心概念

1. **p_group**: 指针数组，管理多个内存单元
2. **unit**: 内存单元，每个单元存储固定数量的文件名
3. **循环队列**: 在p_group层面实现循环队列逻辑
4. **动态扩展**: 当单元不足时自动分配新单元

### 内存布局

```
p_group[0] -> unit_0 [file1, file2, file3, ...]
p_group[1] -> unit_1 [file4, file5, file6, ...]
p_group[2] -> unit_2 [file7, file8, file9, ...]
...
```

## 文件结构

- `file_index_storage.h/cpp` - C++核心实现
- `file_index_storage_c_interface.h/cpp` - C语言接口
- `file_index_storage_test.c` - 测试程序
- `test_main.c` - 测试主程序
- `CMakeLists.txt` - 编译配置

## 使用方法

### C++接口使用

```cpp
#include "file_index_storage.h"

// Create a storage instance
// Parameters are the maximum unit count, maximum filename length, and capacity per unit
file_index_storage storage(5, 32, 10);

// Add a file
storage.add_new_file("example.txt");

// Take a file out of storage
char filename[32];
storage.pop_old_file(filename);

// Query the status
uint32_t count = storage.get_count();
bool empty = storage.is_storage_empty();
```

### C接口使用

```c
#include "file_index_storage_c_interface.h"

// Create a storage instance
file_index_storage_handle_t storage = file_index_storage_create(5, 32, 10);

// Add a file
file_index_storage_add_file(storage, "example.txt");

// Take a file out of storage
char filename[32];
file_index_storage_pop_file(storage, filename);

// Query the status
uint32_t count = file_index_storage_get_count(storage);
bool empty = file_index_storage_is_empty(storage);

// Destroy the instance
file_index_storage_destroy(storage);
```

## 运行测试

### 方法1：在现有项目中集成

在你的main.c中添加：

```c
#include "test_main.c"

void app_main() {
    // Other initialization goes here...
    
    // Start the file index storage test
    start_file_index_storage_test();
    
    // Other application code goes here...
}
```

### 方法2：独立测试

修改`test_main.c`，取消注释app_main函数，然后编译运行。

### 测试内容

1. **基本操作测试**：添加、取出、状态查询
2. **单元边界测试**：跨单元操作、容量限制
3. **大量数据测试**：批量操作、内存管理
4. **错误处理测试**：异常情况处理
5. **性能测试**：操作耗时统计

## 配置参数

### 构造函数参数

- `p_group_capacity`: 最大单元数量（建议5-20）
- `file_name_max`: 单个文件名最大长度（包含\0）
- `unit_capacity`: 每个单元存储的文件名数量

### 内存使用估算

总内存使用 ≈ `p_group_capacity * unit_capacity * file_name_max` 字节

例如：5个单元 × 10个文件名/单元 × 32字节/文件名 = 1600字节

## 注意事项

1. **内存分配**：使用SPIRAM，确保ESP32配置正确
2. **字符串安全**：文件名会自动添加\0结尾
3. **容量限制**：达到最大容量时，添加操作会失败
4. **线程安全**：当前实现不是线程安全的，多线程使用需要外部同步

## 编译要求

- ESP-IDF 5.3+
- C++11支持
- 启用SPIRAM（推荐）

## 故障排除

### 常见问题

1. **编译错误**：检查CMakeLists.txt配置和C++标准设置
2. **内存分配失败**：检查SPIRAM配置和可用内存
3. **测试失败**：检查ESP_LOG输出，确认具体失败点

### 调试建议

- 启用详细日志：`esp_log_level_set("FILE_INDEX_TEST", ESP_LOG_DEBUG);`
- 监控内存使用：使用`heap_caps_get_free_size(MALLOC_CAP_SPIRAM)`
- 单步调试：使用断点调试关键函数

## 性能特征

- **添加操作**：O(1) 平均时间复杂度
- **取出操作**：O(1) 平均时间复杂度
- **内存效率**：按需分配，自动释放
- **适用场景**：中等规模文件索引管理（百到千级别）