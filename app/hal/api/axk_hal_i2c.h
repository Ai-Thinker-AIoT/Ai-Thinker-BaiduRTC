/**
 * @file      axk_hal_i2c.h
 * @brief     应用层 HAL —— I2C 主机接口契约
 * @author    Master-Yang
 * @date      2026-12-01
 * @version   1.0.0
 *
 * 设计原则：
 * - 只提供主机收发所需的最小能力：初始化、写、读、写后读（重复起始）。
 * - 通用 I2C 能力，port 参数化：一个接口服务多个 I2C 实例，实例含义由板配置决定。
 * - 引脚与速率由调用方通过 cfg 传入（板配置提供），本层不读产品配置。
 * - 返回值约定：0 = 成功，负值 = 错误码。
 * - 传输为阻塞式，只允许在任务上下文调用，中断上下文禁止调用。
 */

#ifndef AXK_HAL_I2C_H
#define AXK_HAL_I2C_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* I2C 配置（由调用方从板配置获取后传入） */
typedef struct {
    uint8_t  port;       /* I2C 实例号（0 = I2C0，1 = I2C1） */
    uint8_t  sda_pin;    /* SDA 引脚 */
    uint8_t  scl_pin;    /* SCL 引脚 */
    uint32_t speed_hz;   /* 总线速率（Hz），常用 100000 / 400000 */
} axk_hal_i2c_cfg_t;

/**
 * @brief  初始化 I2C 主机并配置 SDA/SCL 引脚。
 * @param[in]  cfg  I2C 配置（不可为 NULL）
 * @return     0 = 成功，负值 = 错误码
 * @retval     0    初始化成功
 * @retval     -1   参数非法
 * @retval     -2   芯片未找到对应的 I2C 设备
 * @note       重复调用会重新初始化总线；引脚由 cfg 决定。
 * @see        axk_hal_i2c_write(), axk_hal_i2c_read()
 */
int axk_hal_i2c_init(const axk_hal_i2c_cfg_t *cfg);

/**
 * @brief  向 7 位地址从机写数据（含 STOP）。
 * @param[in]  port    I2C 实例号
 * @param[in]  addr7   从机 7 位地址
 * @param[in]  data    待写数据（不可为 NULL）
 * @param[in]  len     数据长度（1..1024）
 * @return     0 = 成功，负值 = 错误码
 * @retval     0    写入成功
 * @retval     -1   参数非法或端口未初始化
 * @retval     <0   芯片驱动返回的错误码
 * @note       阻塞传输，超时约 100 ms。
 * @see        axk_hal_i2c_read()
 */
int axk_hal_i2c_write(uint8_t port, uint8_t addr7, const uint8_t *data,
                      size_t len);

/**
 * @brief  从 7 位地址从机读数据（START + 读 + STOP）。
 * @param[in]  port    I2C 实例号
 * @param[in]  addr7   从机 7 位地址
 * @param[out] data    接收缓冲区（不可为 NULL）
 * @param[in]  len     读取长度（1..1024）
 * @return     0 = 成功，负值 = 错误码
 * @retval     0    读取成功
 * @retval     -1   参数非法或端口未初始化
 * @retval     <0   芯片驱动返回的错误码
 * @note       适用于“先发测量命令、等待、再直接读”的器件（如 SHT30）。
 * @see        axk_hal_i2c_write_read()
 */
int axk_hal_i2c_read(uint8_t port, uint8_t addr7, uint8_t *data, size_t len);

/**
 * @brief  写命令后以重复起始读数据（寄存器读）。
 * @param[in]  port      I2C 实例号
 * @param[in]  addr7     从机 7 位地址
 * @param[in]  cmd       命令/寄存器地址（不可为 NULL）
 * @param[in]  cmd_len   命令长度（1..1024）
 * @param[out] data      接收缓冲区（不可为 NULL）
 * @param[in]  len       读取长度（1..1024）
 * @return     0 = 成功，负值 = 错误码
 * @retval     0    传输成功
 * @retval     -1   参数非法或端口未初始化
 * @retval     <0   芯片驱动返回的错误码
 * @note       两次传输之间不发 STOP，符合大多数寄存器的读时序。
 * @see        axk_hal_i2c_write(), axk_hal_i2c_read()
 */
int axk_hal_i2c_write_read(uint8_t port, uint8_t addr7, const uint8_t *cmd,
                           size_t cmd_len, uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* AXK_HAL_I2C_H */
