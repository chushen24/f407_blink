#include "self_test.h"
#include "W25Q.h"
#include "mpu6050.h"

void SelfTest_Run(AppStatus_t *status,
                  SPI_HandleTypeDef *hspi,
                  I2C_HandleTypeDef *hi2c)
{
    uint8_t who = 0U;
    if (status == NULL)
    {
        return;
    }

    status->flash_jedec_id = W25Q_Read_ID(hspi);
    status->flash_state = SELF_TEST_FAIL;

    if ((status->flash_jedec_id != 0U) &&
        (status->flash_jedec_id != 0xFFFFFFU) &&
        ((status->flash_jedec_id >> 16) == 0xEFU))
    {
        status->flash_state = SELF_TEST_PASS;
    }

    status->mpu_who_am_i = 0U;
    status->mpu_state = SELF_TEST_FAIL;

    if (MPU6050_ReadWhoAmI(hi2c, &who) == HAL_OK)
    {
        status->mpu_who_am_i = who;  /* 不管对不对，先保存真实读数 */

        if (who == 0x68U)
        {
            status->mpu_state = SELF_TEST_PASS;
        }
    }
  
}

uint8_t SelfTest_AllPassed(const AppStatus_t *status)
{
    if (status == NULL)
    {
        return 0U;
    }

    if ((status->flash_state == SELF_TEST_PASS) &&
        (status->mpu_state == SELF_TEST_PASS))
    {
        return 1U;
    }

    return 0U;
}
