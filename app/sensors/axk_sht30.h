/**
 * @file      axk_sht30.h
 * @brief     SHT30 温湿度传感器驱动接口
 * @author    Master-Yang
 * @date      2026-12-01
 * @version   1.0.0
 *
 * 器件：Sensirion SHT30（I2C，默认地址 0x44）
 * 接线：VDD -> 3V3，GND -> GND，SDA -> 板级 I2C SDA，SCL -> 板级 I2C SCL
 *
 * 说明：
 * - 引脚与速率取自板配置 axk_hw_cfg.h 的 AXK_HW_I2C0_*。
 * - 首次调用 read 时自动完成 I2C 初始化，无需额外 init 调用。
 * - 传输为阻塞式，单次读取约 20 ms，只允许在任务上下文调用。
 */

#ifndef AXK_SHT30_H
#define AXK_SHT30_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief  初始化 SHT30 所在的 I2C 总线。
 * @param[in]  N/A
 * @return     0 = 成功，负值 = 错误码
 * @retval     0    初始化成功
 * @retval     <0   I2C HAL 返回的错误码
 * @note       可重复调用；已初始化时直接返回 0。
 * @see        axk_sht30_read()
 */
int axk_sht30_init(void);

/**
 * @brief  读取一次温湿度。
 * @param[out] temperature  温度（摄氏度），不可为 NULL
 * @param[out] humidity     相对湿度（%RH），不可为 NULL
 * @return     0 = 成功，负值 = 错误码
 * @retval     0    读取成功
 * @retval     -1   参数非法
 * @retval     <0   I2C 传输或 CRC 校验失败
 * @note       单次测量（高重复性、不拉时钟），阻塞约 20 ms；失败自动重试。
 * @see        axk_sht30_init()
 */
int axk_sht30_read(float *temperature, float *humidity);

#ifdef __cplusplus
}
#endif

#endif /* AXK_SHT30_H */
