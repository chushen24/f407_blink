#include "W25Q.h"

#define W25Q_SPI_TIMEOUT_MS     1000U
#define W25Q_PROGRAM_TIMEOUT_MS 1000U
#define W25Q_ERASE_TIMEOUT_MS   2000U
#define W25Q_PAGE_SIZE          256U

static uint32_t w25q_addr24(const uint8_t *addr)
{
  return ((uint32_t)addr[0] << 16) | ((uint32_t)addr[1] << 8) | addr[2];
}

static HAL_StatusTypeDef W25Q_ReadStatus1(SPI_HandleTypeDef *hspi, uint8_t *status)
{
  uint8_t tx[2] = {FLASH_CMD_READ_STATUS1, 0xFFU};
  uint8_t rx[2] = {0U, 0U};
  HAL_StatusTypeDef ret;

  FLASH_CS_LOW();
  ret = HAL_SPI_TransmitReceive(hspi, tx, rx, 2U, W25Q_SPI_TIMEOUT_MS);
  FLASH_CS_HIGH();
  if (ret == HAL_OK)
  {
    *status = rx[1];
  }
  return ret;
}

static HAL_StatusTypeDef W25Q_WaitReady(SPI_HandleTypeDef *hspi, uint32_t timeout_ms)
{
  uint32_t start = HAL_GetTick();

  for (;;)
  {
    uint8_t status;
    HAL_StatusTypeDef ret = W25Q_ReadStatus1(hspi, &status);
    if (ret != HAL_OK)
    {
      return ret;
    }
    if ((status & 0x01U) == 0U)
    {
      return HAL_OK;
    }
    if ((HAL_GetTick() - start) >= timeout_ms)
    {
      return HAL_TIMEOUT;
    }
  }
}

uint32_t W25Q_Read_ID(SPI_HandleTypeDef *hspi)
{
  uint8_t tx[4] = {FLASH_CMD_JEDEC_ID, 0xFFU, 0xFFU, 0xFFU};
  uint8_t rx[4] = {0U};
  HAL_StatusTypeDef ret;

  if (hspi == NULL)
  {
    return 0U;
  }
  FLASH_CS_LOW();
  ret = HAL_SPI_TransmitReceive(hspi, tx, rx, 4U, W25Q_SPI_TIMEOUT_MS);
  FLASH_CS_HIGH();
  if (ret != HAL_OK)
  {
    return 0U;
  }
  return ((uint32_t)rx[1] << 16) | ((uint32_t)rx[2] << 8) | rx[3];
}

HAL_StatusTypeDef W25Q_Read_Data(SPI_HandleTypeDef *hspi, uint8_t *data, const uint8_t *addr, uint16_t len)
{
  uint8_t cmd[4];
  HAL_StatusTypeDef ret;

  if ((hspi == NULL) || (data == NULL) || (addr == NULL))
  {
    return HAL_ERROR;
  }
  if (len == 0U)
  {
    return HAL_OK;
  }
  if ((uint32_t)len > (0x01000000UL - w25q_addr24(addr)))
  {
    return HAL_ERROR;
  }

  cmd[0] = FLASH_CMD_READ_DATA;
  cmd[1] = addr[0];
  cmd[2] = addr[1];
  cmd[3] = addr[2];
  FLASH_CS_LOW();
  ret = HAL_SPI_Transmit(hspi, cmd, 4U, W25Q_SPI_TIMEOUT_MS);
  if (ret == HAL_OK)
  {
    ret = HAL_SPI_Receive(hspi, data, len, W25Q_SPI_TIMEOUT_MS);
  }
  FLASH_CS_HIGH();
  return ret;
}

HAL_StatusTypeDef W25Q_Write_Enable(SPI_HandleTypeDef *hspi)
{
  uint8_t cmd = FLASH_CMD_WRITE_ENABLE;
  HAL_StatusTypeDef ret;

  if (hspi == NULL)
  {
    return HAL_ERROR;
  }
  FLASH_CS_LOW();
  ret = HAL_SPI_Transmit(hspi, &cmd, 1U, W25Q_SPI_TIMEOUT_MS);
  FLASH_CS_HIGH();
  return ret;
}

uint8_t W25Q_Busy(SPI_HandleTypeDef *hspi)
{
  uint8_t status;

  if ((hspi == NULL) || (W25Q_ReadStatus1(hspi, &status) != HAL_OK))
  {
    return 1U;
  }
  return status & 0x01U;
}

HAL_StatusTypeDef W25Q_Write_Data(SPI_HandleTypeDef *hspi, const uint8_t *data, const uint8_t *addr, uint16_t len)
{
  uint32_t address;

  if ((hspi == NULL) || (data == NULL) || (addr == NULL))
  {
    return HAL_ERROR;
  }
  if (len == 0U)
  {
    return HAL_OK;
  }
  address = w25q_addr24(addr);
  if ((uint32_t)len > (0x01000000UL - address))
  {
    return HAL_ERROR;
  }

  while (len > 0U)
  {
    uint16_t chunk = (uint16_t)(W25Q_PAGE_SIZE - (address & (W25Q_PAGE_SIZE - 1U)));
    uint8_t cmd[4];
    HAL_StatusTypeDef ret;

    if (chunk > len)
    {
      chunk = len;
    }
    cmd[0] = FLASH_CMD_PAGE_PROGRAM;
    cmd[1] = (uint8_t)(address >> 16);
    cmd[2] = (uint8_t)(address >> 8);
    cmd[3] = (uint8_t)address;

    ret = W25Q_Write_Enable(hspi);
    if (ret != HAL_OK)
    {
      return ret;
    }
    FLASH_CS_LOW();
    ret = HAL_SPI_Transmit(hspi, cmd, 4U, W25Q_SPI_TIMEOUT_MS);
    if (ret == HAL_OK)
    {
      ret = HAL_SPI_Transmit(hspi, (uint8_t *)data, chunk, W25Q_SPI_TIMEOUT_MS);
    }
    FLASH_CS_HIGH();
    if (ret != HAL_OK)
    {
      return ret;
    }
    ret = W25Q_WaitReady(hspi, W25Q_PROGRAM_TIMEOUT_MS);
    if (ret != HAL_OK)
    {
      return ret;
    }
    address += chunk;
    data += chunk;
    len = (uint16_t)(len - chunk);
  }
  return HAL_OK;
}

HAL_StatusTypeDef W25Q_Erase(SPI_HandleTypeDef *hspi, const uint8_t *addr)
{
  uint8_t cmd[4];
  HAL_StatusTypeDef ret;

  if ((hspi == NULL) || (addr == NULL))
  {
    return HAL_ERROR;
  }
  cmd[0] = FLASH_CMD_SECTOR_ERASE;
  cmd[1] = addr[0];
  cmd[2] = addr[1];
  cmd[3] = addr[2];

  ret = W25Q_Write_Enable(hspi);
  if (ret != HAL_OK)
  {
    return ret;
  }
  FLASH_CS_LOW();
  ret = HAL_SPI_Transmit(hspi, cmd, 4U, W25Q_SPI_TIMEOUT_MS);
  FLASH_CS_HIGH();
  if (ret != HAL_OK)
  {
    return ret;
  }
  return W25Q_WaitReady(hspi, W25Q_ERASE_TIMEOUT_MS);
}
