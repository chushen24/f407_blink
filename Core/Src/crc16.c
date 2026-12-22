#include "crc16.h"

uint16_t crc16_modbus(const uint8_t *p, uint16_t n)
{
  uint16_t crc = 0xFFFFU;
  while (n-- > 0U)
  {
    crc ^= *p++;
    for (uint8_t i = 0U; i < 8U; i++)
    {
      if ((crc & 1U) != 0U)
      {
        crc = (uint16_t)((crc >> 1) ^ 0xA001U);
      }
      else
      {
        crc >>= 1;
      }
    }
  }
  return crc;
}
