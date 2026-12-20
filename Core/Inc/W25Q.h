#ifndef __W25Q_H
#define __W25Q_H

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"
#include "spi.h"
#include "W25Q_Addrs.h"

/* addr 均指向 3 字节、高字节在前的 24 位地址 */
uint32_t W25Q_Read_ID(SPI_HandleTypeDef *hspi);
HAL_StatusTypeDef W25Q_Read_Data(SPI_HandleTypeDef *hspi, uint8_t *data, const uint8_t *addr, uint16_t len);
HAL_StatusTypeDef W25Q_Write_Enable(SPI_HandleTypeDef *hspi);
uint8_t W25Q_Busy(SPI_HandleTypeDef *hspi);
HAL_StatusTypeDef W25Q_Write_Data(SPI_HandleTypeDef *hspi, const uint8_t *data, const uint8_t *addr, uint16_t len);
HAL_StatusTypeDef W25Q_Erase(SPI_HandleTypeDef *hspi, const uint8_t *addr);

#ifdef __cplusplus
}
#endif

#endif /* __W25Q_H */
