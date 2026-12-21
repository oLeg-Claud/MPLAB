#pragma once

#include <avr/io.h>
#include <avr/pgmspace.h>
#include <ccp.h>
#include <string.h>

/** Datatype for flash address */
typedef uint32_t flash_adr_t;

/** Datatype for EEPROM address */
typedef uint16_t eeprom_adr_t;

/** Datatype for return status of NVMCTRL operations */
typedef enum {
	NVM_OK    = 0, ///< NVMCTRL free, no write ongoing.
	NVM_ERROR = 1, ///< NVMCTRL operation retsulted in error
	NVM_BUSY  = 2, ///< NVMCTRL busy, write ongoing.
} nvmctrl_status_t;


inline void FLASH_spm_write_word(uint32_t flash_address, uint16_t word) {
    // На AVR128DB запись в буфер Flash делается прямой записью по адресу
    *(volatile uint16_t*)(uintptr_t)flash_address = word;
}


inline nvmctrl_status_t FLASH_write_flash_n(uint16_t from,  uint8_t *data, uint16_t n)
{
	uint16_t *word_buffer = (uint16_t *)data;

	/* Wait for completion of previous operation */
	while (NVMCTRL.STATUS & (NVMCTRL_EEBUSY_bm | NVMCTRL_FBUSY_bm))
	;
	{
		/* Erase the flash page */
		ccp_write_spm((void *)&NVMCTRL.CTRLA, NVMCTRL_CMD_FLPER_gc);

		/* Perform a dummy write to this address to update the address register in NVMCTL */
		FLASH_spm_write_word(0x18000 + from, 0);

		/* Wait for completion of previous operation */
		while (NVMCTRL.STATUS & NVMCTRL_FBUSY_bm)
		;
	}

	/*A change from one command to another must always go through NOCMD or NOOP*/
	ccp_write_spm((void *)&NVMCTRL.CTRLA, NVMCTRL_CMD_NONE_gc);

	/* Write the flash page */
	ccp_write_spm((void *)&NVMCTRL.CTRLA, NVMCTRL_CMD_FLWR_gc);

    uint16_t words_count = (n + 1) / 2;

	/* Write data to the page buffer */
	for (uint16_t i = 0; i < words_count; i++) {
		FLASH_spm_write_word(0x18000 + from + (i * 2), word_buffer[i]);
	}
	/* Clear the current command */
	ccp_write_spm((void *)&NVMCTRL.CTRLA, NVMCTRL_CMD_NONE_gc);

	if (NVMCTRL.STATUS & NVMCTRL_ERROR_gm)
	return NVM_ERROR;
	else
	return NVM_OK;
}

inline void FLASH_write_flash_page(uint16_t from,  uint8_t *data, uint16_t n)
{
    
    while (n >= 512)
    {
        FLASH_write_flash_n(from, data, 512);
        from += 512;
        data += 512;
        n -= 512;
    }
    if (n > 0) FLASH_write_flash_n(from, data, n);
    
}

