/*
 * SimA7670C.c
 *
 *  Created on: Nov 24, 2026
 *      Author: LeTienDuc
 */

#include "SimA7670C.h"

/* ============================================================================
 * Các hằng số và mặt nạ nội bộ
 * ============================================================================ */
#define A7670C_RSP_OK               "\r\nOK\r\n"
#define A7670C_RSP_ERROR            "\r\nERROR\r\n"
#define A7670C_THREAD_FLAG_RX       0x01U
#define A7670C_RING_BUF_MASK        (A7670C_RING_BUF_SIZE - 1U)

/* Kiểm tra tĩnh tại thời điểm biên dịch: A7670C_RING_BUF_SIZE phải là lũy thừa của 2 */
typedef char A7670C_StaticAssertRingPow2[((A7670C_RING_BUF_SIZE & (A7670C_RING_BUF_SIZE - 1U)) == 0U) ? 1 : -1];
_Static_assert(A7670C_DMA_RX_BUF_SIZE < A7670C_RING_BUF_SIZE, "DMA block must fit in the receive ring");

/* ============================================================================
 * Khai báo nguyên mẫu hàm nội bộ (Sắp xếp theo thứ tự tầng thực thi)
 * ============================================================================ */
/* Tầng 1: Tiện ích hệ thống, Watchdog & Vùng găng PRIMASK */
static void SafeDelayMs(uint32_t ms);
static inline void FeedWatchdogIfSet(const A7670C_Handle_t *dev);
static inline uint32_t EnterCriticalSection(void);
static inline void ExitCriticalSection(uint32_t primask);
static void LockMutex(A7670C_Handle_t *dev);
static void UnlockMutex(A7670C_Handle_t *dev);

/* Tầng 2: Điều khiển chân phần cứng (An toàn trước - Kích xung sau) */
static void SetControlPinsSafeState(const A7670C_Handle_t *dev, bool settle_delay);
static void SetDtrPinState(const A7670C_Handle_t *dev, GPIO_PinState state);
static void PulsePowerKeyPin(const A7670C_Handle_t *dev, uint32_t pulse_ms);
static void PulseResetPin(const A7670C_Handle_t *dev, uint32_t pulse_ms);

/* Tầng 3: Circular DMA Ring Buffer & Phân tích phản hồi AT */
static void StartUartReception(A7670C_Handle_t *dev);
static void RingBufferPushBytes(A7670C_Handle_t *dev, const uint8_t *data, uint16_t len);
static void DmaSyncToRingBuffer(A7670C_Handle_t *dev);
static uint16_t RingBufferPopToResp(A7670C_Handle_t *dev);
static void FlushRxRingBuffer(A7670C_Handle_t *dev);
static const char* FindInBinaryBuffer(const char *buf, uint16_t buf_len, const char *needle);
static bool HasErrorResponse(const char *buf, uint16_t len);
static A7670C_Status_t WaitForResponse(A7670C_Handle_t *dev,
                                       const char *required_prefix,
                                       const char *expected_rsp,
                                       uint32_t timeout_ms);
static A7670C_Status_t SendAndWaitInternal(A7670C_Handle_t *dev,
                                           const char *cmd,
                                           const char *required_prefix,
                                           const char *expected_rsp,
                                           uint32_t timeout_ms);

/* Tầng 4: Khởi tạo firmware SIM & Truy vấn trạng thái mạng */
static A7670C_Status_t ConfigureSimFirmware(A7670C_Handle_t *dev);
static int QueryRegistrationStat(A7670C_Handle_t *dev, const char *cmd, const char *prefix);

/* ============================================================================
 * TẦNG 1: TIỆN ÍCH HỆ THỐNG, WATCHDOG & VÙNG GĂNG PRIMASK
 * ============================================================================ */

static inline void SafeDelayMs(uint32_t ms) {
#if (A7670C_USE_FREERTOS == 1)
    if (osKernelGetState() == osKernelRunning) {
        osDelay(ms);
        return;
    }
#endif
    HAL_Delay(ms);
}

static inline void FeedWatchdogIfSet(const A7670C_Handle_t *dev) {
    if (dev != NULL && dev->watchdog_cb != NULL) {
        dev->watchdog_cb();
    }
}

/**
 * @brief Lưu trạng thái PRIMASK hiện tại và tắt ngắt cục bộ (không làm bật nhầm ngắt khi lồng nhau).
 */
static inline uint32_t EnterCriticalSection(void) {
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    return primask;
}

/**
 * @brief Khôi phục trạng thái PRIMASK trước đó.
 */
static inline void ExitCriticalSection(uint32_t primask) {
    if (primask == 0U) {
        __enable_irq();
    }
}

static inline void LockMutex(A7670C_Handle_t *dev) {
#if (A7670C_USE_FREERTOS == 1)
    if (dev->mutex != NULL && osKernelGetState() == osKernelRunning) {
        (void)osMutexAcquire(dev->mutex, osWaitForever);
    }
#else
    (void)dev;
#endif
}

static inline void UnlockMutex(A7670C_Handle_t *dev) {
#if (A7670C_USE_FREERTOS == 1)
    if (dev->mutex != NULL && osKernelGetState() == osKernelRunning) {
        (void)osMutexRelease(dev->mutex);
    }
#else
    (void)dev;
#endif
}

/* ============================================================================
 * TẦNG 2: ĐIỀU KHIỂN CHÂN PHẦN CỨNG (AN TOÀN TRƯỚC - KÍCH XUNG SAU)
 * ============================================================================ */

static void SetControlPinsSafeState(const A7670C_Handle_t *dev, bool settle_delay) {
    if (dev->gpio.pwr_port != NULL) {
        HAL_GPIO_WritePin(dev->gpio.pwr_port, dev->gpio.pwr_pin, A7670C_PWRKEY_IDLE_STATE);
    }
    if (dev->gpio.rst_port != NULL) {
        HAL_GPIO_WritePin(dev->gpio.rst_port, dev->gpio.rst_pin, A7670C_RST_IDLE_STATE);
    }
    if (dev->gpio.dtr_port != NULL) {
        HAL_GPIO_WritePin(dev->gpio.dtr_port, dev->gpio.dtr_pin, A7670C_DTR_WAKE_STATE);
    }
    if (settle_delay) {
        SafeDelayMs(A7670C_PIN_SETTLE_DELAY_MS);
    }
}

static void SetDtrPinState(const A7670C_Handle_t *dev, GPIO_PinState state) {
    if (dev->gpio.dtr_port != NULL) {
        HAL_GPIO_WritePin(dev->gpio.dtr_port, dev->gpio.dtr_pin, state);
    }
}

static void PulsePowerKeyPin(const A7670C_Handle_t *dev, uint32_t pulse_ms) {
    if (dev->gpio.pwr_port == NULL) {
        return;
    }
    SetControlPinsSafeState(dev, true);
    HAL_GPIO_WritePin(dev->gpio.pwr_port, dev->gpio.pwr_pin, A7670C_PWRKEY_ACTIVE_STATE);
    SafeDelayMs(pulse_ms);
    HAL_GPIO_WritePin(dev->gpio.pwr_port, dev->gpio.pwr_pin, A7670C_PWRKEY_IDLE_STATE);
}

static void PulseResetPin(const A7670C_Handle_t *dev, uint32_t pulse_ms) {
    if (dev->gpio.rst_port == NULL) {
        return;
    }
    SetControlPinsSafeState(dev, true);
    HAL_GPIO_WritePin(dev->gpio.rst_port, dev->gpio.rst_pin, A7670C_RST_ACTIVE_STATE);
    SafeDelayMs(pulse_ms);
    HAL_GPIO_WritePin(dev->gpio.rst_port, dev->gpio.rst_pin, A7670C_RST_IDLE_STATE);
}

/* ============================================================================
 * TẦNG 3: CIRCULAR DMA RING BUFFER & PHÂN TÍCH PHẢN HỒI AT
 * ============================================================================ */

/**
 * @brief Kích hoạt nhận UART ReceiveToIdle (hỗ trợ cả DMA Circular, DMA Normal và IT).
 */
static void StartUartReception(A7670C_Handle_t *dev) {
    uint32_t primask = EnterCriticalSection();
    dev->rx_ctx.dma_last_pos  = 0U;
    dev->rx_ctx.rx_event_flag = false;
    ExitCriticalSection(primask);

    if (dev->hdma_rx != NULL) {
        (void)HAL_UARTEx_ReceiveToIdle_DMA(dev->huart, dev->rx_ctx.dma_buf, A7670C_DMA_RX_BUF_SIZE);
    } else {
        (void)HAL_UARTEx_ReceiveToIdle_IT(dev->huart, dev->rx_ctx.dma_buf, A7670C_DMA_RX_BUF_SIZE);
    }
}

/**
 * @brief Đẩy một khối byte vào Ring Buffer (gọi trong vùng găng PRIMASK).
 */
static void RingBufferPushBytes(A7670C_Handle_t *dev, const uint8_t *data, uint16_t len) {
    uint16_t head = dev->rx_ctx.ring_head;
    uint16_t tail = dev->rx_ctx.ring_tail;

    uint16_t free_bytes = (uint16_t)((tail - head - 1U) & A7670C_RING_BUF_MASK);
    if (len > free_bytes) {
        uint16_t dropped = len - free_bytes;
        dev->rx_ctx.ring_tail = (uint16_t)((tail + dropped) & A7670C_RING_BUF_MASK);
        dev->ring_overflow_count += dropped;
    }
    uint16_t contiguous = A7670C_RING_BUF_SIZE - head;
    uint16_t first = (len < contiguous) ? len : contiguous;
    memcpy(&dev->rx_ctx.ring_buf[head], data, first);
    if (first < len) memcpy(dev->rx_ctx.ring_buf, data + first, len - first);
    dev->rx_ctx.ring_head = (uint16_t)((head + len) & A7670C_RING_BUF_MASK);
}

/**
 * @brief Đồng bộ các byte mới từ bộ đệm DMA Circular sang Ring Buffer.
 * @note  CPU chỉ đọc dma_buf, không bao giờ ghi đè lên vùng nhớ của DMA.
 */
static void DmaSyncToRingBuffer(A7670C_Handle_t *dev) {
    if (dev->hdma_rx == NULL || dev->hdma_rx->Init.Mode != DMA_CIRCULAR) {
        return;
    }

    uint32_t primask = EnterCriticalSection();
    uint16_t rem = (uint16_t)__HAL_DMA_GET_COUNTER(dev->hdma_rx);
    uint16_t pos = (rem <= A7670C_DMA_RX_BUF_SIZE) ? (uint16_t)(A7670C_DMA_RX_BUF_SIZE - rem) : 0U;
    if (pos >= A7670C_DMA_RX_BUF_SIZE) {
        pos = 0U;
    }

    uint16_t last = dev->rx_ctx.dma_last_pos;
    if (pos != last) {
        if (pos > last) {
            RingBufferPushBytes(dev, &dev->rx_ctx.dma_buf[last], (uint16_t)(pos - last));
        } else {
            /* Con trỏ DMA đã quay vòng qua cuối mảng dma_buf */
            RingBufferPushBytes(dev, &dev->rx_ctx.dma_buf[last], (uint16_t)(A7670C_DMA_RX_BUF_SIZE - last));
            if (pos > 0U) {
                RingBufferPushBytes(dev, &dev->rx_ctx.dma_buf[0], pos);
            }
        }
        dev->rx_ctx.dma_last_pos = pos;
    }
    ExitCriticalSection(primask);
}

/**
 * @brief Rút toàn bộ byte hiện có trong Ring Buffer nối vào bộ đệm resp_buf của Task.
 */
static uint16_t RingBufferPopToResp(A7670C_Handle_t *dev) {
    DmaSyncToRingBuffer(dev);

    uint32_t primask = EnterCriticalSection();
    uint16_t head = dev->rx_ctx.ring_head;
    uint16_t tail = dev->rx_ctx.ring_tail;

    uint16_t available = (uint16_t)((head - tail) & A7670C_RING_BUF_MASK);
    uint16_t room = A7670C_RESP_BUF_SIZE - 1U - dev->rx_ctx.resp_len;
    uint16_t popped = (available < room) ? available : room;
    if (popped != 0U) {
        char *dst = &dev->rx_ctx.resp_buf[dev->rx_ctx.resp_len];
        uint16_t contiguous = A7670C_RING_BUF_SIZE - tail;
        uint16_t first = (popped < contiguous) ? popped : contiguous;
        memcpy(dst, &dev->rx_ctx.ring_buf[tail], first);
        if (first < popped) memcpy(dst + first, dev->rx_ctx.ring_buf, popped - first);
        dev->rx_ctx.resp_len += popped;
        dev->rx_ctx.ring_tail = (uint16_t)((tail + popped) & A7670C_RING_BUF_MASK);
    }
    ExitCriticalSection(primask);

    /* Ghi ký tự kết thúc chuỗi trên resp_buf (vùng nhớ riêng của Task, an toàn tuyệt đối) */
    dev->rx_ctx.resp_buf[dev->rx_ctx.resp_len] = '\0';
    return popped;
}

/**
 * @brief Xóa sạch toàn bộ dữ liệu cũ còn tồn đọng trong Ring Buffer và resp_buf trước khi gửi lệnh mới.
 */
static void FlushRxRingBuffer(A7670C_Handle_t *dev) {
    DmaSyncToRingBuffer(dev);

    uint32_t primask = EnterCriticalSection();
    dev->rx_ctx.ring_tail     = dev->rx_ctx.ring_head;
    dev->rx_ctx.rx_event_flag = false;
    ExitCriticalSection(primask);

    dev->rx_ctx.resp_len    = 0U;
    dev->rx_ctx.resp_buf[0] = '\0';
}

static const char* FindInBinaryBuffer(const char *buf, uint16_t buf_len, const char *needle) {
    size_t needle_len = strlen(needle);
    if (needle_len == 0U || buf_len < needle_len) {
        return NULL;
    }

    for (uint16_t i = 0U; i <= (uint16_t)(buf_len - needle_len); i++) {
        if (memcmp(&buf[i], needle, needle_len) == 0) {
            return &buf[i];
        }
    }
    return NULL;
}

/**
 * @brief Phát hiện sớm các chuỗi báo lỗi chuẩn của SIMCom (ERROR, +CME ERROR:, +CMS ERROR:).
 */
static bool HasErrorResponse(const char *buf, uint16_t len) {
    return (FindInBinaryBuffer(buf, len, A7670C_RSP_ERROR) != NULL) ||
           (FindInBinaryBuffer(buf, len, "+CME ERROR:") != NULL)    ||
           (FindInBinaryBuffer(buf, len, "+CMS ERROR:") != NULL);
}

/**
 * @brief Chờ phản hồi AT từ Ring Buffer.
 * @param required_prefix Tiền tố bắt buộc phải có (ví dụ "+CSQ:" cho lệnh truy vấn, NULL nếu không cần).
 * @param expected_rsp    Chuỗi kết thúc mong đợi (thường là "\r\nOK\r\n").
 */
static A7670C_Status_t WaitForResponse(A7670C_Handle_t *dev,
                                       const char *required_prefix,
                                       const char *expected_rsp,
                                       uint32_t timeout_ms) {
    uint32_t start_tick = HAL_GetTick();

    while ((HAL_GetTick() - start_tick) < timeout_ms) {
        FeedWatchdogIfSet(dev);
        (void)RingBufferPopToResp(dev);

        if (dev->rx_ctx.resp_len > 0U) {
            /* 1. Kiểm tra chuỗi thành công (và tiền tố bắt buộc nếu là lệnh truy vấn) */
            bool has_prefix = (required_prefix == NULL) ||
                              (FindInBinaryBuffer(dev->rx_ctx.resp_buf, dev->rx_ctx.resp_len, required_prefix) != NULL);
            bool has_rsp    = (FindInBinaryBuffer(dev->rx_ctx.resp_buf, dev->rx_ctx.resp_len, expected_rsp) != NULL);

            if (has_prefix && has_rsp) {
                return A7670C_OK;
            }

            /* 2. Thoát sớm ngay lập tức nếu module báo lỗi AT */
            if (HasErrorResponse(dev->rx_ctx.resp_buf, dev->rx_ctx.resp_len)) {
                return A7670C_ERR_AT_ERROR;
            }

            /* Slide buffer if an unrelated URC filled resp_buf before the expected AT response. */
            if (dev->rx_ctx.resp_len >= (A7670C_RESP_BUF_SIZE - 1U)) {
                const uint16_t keep = 64U;
                memmove(dev->rx_ctx.resp_buf,
                        &dev->rx_ctx.resp_buf[dev->rx_ctx.resp_len - keep],
                        keep);
                dev->rx_ctx.resp_len = keep;
                dev->rx_ctx.resp_buf[keep] = '\0';
                if (RingBufferPopToResp(dev) > 0U) {
                    continue;
                }
            }
        }

#if (A7670C_USE_FREERTOS == 1)
        if (osKernelGetState() == osKernelRunning) {
            (void)osThreadFlagsWait(A7670C_THREAD_FLAG_RX, osFlagsWaitAny, 20U);
        } else {
            HAL_Delay(5U);
        }
#else
        if (!dev->rx_ctx.rx_event_flag) {
            HAL_Delay(5U);
        }
        dev->rx_ctx.rx_event_flag = false;
#endif
    }

    /* Rút nốt lần cuối phòng trường hợp dữ liệu vừa chạm tới sát mốc timeout */
    (void)RingBufferPopToResp(dev);
    bool has_prefix = (required_prefix == NULL) ||
                      (FindInBinaryBuffer(dev->rx_ctx.resp_buf, dev->rx_ctx.resp_len, required_prefix) != NULL);
    bool has_rsp    = (FindInBinaryBuffer(dev->rx_ctx.resp_buf, dev->rx_ctx.resp_len, expected_rsp) != NULL);
    if (has_prefix && has_rsp) {
        return A7670C_OK;
    }
    if (HasErrorResponse(dev->rx_ctx.resp_buf, dev->rx_ctx.resp_len)) {
        return A7670C_ERR_AT_ERROR;
    }

    /* Chờ khoảng lặng ngắn và xả rác nếu timeout để tránh phản hồi muộn làm lệch lệnh tiếp theo */
    SafeDelayMs(A7670C_TIMEOUT_GUARD_MS);
    (void)RingBufferPopToResp(dev);
    return A7670C_ERR_TIMEOUT;
}

static A7670C_Status_t SendBytesAndWaitInternal(A7670C_Handle_t *dev,
                                                const uint8_t *data,
                                                uint16_t len,
                                                const char *required_prefix,
                                                const char *expected_rsp,
                                                uint32_t timeout_ms) {
    FlushRxRingBuffer(dev);

#if (A7670C_USE_FREERTOS == 1)
    if (osKernelGetState() == osKernelRunning) {
        /* Gán waiting_thread TRƯỚC khi truyền UART để không bỏ lỡ cờ ngắt phản hồi cực nhanh */
        dev->waiting_thread = osThreadGetId();
        (void)osThreadFlagsClear(A7670C_THREAD_FLAG_RX);
    }
#endif

    HAL_StatusTypeDef hal_st = HAL_OK;
    if (len > 0U) {
        FeedWatchdogIfSet(dev);
        hal_st = HAL_UART_Transmit(dev->huart,
                                   (uint8_t *)data,
                                   len,
                                   A7670C_UART_TX_TIMEOUT_MS + (uint32_t)len);
    }
    if (hal_st != HAL_OK) {
#if (A7670C_USE_FREERTOS == 1)
        dev->waiting_thread = NULL;
#endif
        return A7670C_ERR_UART_TX;
    }

    A7670C_Status_t status = A7670C_OK;
    if (expected_rsp != NULL) {
        status = WaitForResponse(dev, required_prefix, expected_rsp, timeout_ms);
    }

#if (A7670C_USE_FREERTOS == 1)
    dev->waiting_thread = NULL;
#endif
    return status;
}

static A7670C_Status_t SendAndWaitInternal(A7670C_Handle_t *dev,
                                           const char *cmd,
                                           const char *required_prefix,
                                           const char *expected_rsp,
                                           uint32_t timeout_ms) {
    return SendBytesAndWaitInternal(dev,
                                    (const uint8_t *)cmd,
                                    (uint16_t)strlen(cmd),
                                    required_prefix,
                                    expected_rsp,
                                    timeout_ms);
}

/* ============================================================================
 * TẦNG 4: KHỞI TẠO FIRMWARE SIM & TRUY VẤN TRẠNG THÁI MẠNG NỘI BỘ
 * ============================================================================ */

static A7670C_Status_t ConfigureSimFirmware(A7670C_Handle_t *dev) {
    bool is_ready = false;
    uint32_t start_tick = HAL_GetTick();

    while ((HAL_GetTick() - start_tick) < A7670C_BOOT_POLL_TIMEOUT_MS) {
        FeedWatchdogIfSet(dev);
        if (SendAndWaitInternal(dev, "AT\r\n", NULL, A7670C_RSP_OK, 800U) == A7670C_OK) {
            is_ready = true;
            break;
        }
        SafeDelayMs(300U);
    }

    if (!is_ready) {
        dev->power_mode = A7670C_MODE_POWER_OFF;
        return A7670C_ERR_TIMEOUT;
    }

    dev->power_mode = A7670C_MODE_ACTIVE;

    (void)SendAndWaitInternal(dev, "ATE0\r\n", NULL, A7670C_RSP_OK, 1000U);
    (void)SendAndWaitInternal(dev, "AT+CMEE=2\r\n", NULL, A7670C_RSP_OK, 1000U);
    (void)SendAndWaitInternal(dev, "AT+CSCLK=0\r\n", NULL, A7670C_RSP_OK, 1000U);
    (void)SendAndWaitInternal(dev, "AT+CFUN=1\r\n", NULL, A7670C_RSP_OK, 5000U);
    (void)SendAndWaitInternal(dev, "AT+CTZU=1\r\n", NULL, A7670C_RSP_OK, 1000U);
    (void)SendAndWaitInternal(dev, "AT+CNETLIGHT=1\r\n", NULL, A7670C_RSP_OK, 1000U);

    char cnmp_cmd[24];
    snprintf(cnmp_cmd, sizeof(cnmp_cmd), "AT+CNMP=%u\r\n", (unsigned int)A7670C_DEFAULT_NETWORK_MODE);
    (void)SendAndWaitInternal(dev, cnmp_cmd, NULL, A7670C_RSP_OK, 2000U);

    return A7670C_OK;
}

/**
 * @brief Phân tích giá trị stat từ phản hồi "+CEREG: <n>,<stat>" hoặc "+CREG: <n>,<stat>" bằng strchr/strtol.
 */
static int QueryRegistrationStat(A7670C_Handle_t *dev, const char *cmd, const char *prefix) {
    if (SendAndWaitInternal(dev, cmd, prefix, A7670C_RSP_OK, A7670C_DEFAULT_CMD_TIMEOUT_MS) == A7670C_OK) {
        const char *p = strstr(dev->rx_ctx.resp_buf, prefix);
        if (p != NULL) {
            const char *comma = strchr(p, ',');
            if (comma != NULL) {
                char *endptr = NULL;
                long stat = strtol(comma + 1, &endptr, 10);
                if (endptr != (comma + 1)) {
                    return (int)stat;
                }
            }
        }
    }
    return 99;
}

/* ============================================================================
 * NHÓM 1 (PUBLIC): KHỞI TẠO HỆ THỐNG
 * ============================================================================ */

A7670C_GpioConfig_t A7670C_GetDefaultGpioConfig(void) {
    A7670C_GpioConfig_t cfg = {
        .dtr_port = A7670C_DEFAULT_DTR_PORT,
        .dtr_pin  = A7670C_DEFAULT_DTR_PIN,
        .rst_port = A7670C_DEFAULT_RST_PORT,
        .rst_pin  = A7670C_DEFAULT_RST_PIN,
        .pwr_port = A7670C_DEFAULT_PWR_PORT,
        .pwr_pin  = A7670C_DEFAULT_PWR_PIN
    };
    return cfg;
}

void A7670C_SetWatchdogCallback(A7670C_Handle_t *dev, A7670C_WatchdogCallback_t cb) {
    if (dev != NULL) {
        dev->watchdog_cb = cb;
    }
}

static A7670C_Status_t InitHardwareContext(A7670C_Handle_t *dev,
                                           UART_HandleTypeDef *huart,
                                           DMA_HandleTypeDef *hdma_rx,
                                           const A7670C_GpioConfig_t *gpio_cfg) {
    if (dev == NULL || huart == NULL) {
        return A7670C_ERR_INVALID_ARG;
    }

    (void)HAL_UART_AbortReceive(huart);

#if (A7670C_USE_FREERTOS == 1)
    osMutexId_t existing_mutex = dev->mutex;
#endif
    A7670C_WatchdogCallback_t existing_wdg = dev->watchdog_cb;

    memset(dev, 0, sizeof(A7670C_Handle_t));
    dev->huart       = huart;
    dev->hdma_rx     = hdma_rx;
    dev->watchdog_cb = existing_wdg;

    if (gpio_cfg != NULL) {
        dev->gpio = *gpio_cfg;
    } else {
        dev->gpio = A7670C_GetDefaultGpioConfig();
    }

#if (A7670C_USE_FREERTOS == 1)
    if (existing_mutex == NULL) {
        osMutexAttr_t mutex_attr = {
            .name      = "A7670C_Mutex",
            .attr_bits = osMutexRecursive
        };
        dev->mutex = osMutexNew(&mutex_attr);
    } else {
        dev->mutex = existing_mutex;
    }
    if (dev->mutex == NULL) {
        return A7670C_ERR_MUTEX;
    }
#endif

    SetControlPinsSafeState(dev, true);
    StartUartReception(dev);
    return A7670C_OK;
}

A7670C_Status_t A7670C_InitOffline(A7670C_Handle_t *dev,
                                   UART_HandleTypeDef *huart,
                                   DMA_HandleTypeDef *hdma_rx,
                                   const A7670C_GpioConfig_t *gpio_cfg) {
    A7670C_Status_t st = InitHardwareContext(dev, huart, hdma_rx, gpio_cfg);
    if (st != A7670C_OK) {
        return st;
    }

    /* Đảm bảo SIM tắt nguồn hoàn toàn bằng chân PWRKEY (nếu đang bật mới kích tắt) */
    return A7670C_HardPowerOff(dev);
}

/**
 * @brief Ham dung chung cho ca A7670C_Init va A7670C_PowerOn:
 *        Tham do AT -> kich PWRKEY / fallback RST -> cau hinh firmware -> kiem tra USIM -> doc dinh danh.
 */
static A7670C_Status_t BootModemAndCheckUsim(A7670C_Handle_t *dev,
                                             uint8_t ping_attempts,
                                             bool force_refresh_identity) {
    /* Dam bao luong DMA/UART1 RX luon san sang truoc khi giao tiep (dac biet sau STOP Mode) */
    if (dev->huart != NULL) {
        if (dev->huart->ErrorCode != HAL_UART_ERROR_NONE) {
            A7670C_UartErrorCallback(dev);
        } else if (dev->huart->RxState == HAL_UART_STATE_READY) {
            StartUartReception(dev);
        }
    }

    bool already_awake = false;
    for (uint8_t i = 0U; i < ping_attempts; i++) {
        FeedWatchdogIfSet(dev);
        if (SendAndWaitInternal(dev, "AT\r\n", NULL, A7670C_RSP_OK, 400U) == A7670C_OK) {
            already_awake = true;
            break;
        }
        if (i + 1U < ping_attempts) {
            SafeDelayMs(150U);
        }
    }

    A7670C_Status_t status = A7670C_ERR_TIMEOUT;
    if (already_awake) {
        status = ConfigureSimFirmware(dev);
    } else {
        if (dev->gpio.pwr_port != NULL) {
            PulsePowerKeyPin(dev, A7670C_PWRKEY_ON_PULSE_MS);
            SafeDelayMs(2000U);
            status = ConfigureSimFirmware(dev);
        }

        if (status != A7670C_OK && dev->gpio.rst_port != NULL) {
            PulseResetPin(dev, A7670C_RESET_PULSE_MS);
            SafeDelayMs(3000U);
            status = ConfigureSimFirmware(dev);
        }
    }

    if (status != A7670C_OK) {
        return status;
    }

    if (force_refresh_identity || dev->identity.imei[0] == '\0') {
        (void)A7670C_GetImei(dev);
    }

    A7670C_Status_t sim_status = A7670C_ERR_NO_SIM;
    for (uint8_t i = 0U; i < 10U; i++) {
        FeedWatchdogIfSet(dev);
        sim_status = A7670C_CheckSimStatus(dev);
        if (sim_status == A7670C_OK) {
            break;
        }
        if ((sim_status == A7670C_ERR_NO_SIM || sim_status == A7670C_ERR_SIM_PIN) && i >= 3U) {
            break;
        }
        SafeDelayMs(500U);
    }

    if (sim_status != A7670C_OK) {
        return sim_status;
    }

    if (force_refresh_identity || dev->identity.iccid[0] == '\0') {
        (void)A7670C_GetSimIdentity(dev);
    }

    return A7670C_OK;
}

A7670C_Status_t A7670C_Init(A7670C_Handle_t *dev,
                            UART_HandleTypeDef *huart,
                            DMA_HandleTypeDef *hdma_rx,
                            const A7670C_GpioConfig_t *gpio_cfg,
                            bool auto_register_net) {
    A7670C_Status_t st = InitHardwareContext(dev, huart, hdma_rx, gpio_cfg);
    if (st != A7670C_OK) {
        return st;
    }

    A7670C_Status_t status = BootModemAndCheckUsim(dev, 3U, true);
    if (status != A7670C_OK) {
        return status;
    }

    /* Tu dong dang ky mang va cap nhat day du thong so mang */
    if (auto_register_net) {
        status = A7670C_AutoRegisterNetwork(dev, A7670C_NET_REG_TIMEOUT_MS);
        if (status == A7670C_OK) {
            (void)A7670C_UpdateNetworkInfo(dev);
        }
        return status;
    }

    return A7670C_OK;
}

/* ============================================================================
 * NHÓM 2 (PUBLIC): QUẢN LÝ NGUỒN & CÁC CHẾ ĐỘ NGỦ
 * ============================================================================ */

A7670C_Status_t A7670C_PowerOn(A7670C_Handle_t *dev) {
    if (dev == NULL || dev->gpio.pwr_port == NULL) {
        return A7670C_ERR_INVALID_ARG;
    }

    LockMutex(dev);
    SetControlPinsSafeState(dev, true);
    A7670C_Status_t status = BootModemAndCheckUsim(dev, 1U, false);
    UnlockMutex(dev);
    return status;
}

A7670C_Status_t A7670C_HardwareReset(A7670C_Handle_t *dev) {
    if (dev == NULL || dev->gpio.rst_port == NULL) {
        return A7670C_ERR_INVALID_ARG;
    }

    LockMutex(dev);
    PulseResetPin(dev, A7670C_RESET_PULSE_MS);
    SafeDelayMs(4000U);

    A7670C_Status_t status = ConfigureSimFirmware(dev);
    UnlockMutex(dev);
    return status;
}

A7670C_Status_t A7670C_EnterDtrSleep(A7670C_Handle_t *dev) {
    if (dev == NULL || dev->gpio.dtr_port == NULL) {
        return A7670C_ERR_INVALID_ARG;
    }

    LockMutex(dev);
    SetControlPinsSafeState(dev, true);

    (void)SendAndWaitInternal(dev, "AT+CNETLIGHT=0\r\n", NULL, A7670C_RSP_OK, 1000U);
    A7670C_Status_t status = SendAndWaitInternal(dev, "AT+CSCLK=1\r\n", NULL, A7670C_RSP_OK, 2000U);

    if (status == A7670C_OK) {
        SetDtrPinState(dev, A7670C_DTR_SLEEP_STATE);
        dev->power_mode = A7670C_MODE_DTR_SLEEP;
    }
    UnlockMutex(dev);
    return status;
}

A7670C_Status_t A7670C_WakeUpFromDtrSleep(A7670C_Handle_t *dev) {
    if (dev == NULL || dev->gpio.dtr_port == NULL) {
        return A7670C_ERR_INVALID_ARG;
    }

    LockMutex(dev);
    SetControlPinsSafeState(dev, true);
    SafeDelayMs(50U);

    A7670C_Status_t status = A7670C_ERR_TIMEOUT;
    for (uint8_t i = 0U; i < 4U; i++) {
        if (SendAndWaitInternal(dev, "AT\r\n", NULL, A7670C_RSP_OK, 500U) == A7670C_OK) {
            status = A7670C_OK;
            break;
        }
        SafeDelayMs(100U);
    }

    if (status == A7670C_OK) {
        (void)SendAndWaitInternal(dev, "AT+CSCLK=0\r\n", NULL, A7670C_RSP_OK, 1000U);
        (void)SendAndWaitInternal(dev, "AT+CNETLIGHT=1\r\n", NULL, A7670C_RSP_OK, 1000U);
        dev->power_mode = A7670C_MODE_ACTIVE;
    }
    UnlockMutex(dev);
    return status;
}

A7670C_Status_t A7670C_EnterFlightMode(A7670C_Handle_t *dev) {
    if (dev == NULL) {
        return A7670C_ERR_INVALID_ARG;
    }

    LockMutex(dev);
    SetControlPinsSafeState(dev, (dev->power_mode == A7670C_MODE_DTR_SLEEP));

    (void)SendAndWaitInternal(dev, "AT+CNETLIGHT=0\r\n", NULL, A7670C_RSP_OK, 1000U);
    A7670C_Status_t status = SendAndWaitInternal(dev, "AT+CFUN=4\r\n", NULL, A7670C_RSP_OK, 5000U);
    if (status == A7670C_OK) {
        dev->power_mode            = A7670C_MODE_FLIGHT;
        dev->network.is_registered = false;
    }
    UnlockMutex(dev);
    return status;
}

A7670C_Status_t A7670C_ExitFlightMode(A7670C_Handle_t *dev) {
    if (dev == NULL) {
        return A7670C_ERR_INVALID_ARG;
    }

    LockMutex(dev);
    SetControlPinsSafeState(dev, (dev->power_mode == A7670C_MODE_DTR_SLEEP));

    A7670C_Status_t status = SendAndWaitInternal(dev, "AT+CFUN=1\r\n", NULL, A7670C_RSP_OK, 5000U);
    if (status == A7670C_OK) {
        (void)SendAndWaitInternal(dev, "AT+CNETLIGHT=1\r\n", NULL, A7670C_RSP_OK, 1000U);
        SafeDelayMs(1000U);
        dev->power_mode = A7670C_MODE_ACTIVE;
    }
    UnlockMutex(dev);
    return status;
}

A7670C_Status_t A7670C_PowerOff(A7670C_Handle_t *dev) {
    if (dev == NULL) {
        return A7670C_ERR_INVALID_ARG;
    }

    LockMutex(dev);
    SetControlPinsSafeState(dev, (dev->power_mode == A7670C_MODE_DTR_SLEEP));

    /* Chờ "OK" theo chuẩn SIMCom A7670 AT Command Manual khi thực thi AT+CPOF */
    A7670C_Status_t status = SendAndWaitInternal(dev,
                                                 "AT+CPOF\r\n",
                                                 NULL,
                                                 A7670C_RSP_OK,
                                                 A7670C_POWER_DOWN_TIMEOUT_MS);
    SafeDelayMs(500U);
    SetControlPinsSafeState(dev, false);

    dev->power_mode            = A7670C_MODE_POWER_OFF;
    dev->network.is_registered = false;
    UnlockMutex(dev);
    return status;
}

A7670C_Status_t A7670C_HardPowerOff(A7670C_Handle_t *dev) {
    if (dev == NULL || dev->gpio.pwr_port == NULL) {
        return A7670C_ERR_INVALID_ARG;
    }

    LockMutex(dev);
    SetControlPinsSafeState(dev, true);

    /* Kiểm tra SIM có thực sự đang bật không trước khi kích xung PWRKEY tắt (tránh bật nhầm nếu SIM đang tắt) */
    bool is_alive = false;
    for (uint8_t i = 0U; i < 2U; i++) {
        FeedWatchdogIfSet(dev);
        if (SendAndWaitInternal(dev, "AT\r\n", NULL, A7670C_RSP_OK, 350U) == A7670C_OK) {
            is_alive = true;
            break;
        }
        SafeDelayMs(100U);
    }

    if (is_alive) {
        PulsePowerKeyPin(dev, A7670C_PWRKEY_OFF_PULSE_MS);
        SafeDelayMs(2500U);
        if (SendAndWaitInternal(dev, "AT\r\n", NULL, A7670C_RSP_OK, 500U) == A7670C_OK) {
            dev->power_mode = A7670C_MODE_ACTIVE;
            UnlockMutex(dev);
            return A7670C_ERR_TIMEOUT;
        }
    }

    dev->power_mode            = A7670C_MODE_POWER_OFF;
    dev->network.is_registered = false;
    UnlockMutex(dev);
    return A7670C_OK;
}

A7670C_Status_t A7670C_SetPowerMode(A7670C_Handle_t *dev, A7670C_PowerMode_t mode) {
    if (dev == NULL) {
        return A7670C_ERR_INVALID_ARG;
    }

    switch (mode) {
        case A7670C_MODE_ACTIVE:
            if (dev->power_mode == A7670C_MODE_POWER_OFF) {
                return A7670C_PowerOn(dev);
            } else if (dev->power_mode == A7670C_MODE_DTR_SLEEP) {
                return A7670C_WakeUpFromDtrSleep(dev);
            } else {
                return A7670C_ExitFlightMode(dev);
            }

        case A7670C_MODE_DTR_SLEEP:
            return A7670C_EnterDtrSleep(dev);

        case A7670C_MODE_FLIGHT:
            return A7670C_EnterFlightMode(dev);

        case A7670C_MODE_MINIMUM: {
            LockMutex(dev);
            SetControlPinsSafeState(dev, (dev->power_mode == A7670C_MODE_DTR_SLEEP));
            (void)SendAndWaitInternal(dev, "AT+CNETLIGHT=0\r\n", NULL, A7670C_RSP_OK, 1000U);
            A7670C_Status_t st = SendAndWaitInternal(dev, "AT+CFUN=0\r\n", NULL, A7670C_RSP_OK, 5000U);
            if (st == A7670C_OK) {
                dev->power_mode            = A7670C_MODE_MINIMUM;
                dev->network.is_registered = false;
            }
            UnlockMutex(dev);
            return st;
        }

        case A7670C_MODE_POWER_OFF:
            return A7670C_PowerOff(dev);

        default:
            return A7670C_ERR_INVALID_ARG;
    }
}

/* ============================================================================
 * NHÓM 3 (PUBLIC): ĐỊNH DANH THIẾT BỊ, ĐĂNG KÝ MẠNG & LẤY THÔNG SỐ MẠNG
 * ============================================================================ */

A7670C_Status_t A7670C_Ping(A7670C_Handle_t *dev) {
    return A7670C_SendAtCommand(dev, "AT\r\n", A7670C_RSP_OK, A7670C_DEFAULT_CMD_TIMEOUT_MS);
}

A7670C_Status_t A7670C_GetImei(A7670C_Handle_t *dev) {
    if (dev == NULL) {
        return A7670C_ERR_INVALID_ARG;
    }

    LockMutex(dev);
    A7670C_Status_t status = SendAndWaitInternal(dev, "AT+CGSN\r\n", NULL, A7670C_RSP_OK, A7670C_DEFAULT_CMD_TIMEOUT_MS);
    if (status == A7670C_OK) {
        /* AT+CGSN trả về một dòng 15 số. Bỏ qua echo và URC đi kèm. */
        const char *line = dev->rx_ctx.resp_buf;
        status = A7670C_ERR_GENERIC;
        while (*line != '\0') {
            line += strspn(line, "\r\n");
            size_t len = strcspn(line, "\r\n");
            const char *value = line;
            if (len >= 6U && strncmp(value, "+CGSN:", 6U) == 0) value += 6;
            while (*value == ' ') ++value;
            bool quoted = (*value == '"');
            if (quoted) ++value;
            if (strspn(value, "0123456789") == 15U) {
                const char *end = value + 15;
                if (!quoted || *end == '"') {
                    if (quoted) ++end;
                    while (*end == ' ') ++end;
                    if (end == line + len) {
                        memcpy(dev->identity.imei, value, 15U);
                        dev->identity.imei[15] = '\0';
                        status = A7670C_OK;
                        break;
                    }
                }
            }
            line += len;
        }
    }
    UnlockMutex(dev);
    return status;
}

A7670C_Status_t A7670C_CheckSimStatus(A7670C_Handle_t *dev) {
    if (dev == NULL) {
        return A7670C_ERR_INVALID_ARG;
    }

    LockMutex(dev);
    A7670C_Status_t status = SendAndWaitInternal(dev, "AT+CPIN?\r\n", "+CPIN:", A7670C_RSP_OK, A7670C_DEFAULT_CMD_TIMEOUT_MS);

    if (status == A7670C_OK) {
        if (strstr(dev->rx_ctx.resp_buf, "+CPIN: READY") != NULL) {
            dev->sim_state = A7670C_SIM_READY;
            status = A7670C_OK;
        } else if (strstr(dev->rx_ctx.resp_buf, "+CPIN: SIM PIN") != NULL) {
            dev->sim_state = A7670C_SIM_PIN_REQUIRED;
            status = A7670C_ERR_SIM_PIN;
        } else if (strstr(dev->rx_ctx.resp_buf, "+CPIN: SIM PUK") != NULL) {
            dev->sim_state = A7670C_SIM_PUK_REQUIRED;
            status = A7670C_ERR_SIM_PIN;
        } else {
            dev->sim_state = A7670C_SIM_UNKNOWN;
            status = A7670C_ERR_NO_SIM;
        }
    } else if (status == A7670C_ERR_AT_ERROR) {
        /* Với AT+CMEE=2, module trả về "+CME ERROR: SIM not inserted" ngay lập tức */
        if (strstr(dev->rx_ctx.resp_buf, "SIM not inserted") != NULL ||
            strstr(dev->rx_ctx.resp_buf, "SIM failure") != NULL) {
            dev->sim_state = A7670C_SIM_UNKNOWN;
            status = A7670C_ERR_NO_SIM;
        } else if (strstr(dev->rx_ctx.resp_buf, "SIM PIN") != NULL ||
                   strstr(dev->rx_ctx.resp_buf, "SIM PUK") != NULL) {
            dev->sim_state = A7670C_SIM_PIN_REQUIRED;
            status = A7670C_ERR_SIM_PIN;
        }
    }

    UnlockMutex(dev);
    return status;
}

A7670C_Status_t A7670C_GetSimIdentity(A7670C_Handle_t *dev) {
    if (dev == NULL) {
        return A7670C_ERR_INVALID_ARG;
    }

    LockMutex(dev);
    A7670C_Status_t status = A7670C_OK;

    if (SendAndWaitInternal(dev, "AT+CICCID\r\n", "+ICCID:", A7670C_RSP_OK, A7670C_DEFAULT_CMD_TIMEOUT_MS) == A7670C_OK) {
        const char *p = strstr(dev->rx_ctx.resp_buf, "+ICCID:");
        if (p != NULL) {
            (void)sscanf(p, "+ICCID: %23[0-9A-Fa-f]", dev->identity.iccid);
        }
    } else {
        status = A7670C_ERR_GENERIC;
    }

    if (SendAndWaitInternal(dev, "AT+CIMI\r\n", NULL, A7670C_RSP_OK, A7670C_DEFAULT_CMD_TIMEOUT_MS) == A7670C_OK) {
        const char *p = dev->rx_ctx.resp_buf;
        while (*p != '\0' && (*p < '0' || *p > '9')) {
            p++;
        }
        (void)sscanf(p, "%19[0-9]", dev->identity.imsi);
    }

    UnlockMutex(dev);
    return status;
}

A7670C_Status_t A7670C_AutoRegisterNetwork(A7670C_Handle_t *dev, uint32_t timeout_ms) {
    if (dev == NULL) {
        return A7670C_ERR_INVALID_ARG;
    }

    uint32_t start_tick        = HAL_GetTick();
    A7670C_Status_t status     = A7670C_ERR_NO_NETWORK;
    dev->network.is_registered = false;

    while ((HAL_GetTick() - start_tick) < timeout_ms) {
        FeedWatchdogIfSet(dev);

        /* Chỉ khóa Mutex trong lúc gửi lệnh thăm dò, nhả Mutex khi ngủ chờ để không chặn task khác */
        LockMutex(dev);
        int cereg = QueryRegistrationStat(dev, "AT+CEREG?\r\n", "+CEREG:");
        int creg  = QueryRegistrationStat(dev, "AT+CREG?\r\n", "+CREG:");
        dev->network.cereg_stat = (uint8_t)cereg;
        dev->network.creg_stat  = (uint8_t)creg;

        if (cereg == 1 || cereg == 5 || creg == 1 || creg == 5) {
            dev->network.is_registered = true;
            UnlockMutex(dev);
            return A7670C_OK;
        }
        UnlockMutex(dev);

        /* Thoát sớm nếu bị nhà mạng từ chối đăng ký (stat == 3) trên cả 4G và 2G */
        if (cereg == 3 && (creg == 3 || creg == 0 || creg == 99)) {
            return A7670C_ERR_NET_DENIED;
        }

        SafeDelayMs(1000U);
    }

    return status;
}

A7670C_Status_t A7670C_GetSignalQuality(A7670C_Handle_t *dev) {
    if (dev == NULL) {
        return A7670C_ERR_INVALID_ARG;
    }

    LockMutex(dev);
    A7670C_Status_t status = SendAndWaitInternal(dev, "AT+CSQ\r\n", "+CSQ:", A7670C_RSP_OK, A7670C_DEFAULT_CMD_TIMEOUT_MS);

    if (status == A7670C_OK) {
        const char *p = strstr(dev->rx_ctx.resp_buf, "+CSQ:");
        int rssi = 99, ber = 99;
        if (p != NULL && sscanf(p, "+CSQ: %d,%d", &rssi, &ber) == 2) {
            dev->network.rssi = (uint8_t)rssi;
            dev->network.ber  = (uint8_t)ber;

            if (rssi == 99 || rssi > 31) {
                dev->network.rssi_dbm     = -115;
                dev->network.signal_level = A7670C_SIGNAL_NONE;
            } else {
                dev->network.rssi_dbm = (int16_t)(-113 + (2 * rssi));
                if (rssi < 5)       dev->network.signal_level = A7670C_SIGNAL_NONE;
                else if (rssi < 10) dev->network.signal_level = A7670C_SIGNAL_POOR;
                else if (rssi < 15) dev->network.signal_level = A7670C_SIGNAL_FAIR;
                else if (rssi < 25) dev->network.signal_level = A7670C_SIGNAL_GOOD;
                else                dev->network.signal_level = A7670C_SIGNAL_EXCELLENT;
            }
        } else {
            status = A7670C_ERR_GENERIC;
        }
    }

    UnlockMutex(dev);
    return status;
}

A7670C_Status_t A7670C_GetOperatorInfo(A7670C_Handle_t *dev) {
    if (dev == NULL) {
        return A7670C_ERR_INVALID_ARG;
    }

    LockMutex(dev);
    A7670C_Status_t status = SendAndWaitInternal(dev, "AT+COPS?\r\n", "+COPS:", A7670C_RSP_OK, A7670C_DEFAULT_CMD_TIMEOUT_MS);

    if (status == A7670C_OK) {
        const char *p = strstr(dev->rx_ctx.resp_buf, "+COPS:");
        if (p != NULL) {
            int act = -1;
            char op_buf[32] = {0};
            int parsed = sscanf(p, "+COPS: %*d,%*d,\"%31[^\"]\",%d", op_buf, &act);
            if (parsed >= 1) {
                snprintf(dev->network.operator_name, sizeof(dev->network.operator_name), "%s", op_buf);
                if (parsed == 2) {
                    if (act == 7) {
                        dev->network.radio_tech = A7670C_RAT_LTE_4G;
                    } else if (act == 2 || act == 4 || act == 5 || act == 6) {
                        dev->network.radio_tech = A7670C_RAT_UMTS_3G;
                    } else if (act == 0 || act == 1 || act == 3) {
                        dev->network.radio_tech = A7670C_RAT_GSM_2G;
                    } else {
                        dev->network.radio_tech = A7670C_RAT_UNKNOWN;
                    }
                }
            }
        }
    }

    UnlockMutex(dev);
    return status;
}

A7670C_Status_t A7670C_GetSystemInfo(A7670C_Handle_t *dev) {
    if (dev == NULL) {
        return A7670C_ERR_INVALID_ARG;
    }

    LockMutex(dev);
    A7670C_Status_t status = SendAndWaitInternal(dev, "AT+CPSI?\r\n", "+CPSI:", A7670C_RSP_OK, A7670C_DEFAULT_CMD_TIMEOUT_MS);

    if (status == A7670C_OK) {
        const char *p = strstr(dev->rx_ctx.resp_buf, "+CPSI:");
        if (p != NULL) {
            p += 6;
            while (*p == ' ') {
                p++;
            }
            size_t i = 0U;
            while (p[i] != '\0' && p[i] != '\r' && p[i] != '\n' && i < (sizeof(dev->network.cpsi_info) - 1U)) {
                dev->network.cpsi_info[i] = p[i];
                i++;
            }
            dev->network.cpsi_info[i] = '\0';
        }
    }

    UnlockMutex(dev);
    return status;
}

A7670C_Status_t A7670C_GetNetworkTime(A7670C_Handle_t *dev) {
    if (dev == NULL) {
        return A7670C_ERR_INVALID_ARG;
    }

    LockMutex(dev);
    A7670C_Status_t status = SendAndWaitInternal(dev, "AT+CCLK?\r\n", "+CCLK:", A7670C_RSP_OK, A7670C_DEFAULT_CMD_TIMEOUT_MS);

    if (status == A7670C_OK) {
        const char *p = strstr(dev->rx_ctx.resp_buf, "+CCLK:");
        if (p != NULL) {
            (void)sscanf(p, "+CCLK: \"%31[^\"]\"", dev->network.network_time);
        }
    }

    UnlockMutex(dev);
    return status;
}

A7670C_Status_t A7670C_UpdateNetworkInfo(A7670C_Handle_t *dev) {
    if (dev == NULL) {
        return A7670C_ERR_INVALID_ARG;
    }

    LockMutex(dev);
    int cereg = QueryRegistrationStat(dev, "AT+CEREG?\r\n", "+CEREG:");
    int creg  = QueryRegistrationStat(dev, "AT+CREG?\r\n", "+CREG:");
    dev->network.cereg_stat    = (uint8_t)cereg;
    dev->network.creg_stat     = (uint8_t)creg;
    dev->network.is_registered = (cereg == 1 || cereg == 5 || creg == 1 || creg == 5);

    (void)A7670C_GetSignalQuality(dev);
    (void)A7670C_GetOperatorInfo(dev);
    (void)A7670C_GetSystemInfo(dev);
    (void)A7670C_GetNetworkTime(dev);
    UnlockMutex(dev);

    return dev->network.is_registered ? A7670C_OK : A7670C_ERR_NO_NETWORK;
}

/* ============================================================================
 * NHÓM 4 (PUBLIC): GIAO TIẾP AT MỞ RỘNG & XỬ LÝ NGẮT UART
 * ============================================================================ */

A7670C_Status_t A7670C_SendAtCommand(A7670C_Handle_t *dev,
                                     const char *cmd,
                                     const char *expected_rsp,
                                     uint32_t timeout_ms) {
    if (dev == NULL || cmd == NULL) {
        return A7670C_ERR_INVALID_ARG;
    }

    LockMutex(dev);
    A7670C_Status_t status = SendAndWaitInternal(dev, cmd, NULL, expected_rsp, timeout_ms);
    UnlockMutex(dev);
    return status;
}

size_t A7670C_CopyLastResponse(const A7670C_Handle_t *dev, char *dst, size_t dst_size) {
    if (dev == NULL || dst == NULL || dst_size == 0U) {
        return 0U;
    }

    LockMutex((A7670C_Handle_t *)dev);
    size_t copy_len = dev->rx_ctx.resp_len;
    if (copy_len >= dst_size) {
        copy_len = dst_size - 1U;
    }
    memcpy(dst, dev->rx_ctx.resp_buf, copy_len);
    dst[copy_len] = '\0';
    UnlockMutex((A7670C_Handle_t *)dev);

    return copy_len;
}

void A7670C_UartRxEventCallback(A7670C_Handle_t *dev, uint16_t size) {
    if (dev == NULL) {
        return;
    }

    if (dev->hdma_rx != NULL && dev->hdma_rx->Init.Mode == DMA_CIRCULAR) {
        /* Chế độ DMA Circular: DMA tự chạy liên tục, chỉ cần đồng bộ con trỏ vào Ring Buffer */
        DmaSyncToRingBuffer(dev);
    } else {
        /* Chế độ DMA Normal hoặc IT: Đẩy gói vừa nhận vào Ring Buffer và arm lại ngay lập tức */
        uint32_t primask = EnterCriticalSection();
        uint16_t rx_count = (size <= A7670C_DMA_RX_BUF_SIZE) ? size : A7670C_DMA_RX_BUF_SIZE;
        if (rx_count > 0U) {
            RingBufferPushBytes(dev, dev->rx_ctx.dma_buf, rx_count);
        }
        ExitCriticalSection(primask);

        if (dev->hdma_rx != NULL) {
            (void)HAL_UARTEx_ReceiveToIdle_DMA(dev->huart, dev->rx_ctx.dma_buf, A7670C_DMA_RX_BUF_SIZE);
        } else {
            (void)HAL_UARTEx_ReceiveToIdle_IT(dev->huart, dev->rx_ctx.dma_buf, A7670C_DMA_RX_BUF_SIZE);
        }
    }

    dev->rx_ctx.rx_event_flag = true;

#if (A7670C_USE_FREERTOS == 1)
    osThreadId_t tid = dev->waiting_thread;
    if (tid != NULL) {
        (void)osThreadFlagsSet(tid, A7670C_THREAD_FLAG_RX);
    }
#endif
}

void A7670C_UartErrorCallback(A7670C_Handle_t *dev) {
    if (dev == NULL || dev->huart == NULL) {
        return;
    }

    dev->uart_error_count++;

    __HAL_UART_CLEAR_OREFLAG(dev->huart);
    __HAL_UART_CLEAR_NEFLAG(dev->huart);
    __HAL_UART_CLEAR_FEFLAG(dev->huart);

    (void)HAL_UART_AbortReceive(dev->huart);

    uint32_t primask = EnterCriticalSection();
    dev->rx_ctx.ring_head     = 0U;
    dev->rx_ctx.ring_tail     = 0U;
    dev->rx_ctx.dma_last_pos  = 0U;
    dev->rx_ctx.rx_event_flag = false;
    ExitCriticalSection(primask);

    StartUartReception(dev);
}

static bool MqttReadByteWait(A7670C_Handle_t *dev, uint16_t *resp_cursor, uint8_t *out_byte, uint32_t deadline_tick) {
    for (;;) {
        if ((int32_t)(HAL_GetTick() - deadline_tick) >= 0) return false;
        if (*resp_cursor < dev->rx_ctx.resp_len) {
            *out_byte = (uint8_t)dev->rx_ctx.resp_buf[(*resp_cursor)++];
            return true;
        }

        DmaSyncToRingBuffer(dev);
        uint32_t primask = EnterCriticalSection();
        uint16_t head = dev->rx_ctx.ring_head;
        uint16_t tail = dev->rx_ctx.ring_tail;
        if (tail != head) {
            *out_byte = dev->rx_ctx.ring_buf[tail];
            dev->rx_ctx.ring_tail = (uint16_t)((tail + 1U) & A7670C_RING_BUF_MASK);
            ExitCriticalSection(primask);
            return true;
        }
        ExitCriticalSection(primask);

        FeedWatchdogIfSet(dev);
#if (A7670C_USE_FREERTOS == 1)
        if (osKernelGetState() == osKernelRunning) {
            (void)osThreadFlagsWait(A7670C_THREAD_FLAG_RX, osFlagsWaitAny, 20U);
        } else {
            HAL_Delay(2U);
        }
#else
        HAL_Delay(2U);
#endif
    }
}

static bool MqttReadLine(A7670C_Handle_t *dev, uint16_t *resp_cursor, char *line, uint16_t line_cap, uint32_t deadline_tick) {
    uint16_t idx = 0U;
    uint8_t ch = 0U;
    while (MqttReadByteWait(dev, resp_cursor, &ch, deadline_tick)) {
        if (ch == '\n') {
            line[idx] = '\0';
            return true;
        }
        if (ch != '\r' && idx < (line_cap - 1U)) {
            line[idx++] = (char)ch;
        }
    }
    return false;
}

A7670C_Status_t A7670C_MqttSubscribe(A7670C_Handle_t *dev, const char *topic, uint8_t qos, uint32_t timeout_ms) {
    if (dev == NULL || topic == NULL || topic[0] == '\0') {
        return A7670C_ERR_INVALID_ARG;
    }

    char cmd[80];
    uint16_t topic_len = (uint16_t)strlen(topic);
    snprintf(cmd, sizeof(cmd), "AT+CMQTTSUBTOPIC=0,%u,%u\r\n", (unsigned)topic_len, (unsigned)qos);

    LockMutex(dev);
    A7670C_Status_t st = SendAndWaitInternal(dev, cmd, NULL, ">", 2000U);
    if (st == A7670C_OK) {
        st = SendBytesAndWaitInternal(dev, (const uint8_t *)topic, topic_len, NULL, A7670C_RSP_OK, 2000U);
    }
    if (st == A7670C_OK) {
        st = SendAndWaitInternal(dev, "AT+CMQTTSUB=0\r\n", NULL, "+CMQTTSUB: 0,0", timeout_ms);
    }
    UnlockMutex(dev);
    return st;
}

A7670C_Status_t A7670C_MqttPublish(A7670C_Handle_t *dev,
                                   const char *topic,
                                   const uint8_t *payload,
                                   uint16_t payload_len,
                                   uint8_t qos,
                                   uint32_t timeout_ms) {
    if (dev == NULL || topic == NULL || topic[0] == '\0' || (payload == NULL && payload_len > 0U)) {
        return A7670C_ERR_INVALID_ARG;
    }

    char cmd[64];
    uint16_t topic_len = (uint16_t)strlen(topic);

    LockMutex(dev);
    snprintf(cmd, sizeof(cmd), "AT+CMQTTTOPIC=0,%u\r\n", (unsigned)topic_len);
    A7670C_Status_t st = SendAndWaitInternal(dev, cmd, NULL, ">", 2000U);
    if (st == A7670C_OK) {
        st = SendBytesAndWaitInternal(dev, (const uint8_t *)topic, topic_len, NULL, A7670C_RSP_OK, 2000U);
    }
    if (st == A7670C_OK) {
        snprintf(cmd, sizeof(cmd), "AT+CMQTTPAYLOAD=0,%u\r\n", (unsigned)payload_len);
        st = SendAndWaitInternal(dev, cmd, NULL, ">", 2000U);
    }
    if (st == A7670C_OK) {
        st = SendBytesAndWaitInternal(dev, payload, payload_len, NULL, A7670C_RSP_OK, 2000U);
    }
    if (st == A7670C_OK) {
        snprintf(cmd, sizeof(cmd), "AT+CMQTTPUB=0,%u,60\r\n", (unsigned)(qos & 0x03U));
        st = SendAndWaitInternal(dev, cmd, NULL, "+CMQTTPUB: 0,0", timeout_ms);
    }
    UnlockMutex(dev);
    return st;
}

A7670C_Status_t A7670C_MqttPollRx(A7670C_Handle_t *dev,
                                  char *topic_buf, uint16_t topic_cap, uint16_t *out_topic_len,
                                  uint8_t *payload_buf, uint16_t payload_cap, uint16_t *out_payload_len,
                                  uint32_t timeout_ms, bool scan_from_last_rsp) {
    if (dev == NULL || topic_buf == NULL || topic_cap == 0U ||
        payload_buf == NULL || payload_cap == 0U ||
        out_topic_len == NULL || out_payload_len == NULL) {
        return A7670C_ERR_INVALID_ARG;
    }

    *out_topic_len   = 0U;
    *out_payload_len = 0U;
    topic_buf[0]     = '\0';

    LockMutex(dev);
#if (A7670C_USE_FREERTOS == 1)
    if (osKernelGetState() == osKernelRunning) {
        dev->waiting_thread = osThreadGetId();
        (void)osThreadFlagsClear(A7670C_THREAD_FLAG_RX);
    }
#endif

    uint16_t resp_cursor = 0U;
    if (scan_from_last_rsp) {
        const char *pub = FindInBinaryBuffer(dev->rx_ctx.resp_buf, dev->rx_ctx.resp_len, "+CMQTTPUB: 0,0");
        if (pub != NULL) {
            resp_cursor = (uint16_t)((size_t)(pub - dev->rx_ctx.resp_buf) + strlen("+CMQTTPUB: 0,0"));
        } else {
            resp_cursor = dev->rx_ctx.resp_len;
        }
    }

    uint32_t deadline_tick = HAL_GetTick() + timeout_ms;
    char line[96];
    bool in_msg = false;
    bool payload_overflow = false;
    uint32_t expected_payload_len = 0UL;
    A7670C_Status_t result = A7670C_ERR_TIMEOUT;

    while (MqttReadLine(dev, &resp_cursor, line, sizeof(line), deadline_tick)) {
        if (strncmp(line, "+CMQTTRXSTART:", 14) == 0) {
            in_msg               = true;
            payload_overflow     = false;
            expected_payload_len = 0UL;
            *out_topic_len       = 0U;
            *out_payload_len     = 0U;
            topic_buf[0]         = '\0';

            const char *c1 = strchr(line, ',');
            const char *c2 = (c1 != NULL) ? strchr(c1 + 1, ',') : NULL;
            if (c2 != NULL) {
                expected_payload_len = (uint32_t)strtoul(c2 + 1, NULL, 10);
            }
        } else if (in_msg && strncmp(line, "+CMQTTRXTOPIC:", 14) == 0) {
            const char *comma = strchr(line, ',');
            uint32_t sub_len = (comma != NULL) ? (uint32_t)strtoul(comma + 1, NULL, 10) : 0UL;
            for (uint32_t i = 0U; i < sub_len; i++) {
                uint8_t b = 0U;
                if (!MqttReadByteWait(dev, &resp_cursor, &b, deadline_tick)) {
                    goto exit_poll;
                }
                if (*out_topic_len < (uint16_t)(topic_cap - 1U)) {
                    topic_buf[(*out_topic_len)++] = (char)b;
                }
            }
            topic_buf[*out_topic_len] = '\0';
        } else if (in_msg && strncmp(line, "+CMQTTRXPAYLOAD:", 16) == 0) {
            /* Doc chinh xac sub_len byte tho (ke ca 0x00 va \r\n), tuyet doi khong dung strlen/strstr */
            const char *comma = strchr(line, ',');
            uint32_t sub_len = (comma != NULL) ? (uint32_t)strtoul(comma + 1, NULL, 10) : 0UL;
            for (uint32_t i = 0U; i < sub_len; i++) {
                uint8_t b = 0U;
                if (!MqttReadByteWait(dev, &resp_cursor, &b, deadline_tick)) {
                    goto exit_poll;
                }
                if (*out_payload_len < payload_cap) {
                    payload_buf[(*out_payload_len)++] = b;
                } else {
                    payload_overflow = true;
                }
            }
        } else if (in_msg && strncmp(line, "+CMQTTRXEND:", 12) == 0) {
            if (payload_overflow ||
                (expected_payload_len > 0UL && (uint32_t)(*out_payload_len) != expected_payload_len)) {
                result = A7670C_ERR_GENERIC;
            } else {
                result = A7670C_OK;
            }
            break;
        }
    }

exit_poll:
    if (result != A7670C_OK) {
        *out_topic_len   = 0U;
        *out_payload_len = 0U;
        topic_buf[0]     = '\0';
    }

    if (resp_cursor < dev->rx_ctx.resp_len) {
        uint16_t rem = (uint16_t)(dev->rx_ctx.resp_len - resp_cursor);
        memmove(dev->rx_ctx.resp_buf, &dev->rx_ctx.resp_buf[resp_cursor], rem);
        dev->rx_ctx.resp_len = rem;
        dev->rx_ctx.resp_buf[rem] = '\0';
    } else {
        dev->rx_ctx.resp_len = 0U;
        dev->rx_ctx.resp_buf[0] = '\0';
    }

#if (A7670C_USE_FREERTOS == 1)
    dev->waiting_thread = NULL;
#endif
    UnlockMutex(dev);
    return result;
}
