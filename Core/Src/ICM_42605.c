#include "ICM_42605.h"

ICM_42605_t Icm_42605;

void ICM_42605_Write(SPI_HandleTypeDef *hspi, uint8_t *data, uint16_t len)
{
    ICM_42605_CS_LOW();
    HAL_SPI_Transmit(hspi, data, len, 1000);
    ICM_42605_CS_HIGH();
}

void ICM_42605_Init(SPI_HandleTypeDef *hspi)
{
    uint8_t tmp[2] = {0x76,0x00};
    ICM_42605_Write(hspi, tmp, 2);
    tmp[0] = 0x11;
    tmp[1] = 0x01;
    ICM_42605_Write(hspi, tmp, 2);
    HAL_Delay(1);
    tmp[0] = 0x4F;
    tmp[1] = 0x06;
    ICM_42605_Write(hspi, tmp, 2);

    /* INT1: push-pull, active high, pulsed (data ready -> PB5 rising edge) */
    tmp[0] = 0x14;
    tmp[1] = 0x03;
    ICM_42605_Write(hspi, tmp, 2);

    /* Clear INT_ASYNC_RESET and select the 8 us interrupt pulse */
    tmp[0] = 0x64;
    tmp[1] = 0x60;
    ICM_42605_Write(hspi, tmp, 2);

    /* Route the UI data-ready interrupt to INT1 */
    tmp[0] = 0x65;
    tmp[1] = 0x08;
    ICM_42605_Write(hspi, tmp, 2);

    tmp[0] = 0x4E;
    tmp[1] = 0x0F;
    ICM_42605_Write(hspi, tmp, 2);
    HAL_Delay(50);
}

void ICM_42605_ReadData(SPI_HandleTypeDef *hspi, uint8_t *data)
{
    uint8_t cmd = 0x9FU;    /* ACCEL_DATA_X1 (0x1F) | SPI read bit (0x80) */

    if ((hspi == NULL) || (data == NULL) || (hspi->State != HAL_SPI_STATE_READY))
    {
        return;
    }

    ICM_42605_CS_LOW();
    if (HAL_SPI_Transmit(hspi, &cmd, 1U, 1000U) != HAL_OK)
    {
        ICM_42605_CS_HIGH();
        return;
    }

    /* Keep CS low: the sensor now clocks out ACCEL_X1..GYRO_Z1 (12 bytes). */
    if (HAL_SPI_Receive_DMA(hspi, data, 12U) != HAL_OK)
    {
        ICM_42605_CS_HIGH();
    }
}

void ICM_42605_Unencode(uint8_t *data)
{
    Icm_42605.accel_x = (int16_t)(((uint16_t)data[0] << 8) | data[1]);
    Icm_42605.accel_y = (int16_t)(((uint16_t)data[2] << 8) | data[3]);
    Icm_42605.accel_z = (int16_t)(((uint16_t)data[4] << 8) | data[5]);
    Icm_42605.gyro_x = (int16_t)(((uint16_t)data[6] << 8) | data[7]);
    Icm_42605.gyro_y = (int16_t)(((uint16_t)data[8] << 8) | data[9]);
    Icm_42605.gyro_z = (int16_t)(((uint16_t)data[10] << 8) | data[11]);
}
