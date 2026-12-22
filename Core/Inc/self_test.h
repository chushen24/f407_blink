#ifndef __SELF_TEST_H
#define __SELF_TEST_H

#include "main.h"
#include "app_status.h"

void SelfTest_Run(AppStatus_t *status,
                  SPI_HandleTypeDef *hspi,
                  I2C_HandleTypeDef *hi2c);

uint8_t SelfTest_AllPassed(const AppStatus_t *status);

#endif
