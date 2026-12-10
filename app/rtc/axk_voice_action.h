/**
 * @file      axk_voice_action.h
 * @brief     离线/在线统一命令：动作表、状态、去重与队列（可移植层）
 * @author    Master-Yang
 * @date      2026-12-03
 * @version   1.0.0
 *
 * 本模块不依赖 RTOS、芯片 SDK、网络或 cJSON，可在主机单测中直接编译。
 * 设备侧把 7014 离线 ID、云端 ASR 文本和云端 [F] 调用归一化为本模块的
 * 动作键，再由本模块完成状态更新、跨来源去重和 FIFO 排队。
 *
 * 云端 ASR 文本的“设备词 + 动作词”规则解析也放在本层（axk_vc_parse_text），
 * 这样倒装、同义词和带数值的命令可以在主机单测里穷举，不依赖语音输入。
 *
 * 设计约束：
 * - 动作表是唯一真值：39 条离线动作 + set_temp/volume/set/fan/set_speed；
 * - 状态表是设备状态的唯一真值，动态变量只是镜像；
 * - 去重只做跨来源，同来源重复允许；查询不入动作表，也不去重；
 * - 所有数组静态分配，无 malloc。
 */

#ifndef AXK_VOICE_ACTION_H
#define AXK_VOICE_ACTION_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "axk_config.h"

/** 动作表条目数：39 条离线动作 + 3 条在线专用动作。 */
#define AXK_VC_ACTION_COUNT 42
/** 状态键总数：18 个数值状态 + last_action + last_action_source。 */
#define AXK_VC_STATE_COUNT 20
/** 数值状态数量；last_action/last_action_source 单独存放。 */
#define AXK_VC_STATE_VALUE_COUNT 18
/** last_action 缓冲长度。 */
#define AXK_VC_LAST_ACTION_MAX 32
/** 队列会话 ID 缓冲长度。 */
#define AXK_VC_SESSION_ID_MAX 24
/** 队列里表示“查询”的动作索引。 */
#define AXK_VC_ACTION_NONE 0xFF

/** 动作触发来源。 */
typedef enum {
    AXK_VC_SOURCE_OFFLINE = 0,      /* 7014 离线命令词 */
    AXK_VC_SOURCE_CLOUD_TEXT = 1,   /* 云端 ASR 文本精确命中 */
    AXK_VC_SOURCE_CLOUD_FC = 2,     /* 云端 Function Call [F] */
    AXK_VC_SOURCE_NONE = 0xFF,      /* 未记录 */
} axk_vc_source_t;

/** 状态键。 */
typedef enum {
    AXK_VC_STATE_LIGHT = 0,
    AXK_VC_STATE_AC,
    AXK_VC_STATE_AC_MODE,
    AXK_VC_STATE_AC_TEMP,
    AXK_VC_STATE_FAN,
    AXK_VC_STATE_FAN_SPEED,
    AXK_VC_STATE_FAN_OSC,
    AXK_VC_STATE_CURTAIN,
    AXK_VC_STATE_DOOR_LOCK,
    AXK_VC_STATE_TV,
    AXK_VC_STATE_VACUUM,
    AXK_VC_STATE_SOCKET,
    AXK_VC_STATE_MUSIC,
    AXK_VC_STATE_MODE,
    AXK_VC_STATE_VOLUME,
    AXK_VC_STATE_TOILET_SEAT,
    AXK_VC_STATE_TOILET_WASH,
    AXK_VC_STATE_TOILET_DRY,
    AXK_VC_STATE_LAST_ACTION,
    AXK_VC_STATE_LAST_SOURCE,
} axk_vc_state_key_t;

/** 状态值常量；不同状态复用 0/1，语义由状态键决定。 */
#define AXK_VC_VAL_OFF 0
#define AXK_VC_VAL_ON 1
#define AXK_VC_VAL_CLOSED 0
#define AXK_VC_VAL_OPEN 1
#define AXK_VC_VAL_LOCKED 0
#define AXK_VC_VAL_UNLOCKED 1
#define AXK_VC_VAL_IDLE 0
#define AXK_VC_VAL_CLEANING 1
#define AXK_VC_VAL_PAUSED 0
#define AXK_VC_VAL_PLAYING 1
#define AXK_VC_VAL_BLUETOOTH 0
#define AXK_VC_VAL_DIALOG 1
#define AXK_VC_VAL_COOL 0
#define AXK_VC_VAL_HEAT 1
#define AXK_VC_VAL_WASH_OFF 0
#define AXK_VC_VAL_WASH_HIP 1
#define AXK_VC_VAL_WASH_FEMALE 2

/** 状态更新操作。 */
typedef enum {
    AXK_VC_OP_SET_CONST = 0,    /* 写入常量，如 light=on */
    AXK_VC_OP_SET_VALUE = 1,    /* 写入请求值，越界返回错误 */
    AXK_VC_OP_ADD = 2,          /* 在当前值上加减并钳位 */
} axk_vc_state_op_t;

/** 一条状态更新。 */
typedef struct {
    uint8_t key;                /* axk_vc_state_key_t 数值键 */
    uint8_t op;                 /* axk_vc_state_op_t */
    int value;                  /* SET_CONST 的常量或 ADD 的增量 */
    int min;                    /* ADD/SET_VALUE 的下限 */
    int max;                    /* ADD/SET_VALUE 的上限 */
} axk_vc_state_update_t;

/** 动作表条目。 */
typedef struct {
    uint8_t cmd_id;             /* 7014 命令 ID；0 表示仅在线 */
    const char *device;         /* 云端 device */
    const char *action;         /* 云端 action */
    uint8_t reply;              /* 离线回复音索引；0 表示无 */
    uint8_t update_count;       /* updates 有效条目数，最多 2 */
    axk_vc_state_update_t updates[2];
} axk_vc_action_def_t;

/** 设备状态表。 */
typedef struct {
    int values[AXK_VC_STATE_VALUE_COUNT];
    char last_action[AXK_VC_LAST_ACTION_MAX];
    uint8_t last_source;        /* axk_vc_source_t */
} axk_vc_state_t;

/** 跨来源去重历史；按动作索引记录最近一次执行。 */
typedef struct {
    uint32_t last_ms[AXK_VC_ACTION_COUNT];
    uint8_t last_source[AXK_VC_ACTION_COUNT];
} axk_vc_dedup_t;

/** 队列条目。 */
typedef struct {
    uint8_t action_index;       /* 动作表索引；AXK_VC_ACTION_NONE 表示查询 */
    uint8_t is_query;           /* 1=查询，0=执行 */
    uint8_t has_value;          /* 1=value 有效 */
    int value;                  /* 动作参数 */
    axk_vc_source_t source;     /* 来源 */
    char session_id[AXK_VC_SESSION_ID_MAX];
    uint32_t enqueue_ms;        /* 入队时刻，毫秒 */
} axk_vc_request_t;

/** FIFO 队列。 */
typedef struct {
    axk_vc_request_t items[AXK_VC_QUEUE_DEPTH];
    uint8_t head;
    uint8_t tail;
    uint8_t count;
} axk_vc_queue_t;

/** 云端 ASR 文本解析结果类型。 */
typedef enum {
    AXK_VC_TEXT_NONE = 0,       /* 不是可控命令 */
    AXK_VC_TEXT_ACTION = 1,     /* 设备与动作唯一，可直接执行 */
    AXK_VC_TEXT_DEVICE_ONLY = 2,/* 只有唯一设备名，用于接续待执行意图 */
    AXK_VC_TEXT_AMBIG_DEVICE = 3,/* 缺设备或多个设备，需本地追问 */
    AXK_VC_TEXT_AMBIG_ACTION = 4,/* 同一句出现多个冲突动作 */
    AXK_VC_TEXT_UNSUPPORTED = 5, /* 设备与动作唯一，但设备不支持该动作 */
} axk_vc_text_kind_t;

/** 与设备无关的动作意图；待执行意图和逐设备映射共用。 */
typedef enum {
    AXK_VC_INTENT_NONE = 0,
    AXK_VC_INTENT_ON,
    AXK_VC_INTENT_OFF,
    AXK_VC_INTENT_UP,
    AXK_VC_INTENT_DOWN,
    AXK_VC_INTENT_SET_TEMP,
    AXK_VC_INTENT_SET_SPEED,
    AXK_VC_INTENT_SET_VOLUME,
    AXK_VC_INTENT_COOL,
    AXK_VC_INTENT_HEAT,
    AXK_VC_INTENT_OSC_ON,
    AXK_VC_INTENT_OSC_OFF,
    AXK_VC_INTENT_PLAY,
    AXK_VC_INTENT_PAUSE,
    AXK_VC_INTENT_NEXT,
    AXK_VC_INTENT_PREV,
    AXK_VC_INTENT_START,
    AXK_VC_INTENT_STOP,
    AXK_VC_INTENT_SEAT_OPEN,
    AXK_VC_INTENT_SEAT_CLOSE,
    AXK_VC_INTENT_FLUSH,
    AXK_VC_INTENT_HIP_WASH,
    AXK_VC_INTENT_FEMALE_WASH,
    AXK_VC_INTENT_DRY,
    AXK_VC_INTENT_STOP_WASH,
    AXK_VC_INTENT_BLUETOOTH,
    AXK_VC_INTENT_DIALOG,
} axk_vc_intent_t;

/** 文本解析结果。 */
typedef struct {
    uint8_t kind;                 /* axk_vc_text_kind_t */
    uint8_t intent;               /* axk_vc_intent_t */
    uint8_t device_count;         /* 显式设备词命中的设备类别数 */
    bool has_value;
    int value;
    const axk_vc_action_def_t *def; /* TEXT_ACTION 时有效 */
    char device[16];              /* 唯一设备名；DEVICE_ONLY 时也可用 */
} axk_vc_text_parse_t;

/** 返回码。 */
typedef enum {
    AXK_VC_OK = 0,
    AXK_VC_ERR_NOT_FOUND = -1,
    AXK_VC_ERR_VALUE = -2,
    AXK_VC_ERR_QUEUE_FULL = -3,
    AXK_VC_ERR_QUEUE_EMPTY = -4,
    AXK_VC_ERR_BUFFER = -5,
} axk_vc_status_t;

/**
 * @brief  初始化状态表为约定初值。
 * @param[out]  state  状态表
 */
void axk_vc_state_init(axk_vc_state_t *state);

/**
 * @brief  读取数值状态。
 * @param[in]  state  状态表
 * @param[in]  key    状态键（0..AXK_VC_STATE_VALUE_COUNT-1）
 * @return 状态值；键越界或为字符串键时返回 -1
 */
int axk_vc_state_get(const axk_vc_state_t *state, uint8_t key);

/**
 * @brief  读取最近一次动作键文本。
 * @param[in]  state  状态表
 * @return 以 NUL 结尾的动作键；未执行过时为空串
 */
const char *axk_vc_state_last_action(const axk_vc_state_t *state);

/**
 * @brief  读取最近一次动作来源。
 * @param[in]  state  状态表
 * @return axk_vc_source_t；未执行过时为 AXK_VC_SOURCE_NONE
 */
uint8_t axk_vc_state_last_source(const axk_vc_state_t *state);

/**
 * @brief  生成全量设备状态串（调试/查询参考，不用于 ENHANCE_QUERY）。
 * @param[in]   state  状态表
 * @param[out]  buf    输出缓冲
 * @param[in]   size   缓冲长度，建议不小于 160
 * @return 写入长度（不含 NUL）；缓冲不足返回 AXK_VC_ERR_BUFFER
 *
 * 包含灯、空调、风扇、窗帘、门锁、电视、音量七项；运行时的多轮上下文请用
 * axk_vc_state_format_last_action()，避免全量状态影响用户意图。
 */
int axk_vc_state_format_compact(const axk_vc_state_t *state, char *buf, size_t size);

/**
 * @brief  生成“上一次动作”的自然状态句，供 [SET]:[ENHANCE_QUERY] 的 post_query 使用。
 * @param[in]   state  状态表
 * @param[out]  buf    输出缓冲
 * @param[in]   size   缓冲长度，建议不小于 96
 * @return 写入长度（不含 NUL）；无 last_action 返回 0；缓冲不足返回 AXK_VC_ERR_BUFFER
 *
 * 只描述最近一次动作涉及的设备，避免把全部设备状态塞进用户 query。
 */
int axk_vc_state_format_last_action(const axk_vc_state_t *state, char *buf, size_t size);

/**
 * @brief  按 7014 命令 ID 查动作。
 * @param[in]  cmd_id  命令 ID（2..40）
 * @return 动作条目；未找到返回 NULL
 */
const axk_vc_action_def_t *axk_vc_action_by_cmd_id(uint8_t cmd_id);

/**
 * @brief  按动作表索引取条目。
 * @param[in]  index  0..AXK_VC_ACTION_COUNT-1
 * @return 动作条目；越界返回 NULL
 */
const axk_vc_action_def_t *axk_vc_action_at(uint8_t index);

/**
 * @brief  把通用动作意图映射到指定设备的动作表条目。
 * @param[in]  intent  动作意图（axk_vc_intent_t）
 * @param[in]  device  规范设备名（light/air_conditioner/...）
 * @return 动作条目；设备不支持该动作时返回 NULL
 *
 * 仅做语义映射，不校验 value 范围；范围由 axk_vc_apply 统一校验。
 */
const axk_vc_action_def_t *axk_vc_action_by_intent(uint8_t intent, const char *device);

/**
 * @brief  解析一条云端 ASR 文本中的设备与动作。
 * @param[in]   text  文本（不要求 NUL 结尾）
 * @param[in]   len   文本长度
 * @param[out]  out   解析结果；调用方无需预清零
 *
 * 规则：
 * - 只有设备与动作唯一才返回 AXK_VC_TEXT_ACTION；
 * - 支持倒装（空调打开）、同义词（台灯/电扇/声音）和带值（调到24度）；
 * - 只有设备名时返回 AXK_VC_TEXT_DEVICE_ONLY，用于接续待执行意图；
 * - 缺设备或多设备返回 AMBIG_DEVICE，动作冲突返回 AMBIG_ACTION；
 * - 疑问句、状态陈述句（空调关着）、未接入设备（打开手机）返回 NONE，
 *   交给云端或设备侧其他处理器。
 */
void axk_vc_parse_text(const char *text, size_t len, axk_vc_text_parse_t *out);

/**
 * @brief  按云端 device/action 查动作，兼容 open/close 别名。
 * @param[in]  device  设备名
 * @param[in]  action  动作名
 * @return 动作条目；未找到返回 NULL
 *
 * 对 light/air_conditioner/fan/tv/socket 这类开关设备，open 归一化为 on、
 * close 归一化为 off；窗帘和门锁保留 open/close 语义。
 */
const axk_vc_action_def_t *axk_vc_action_by_key(const char *device, const char *action);

/**
 * @brief  取动作在表中的索引。
 * @param[in]  def  动作条目
 * @return 0..AXK_VC_ACTION_COUNT-1；非本表条目返回 AXK_VC_ACTION_NONE
 */
uint8_t axk_vc_action_index(const axk_vc_action_def_t *def);

/**
 * @brief  把动作格式化为 "device/action"。
 * @param[in]   def   动作条目
 * @param[out]  buf   输出缓冲
 * @param[in]   size  缓冲长度
 * @return 写入长度（不含 NUL）；缓冲不足返回 AXK_VC_ERR_BUFFER
 */
int axk_vc_action_key(const axk_vc_action_def_t *def, char *buf, size_t size);

/**
 * @brief  对状态表应用一条动作。
 * @param[in,out]  state      状态表
 * @param[in]      def        动作条目
 * @param[in]      has_value  是否带 value
 * @param[in]      value      动作参数
 * @param[in]      source     触发来源
 * @return AXK_VC_OK；参数错误/越界返回负值
 *
 * 先校验全部更新再写入，避免越界时出现半更新。步进动作钳位，
 * set_temp/volume set/fan set_speed 越界直接返回 AXK_VC_ERR_VALUE。
 */
int axk_vc_apply(axk_vc_state_t *state, const axk_vc_action_def_t *def,
                 bool has_value, int value, axk_vc_source_t source);

/**
 * @brief  判断动作在当前设备状态下是否可执行。
 * @param[in]  state  当前状态表
 * @param[in]  def    动作条目
 * @return true 可执行；false 设备处于关闭状态等前提不满足
 *
 * 空调关闭时拒绝 temp_up/temp_down；风扇关闭时拒绝 speed_up/
 * speed_down/set_speed。只做前提判断，不修改状态。
 */
bool axk_vc_action_state_ok(const axk_vc_state_t *state, const axk_vc_action_def_t *def);

/**
 * @brief  初始化去重历史。
 * @param[out]  dedup  去重历史
 */
void axk_vc_dedup_init(axk_vc_dedup_t *dedup);

/**
 * @brief  判断动作是否应执行。
 * @param[in]  dedup         去重历史
 * @param[in]  action_index  动作索引
 * @param[in]  source        本次来源
 * @param[in]  now_ms        当前毫秒
 * @return true 应执行；false 跨来源窗口内重复，只回 ACK 不执行
 */
bool axk_vc_dedup_should_execute(const axk_vc_dedup_t *dedup, uint8_t action_index,
                                 axk_vc_source_t source, uint32_t now_ms);

/**
 * @brief  记录一次实际执行。
 * @param[in,out]  dedup         去重历史
 * @param[in]      action_index  动作索引
 * @param[in]      source        来源
 * @param[in]      now_ms        当前毫秒
 */
void axk_vc_dedup_mark(axk_vc_dedup_t *dedup, uint8_t action_index,
                       axk_vc_source_t source, uint32_t now_ms);

/**
 * @brief  初始化队列。
 * @param[out]  queue  队列
 */
void axk_vc_queue_init(axk_vc_queue_t *queue);

/**
 * @brief  入队。
 * @param[in,out]  queue  队列
 * @param[in]      req    请求
 * @return AXK_VC_OK；队满返回 AXK_VC_ERR_QUEUE_FULL
 */
int axk_vc_queue_push(axk_vc_queue_t *queue, const axk_vc_request_t *req);

/**
 * @brief  出队。
 * @param[in,out]  queue  队列
 * @param[out]     out    请求
 * @return AXK_VC_OK；队空返回 AXK_VC_ERR_QUEUE_EMPTY
 */
int axk_vc_queue_pop(axk_vc_queue_t *queue, axk_vc_request_t *out);

/**
 * @brief  当前队列深度。
 * @param[in]  queue  队列
 * @return 0..AXK_VC_QUEUE_DEPTH
 */
uint8_t axk_vc_queue_depth(const axk_vc_queue_t *queue);

/**
 * @brief  清空队列（唤醒打断时调用）。
 * @param[in,out]  queue  队列
 */
void axk_vc_queue_clear(axk_vc_queue_t *queue);

#endif /* AXK_VOICE_ACTION_H */
