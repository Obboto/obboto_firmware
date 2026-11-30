#include "esp_heap_caps.h"
#include <cstdint>
#include <cstddef>
#include <cstring>

// File entry containing a filename and timestamp
// The structure size is determined at runtime because file_name has variable length
struct file_entry {
    long long timestamp;    // File timestamp (8 bytes)
    char file_name[];       // Variable-length filename array. Its size is set during initialization.
};

class file_index_storage {
private:
    const uint8_t file_name_max;
    const uint8_t unit_capacity;

    file_entry *tail_unit_p = nullptr;
    uint8_t tail_unit_index = 0;
    file_entry *head_unit_p = nullptr;
    uint8_t head_unit_index = 0;

    uint8_t p_group_capacity = 0;
    file_entry **p_group = nullptr;
    uint8_t p_group_head = 0;
    uint8_t p_group_tail = 0;
    uint8_t p_group_size = 0;

    uint32_t file_entry_nums = 0;
    
    // Get the address of the file_entry at index
    file_entry* get_entry_at_index(file_entry* unit_base, uint8_t index) {
        size_t entry_size = sizeof(long long) + this->file_name_max;
        return (file_entry*)((uint8_t*)unit_base + index * entry_size);
    }

    //Find the valid entry at index from the head, crossing unit boundaries and wrapping around
    file_entry*  get_entry(uint32_t index) {
        uint32_t global = this->head_unit_index + index;
        uint32_t unit_offset = global / this->unit_capacity;
        uint32_t entry_index = global % this->unit_capacity;
        uint8_t unit_pos = (this->p_group_head + unit_offset) % this->p_group_capacity;
        file_entry* unit_base = this->p_group[unit_pos];
        size_t entry_size = sizeof(long long) + this->file_name_max;
        return (file_entry*)((uint8_t*)unit_base + entry_index * entry_size);
    }

    bool push_unit() {
        if (p_group_size == p_group_capacity) {
            return false;
        }
        // Calculate the tail pointer from the tail index plus one
        // Use modulo to wrap rear to the beginning of the array
        uint8_t rear = (this->p_group_head + this->p_group_size) % this->p_group_capacity;
        // Append num to the queue
        // File entry size is the 8-byte timestamp plus file_name_max bytes for the filename
        size_t entry_size = sizeof(long long) + this->file_name_max;
        size_t total_size = entry_size * this->unit_capacity;
        
        // Allocate a contiguous block of memory
        uint8_t *new_unit_memory = (uint8_t*)heap_caps_malloc(total_size, MALLOC_CAP_SPIRAM);
        if (new_unit_memory == nullptr) {
            return false; // Memory allocation failed
        }
        memset(new_unit_memory,0,total_size);// Initialize each file_entry
        // Cast the memory block to a file_entry pointer to the first entry
        this->tail_unit_p = this->p_group[rear] = (file_entry*)new_unit_memory;
        this->tail_unit_index = 0;

        // printf("unit addr:0x%x\n",tail_unit_p); 
        
        // Set head_unit_p as well when adding the first unit
        if (this->p_group_size == 0) {
            this->head_unit_p = this->p_group[rear];
        }

        this->p_group_size++;
        return true;
    }
    bool pop_unit() {
        if (p_group_size == 0) {
            printf("p_group is empty pop unit error!");
            return false;
        }
        
        // Free the contiguous block for the whole unit
        heap_caps_free(this->p_group[p_group_head]);
        this->p_group_head = (this->p_group_head + 1) % this->p_group_capacity;
        this->p_group_size--;
        
        // Point head_unit_p at the new head unit
        if (this->p_group_size > 0) {
            this->head_unit_p = this->p_group[this->p_group_head];
        } else {
            this->head_unit_p = nullptr;
        }
        this->head_unit_index = 0;
        
        return true;
    }
public:
    file_index_storage() = delete;
    file_index_storage(uint8_t p_group_capacity,uint8_t file_name_max,uint8_t unit_capacity)
     :p_group_capacity(p_group_capacity),
     file_name_max(file_name_max),
     unit_capacity(unit_capacity) {
        p_group = static_cast<file_entry **>(heap_caps_malloc(p_group_capacity * sizeof(file_entry*), MALLOC_CAP_SPIRAM));
        if (p_group == nullptr) {
            // Set capacity to zero to mark the storage as invalid when allocation fails
            this->p_group_capacity = 0;
        }
    }
    ~file_index_storage() {
        // Free all allocated units
        while (p_group_size > 0) {
            // Free the contiguous block for the whole unit
            heap_caps_free(this->p_group[p_group_head]);
            this->p_group_head = (this->p_group_head + 1) % this->p_group_capacity;
            this->p_group_size--;
        }
        // Free the pointer array
        if (p_group != nullptr) {
            heap_caps_free(p_group);
        }
    }

    bool add_new_file(const char *file_name);
    bool add_new_file(const char* file_name, long long time);
    bool pop_old_file(char *file_name);
    bool pop_old_file(char *file_name, long long *timestamp);
    bool peek_oldest_file(char* file_name);
    bool peek_oldest_file(char* file_name, long long *timestamp);
    bool get_oldest_file_timestamp(long long *timestamp);

    bool get_file_name_by_index(int index , char *file_name);
    uint32_t load_all_file_info(const char *folder_path);
    void print_all_file_info(const char *folder_path);
    
    // Get the current number of stored files
    uint32_t get_count() const;
    
    // Check whether storage is empty
    bool is_storage_empty() const;
    
    // Get the current number of units in use for testing
    uint8_t get_unit_count() const { return p_group_size; }
    
    // Check that the object is valid and memory allocation succeeded
    bool is_valid() const { return p_group != nullptr && p_group_capacity > 0; }

    bool sort_all_files_by_timestamp();
};

