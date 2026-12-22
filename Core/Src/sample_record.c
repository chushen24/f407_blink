#include "sample_record.h"
#include "crc16.h"

static void put_u16_le(uint8_t *p, uint16_t v)
{
  p[0] = (uint8_t)(v & 0xFFU);
  p[1] = (uint8_t)((v >> 8U) & 0xFFU);
}

static void put_u32_le(uint8_t *p, uint32_t v)
{
  p[0] = (uint8_t)(v & 0xFFU);
  p[1] = (uint8_t)((v >> 8U) & 0xFFU);
  p[2] = (uint8_t)((v >> 16U) & 0xFFU);
  p[3] = (uint8_t)((v >> 24U) & 0xFFU);
}

void SampleRecord_Encode(const Sample_t *sample,
                         uint8_t out[SAMPLE_RECORD_SIZE])
{
  uint16_t crc;

  /* Fixed header: sync, wire version and the sensor reported by the caller. */
  out[0] = 0xA5U;
  out[1] = 0x5AU;
  out[2] = (uint8_t)SAMPLE_VERSION;
  out[3] = sample->sensor_id;

  put_u32_le(&out[4], sample->seq);
  put_u32_le(&out[8], sample->ts_ms);
  put_u16_le(&out[12], (uint16_t)sample->ax);
  put_u16_le(&out[14], (uint16_t)sample->ay);
  put_u16_le(&out[16], (uint16_t)sample->az);
  put_u16_le(&out[18], (uint16_t)sample->gx);
  put_u16_le(&out[20], (uint16_t)sample->gy);
  put_u16_le(&out[22], (uint16_t)sample->gz);

  /* flags, reserved and pad are zero until a later wire version defines them. */
  out[24] = 0U;
  out[25] = 0U;
  out[26] = 0U;
  out[27] = 0U;

  crc = crc16_modbus(out, 28U);
  put_u16_le(&out[28], crc);
  out[30] = 0U;
  out[31] = 0U;
}
