#ifndef SAMPLE_RECORD_H
#define SAMPLE_RECORD_H

#include <stdint.h>

#define SAMPLE_RECORD_SIZE   32U
#define SAMPLE_VERSION       1U
#define SAMPLE_SENSOR_MPU6050 1U

typedef struct
{
  uint32_t seq;       /* 全局递增序号 */
  uint32_t ts_ms;     /* 采样时刻 HAL_GetTick() */
  int16_t  ax, ay, az;
  int16_t  gx, gy, gz;
  uint8_t  sensor_id; /* 本步传 SAMPLE_SENSOR_MPU6050 */
} Sample_t;

void SampleRecord_Encode(const Sample_t *sample,
                         uint8_t out[SAMPLE_RECORD_SIZE]);

#endif
