#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <avr/io.h>
#include <avr/pgmspace.h>
#include <ccp.h>
#include <flash_n.hpp>

class logg_t {
public:
    static const uint16_t PG_SIZE = 512;
    static const uint16_t ENTRY_SIZE = 32; // 5 полей по 4 байта + 3 поля padding
    static const uint16_t ENTRIES_PER_PAGE = PG_SIZE / ENTRY_SIZE; // 16 записей на страницу

    // Конструктор без параметров — диапазон from от 0x1000 до 0x8000
    logg_t() {
        base_offset = 0x1000; 
        max_entries = 896; // 0x7000 байт / 32 байта = 896 записей   
        current_index = 0;
        
        // Сканируем выделенный диапазон памяти от 0x19000 до 0x20000
        find_current_index_and_state();
    }

    // Начать новую запись (выполняет стирание страницы при необходимости)
    // Возвращает true, если индекс успешно записан
    bool start_new_record() {
// 1. Физический сдвиг на следующий слот циклического буфера
        current_global_idx++;
        if (current_global_idx >= max_entries) {
            current_global_idx = 0;
        }

        current_index++;

        // 3. Проверка на начало физической страницы FLASH (каждые 16 записей)
        uint16_t local_entry_idx = current_global_idx % ENTRIES_PER_PAGE;
        if (local_entry_idx == 0) {
            erase_current_page();
        }

        // 4. Запись нового индекса в начало этого слота
        return write_field_u32(0, current_index);    }

    // Функции пошагового обновления полей текущей записи. 
    // Возвращают true, если запись успешна, или false, если ячейка FLASH была не пустой.
    bool write_StartDelayTime(uint32_t time) {
        return write_field_u32(4, time);
    }

    bool write_StartWorkTime(uint32_t time) {
        return write_field_u32(8, time);
    }

    bool write_StopWorkTime(uint32_t time) {
        return write_field_u32(12, time);
    }

    bool write_ReadRAMTime(uint32_t time) {
        return write_field_u32(16, time);
    }

    // Геттеры для отладки и проверки состояния
    uint16_t get_base_offset() const { return base_offset; }
    uint16_t get_max_entries() const { return max_entries; }
    uint16_t get_current_global_idx() const { return current_global_idx; }
    uint32_t get_current_index() const { return current_index; }
    bool get_structure_error() const { return structure_error; }

private:
    uint16_t base_offset;        
    uint16_t max_entries;        
    uint16_t current_global_idx; 
    uint32_t current_index;      // В RAM хранится только текущий индекс сессии
    bool structure_error; // Флаг ошибки целостности структуры
    
    // Метод чистого аппаратного стирания физической страницы (512 байт)
    void erase_current_page() {
        uint16_t write_offset = base_offset + (current_global_idx * ENTRY_SIZE);
        uint16_t page_start_offset = write_offset & ~(PG_SIZE - 1);
        uint32_t flash_page_addr = 0x18000 + page_start_offset;

        while (NVMCTRL.STATUS & (NVMCTRL_EEBUSY_bm | NVMCTRL_FBUSY_bm));

        ccp_write_spm((void *)&NVMCTRL.CTRLA, NVMCTRL_CMD_FLPER_gc);
        FLASH_spm_write_word(flash_page_addr, 0);

        while (NVMCTRL.STATUS & NVMCTRL_FBUSY_bm);

        ccp_write_spm((void *)&NVMCTRL.CTRLA, NVMCTRL_CMD_NONE_gc);
    }

    // Доработанная атомарная запись поля с проверкой на 0xFFFFFFFF
    bool write_field_u32(uint16_t field_offset, uint32_t value) {
        // Вычисляем точный адрес для этого поля во FLASH (с окном 0x18000)
        uint32_t flash_addr = 0x18000 + base_offset + (current_global_idx * ENTRY_SIZE) + field_offset;
        
        // Считываем текущее значение из FLASH перед записью
        uint32_t current_flash_val = *(uint32_t*) ((uint16_t)flash_addr);
        
        // КРИТИЧЕСКАЯ ПРОВЕРКА: Если в памяти НЕ 0xFFFFFFFF, значит ячейка уже записана.
        // Запись поверх невозможна без стирания, возвращаем false.
        if (current_flash_val != 0xFFFFFFFF) {
            return false;
        }

        // Разделяем 32-битное значение на два 16-битных слова
        uint16_t word_low  = (uint16_t)(value & 0xFFFF);
        uint16_t word_high = (uint16_t)((value >> 16) & 0xFFFF);

        // Ожедаем завершения предыдущих операций NVMCTRL
        while (NVMCTRL.STATUS & (NVMCTRL_EEBUSY_bm | NVMCTRL_FBUSY_bm));

        // Включаем команду записи во FLASH (FLWR)
        ccp_write_spm((void *)&NVMCTRL.CTRLA, NVMCTRL_CMD_FLWR_gc);

        // Записываем два слова напрямую во FLASH через ассемблерную функцию
        FLASH_spm_write_word(flash_addr,     word_low);
        FLASH_spm_write_word(flash_addr + 2, word_high);

        // Очищаем команду, фиксируя прожиг этих 4 байт на кристалле
        ccp_write_spm((void *)&NVMCTRL.CTRLA, NVMCTRL_CMD_NONE_gc);
        
        return true; // Запись успешно произведена
    }

    // Поиск актуальной записи во FLASH при старте микроконтроллера
 void find_current_index_and_state() {
        uint32_t max_found_index = 0;
        int16_t best_entry_idx = -1;
        bool found_any = false;

        // Сканируем всю FLASH для поиска записи с максимальным валидным индексом
        for (uint16_t i = 0; i < max_entries; i++) {
            uint16_t flash_addr = 0x8000 + base_offset + (i * ENTRY_SIZE);
            uint32_t stored_index = *(uint32_t*)flash_addr;

            if (stored_index != 0xFFFFFFFF) {
                // Элемент содержит записанные данные
                if (!found_any || stored_index >= max_found_index) {
                    max_found_index = stored_index;
                    best_entry_idx = i;
                    found_any = true;
                }
            }
        }

        // Шаг 2: Проверка последовательности и непрерывности записей по кольцу
        if (found_any) {
            // Пропуск ячейки 0 при наличии записей в других ячейках - это ошибка
            if (*(uint32_t*)(0x8000 + base_offset) == 0xFFFFFFFF) {
                structure_error = true;
            }

            // Идем назад от ячейки с максимальным индексом и проверяем последовательность
            uint16_t current_slot = best_entry_idx;
            uint32_t expected_val = max_found_index;
            bool hit_erased = false;

            for (uint16_t step = 0; step < max_entries; step++) {
                uint16_t check_idx = (current_slot - step + max_entries) % max_entries;
                uint32_t val = *(uint32_t*)(0x8000 + base_offset + (check_idx * ENTRY_SIZE));

                if (val == 0xFFFFFFFF) {
                    hit_erased = true;
                } else {
                    // Если мы уже встречали пустую ячейку при движении назад, 
                    // а сейчас снова встретили заполненную - у нас "дыра" в буфере!
                    if (hit_erased) {
                        structure_error = true;
                    }
                    if (val != expected_val) {
                        structure_error = true; // Шаг индексов нарушен
                    }
                    expected_val--;
                }
            }
        }


        if (!found_any) {
            // FLASH полностью пуста – готовимся писать в нулевую ячейку
            current_global_idx = max_entries - 1; // Инкремент в start_new_record() даст 0
            current_index = 0;                    // Первая запись получит индекс 1
        } else {
            // Успешно восстановили положение последней активной записи после перезагрузки
            current_global_idx = (uint16_t)best_entry_idx;
            current_index = max_found_index;
        }
    }};
