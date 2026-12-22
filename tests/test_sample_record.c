/*
 * Host-side tests for the 32-byte sample record (step 9B).
 *
 * Build and run from the firmware root:
 *   gcc -std=c11 -Wall -Wextra -Werror -I Core/Inc \
 *       tests/test_sample_record.c Core/Src/sample_record.c Core/Src/crc16.c \
 *       -o tests/test_sample_record.exe
 *   .\tests\test_sample_record.exe
 *
 * The golden bytes below are written out by hand from the wire specification.
 * The test does not use SampleRecord_Encode to compute its own expectations.
 */
#include "crc16.h"
#include "sample_record.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int g_checks;
static int g_failures;

#define CHECK(condition, description)                                      \
  do {                                                                     \
    g_checks++;                                                            \
    if (!(condition)) {                                                    \
      g_failures++;                                                        \
      printf("  FAIL line %d: %s\n", __LINE__, description);              \
    }                                                                      \
  } while (0)

static uint16_t get_u16_le(const uint8_t *p)
{
  return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8U));
}

static uint32_t get_u32_le(const uint8_t *p)
{
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8U) |
         ((uint32_t)p[2] << 16U) | ((uint32_t)p[3] << 24U);
}

static void print_frame(const uint8_t b[SAMPLE_RECORD_SIZE])
{
  size_t i;
  for (i = 0; i < SAMPLE_RECORD_SIZE; i++) {
    printf("%02X%s", b[i], (i == SAMPLE_RECORD_SIZE - 1U) ? "\n" : " ");
  }
}

static void check_frame(const char *name, const Sample_t *sample,
                        const uint8_t expected[SAMPLE_RECORD_SIZE])
{
  uint8_t out[SAMPLE_RECORD_SIZE];

  /* Poison the buffer so an unwritten reserved/pad byte cannot pass by luck. */
  memset(out, 0xEE, sizeof(out));
  SampleRecord_Encode(sample, out);
  CHECK(memcmp(out, expected, SAMPLE_RECORD_SIZE) == 0, name);
  if (memcmp(out, expected, SAMPLE_RECORD_SIZE) != 0) {
    printf("    actual: ");
    print_frame(out);
    printf("    expect: ");
    print_frame(expected);
  }
}

static void decode_and_check(const char *name, const Sample_t *expected,
                             const uint8_t out[SAMPLE_RECORD_SIZE])
{
  CHECK(get_u32_le(&out[4]) == expected->seq, "decoded seq");
  CHECK(get_u32_le(&out[8]) == expected->ts_ms, "decoded ts_ms");
  CHECK((int16_t)get_u16_le(&out[12]) == expected->ax, "decoded ax");
  CHECK((int16_t)get_u16_le(&out[14]) == expected->ay, "decoded ay");
  CHECK((int16_t)get_u16_le(&out[16]) == expected->az, "decoded az");
  CHECK((int16_t)get_u16_le(&out[18]) == expected->gx, "decoded gx");
  CHECK((int16_t)get_u16_le(&out[20]) == expected->gy, "decoded gy");
  CHECK((int16_t)get_u16_le(&out[22]) == expected->gz, "decoded gz");
  CHECK(out[3] == expected->sensor_id, "decoded sensor_id");
  CHECK(out[2] == SAMPLE_VERSION, "decoded version");
  printf("  %s: round-trip fields match (%lu bytes, seq=%lu, ts=%lu)\n", name,
         (unsigned long)SAMPLE_RECORD_SIZE, (unsigned long)get_u32_le(&out[4]),
         (unsigned long)get_u32_le(&out[8]));
}

static uint16_t stored_crc(const Sample_t *sample)
{
  uint8_t out[SAMPLE_RECORD_SIZE];
  SampleRecord_Encode(sample, out);
  return get_u16_le(&out[28]);
}

int main(void)
{
  /* Vector A: mixed positive/negative values, including both int16 extremes. */
  static const uint8_t expected_a[SAMPLE_RECORD_SIZE] = {
      0xA5, 0x5A, 0x01, 0x01, 0x04, 0x03, 0x02, 0x01,
      0x45, 0x23, 0x01, 0x00, 0x02, 0x01, 0xFE, 0xFF,
      0xFF, 0x7F, 0x00, 0x80, 0x10, 0x00, 0x30, 0xF8,
      0x00, 0x00, 0x00, 0x00, 0x06, 0x3D, 0x00, 0x00};
  /* Vector B: all-zero sample, sensor_id 1. */
  static const uint8_t expected_b[SAMPLE_RECORD_SIZE] = {
      0xA5, 0x5A, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x2D, 0x6F, 0x00, 0x00};
  /* Vector C: maximum timestamp, seq 1. */
  static const uint8_t expected_c[SAMPLE_RECORD_SIZE] = {
      0xA5, 0x5A, 0x01, 0x01, 0x01, 0x00, 0x00, 0x00,
      0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x25, 0x05, 0x00, 0x00};
  Sample_t a = {0x01020304U, 0x00012345U, 0x0102, -2, 32767,
                -32768, 16, -2000, 0x01};
  Sample_t b = {0U, 0U, 0, 0, 0, 0, 0, 0, 0x01};
  Sample_t c = {1U, 0xFFFFFFFFU, 0, 0, 0, 0, 0, 0, 0x01};
  uint8_t out_a[SAMPLE_RECORD_SIZE];
  uint8_t out_again[SAMPLE_RECORD_SIZE];
  uint8_t tampered[SAMPLE_RECORD_SIZE];
  uint16_t crc_a;
  Sample_t changed;

  printf("9B sample record host tests\n");

  printf("[golden vectors]\n");
  check_frame("vector A complete 32-byte frame", &a, expected_a);
  check_frame("vector B complete 32-byte frame", &b, expected_b);
  check_frame("vector C complete 32-byte frame", &c, expected_c);

  printf("[field decoding / round trip]\n");
  memset(out_a, 0xEE, sizeof(out_a));
  SampleRecord_Encode(&a, out_a);
  decode_and_check("vector A", &a, out_a);
  CHECK(get_u16_le(&out_a[28]) == 0x3D06U, "vector A stored CRC is 06 3D");
  CHECK(get_u16_le(&out_a[24]) == 0U, "flags are zero");
  CHECK(get_u16_le(&out_a[26]) == 0U, "reserved are zero");
  CHECK(get_u16_le(&out_a[30]) == 0U, "pad is zero");

  /* sensor_id is data, not a hard-coded 0x01. */
  changed = a;
  changed.sensor_id = 0x7E;
  {
    uint8_t out_d[SAMPLE_RECORD_SIZE];
    uint16_t expected_crc;
    SampleRecord_Encode(&changed, out_d);
    CHECK(out_d[3] == 0x7EU, "sensor_id 0x7E is written to byte 3");
    expected_crc = crc16_modbus(out_d, 28U);
    CHECK(get_u16_le(&out_d[28]) == expected_crc,
          "sensor_id change is covered by the stored CRC");
    CHECK(get_u16_le(&out_d[28]) != 0x3D06U,
          "sensor_id change produces a different CRC");
  }

  printf("[CRC sensitivity]\n");
  crc_a = get_u16_le(&out_a[28]);
  changed = a;
  changed.seq ^= 1U;
  CHECK(stored_crc(&changed) != crc_a, "changing seq changes CRC");
  changed = a;
  changed.ts_ms ^= 1U;
  CHECK(stored_crc(&changed) != crc_a, "changing ts_ms changes CRC");
  changed = a;
  changed.ax ^= 1;
  CHECK(stored_crc(&changed) != crc_a, "changing ax changes CRC");
  changed = a;
  changed.ay ^= 1;
  CHECK(stored_crc(&changed) != crc_a, "changing ay changes CRC");
  changed = a;
  changed.az ^= 1;
  CHECK(stored_crc(&changed) != crc_a, "changing az changes CRC");
  changed = a;
  changed.gx ^= 1;
  CHECK(stored_crc(&changed) != crc_a, "changing gx changes CRC");
  changed = a;
  changed.gy ^= 1;
  CHECK(stored_crc(&changed) != crc_a, "changing gy changes CRC");
  changed = a;
  changed.gz ^= 1;
  CHECK(stored_crc(&changed) != crc_a, "changing gz changes CRC");

  memcpy(tampered, out_a, sizeof(tampered));
  tampered[28] ^= 0x01U;
  CHECK(crc16_modbus(tampered, 28U) != get_u16_le(&tampered[28]),
        "flipping stored CRC low byte is detected");
  memcpy(tampered, out_a, sizeof(tampered));
  tampered[29] ^= 0x01U;
  CHECK(crc16_modbus(tampered, 28U) != get_u16_le(&tampered[28]),
        "flipping stored CRC high byte is detected");
  memcpy(tampered, out_a, sizeof(tampered));
  tampered[7] ^= 0x01U;
  CHECK(crc16_modbus(tampered, 28U) != get_u16_le(&tampered[28]),
        "flipping a payload byte is detected by CRC");
  CHECK(crc16_modbus(out_a, 28U) == crc_a,
        "CRC covers offsets 0..27 and matches stored little-endian value");

  printf("[repeatability / no stale bytes]\n");
  {
    uint8_t scratch[SAMPLE_RECORD_SIZE];
    SampleRecord_Encode(&b, scratch);
    SampleRecord_Encode(&c, scratch);
    memset(out_again, 0x00, sizeof(out_again));
    SampleRecord_Encode(&a, out_again);
    CHECK(memcmp(out_again, out_a, SAMPLE_RECORD_SIZE) == 0,
          "A -> B -> C -> A reproduces the exact first frame");
    memset(out_again, 0xA5, sizeof(out_again));
    SampleRecord_Encode(&a, out_again);
    CHECK(memcmp(out_again, out_a, SAMPLE_RECORD_SIZE) == 0,
          "encoding A over a different old buffer overwrites all 32 bytes");
  }

  printf("\n%d checks, %d failures.\n", g_checks, g_failures);
  return g_failures == 0 ? 0 : 1;
}
