#ifndef SENSOR_H
#define SENSOR_H

#include "main.h"

typedef struct {
    uint32_t temperature;
    uint32_t humidity;
} DHT11_Data_t;

void ldr_init(void);
uint32_t readLight(void);
void dht11_init(void);
// uint32_t readTemp(void);
bool dht11_read(DHT11_Data_t *result);

#endif SENSOR_H

