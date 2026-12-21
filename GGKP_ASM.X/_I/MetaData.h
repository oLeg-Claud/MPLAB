#pragma once

#include <avr/io.h>
#include <avr/pgmspace.h>

const unsigned char __attribute__ ((section(".meta_data"), used)) cmetaAll[] = {
59,0,2,57,71,103,107,112,83,49,54,95,65,83,77,0,144,4,240,49,49,46,48,57,46,50,48,
50,54,32,49,52,58,53,52,58,53,48,32,71,71,75,80,83,49,54,95,65,83,77,0,151,18,145,
6,160,1,0,132};

inline uint8_t ReadMetaData(uint8_t* p, uint8_t n, uint16_t from)
{
	memcpy_P(p, (uint8_t*) &cmetaAll + from, n);	
	return n;
}



