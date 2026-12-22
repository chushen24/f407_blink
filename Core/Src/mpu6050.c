#include "mpu6050.h"

#define MPU6050_ADDRESS		0xD0
uint8_t mpu6050_data[14];

HAL_StatusTypeDef MPU6050_Init(I2C_HandleTypeDef *hi2c)
{
    uint8_t tmp = 0x01U;   /* 清 SLEEP，时钟选 X 轴陀螺 PLL */

    if (HAL_I2C_Mem_Write(hi2c, MPU6050_ADDRESS,
                          MPU6050_PWR_MGMT_1, I2C_MEMADD_SIZE_8BIT,
                          &tmp, 1U, 100U) != HAL_OK)
    {
        return HAL_ERROR;
    }

    tmp = 0x00U;
    if (HAL_I2C_Mem_Write(hi2c, MPU6050_ADDRESS,
                          MPU6050_PWR_MGMT_2, I2C_MEMADD_SIZE_8BIT,
                          &tmp, 1U, 100U) != HAL_OK)
    {
        return HAL_ERROR;
    }

    tmp = 0x09;
    if (HAL_I2C_Mem_Write(hi2c, MPU6050_ADDRESS,
                          MPU6050_SMPLRT_DIV, I2C_MEMADD_SIZE_8BIT,
                          &tmp, 1U, 100U) != HAL_OK)
    {
        return HAL_ERROR;
    }

    tmp = 0x06;
    if (HAL_I2C_Mem_Write(hi2c, MPU6050_ADDRESS,
                          MPU6050_CONFIG, I2C_MEMADD_SIZE_8BIT,
                          &tmp, 1U, 100U) != HAL_OK)
    {
        return HAL_ERROR;
    }

    tmp = 0x18;
    if (HAL_I2C_Mem_Write(hi2c, MPU6050_ADDRESS,
                          MPU6050_GYRO_CONFIG, I2C_MEMADD_SIZE_8BIT,
                          &tmp, 1U, 100U) != HAL_OK)
    {
        return HAL_ERROR;
    }

    tmp = 0x18;
    if (HAL_I2C_Mem_Write(hi2c, MPU6050_ADDRESS,
                          MPU6050_ACCEL_CONFIG, I2C_MEMADD_SIZE_8BIT,
                          &tmp, 1U, 100U) != HAL_OK)
    {
        return HAL_ERROR;
    }
    return HAL_OK;
}

HAL_StatusTypeDef MPU6050_ReadWhoAmI(I2C_HandleTypeDef *hi2c, uint8_t *who)
{
    if ((hi2c == NULL) || (who == NULL))
    {
        return HAL_ERROR;
    }
    return HAL_I2C_Mem_Read(hi2c, MPU6050_ADDRESS, MPU6050_WHO_AM_I, I2C_MEMADD_SIZE_8BIT, who, 1U, 100U);

}

void MPU6050_Read(I2C_HandleTypeDef *hi2c1)
{
    HAL_I2C_Mem_Read_DMA(hi2c1, MPU6050_ADDRESS, MPU6050_ACCEL_XOUT_H, I2C_MEMADD_SIZE_8BIT, mpu6050_data, 14U);
}

void MPU6050_GetData(MPU6050_Data_t *data)
{
    data->accel_x = (int16_t)(mpu6050_data[0] << 8 | mpu6050_data[1]);
    data->accel_y = (int16_t)(mpu6050_data[2] << 8 | mpu6050_data[3]);
    data->accel_z = (int16_t)(mpu6050_data[4] << 8 | mpu6050_data[5]);

    data->gyro_x = (int16_t)(mpu6050_data[8] << 8 | mpu6050_data[9]);
    data->gyro_y = (int16_t)(mpu6050_data[10] << 8 | mpu6050_data[11]);
    data->gyro_z = (int16_t)(mpu6050_data[12] << 8 | mpu6050_data[13]);
}

