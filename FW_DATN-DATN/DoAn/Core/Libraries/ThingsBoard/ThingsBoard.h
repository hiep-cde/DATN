/**
 * @file    ThingsBoard.h
 * @brief   Thư viện giao tiếp ThingsBoard IoT Server qua giao thức MQTT
 *          sử dụng module truyền thông 4G LTE SIM A7670C.
 *          Bao gồm:
 *          - Đăng ký mạng 4G và kiểm tra chất lượng sóng CSQ
 *          - Kết nối ThingsBoard MQTT Broker với MQTT Basic
 *          - Đóng gói dữ liệu Telemetry chuẩn JSON: {"ts": <ms>, "values": {...}}
 *          - Gửi bù dữ liệu ngoại tuyến từ thẻ nhớ SD (Store-and-Forward)
 *          - Quản lý chế độ ngủ DTR Sleep (duy trì đăng ký mạng di động)
 *          - Cơ chế tự phục hồi và Hard Reset khi mất kết nối kéo dài
 * @author  Senior Embedded Firmware Engineer
 * @date    2026-11-28
 */

#ifndef LIBRARIES_THINGSBOARD_THINGSBOARD_H_
#define LIBRARIES_THINGSBOARD_THINGSBOARD_H_

#include "app_config.h"
#include "../app_data/app_data.h"
#include "../SimA7670C/SimA7670C.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Cấu trúc theo dõi lỗi & chẩn đoán MQTT/SIM (xem trong Live Expressions: g_tb_debug)
 *        last_stage: 0=None, 1=WakeFail, 2=NetRegFail, 3=MqttStartFail,
 *                    4=MqttAccqFail, 5=MqttConnectFail, 6=TopicFail,
 *                    7=PayloadFail, 8=PubFail, 9=OK
 */
typedef struct {
    uint8_t  last_stage;       /**< Bước gần nhất (0..9) */
    uint8_t  last_sim_status;  /**< Mã A7670C_Status_t gần nhất */
    uint32_t ok_count;         /**< Số lần Publish +CMQTTPUB: 0,0 thành công */
    uint32_t fail_count;       /**< Số lần lỗi MQTT/mạng */
    char     last_at_rsp[64];  /**< Phản hồi AT gần nhất từ SIM khi lỗi hoặc OK */
} ThingsBoard_Debug_t;

extern volatile ThingsBoard_Debug_t g_tb_debug;

typedef struct {
    uint8_t  system_mode;           /**< 0: continuous, 1: sleep, 2: stop */
    uint32_t wake_time_sec;         /**< Thoi gian duy tri thuc moi chu ky Sleep/Stop (giay) */
    uint32_t sleep_time_sec;        /**< Thoi gian ngu Sleep Mode (giay) */
    uint32_t continuous_delay_sec;  /**< Chu ky gui che do lien tuc / khi dang thuc (giay) */
    uint32_t gps_wait_ms;           /**< Thời gian chờ fix sau lần nghỉ khi lượt trước đã có fix (ms) */
    float    moisture_min;          /**< Nguong do am dat thap (%) */
    float    ph_min;                /**< Nguong pH toi thieu */
    float    ph_max;                /**< Nguong pH toi da */
    float    battery_min;           /**< Nguong canh bao pin yeu (%) */
    uint32_t stop_time_sec;        /**< Thời lượng Stop (giây) */
    uint32_t samples_per_wake;     /**< Số lượt đo mỗi lần thức ở Sleep/Stop */
} App_RuntimeConfig_t;

/**
 * @brief  Gan con tro cau hinh runtime de ThingsBoard_SendTelemetry danh gia co canh bao nguong
 */
void ThingsBoard_BindConfig(App_RuntimeConfig_t *cfg);
bool ThingsBoard_IsAttrRespSubscribed(void);
void ThingsBoard_HandleIncoming(const char *topic, uint8_t *payload, uint16_t payload_len);

/**
 * @brief  Nap cau hinh runtime da luu tren the SD (CONFIG.BIN), giu nguyen mac dinh neu chua co hoac loi CRC.
 */
void ThingsBoard_LoadSavedConfig(App_RuntimeConfig_t *cfg);

/**
 * @brief  Khởi tạo module ThingsBoard và liên kết với handle SIM A7670C
 * @param  sim_handle: Con trỏ tới cấu trúc điều khiển module SIM A7670C
 */
void ThingsBoard_Init(A7670C_Handle_t *sim_handle);

/**
 * @brief  Đánh thức module SIM từ chế độ ngủ DTR bằng cách kéo DTR xuống LOW
 * @return true nếu SIM phản hồi lệnh AT trong khoảng timeout (hoặc bật nguồn thành công)
 */
bool ThingsBoard_WakeSim(void);

/**
 * @brief  Kiểm tra đăng ký mạng di động (4G/2G) và đọc cường độ sóng CSQ
 * @return true nếu đã đăng ký mạng thành công
 */
bool ThingsBoard_CheckNetwork(void);

/**
 * @brief  Khởi động service MQTT và kết nối tới ThingsBoard Broker
 * @return true nếu kết nối MQTT thành công
 */
bool ThingsBoard_Connect(void);

/**
 * @brief  Ngắt kết nối MQTT với ThingsBoard Broker một cách văn minh
 */
void ThingsBoard_Disconnect(void);

/**
 * @brief  Đóng gói chuỗi JSON Telemetry và Publish lên ThingsBoard qua MQTT QoS 1
 * @param  data: Con trỏ tới cấu trúc dữ liệu cảm biến đo đạc
 * @return true nếu gửi thành công và nhận PUBACK
 */
bool ThingsBoard_SendTelemetry(const SensorData_t *data);

/**
 * @brief  Gửi bù các bản ghi chưa gửi từ thẻ nhớ SD lên ThingsBoard (Store-and-Forward)
 */
void ThingsBoard_ProcessStoreAndForward(uint32_t cycle_start, uint32_t interval_ms);

/* Capture alert decisions before writing the sample to SD. */
uint16_t ThingsBoard_GetAlertFlags(const SensorData_t *data);

/**
 * @brief  Đưa SIM vào chế độ ngủ nhẹ DTR (duy trì đăng ký mạng)
 */
bool ThingsBoard_PutSimToSleep(void);
bool ThingsBoard_ReportEnteringRest(App_Mode_t mode);

/**
 * @brief  Tắt hẳn nguồn SIM bằng chân PWRKEY (đóng MQTT trước nếu đang kết nối)
 */
bool ThingsBoard_PowerOffSim(void);

/**
 * @brief  Xử lý bộ đếm chu kỳ lỗi liên tiếp và thực hiện Hard Reset SIM khi vượt ngưỡng
 * @param  cycle_success: true nếu chu kỳ hiện tại gửi dữ liệu thành công
 */
void ThingsBoard_HandleFailureCount(bool cycle_success);

/**
 * @brief  Dong bo Shared Attributes / RPC dieu khien tu xa (doi system_mode, cycle_min, cont_delay_s, gps_wait_ms, reboot).
 * @param  cfg: Cau hinh thoi gian chay cua he thong (cap nhat neu server thay doi).
 * @param  force_attr_poll: true de chu dong hoi Shared Attributes qua request/2 (bat buoc khi thuc day tu Sleep/Stop).
 */
void ThingsBoard_SyncRemoteConfig(App_RuntimeConfig_t *cfg, bool force_attr_poll);

#ifdef __cplusplus
}
#endif

#endif /* LIBRARIES_THINGSBOARD_THINGSBOARD_H_ */
