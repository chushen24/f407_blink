#ifndef __MPU6050_H
#define __MPU6050_H

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"
#include "i2c.h"
#include "mpu6050_reg.h"

typedef struct 
{
	int16_t accel_x;
	int16_t accel_y;
	int16_t accel_z;
	int16_t gyro_x;
	int16_t gyro_y;
	int16_t gyro_z;
} MPU6050_Data_t;

HAL_StatusTypeDef MPU6050_Init(I2C_HandleTypeDef *hi2c);
HAL_StatusTypeDef MPU6050_ReadWhoAmI(I2C_HandleTypeDef *hi2c, uint8_t *who);
void MPU6050_Read(I2C_HandleTypeDef *hi2c);
void MPU6050_GetData(MPU6050_Data_t *data);
extern uint8_t mpu6050_data[14];

#ifdef __cplusplus
}
#endif

#endif /* __MPU6050_H */
