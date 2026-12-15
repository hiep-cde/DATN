/*
 * SimA7670C.h
 *
 *  Created on: Nov 24, 2026
 *      Author: LeTienDuc
 */

#ifndef LIBRARIES_SIMA7670C_SIMA7670C_H_
#define LIBRARIES_SIMA7670C_SIMA7670C_H_

#include "main.h"
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

/* ============================================================================
 * Cấu hình RTOS (Đặt = 1 nếu dùng FreeRTOS CMSIS-OS v2, đặt = 0 nếu Bare-Metal)
 * ============================================================================ */
#ifndef A7670C_USE_FREERTOS
#define A7670C_USE_FREERTOS             1
#endif

#if (A7670C_USE_FREERTOS == 1)
#include "cmsis_os.h"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Cấu hình chân phần cứng mặc định (Có thể ghi đè qua A7670C_GpioConfig_t)
 * ============================================================================ */
#define A7670C_DEFAULT_DTR_PORT         GPIOA           /**< Port mặc định chân DTR */
#define A7670C_DEFAULT_DTR_PIN          GPIO_PIN_11     /**< Chân mặc định DTR */

#define A7670C_DEFAULT_RST_PORT         GPIOB           /**< Port mặc định chân RESET */
#define A7670C_DEFAULT_RST_PIN          GPIO_PIN_12     /**< Chân mặc định RESET */

#define A7670C_DEFAULT_PWR_PORT         GPIOB           /**< Port mặc định chân PWRKEY */
#define A7670C_DEFAULT_PWR_PIN          GPIO_PIN_13     /**< Chân mặc định PWRKEY */

/* ============================================================================
 * Cấu hình mức logic an toàn & kích hoạt của các chân điều khiển
 * ============================================================================ */
/** @note Với mạch kích PWRKEY / RST qua transistor NPN đảo mức (MMBT3904):
 *        - IDLE  (LOW) : Transistor khóa -> Chân module ở mức cao (An toàn).
 *        - ACTIVE(HIGH): Transistor dẫn  -> Kéo chân module xuống GND để kích xung. */
#define A7670C_PWRKEY_IDLE_STATE        GPIO_PIN_RESET
#define A7670C_PWRKEY_ACTIVE_STATE      GPIO_PIN_SET

#define A7670C_RST_IDLE_STATE           GPIO_PIN_RESET
#define A7670C_RST_ACTIVE_STATE         GPIO_PIN_SET

/** @note Chân DTR khi bật AT+CSCLK=1 (theo SIMCom A7670C Hardware Design):
 *        - WAKE  (LOW) : Giữ module thức, giao tiếp UART bình thường (An toàn).
 *        - SLEEP (HIGH): Cho phép module vào chế độ ngủ khi UART rảnh. */
#define A7670C_DTR_WAKE_STATE           GPIO_PIN_RESET
#define A7670C_DTR_SLEEP_STATE          GPIO_PIN_SET

/* ============================================================================
 * Hằng số bộ đệm & thời gian (Tham chiếu SIMCom A7670C Hardware Design)
 * ============================================================================ */
#define A7670C_DMA_RX_BUF_SIZE          256U    /**< Kích thước bộ đệm phần cứng DMA RX (byte) */
#define A7670C_RING_BUF_SIZE            4096U   /**< Kích thước Ring Buffer trung gian (phải là lũy thừa của 2, đủ lớn cho chunk OTA 1024B + header AT) */
#define A7670C_RESP_BUF_SIZE            512U    /**< Kích thước bộ đệm phân tích phản hồi của Task */

#define A7670C_DEFAULT_CMD_TIMEOUT_MS   2000U   /**< Timeout mặc định cho lệnh AT (ms) */
#define A7670C_UART_TX_TIMEOUT_MS       100U    /**< Timeout truyền UART TX (ms) */
#define A7670C_TIMEOUT_GUARD_MS         50U     /**< Khoảng lặng xả rác sau khi một lệnh bị timeout (ms) */

#define A7670C_PIN_SETTLE_DELAY_MS      50U     /**< Thời gian ổn định mức logic chân điều khiển (ms) */
#define A7670C_PWRKEY_ON_PULSE_MS       1200U   /**< Độ rộng xung bật nguồn PWRKEY (Datasheet Ton >= 50ms, typ 1s) */
#define A7670C_PWRKEY_OFF_PULSE_MS      2800U   /**< Độ rộng xung tắt nguồn cứng PWRKEY (Datasheet Toff >= 2.5s) */
#define A7670C_RESET_PULSE_MS           1000U   /**< Độ rộng xung Reset cứng (Datasheet Treset khuyến nghị 1.5s, min 500ms) */
#define A7670C_BOOT_POLL_TIMEOUT_MS     12000U  /**< Thời gian tối đa chờ firmware SIM phản hồi AT (ms) */
#define A7670C_POWER_DOWN_TIMEOUT_MS    5000U   /**< Thời gian chờ phản hồi tắt nguồn AT+CPOF (ms) */
#define A7670C_NET_REG_TIMEOUT_MS       30000U  /**< Thời gian tối đa tự động chờ đăng ký mạng (ms) */

/** @brief Chế độ ưu tiên mạng mặc định cho AT+CNMP (2: Tự động 4G/2G, 38: Chỉ 4G LTE) */
#define A7670C_DEFAULT_NETWORK_MODE     2U

/* ============================================================================
 * Các kiểu liệt kê trạng thái và mã lỗi (Enums)
 * ============================================================================ */

/**
 * @brief Mã trạng thái / mã lỗi trả về của thư viện A7670C.
 */
typedef enum {
    A7670C_OK               = 0,    /**< Thực thi thành công */
    A7670C_ERR_GENERIC      = -1,   /**< Lỗi chung hoặc phân tích cú pháp thất bại */
    A7670C_ERR_INVALID_ARG  = -2,   /**< Tham số truyền vào không hợp lệ */
    A7670C_ERR_TIMEOUT      = -3,   /**< Quá thời gian chờ phản hồi từ module SIM */
    A7670C_ERR_UART_TX      = -4,   /**< Lỗi truyền dữ liệu qua ngoại vi UART */
    A7670C_ERR_AT_ERROR     = -5,   /**< Module trả về ERROR / +CME ERROR / +CMS ERROR */
    A7670C_ERR_NO_SIM       = -6,   /**< Không phát hiện thẻ USIM */
    A7670C_ERR_SIM_PIN      = -7,   /**< Thẻ SIM đang bị khóa mã PIN/PUK */
    A7670C_ERR_NO_NETWORK   = -8,   /**< Chưa đăng ký được vào mạng di động */
    A7670C_ERR_NET_DENIED   = -9,   /**< Nhà mạng từ chối đăng ký (stat == 3) */
    A7670C_ERR_MUTEX        = -10   /**< Không thể khởi tạo Mutex FreeRTOS */
} A7670C_Status_t;

/**
 * @brief Các chế độ năng lượng / hoạt động của module SIM.
 */
typedef enum {
    A7670C_MODE_POWER_OFF   = 0,    /**< Tắt nguồn hoàn toàn (AT+CPOF hoặc PWRKEY Off) */
    A7670C_MODE_ACTIVE,             /**< Hoạt động đầy đủ (AT+CFUN=1, CSCLK=0, DTR=WAKE) */
    A7670C_MODE_DTR_SLEEP,          /**< Ngủ nhẹ tiết kiệm pin bằng chân DTR (AT+CSCLK=1, DTR=SLEEP) */
    A7670C_MODE_FLIGHT,             /**< Chế độ máy bay - Tắt toàn bộ thu phát sóng RF (AT+CFUN=4) */
    A7670C_MODE_MINIMUM             /**< Chế độ chức năng tối thiểu - Tắt cả RF và SIM (AT+CFUN=0) */
} A7670C_PowerMode_t;

/**
 * @brief Trạng thái vật lý của thẻ USIM.
 */
typedef enum {
    A7670C_SIM_UNKNOWN      = 0,    /**< Chưa kiểm tra hoặc không có SIM */
    A7670C_SIM_READY,               /**< Thẻ SIM sẵn sàng (+CPIN: READY) */
    A7670C_SIM_PIN_REQUIRED,        /**< Thẻ SIM yêu cầu mã PIN */
    A7670C_SIM_PUK_REQUIRED         /**< Thẻ SIM bị khóa PUK */
} A7670C_SimState_t;

/**
 * @brief Phân loại mức cường độ sóng di động dựa theo RSSI.
 */
typedef enum {
    A7670C_SIGNAL_NONE      = 0,    /**< Không có sóng (RSSI = 99 hoặc < 5) */
    A7670C_SIGNAL_POOR,             /**< Sóng yếu (5 <= RSSI < 10) */
    A7670C_SIGNAL_FAIR,             /**< Sóng trung bình (10 <= RSSI < 15) */
    A7670C_SIGNAL_GOOD,             /**< Sóng tốt (15 <= RSSI < 25) */
    A7670C_SIGNAL_EXCELLENT         /**< Sóng rất tốt (RSSI >= 25) */
} A7670C_SignalLevel_t;

/**
 * @brief Công nghệ truy cập mạng vô tuyến đang kết nối.
 */
typedef enum {
    A7670C_RAT_UNKNOWN      = 0,    /**< Chưa xác định */
    A7670C_RAT_GSM_2G,              /**< Mạng 2G GSM/GPRS/EDGE (ACT = 0, 1, 3) */
    A7670C_RAT_UMTS_3G,             /**< Mạng 3G WCDMA/HSPA (ACT = 2, 4, 5, 6) */
    A7670C_RAT_LTE_4G               /**< Mạng 4G LTE Cat-1 (ACT = 7) */
} A7670C_RadioTech_t;

/** @brief Con trỏ hàm callback dùng để làm mới Watchdog (IWDG/WWDG) trong các tác vụ chờ dài. */
typedef void (*A7670C_WatchdogCallback_t)(void);

/* ============================================================================
 * Các cấu trúc dữ liệu (Data Structures)
 * ============================================================================ */

/**
 * @brief Cấu hình các chân GPIO điều khiển phần cứng A7670C.
 */
typedef struct {
    GPIO_TypeDef *dtr_port;         /**< Port chân DTR */
    uint16_t      dtr_pin;          /**< Chân DTR */
    GPIO_TypeDef *rst_port;         /**< Port chân RST */
    uint16_t      rst_pin;          /**< Chân RST */
    GPIO_TypeDef *pwr_port;         /**< Port chân PWRKEY */
    uint16_t      pwr_pin;          /**< Chân PWRKEY */
} A7670C_GpioConfig_t;

/**
 * @brief Thông tin định danh phần cứng module và thẻ SIM.
 */
typedef struct {
    char imei[20];                  /**< Mã định danh thiết bị IMEI (15 chữ số) */
    char iccid[24];                 /**< Mã định danh phôi SIM (ICCID) */
    char imsi[20];                  /**< Mã định danh thuê bao di động (IMSI) */
} A7670C_DeviceIdentity_t;

/**
 * @brief Toàn bộ thông số mạng di động đọc được từ module A7670C.
 */
typedef struct {
    uint8_t              rssi;              /**< Giá trị RSSI thô từ AT+CSQ (0..31, 99 = lỗi) */
    int16_t              rssi_dbm;          /**< Cường độ sóng quy đổi sang dBm (-113 đến -51 dBm) */
    uint8_t              ber;               /**< Tỷ lệ lỗi bit (Bit Error Rate) */
    A7670C_SignalLevel_t signal_level;      /**< Phân loại mức sóng (None -> Excellent) */

    uint8_t              cereg_stat;        /**< Trạng thái đăng ký mạng 4G EPS (1: Home, 5: Roaming, 3: Denied) */
    uint8_t              creg_stat;         /**< Trạng thái đăng ký mạng CS (1: Home, 5: Roaming, 3: Denied) */
    bool                 is_registered;     /**< true nếu đã đăng ký mạng thành công */

    char                 operator_name[32]; /**< Tên nhà mạng (ví dụ: "Viettel", "VN VINAPHONE") */
    A7670C_RadioTech_t   radio_tech;        /**< Công nghệ mạng hiện tại (4G LTE / 3G / 2G GSM) */
    char                 cpsi_info[96];     /**< Chuỗi thông tin chi tiết Cell/Băng tần từ AT+CPSI? */
    char                 network_time[32];  /**< Thời gian thực đồng bộ từ trạm phát sóng (AT+CCLK?) */
} A7670C_NetworkInfo_t;

/**
 * @brief Đối tượng quản lý chính (Handle) của module SIMCom A7670C.
 */
typedef struct {
    UART_HandleTypeDef        *huart;               /**< Con trỏ ngoại vi UART */
    DMA_HandleTypeDef         *hdma_rx;             /**< Con trỏ DMA nhận UART (truyền NULL nếu dùng IT) */
    A7670C_GpioConfig_t        gpio;                /**< Cấu hình chân điều khiển phần cứng */
    A7670C_WatchdogCallback_t  watchdog_cb;         /**< Hàm feed Watchdog tùy chọn (có thể NULL) */

#if (A7670C_USE_FREERTOS == 1)
    osMutexId_t                mutex;               /**< Mutex đệ quy bảo vệ giao tiếp đa luồng */
    volatile osThreadId_t      waiting_thread;      /**< ID Task đang chờ phản hồi từ ISR */
#endif

    struct {
        uint8_t                dma_buf[A7670C_DMA_RX_BUF_SIZE];     /**< Bộ đệm phần cứng chỉ dành cho DMA/UART ghi */
        uint8_t                ring_buf[A7670C_RING_BUF_SIZE];    /**< Ring Buffer vòng tròn lưu byte nhận từ ISR */
        volatile uint16_t      ring_head;                           /**< Vị trí ghi tiếp theo trong Ring Buffer */
        volatile uint16_t      ring_tail;                           /**< Vị trí đọc tiếp theo trong Ring Buffer */
        volatile uint16_t      dma_last_pos;                        /**< Con trỏ vị trí đọc gần nhất trên DMA Circular */
        volatile bool          rx_event_flag;                       /**< Cờ báo có dữ liệu mới từ ngắt RX */
        char                   resp_buf[A7670C_RESP_BUF_SIZE];      /**< Bộ đệm nội bộ của Task chứa phản hồi lệnh hiện tại */
        uint16_t               resp_len;                            /**< Độ dài dữ liệu hiện có trong resp_buf */
    } rx_ctx;

    A7670C_PowerMode_t         power_mode;          /**< Chế độ nguồn / ngủ hiện tại của module */
    A7670C_SimState_t          sim_state;           /**< Trạng thái thẻ USIM */
    A7670C_DeviceIdentity_t    identity;            /**< Thông tin IMEI, ICCID, IMSI */
    A7670C_NetworkInfo_t       network;             /**< Toàn bộ thông số mạng mới nhất */

    uint32_t                   uart_error_count;    /**< Đếm số lần phục hồi lỗi phần cứng UART */
    uint32_t                   ring_overflow_count; /**< Đếm số byte bị tràn Ring Buffer (nếu có) */
} A7670C_Handle_t;

/* ============================================================================
 * NHÓM 1: KHỞI TẠO HỆ THỐNG (Thực hiện đầu tiên trong main.c)
 * ============================================================================ */

/**
 * @brief  Lấy cấu hình chân mặc định (DTR=PA11, RST=PB12, PWR=PB13).
 */
A7670C_GpioConfig_t A7670C_GetDefaultGpioConfig(void);

/**
 * @brief  Đăng ký hàm làm mới Watchdog (IWDG) để tự động gọi trong các vòng lặp chờ dài.
 */
void A7670C_SetWatchdogCallback(A7670C_Handle_t *dev, A7670C_WatchdogCallback_t cb);

/**
 * @brief  Khởi tạo toàn diện module A7670C theo trình tự an toàn phần cứng:
 *         1. Đưa toàn bộ chân điều khiển về trạng thái an toàn (Idle/Wake) trước.
 *         2. Kích hoạt kênh nhận UART DMA Circular / IT Ring Buffer.
 *         3. Kiểm tra module đã sống chưa -> Kích PWRKEY hoặc Fallback RESET cứng.
 *         4. Cấu hình firmware SIM (ATE0, CMEE=2, CSCLK=0, CFUN=1, CTZU=1, CNMP).
 *         5. Tự động đọc IMEI, kiểm tra SIM (thoát sớm nếu thiếu SIM/khóa PIN) và đọc ICCID/IMSI.
 *         6. Tự động chờ đăng ký mạng và cập nhật thông số mạng (nếu auto_register_net = true).
 */
A7670C_Status_t A7670C_Init(A7670C_Handle_t *dev,
                            UART_HandleTypeDef *huart,
                            DMA_HandleTypeDef *hdma_rx,
                            const A7670C_GpioConfig_t *gpio_cfg,
                            bool auto_register_net);

/**
 * @brief  Khởi tạo giao tiếp phần cứng UART/DMA/Mutex cho SIM nhưng giữ SIM ở trạng thái TẮT (dùng chân PWRKEY),
 *         phù hợp khi cần tắt SIM trước để GPS thu vệ tinh không bị nhiễu RF rồi mới bật SIM sau.
 */
A7670C_Status_t A7670C_InitOffline(A7670C_Handle_t *dev,
                                   UART_HandleTypeDef *huart,
                                   DMA_HandleTypeDef *hdma_rx,
                                   const A7670C_GpioConfig_t *gpio_cfg);

/* ============================================================================
 * NHÓM 2: QUẢN LÝ NGUỒN & CÁC CHẾ ĐỘ NGỦ CỦA SIM (An toàn trước - Kích xung sau)
 * ============================================================================ */

/**
 * @brief  Bật nguồn module SIM (kiểm tra Ping trước; nếu chưa bật mới kích PWRKEY và cấu hình firmware).
 */
A7670C_Status_t A7670C_PowerOn(A7670C_Handle_t *dev);

/**
 * @brief  Reset cứng module SIM bằng chân RST và cấu hình lại firmware.
 */
A7670C_Status_t A7670C_HardwareReset(A7670C_Handle_t *dev);

/**
 * @brief  Đưa SIM vào chế độ ngủ nhẹ phần cứng qua chân DTR (AT+CSCLK=1, kéo DTR sang SLEEP).
 */
A7670C_Status_t A7670C_EnterDtrSleep(A7670C_Handle_t *dev);

/**
 * @brief  Đánh thức SIM từ chế độ ngủ DTR (kéo DTR về WAKE, đồng bộ AT, tắt CSCLK, bật NETLIGHT).
 */
A7670C_Status_t A7670C_WakeUpFromDtrSleep(A7670C_Handle_t *dev);

/**
 * @brief  Đưa SIM vào chế độ máy bay (AT+CFUN=4, tắt RF và đèn NETLIGHT).
 */
A7670C_Status_t A7670C_EnterFlightMode(A7670C_Handle_t *dev);

/**
 * @brief  Thoát chế độ máy bay / tối thiểu và bật lại thu phát sóng (AT+CFUN=1).
 */
A7670C_Status_t A7670C_ExitFlightMode(A7670C_Handle_t *dev);

/**
 * @brief  Tắt nguồn SIM an toàn bằng phần mềm (AT+CPOF) và chờ xác nhận "NORMAL POWER DOWN".
 */
A7670C_Status_t A7670C_PowerOff(A7670C_Handle_t *dev);

/**
 * @brief  Tắt nguồn cưỡng bức bằng xung dài trên chân PWRKEY khi SIM bị treo UART.
 */
A7670C_Status_t A7670C_HardPowerOff(A7670C_Handle_t *dev);

/**
 * @brief  Điều phối chuyển đổi qua lại giữa tất cả các chế độ nguồn/ngủ của SIM.
 */
A7670C_Status_t A7670C_SetPowerMode(A7670C_Handle_t *dev, A7670C_PowerMode_t mode);

/* ============================================================================
 * NHÓM 3: ĐỊNH DANH THIẾT BỊ, ĐĂNG KÝ MẠNG & LẤY THÔNG SỐ MẠNG
 * ============================================================================ */

/**
 * @brief  Kiểm tra giao tiếp UART với module SIM bằng lệnh "AT".
 */
A7670C_Status_t A7670C_Ping(A7670C_Handle_t *dev);

/**
 * @brief  Đọc IMEI của module A7670C (AT+CGSN) và lưu vào dev->identity.imei.
 */
A7670C_Status_t A7670C_GetImei(A7670C_Handle_t *dev);

/**
 * @brief  Kiểm tra trạng thái thẻ USIM (AT+CPIN?), thoát sớm nếu SIM thiếu hoặc khóa PIN.
 */
A7670C_Status_t A7670C_CheckSimStatus(A7670C_Handle_t *dev);

/**
 * @brief  Đọc ICCID (AT+CICCID) và IMSI (AT+CIMI) của thẻ SIM vào dev->identity.
 */
A7670C_Status_t A7670C_GetSimIdentity(A7670C_Handle_t *dev);

/**
 * @brief  Tự động chờ đăng ký mạng 4G/2G (nhả Mutex giữa các chu kỳ thăm dò, thoát sớm nếu bị từ chối).
 */
A7670C_Status_t A7670C_AutoRegisterNetwork(A7670C_Handle_t *dev, uint32_t timeout_ms);

/**
 * @brief  Đọc chất lượng sóng (RSSI, dBm, BER, mức sóng) qua lệnh AT+CSQ.
 */
A7670C_Status_t A7670C_GetSignalQuality(A7670C_Handle_t *dev);

/**
 * @brief  Đọc tên nhà mạng và công nghệ mạng (4G LTE / 3G HSPA / 2G GSM) qua AT+COPS?.
 */
A7670C_Status_t A7670C_GetOperatorInfo(A7670C_Handle_t *dev);

/**
 * @brief  Đọc thông tin Cell và trạng thái hệ thống mạng chi tiết qua AT+CPSI?.
 */
A7670C_Status_t A7670C_GetSystemInfo(A7670C_Handle_t *dev);

/**
 * @brief  Đọc thời gian thực đồng bộ từ trạm phát sóng qua AT+CCLK?.
 */
A7670C_Status_t A7670C_GetNetworkTime(A7670C_Handle_t *dev);

/**
 * @brief  Cập nhật trọn bộ thông số mạng (Đăng ký mạng, CSQ/dBm, Nhà mạng, CPSI, CCLK).
 */
A7670C_Status_t A7670C_UpdateNetworkInfo(A7670C_Handle_t *dev);

/* ============================================================================
 * NHÓM 4: GIAO TIẾP AT MỞ RỘNG & XỬ LÝ NGẮT UART
 * ============================================================================ */

/**
 * @brief  Gửi một lệnh AT bất kỳ và chờ chuỗi phản hồi mong muốn (tự thoát sớm khi gặp lỗi AT).
 */
A7670C_Status_t A7670C_SendAtCommand(A7670C_Handle_t *dev,
                                     const char *cmd,
                                     const char *expected_rsp,
                                     uint32_t timeout_ms);

/**
 * @brief  Sao chép an toàn (Thread-safe) nội dung phản hồi gần nhất ra bộ đệm của người dùng.
 * @return Số byte đã sao chép (không tính ký tự kết thúc '\0').
 */
size_t A7670C_CopyLastResponse(const A7670C_Handle_t *dev, char *dst, size_t dst_size);

/**
 * @brief  Dang ky nhan tin nhan MQTT (Subscribe) qua AT+CMQTTSUBTOPIC + AT+CMQTTSUB.
 */
A7670C_Status_t A7670C_MqttSubscribe(A7670C_Handle_t *dev, const char *topic, uint8_t qos, uint32_t timeout_ms);

/**
 * @brief  Gui goi tin MQTT (Topic + Payload voi do dai byte chinh xac, binary-safe).
 */
A7670C_Status_t A7670C_MqttPublish(A7670C_Handle_t *dev,
                                   const char *topic,
                                   const uint8_t *payload,
                                   uint16_t payload_len,
                                   uint8_t qos,
                                   uint32_t timeout_ms);

/**
 * @brief  Cho va doc 1 goi tin MQTT URC (+CMQTTRXSTART..+CMQTTRXEND) an toan voi du lieu nhi phan (0x00, \r\n).
 * @param  scan_from_last_rsp: true neu vua nhan +CMQTTPUB: 0,0 va co the con du byte URC trong resp_buf.
 */
A7670C_Status_t A7670C_MqttPollRx(A7670C_Handle_t *dev,
                                  char *topic_buf, uint16_t topic_cap, uint16_t *out_topic_len,
                                  uint8_t *payload_buf, uint16_t payload_cap, uint16_t *out_payload_len,
                                  uint32_t timeout_ms, bool scan_from_last_rsp);

/**
 * @brief  Callback xử lý sự kiện nhận UART IDLE/HT/TC (gọi trong HAL_UARTEx_RxEventCallback).
 */
void A7670C_UartRxEventCallback(A7670C_Handle_t *dev, uint16_t size);

/**
 * @brief  Callback phục hồi lỗi phần cứng UART ORE/NE/FE (gọi trong HAL_UART_ErrorCallback).
 */
void A7670C_UartErrorCallback(A7670C_Handle_t *dev);

#ifdef __cplusplus
}
#endif

#endif /* LIBRARIES_SIMA7670C_SIMA7670C_H_ */
