#ifndef __ICM_42605_H
#define __ICM_42605_H

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"
#include "spi.h"

typedef struct 
{
    int16_t accel_x;
	int16_t accel_y;
	int16_t accel_z;
	int16_t gyro_x;
	int16_t gyro_y;
	int16_t gyro_z;
} ICM_42605_t;

extern ICM_42605_t Icm_42605;

void ICM_42605_Write(SPI_HandleTypeDef *hspi, uint8_t *data, uint16_t len);
void ICM_42605_Init(SPI_HandleTypeDef *hspi);
void ICM_42605_ReadData(SPI_HandleTypeDef *hspi, uint8_t *data);
void ICM_42605_Unencode(uint8_t *data);

#ifdef __cplusplus
}
#endif

#endif 
