# Hệ thống Quan trắc Môi trường & Nông nghiệp Thông minh IoT (ĐATN — AgriGuard IoT)

Repository tổng hợp toàn bộ mã nguồn **Đồ án Tốt nghiệp (ĐATN)** cho hệ thống giám sát nông nghiệp thông minh tích hợp IoT và Trí tuệ Nhân tạo (**AgriGuard IoT**). Hệ thống khép kín từ **Nút cảm biến nhúng (STM32 + 4G LTE + GPS + OTA)**, **Hạ tầng máy chủ IoT & AI Backend (ThingsBoard + PostgreSQL/pgvector + FastAPI)** đến **Ứng dụng Android (AgriGuard Monitor)** hỗ trợ bản đồ trực quan và trợ lý tư vấn nông nghiệp bằng giọng nói Tiếng Việt.

---

## Mục lục

1. [Kiến trúc tổng thể hệ thống](#1-kiến-trúc-tổng-thể-hệ-thống)
2. [Cấu trúc Repository](#2-cấu-trúc-repository)
3. [Chi tiết các phân hệ](#3-chi-tiết-các-phân-hệ)
   - [3.1. Firmware & Phần cứng (`FW_DATN-DATN`)](#31-firmware--phần-cứng-fw_datn-datn)
   - [3.2. Server & AI Backend (`Server_DATN-main`)](#32-server--ai-backend-server_datn-main)
   - [3.3. Ứng dụng Android (`App_DATN_0212`)](#33-ứng-dụng-android-app_datn_0212)
4. [Ánh xạ dữ liệu Telemetry xuyên suốt hệ thống](#4-ánh-xạ-dữ-liệu-telemetry-xuyên-suốt-hệ-thống)
5. [Hướng dẫn triển khai & Chạy nhanh (Quick Start)](#5-hướng-dẫn-triển-khai--chạy-nhanh-quick-start)
6. [Kiểm thử (Testing)](#6-kiểm-thử-testing)
7. [Lưu ý bảo mật & Hướng phát triển](#7-lưu-ý-bảo-mật--hướng-phát-triển)

---

## 1. Kiến trúc tổng thể hệ thống

```mermaid
flowchart LR
    subgraph EDGE ["1. Nút Quan trắc Nhúng (FW_DATN-DATN)"]
        SENS["Cảm biến: SEM225 RS485, Mực nước 4-20mA, Pin Li-Ion"]
        GPS["GPS Quectel L70-R & RTC"]
        MCU["STM32F103RCT6 (Bootloader + FreeRTOS App)"]
        SD["Thẻ nhớ SD (FatFS Store-and-Forward & Config)"]
        SIM["Module SIM 4G A7670C"]
        SENS --> MCU
        GPS --> MCU
        MCU <--> SD
        MCU <--> SIM
    end

    subgraph SERVER ["2. Hạ tầng Server Docker (Server_DATN-main)"]
        BROKER["MQTT Broker (ThingsBoard MQTT / EMQX Bridge)"]
        TB["ThingsBoard CE (Web UI :9090, REST API, RPC, OTA)"]
        PG["PostgreSQL 16 + pgvector (:5432)"]
        AI_API["FastAPI AI Agent (:8000, OpenAI + Semantic Cache)"]
        BROKER <--> TB
        AI_API <--> PG
    end

    subgraph MOBILE ["3. Ứng dụng Android (App_DATN_0212)"]
        APP["AgriGuard Monitor (MVVM + Room v5)"]
        MAP["Google Maps đa trạm"]
        GEMINI["Gemini AI + STT/TTS Tiếng Việt"]
        APP --- MAP
        APP --- GEMINI
    end

    SIM <-->|"MQTT 4G (Telemetry, Attributes, RPC, OTA)"| BROKER
    TB <-->|"HTTPS / REST API (JWT)"| APP
```

---

## 2. Cấu trúc Repository

```text
DATN/
├── README.md                                  # Tài liệu tổng quan toàn hệ thống (file này)
├── FW_DATN-DATN/                              # Phân hệ 1: Firmware nhúng STM32F103RCT6
│   ├── Bootloader/                            # Bootloader 32 KB (0x08000000), xác minh & nạp OTA an toàn
│   ├── DoAn/                                  # Ứng dụng FreeRTOS + FatFS (110 KiB @ 0x08008000)
│   ├── Shared/                                # Header dùng chung giữa Bootloader và Application (OTA, JSON)
│   ├── ThingsBoard/                           # Widget điều khiển nguồn (power-control-widget.json)
│   ├── tests/                                 # Unit test cho GPS, RTC, SEM225, ThingsBoard, Shared
│   └── README.md                              # Tài liệu chi tiết Firmware
├── Server_DATN-main/
│   └── Server_DATN-main/                      # Phân hệ 2: Hạ tầng Docker Server & AI Backend
│       ├── ai_backend/                        # FastAPI AI Agent, Dockerfile, init.sql (pgvector)
│       ├── docker-compose.yml                 # Khởi chạy ThingsBoard CE, PostgreSQL pgvector, AI Backend
│       ├── .env.example                       # Mẫu cấu hình biến môi trường
│       ├── start.bat / stop.bat               # Script khởi động & dừng nhanh trên Windows
│       ├── simulate_sensors.bat / .ps1        # Script giả lập dữ liệu 8 cảm biến lên ThingsBoard
│       ├── connect_phone.bat                  # Tự động adb reverse cổng 9090, 1884, 8000 cho Android
│       └── README.md                          # Tài liệu chi tiết Server
└── App_DATN_0212/                             # Phân hệ 3: Ứng dụng Android (AgriGuard Monitor)
    ├── app/                                   # Mã nguồn Java 21 (MVVM, Room v5, Retrofit, Maps, Gemini AI)
    ├── gradle/                                # Gradle Wrapper 9.5.0 & Version Catalog (AGP 9.3.3)
    ├── local.defaults.properties              # Mẫu khai báo API keys & Server URL
    └── README.md                              # Tài liệu chi tiết Android App
```

### Tài liệu chi tiết từng phân hệ

| Phân hệ | Công nghệ cốt lõi | Tài liệu chi tiết |
| :--- | :--- | :--- |
| **Firmware & Phần cứng** | STM32F103RCT6, FreeRTOS, FatFS, Modbus RTU, SIM 4G A7670C, GPS L70-R | [FW_DATN-DATN/README.md](FW_DATN-DATN/README.md) |
| **Server & AI Backend** | Docker Compose, ThingsBoard CE, PostgreSQL 16 (`pgvector`), FastAPI, OpenAI | [Server_DATN-main/Server_DATN-main/README.md](Server_DATN-main/Server_DATN-main/README.md) |
| **Mobile App Android** | Android (Java 21), MVVM, Room v5, Retrofit, Google Maps, Gemini AI, Vietnamese TTS | [App_DATN_0212/README.md](App_DATN_0212/README.md) |

---

## 3. Chi tiết các phân hệ

### 3.1. Firmware & Phần cứng (`FW_DATN-DATN`)

Nút quan trắc môi trường thông minh (**DoAn_EnvNode**) chạy trên vi điều khiển **STM32F103RCT6** (Cortex-M3, 256 KB Flash, 48 KB RAM) gồm 2 project độc lập (`Bootloader` và `DoAn`):

- **Thu thập cảm biến đa kênh**:
  - **Cảm biến đất 9-in-1 SEM225** qua RS485 Modbus RTU (`USART3`, 4800 bps): độ ẩm, nhiệt độ, EC, pH, N, P, K, độ mặn, TDS.
  - **Cảm biến mực nước 4–20 mA** (`ADC1_IN1`, `PA1`, shunt 150 Ω, thang 0–100 cm) có chẩn đoán đứt dây (`< 3.80 mA`) và quá dòng (`> 20.50 mA`).
  - **Giám sát pin Li-Ion 1S2P** (`ADC2_IN5`, `PA5`, dải 3.00–4.20 V) bằng bộ lọc Trimmed Mean + EMA + bảng nội suy 12 điểm.
- **Định vị GPS & Thời gian thực RTC**:
  - Module **Quectel L70-R** (`UART4`, 9600 bps) hỗ trợ lọc câu `RMC + GGA`, chế độ Standby (`$PMTK161,0*28`) để Hot Start nhanh và tự động đồng bộ RTC (LSE/LSI) theo UTC+7.
- **3 chế độ quản lý năng lượng cấu hình từ xa** (qua Shared Attributes, RPC `setMode`/`setConfig`/`reboot` và [power-control-widget.json](FW_DATN-DATN/ThingsBoard/power-control-widget.json)):
  - **Continuous**: Giữ SIM, GPS và nguồn Boost 12 V hoạt động liên tục.
  - **Sleep**: Cortex-M3 Sleep (`WFI`), SIM ngủ qua `AT+CSCLK=1` & chân `DTR`, GPS standby, tắt 12 V; đánh thức bằng hẹn giờ hoặc cạnh xuống `PA3`.
  - **Stop**: STM32 Stop Mode, tắt SIM bằng `PWRKEY`, GPS standby, tắt 12 V; RTC Alarm đánh thức định kỳ và nạp Watchdog (`IWDG`).
- **Store-and-Forward & OTA chống brick**:
  - Tự động ghi log CSV lên thẻ SD (`SPI1`) khi mất mạng và gửi bù (`replayed=true`) kèm timestamp đo khi có kết nối lại.
  - Cập nhật **OTA** theo từng mảnh 1024 byte vào vùng flash dự phòng (`0x08023800`, 110 KiB), kiểm tra SHA-256/CRC32 và vector bảng ngắt trước khi Bootloader ghi đè vùng ứng dụng (`0x08008000`) với chiến lược ghi vector sau cùng.

### 3.2. Server & AI Backend (`Server_DATN-main`)

Hạ tầng đóng gói hoàn chỉnh bằng **Docker Compose** gồm 3 container:

| Dịch vụ | Container | Cổng | Vai trò |
| :--- | :--- | :--- | :--- |
| **ThingsBoard CE** | `thingsboard` | `9090` (Web/REST), `1884` (MQTT), `5683/udp` (CoAP) | Quản trị thiết bị, nhận telemetry, dashboard, cảnh báo, RPC & phân phối firmware OTA |
| **PostgreSQL + pgvector** | `iot-agri-db` | `5432` (db: `iot_agri`) | Lưu lịch sử cảm biến (`sensor_logs`), cấu hình cây trồng (`user_crops`) và bộ nhớ đệm vector (`ai_qa_cache`) |
| **FastAPI AI Backend** | `iot-agri-backend` | `8000` (Swagger: `/docs`) | API nhận dữ liệu cảm biến (`POST /api/v1/sensors/data`) và tư vấn AI (`POST /api/v1/ai/chat`) |

- **Semantic Caching bằng pgvector**: Chuyển câu hỏi sang vector 1536 chiều (`text-embedding-3-small`) và truy vấn Cosine Similarity (ngưỡng `>= 0.90`). Khi **Cache HIT**, phản hồi trong vài mili-giây mà không tốn token LLM; khi **Cache MISS**, kết hợp số liệu đất mới nhất gọi `gpt-4o-mini` và lưu lại cache.
- **Tiện ích phát triển đi kèm**: `simulate_sensors.bat` giả lập 8 chỉ số cảm biến mỗi 3 giây; `connect_phone.bat` chạy `adb reverse` đưa cổng server vào điện thoại qua cáp USB.

### 3.3. Ứng dụng Android (`App_DATN_0212`)

Ứng dụng **AgriGuard Monitor** viết bằng **Java 21** theo kiến trúc **MVVM + Repository** với **Room v5** làm Single Source of Truth (Min SDK 26 / Target SDK 37):

- **Xác thực & Cấu hình Server linh hoạt**: Đăng nhập/Đăng ký `TENANT_ADMIN` trên ThingsBoard (lưu JWT trong `EncryptedSharedPreferences`), đổi địa chỉ Server ngay tại màn hình đăng nhập (ngrok, `127.0.0.1:9090`, Wi-Fi LAN, Emulator `10.0.2.2:9090`).
- **Dashboard 8 chỉ số thời gian thực**: Hiển thị Độ ẩm đất, pH, Mực nước, Nhiệt độ, N, P, K, EC (làm mới mỗi 5 giây), trạng thái Trực tuyến/Ngoại tuyến và chuyển đổi nhanh giữa nhiều trạm đo.
- **Bản đồ Google Maps**: Hiển thị vị trí GPS thực tế, `%` pin và trạng thái tất cả các trạm thuộc Tenant; hỗ trợ giao diện 2 cột khi xoay ngang.
- **Trợ lý AI Gemini & Giọng nói Tiếng Việt**:
  - Gọi Google Gemini REST API kèm cơ chế tự động fallback nhiều model khi quá tải (`503`/`429`/`404`).
  - Tư vấn bám sát loại cây trồng, giai đoạn sinh trưởng và số liệu cảm biến thực tế từ Room.
  - Hỗ trợ nhập liệu giọng nói **Speech-to-Text (`vi-VN`)**, đọc phản hồi **Text-to-Speech Tiếng Việt** (ưu tiên `com.google.android.tts`), tự làm sạch Markdown/emoji và lưu lịch sử trò chuyện tách biệt theo từng tài khoản (`chat_messages`).
- **Cảnh báo & Đồng bộ nền**: Đồng bộ cảnh báo ThingsBoard (`api/alarms`) kết hợp `WorkManager` chạy nền mỗi 15 phút.

---

## 4. Ánh xạ dữ liệu Telemetry xuyên suốt hệ thống

| Chỉ số | Đơn vị | Nguồn phần cứng (`FW_DATN-DATN`) | Key Telemetry chính trên ThingsBoard / App |
| :--- | :--- | :--- | :--- |
| **Nhiệt độ đất** | `°C` | SEM225 (RS485 Modbus) | `soil_temp`, `temp` |
| **Độ ẩm đất** | `%` | SEM225 (RS485 Modbus) | `soil_moisture`, `humi` |
| **Độ pH** | `pH` | SEM225 (RS485 Modbus) | `soil_ph`, `ph` |
| **Nitơ (N)** | `mg/kg` | SEM225 (RS485 Modbus) | `soil_n`, `n` |
| **Photpho (P)** | `mg/kg` | SEM225 (RS485 Modbus) | `soil_p`, `p` |
| **Kali (K)** | `mg/kg` | SEM225 (RS485 Modbus) | `soil_k`, `k` |
| **Độ dẫn điện (EC)** | `mS/cm` | SEM225 (RS485 Modbus) | `soil_ec`, `ec` |
| **Mực nước** | `cm` | Đầu dò 4–20 mA (`ADC1_IN1`) | `water_level_cm`, `water` (kèm `water_current_mA`) |
| **Pin thiết bị** | `%` / `V` | Pin Li-Ion 1S2P (`ADC2_IN5`) | `battery_percent`, `battery`, `bat_voltage` |
| **Định vị GPS** | Độ thập phân | Quectel L70-R (`UART4`) | `latitude`, `longitude`, `altitude`, `gps_valid` |
| **Trạng thái hệ thống** | — | STM32 & SIM A7670C | `system_mode`, `wake_reason`, `sim_csq`, `sd_card_ok`, `replayed` |

---

## 5. Hướng dẫn triển khai & Chạy nhanh (Quick Start)

### Bước 1: Khởi chạy hạ tầng Server (Docker)

1. Mở thư mục `Server_DATN-main/Server_DATN-main`, sao chép `.env.example` thành `.env` và điền `OPENAI_API_KEY` (nếu dùng AI Backend FastAPI).
2. Khởi chạy toàn bộ container:
   ```powershell
   cd Server_DATN-main\Server_DATN-main
   docker compose up -d --build
   ```
   *(Hoặc chạy trực tiếp `start.bat` trên Windows. Lần đầu khởi động mất 1–3 phút để ThingsBoard khởi tạo DB).*
3. Truy cập giao diện quản trị:
   - **ThingsBoard Web UI**: `http://localhost:9090` (tài khoản mặc định: `tenant@thingsboard.org` / `tenant`, `sysadmin@thingsboard.org` / `sysadmin`).
   - **AI Backend Swagger UI**: `http://localhost:8000/docs`.
4. *(Tùy chọn)* Nếu chưa có phần cứng thật, chạy `simulate_sensors.bat` để đẩy dữ liệu giả lập lên ThingsBoard.

### Bước 2: Build & Nạp Firmware STM32 (khi dùng phần cứng thật)

1. Mở project `FW_DATN-DATN/Bootloader` và `FW_DATN-DATN/DoAn` trong **STM32CubeIDE** (hoặc dùng GNU Make + GNU Tools for STM32):
   ```powershell
   cd FW_DATN-DATN
   make -C Bootloader -j4 all
   make -C DoAn/Debug -j4 all
   ```
   *(Với bo đầy đủ cảm biến và pin, build cấu hình **Release** trong STM32CubeIDE để lấy `DoAn/Release/DoAn.bin`).*
2. Nạp qua **ST-Link / STM32CubeProgrammer**:
   - `Bootloader/Debug/Bootloader.bin` tại địa chỉ **`0x08000000`**
   - `DoAn/Release/DoAn.bin` (hoặc `DoAn/Debug/DoAn.bin`) tại địa chỉ **`0x08008000`**
3. Kiểm tra cấu hình broker/token trong `FW_DATN-DATN/DoAn/Core/Inc/app_config.h` và import widget điều khiển nguồn từ `FW_DATN-DATN/ThingsBoard/power-control-widget.json` vào Dashboard ThingsBoard.

### Bước 3: Cấu hình & Chạy ứng dụng Android

1. Trong `App_DATN_0212/`, tạo file `local.properties` (không commit lên Git) dựa theo `local.defaults.properties`:
   ```properties
   sdk.dir=C\:\\Users\\<ten_user>\\AppData\\Local\\Android\\Sdk
   GEMINI_API_KEY=your_actual_gemini_api_key_here
   MAPS_API_KEY=your_actual_google_maps_api_key_here
   SERVER_URL=https://your-thingsboard-or-ngrok-url/
   ```
2. Kiểm tra đường dẫn JDK/JBR trong `App_DATN_0212/gradle.properties` cho phù hợp với máy.
3. Mở `App_DATN_0212` bằng **Android Studio** hoặc build APK Debug bằng dòng lệnh:
   ```powershell
   cd App_DATN_0212
   .\gradlew.bat :app:assembleDebug
   ```
4. Nếu kết nối máy chủ cục bộ qua cáp USB, chạy `Server_DATN-main\Server_DATN-main\connect_phone.bat` (hoặc `adb reverse tcp:9090 tcp:9090`) rồi chọn `http://127.0.0.1:9090/` ở màn hình Đăng nhập.

---

## 6. Kiểm thử (Testing)

- **Android Unit Tests** (6 suite, 27 test case cho Parser ThingsBoard, Chat History, Prompt, Vietnamese TTS, Server URL):
  ```powershell
  cd App_DATN_0212
  .\gradlew.bat :app:testDebugUnitTest
  ```
- **Firmware Host Unit Tests**: Thư mục `FW_DATN-DATN/tests/` chứa bộ test mô phỏng HAL (`mock_hal.c`) cho các module `test_gps.c`, `test_rtc.c`, `test_sem225.c`, `test_thingsboard.c`, `test_shared.c`.
- **AI Backend API Test**: Kiểm thử trực tiếp qua Swagger UI tại `http://localhost:8000/docs` hoặc `POST /api/v1/ai/chat` (chi tiết trong [README Server](Server_DATN-main/Server_DATN-main/README.md)).

---

## 7. Lưu ý bảo mật & Hướng phát triển

### Lưu ý bảo mật
- **Không commit khóa bí mật**: Luôn giữ `.env` (chứa `OPENAI_API_KEY`) và `local.properties` (chứa `GEMINI_API_KEY`, `MAPS_API_KEY`) ngoài Git.
- **Đưa lên Production**:
  - Đổi toàn bộ mật khẩu mặc định ThingsBoard (`sysadmin`, `tenant`, `customer`) và chuyển luồng đăng ký tài khoản / gọi API AI từ client Android qua **Backend proxy** thay vì giữ thông tin xác thực trong app.
  - Cấu hình **TLS/SSL** cho kết nối MQTT (thay vì cổng `1883` không mã hóa) và áp dụng chữ ký số cho gói OTA.

### Hướng phát triển tiếp theo
- Hỗ trợ **resume download** khi gián đoạn tải chunk OTA và **tự động Rollback** firmware nếu phiên bản mới phát sinh lỗi nghiệp vụ sau khi boot.
- Kết nối trực tiếp luồng cảnh báo/telemetry giữa ThingsBoard Rule Engine và FastAPI AI Backend (`sensor_logs`) để tự động hóa cảnh báo đẩy (Push Notification).
- Mở rộng ngưỡng tư vấn cây trồng đa dạng hơn và tối ưu cơ chế đồng bộ thời gian thực qua MQTT trên ứng dụng Android (`MqttManager`).
