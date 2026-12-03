#ifndef ARC_SENSORS_BMX280_H
#define ARC_SENSORS_BMX280_H
#include <stdint.h>
/* Bosch BMP280 / BME280 calibration and the datasheet's fixed-point compensation formulas. */
typedef struct {
    uint16_t T1;
    int16_t T2, T3;
    uint16_t P1;
    int16_t P2, P3, P4, P5, P6, P7, P8, P9;
    uint8_t H1;
    int16_t H2;
    uint8_t H3;
    int16_t H4, H5;
    int8_t H6;
} bmx280_calib_t;
/* Raw calibration blocks as read from the chip. */
void bmx280_parse_calib(bmx280_calib_t *c, const uint8_t block_88[24], uint8_t h1_a1, const uint8_t block_e1[7]);
/* Returns temperature in 0.01 degC and the shared t_fine. */
int32_t bmx280_comp_temp(const bmx280_calib_t *c, int32_t adc_t, int32_t *t_fine);
/* Returns pressure in Pa as Q24.8 (divide by 256). 0 on a degenerate calibration. */
uint32_t bmx280_comp_press(const bmx280_calib_t *c, int32_t adc_p, int32_t t_fine);
/* Returns relative humidity in %RH as Q22.10 (divide by 1024), clamped to 0..100 %. */
uint32_t bmx280_comp_hum(const bmx280_calib_t *c, int32_t adc_h, int32_t t_fine);
#endif /* ARC_SENSORS_BMX280_H */
