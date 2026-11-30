#include "file_index_storage.h"
#include <cstring>
#include <algorithm>

bool file_index_storage::add_new_file(const char* file_name) {
    return add_new_file(file_name,0);
}

bool file_index_storage::add_new_file(const char* file_name, long long time) {
    // Check whether a new unit is needed because the current unit is full or this is the first insertion
    if (this->tail_unit_index >= this->unit_capacity || this->p_group_size == 0) {
        if (!this->push_unit()) {
            return false; // Failed to allocate a new unit
        }
    }

    // Get the file_entry at the current tail
    file_entry* current_entry = this->get_entry_at_index(this->tail_unit_p, this->tail_unit_index);
    
    // Copy the filename to the file_entry and set the timestamp
    strncpy(current_entry->file_name, file_name, this->file_name_max - 1);
    current_entry->file_name[this->file_name_max - 1] = '\0';
    current_entry->timestamp = time; // Set the timestamp
    this->tail_unit_index++;
    this->file_entry_nums++;
    return true;
}

bool file_index_storage::pop_old_file(char* file_name) {
    long long timestamp;
    return pop_old_file(file_name,&timestamp);
}

bool file_index_storage::pop_old_file(char* file_name, long long *timestamp) {
    // Check whether the queue is empty
    if (this->is_storage_empty()) {
        return false;
    }
    
    // Get the file_entry at the current head
    file_entry* current_entry = this->get_entry_at_index(this->head_unit_p, this->head_unit_index);
    
    // Copy the filename and timestamp from the file_entry
    strncpy(file_name, current_entry->file_name, this->file_name_max - 1);
    file_name[this->file_name_max - 1] = '\0'; // Ensure that the string is null-terminated
    if (timestamp != nullptr) {
        *timestamp = current_entry->timestamp;
    }
    this->head_unit_index++;
    
    // Check whether to free the current unit
    if (this->head_unit_index >= this->unit_capacity) {
        if (!this->pop_unit()) {
            return false;
        }
    }

    this->file_entry_nums--;
    
    return true;
}

bool file_index_storage::peek_oldest_file(char* file_name) {
    long long timestamp;
    return peek_oldest_file(file_name,&timestamp);
}

bool file_index_storage::peek_oldest_file(char* file_name, long long *timestamp) {
    // Check whether the queue is empty
    if (this->is_storage_empty()) {
        return false;
    }
    
    // Get the file_entry at the current head
    file_entry* current_entry = this->get_entry_at_index(this->head_unit_p, this->head_unit_index);
    
    // Copy the filename and timestamp from the file_entry
    strncpy(file_name, current_entry->file_name, this->file_name_max - 1);
    file_name[this->file_name_max - 1] = '\0'; // Ensure that the string is null-terminated
    if (timestamp != nullptr) {
        *timestamp = current_entry->timestamp;
    }
    return true;
}

bool file_index_storage::get_oldest_file_timestamp(long long *timestamp) {
    // Check whether the queue is empty
    if (this->is_storage_empty()) {
        return false;
    }
    
    // Get the oldest file's timestamp
    // Get the file_entry at the current head
    file_entry* current_entry = this->get_entry_at_index(this->head_unit_p, this->head_unit_index);
    
    if (timestamp != nullptr) {
        *timestamp = current_entry->timestamp;
    }
    return true;
}



//begin with head
//begin with 0
bool file_index_storage::get_file_name_by_index(int index , char *file_name) {
    if (index < this->get_count()) {
        file_entry *entry = this->get_entry(index);
        snprintf(file_name,this->file_name_max-1,"%s",entry->file_name);
        file_name[this->file_name_max - 1] = 0;
        return true;
    }
    return false;
}

#include <sys/stat.h>

uint32_t file_index_storage::load_all_file_info(const char *folder_path) {
    uint32_t scan_folder_size_B = 0;
    char full_file_name[256] = {0};
    for (int i = 0; i < get_count(); i++) {
        file_entry *entry = this->get_entry(i);
        snprintf(full_file_name,sizeof(full_file_name),"%s/%s",folder_path,entry->file_name);
        struct stat st = {0};
        if (stat(full_file_name, &st) == 0 && S_ISREG(st.st_mode)) {
            scan_folder_size_B += st.st_size;
            entry->timestamp = (long long)st.st_mtime;
            if (entry->timestamp == 0)
            {
                printf("%s time is 0\n",full_file_name);
            }
        }else{
            printf("load %s faild\n",full_file_name);
            entry->timestamp = 0;
        }
    }
    return scan_folder_size_B;
}

void file_index_storage::print_all_file_info(const char *folder_path) {
    char full_file_name[256] = {0};
    for (int i = 0; i < get_count(); i++) {
        file_entry *entry = this->get_entry(i);
        snprintf(full_file_name,sizeof(full_file_name),"%s/%s",folder_path,entry->file_name);
        printf("%s time:%lld\n",full_file_name,entry->timestamp);
    }
}

//Doing->add count to class member
uint32_t file_index_storage::get_count() const {
    // if (p_group_size == 0) {
    //     return 0;
    // }
    
    // // Calculate the total file count
    // uint32_t total_count = 0;
    
    // if (p_group_size == 1) {
    //     // Compute the count directly when there is only one unit
    //     total_count = tail_unit_index - head_unit_index;
    // } else {
    //     // Count each unit separately when there are multiple units
    //     // File count in the head unit
    //     total_count += (unit_capacity - head_unit_index);
        
    //     // File count in the middle units, which are all full
    //     if (p_group_size > 2) {
    //         total_count += (p_group_size - 2) * unit_capacity;
    //     }
        
    //     // File count in the tail unit
    //     total_count += tail_unit_index;
    // }
    
    // return total_count;

    return this->file_entry_nums;
}

bool file_index_storage::is_storage_empty() const {
    return (p_group_size == 0) || (p_group_size == 1 && head_unit_index >= tail_unit_index);
}

// Sort the entire data set by timestamp
bool file_index_storage::sort_all_files_by_timestamp() {
    uint32_t total_files = this->get_count();
    if (total_files == 0) {
        return true; // No files to sort
    }
    
    // Calculate the size of each file_entry
    size_t entry_size = sizeof(long long) + this->file_name_max;
    
    // Allocate an array of pointers for sorting
    file_entry** entries = (file_entry**)heap_caps_malloc(total_files * sizeof(file_entry*), MALLOC_CAP_SPIRAM);
    for(int i = 0; i< total_files ; i++) {
        entries[i] = (file_entry*)heap_caps_malloc(entry_size, MALLOC_CAP_SPIRAM);
        memcpy(entries[i], this->get_entry(i), entry_size);
    }

    if (entries == nullptr) {
        // heap_caps_free(temp_buffer);
        return false; // Memory allocation failed
    }
    
    // Sort all files by timestamp
    std::sort(entries, entries + total_files, 
        [](const file_entry* a, const file_entry* b) {
            return a->timestamp < b->timestamp;
        });

    for (int i = 0; i < total_files; i++) {
        file_entry *entry = this->get_entry(i);
        memcpy(entry, entries[i], entry_size);
    }

    // Free temporary memory
    // heap_caps_free(temp_buffer);
    for (int i = 0; i < total_files; i++) {
        heap_caps_free(entries[i]);  // Free each separately allocated block
    }
    heap_caps_free(entries);  // Free the pointer array

    // this->print_all_file_info("/");
    // for (uint32_t i = 0; i < total_files; i++) {
    //     file_entry *entry = this->get_entry(i);
    //     printf("[%d] timestamp=%lld, name=%s\n", i, entry->timestamp, entry->file_name);
    // }
    
    return true;
}