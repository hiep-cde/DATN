# FW_DATN — Nút Quan trắc Môi trường Thông minh (`DoAn_EnvNode`)

Firmware nhúng trên vi điều khiển **STM32F103RCT6** (Cortex-M3, 256 KB Flash, 48 KB RAM) gồm hai project độc lập **`Bootloader`** và **`DoAn` (Application)** chạy trên **FreeRTOS (CMSIS-RTOS v2)** và **FatFS**. Hệ thống thu thập thông số đất, mực nước, điện áp pin, định vị GPS & đồng bộ RTC, ghi log thẻ nhớ SD (Store-and-Forward), giao tiếp **ThingsBoard IoT** qua module SIM 4G **A7670C**, điều khiển cấu hình từ xa và hỗ trợ cập nhật **OTA an toàn chống brick**.

## Chọn server bằng nhánh Git

Dự án duy trì hai nhánh cấu hình độc lập để không phải comment/uncomment mã nguồn khi đổi server:

| Nhánh | Server | Cấu hình chính |
| --- | --- | --- |
| `Saty` | ThingsBoard Saty | `thingsboard.saty.vn:1883`, MQTT Basic, đầy đủ telemetry/attributes/RPC/OTA |
| `DATN` | EMQX public + bridge DATN | `broker.emqx.io:1883`, toàn bộ topic đặt dưới namespace riêng của thiết bị DATN |

Nhánh hiện tại: **`DATN`**. Đổi server bằng cách chuyển nhánh rồi build lại firmware:

```powershell
git switch Saty
# hoặc
git switch DATN
```

Trước khi chuyển nhánh, hãy commit hoặc stash các thay đổi đang làm. Không sửa đồng thời hai cấu hình server trong `app_config.h`; mỗi nhánh đã giữ sẵn đúng cấu hình của server tương ứng.

---

## Tính năng chính

- **Thu thập cảm biến đa kênh**:
  - Cảm biến đất 9-in-1 **SEM225** qua RS485 Modbus RTU (`USART3`, 4800 bps): độ ẩm, nhiệt độ, EC, pH, N, P, K, độ mặn, TDS.
  - Cảm biến mực nước **4–20 mA** (`ADC1_IN1`) qua điện trở shunt 150 Ω kèm chẩn đoán đứt dây (`< 3.80 mA`) và quá dòng (`> 20.50 mA`).
  - Giám sát pin Li-Ion 1S2P (`ADC2_IN5`) qua lọc **Trimmed Mean** (20 lần chuyển đổi cách nhau một tick, bỏ cực trị) + lọc **EMA** + bảng nội suy 12 điểm.
- **Định vị GPS & Thời gian thực RTC**:
  - Module **Quectel L70-R** (`UART4`, 9600 bps) dùng nguồn 3.3 V LDO riêng, hỗ trợ lọc chỉ xuất `RMC + GGA` (`$PMTK314`), **Standby Mode (`$PMTK161,0*28`)** đồng bộ theo giấc ngủ MCU/SIM giữ nguyên ephemeris để Hot Start nhanh.
  - Tự động dò **Cold Start tối đa 3 phút (`180 s`)** khi mới cấp nguồn / chưa có fix và **45 s** cho các chu kỳ thức tiếp theo; tự động đồng bộ **RTC** (LSE 32.768 kHz / fallback LSI) theo giờ chuẩn UTC.
- **Điều phối đo, truyền và nghỉ**. Task điều phối chờ task cảm biến và task telemetry hoàn thành trước khi đổi trạng thái nguồn. Mỗi lượt đo được ghi SD, gửi qua MQTT khi có mạng, rồi kiểm tra cấu hình và OTA. Continuous giữ GPS và SIM hoạt động. Sleep dùng DTR cho SIM. Stop tắt SIM bằng PWRKEY. Cả Sleep và Stop đưa GPS vào standby và tắt boost 12 V.
- **Cấu hình từ xa**. Firmware nhận Shared Attributes và RPC, kiểm tra giới hạn, lưu cấu hình CFG2 kèm CRC32 lên SD. Khi đọc CFG1 hợp lệ, lịch ngủ sâu cũ chuyển thành Stop với cùng thời lượng. Sau khi kết nối lại, giá trị Shared mới được ưu tiên.
- **OTA An toàn (Application + Bootloader)**:
  - Ứng dụng tải từng chunk 1024 byte vào vùng flash tạm tại `0x08023800`, kiểm tra vector và checksum rồi ghi bản ghi chờ cài vào flash.
  - Bootloader kiểm tra CRC32, sao chép ảnh đã tải sang vùng ứng dụng và ghi vector sau cùng. Bản ghi chờ cài được giữ đến khi xác minh ảnh và lưu phiên bản xong để có thể tiếp tục sau mất nguồn.

---

## Cấu trúc thư mục

```text
DoAn/
├── Bootloader/                       # Project Bootloader (32 KB @ 0x08000000)
│   ├── Core/
│   │   ├── Inc/bootloader_main.h     # Định nghĩa vùng Flash, cờ BKP->DR4..DR8
│   │   └── Src/
│   │       ├── main.c                # Khởi tạo Clock (HSE/HSI fallback), GPIO, SPI1
│   │       └── bootloader_main.c     # FastBoot, verify ota.bin, flash vector-last, jump App
│   ├── FATFS/                        # FatFS read-only cho Bootloader
│   ├── Makefile                      # Build CLI tạo Debug/Bootloader.elf & .bin
│   └── STM32F103RCTX_FLASH.ld
│
└── DoAn/                             # Project Application (110 KiB @ 0x08008000)
    ├── Core/
    │   ├── Inc/
    │   │   ├── app_config.h          # Toàn bộ cấu hình hệ thống, MQTT, OTA, timeout
    │   │   ├── FreeRTOSConfig.h      # Cấu hình FreeRTOS (1000 Hz, Heap 12 KB, MAX_SYSCALL=5)
    │   │   └── main.h                # Ánh xạ chân phần cứng
    │   ├── Src/main.c                # Khởi tạo ngoại vi & 3 Task FreeRTOS
    │   └── Libraries/
    │       ├── app_power/            # Điều khiển Boost 12V, IWDG, Stop Mode, phục hồi PLL 72MHz
    │       ├── app_data/             # Mutex SensorData_t, ghi/đọc CSV & CONFIG.BIN trên SD
    │       ├── Battery/              # Đọc điện áp & nội suy % pin Li-Ion (Trimmed Mean + EMA)
    │       ├── WaterLevel/           # Đọc mực nước 4-20 mA & phát hiện đứt dây/quá dòng
    │       ├── SEM225/               # Modbus RTU RS485 đọc 9 thông số đất
    │       ├── GPS/                  # Giải mã NMEA (RMC/GGA), Standby/Wake PMTK, UTC+7
    │       ├── RTC_Lib/              # RTC 1Hz (LSE/LSI), Unix time, Alarm đánh thức Stop Mode
    │       ├── SimA7670C/            # Driver SIM 4G LTE: DMA Circular + RingBuf 4KB + MQTT binary-safe
    │       ├── ThingsBoard/          # Kết nối broker, JSON Telemetry, Store-and-Forward, Config Sync, RPC
    │       └── ota_manager/          # Tải OTA từng mảnh, đối chiếu checksum gói trong flash, quản lý BKP->DR4..DR10
    ├── FATFS/                        # FatFS R/W + user_diskio SPI SD (init <=400kHz -> 9MHz)
    ├── DoAn.ioc                      # Cấu hình STM32CubeMX
    └── STM32F103RCTX_FLASH.ld
```

---

## Phân vùng Bộ nhớ & Kiến trúc Luồng xử lý

```mermaid
flowchart LR
    BOOT["Bootloader (0x08000000, 32KB)"] -->|"Kiểm tra bản ghi chờ cài rồi vào ứng dụng"| APP["DoAn App (0x08008000, 110 KiB)"]

    subgraph RTOS ["FreeRTOS Tasks (Priority Normal)"]
        DT["StartDefaultTask (Dieu phoi & Sleep/Wake)"]
        ST["StartSensorTask (Pin, 12V Sensors, GPS, RTC)"]
        TT["StartTelemetryTask (SD, MQTT, Config, OTA)"]
        DT -->|"START_SENSOR"| ST
        ST -->|"SENSOR_DONE"| DT
        DT -->|"START_TELEMETRY"| TT
        TT -->|"TELEMETRY_DONE"| DT
    end

    ST --> SENS["ADC1/ADC2 + RS485 SEM225 + UART4 GPS"]
    TT --> COMM["SPI1 SD Card + USART1/DMA SIM A7670C"]
    DT --> PWR["Boost 12V + Sleep / Stop + RTC Alarm + IWDG"]
```

| BKP Register | Mục đích | Giá trị |
| :--- | :--- | :--- |
| `BKP->DR1` | Xác nhận khởi tạo RTC & Prescaler | `0xA5A5U` |
| `BKP->DR4` | Trạng thái bắt tay OTA Bootloader <-> App | `0x0000` (None), `0xB007` (Pending), `0xD04E` (Updated), `0xFA1L` (Boot Precheck Failed) |
| `BKP->DR5..DR6` | Kích thước firmware mới (`fw_size`, 32-bit) | Low 16-bit (`DR5`), High 16-bit (`DR6`) |
| `BKP->DR7..DR8` | CRC32 của ảnh SD do ứng dụng tính cho bootloader (32 bit) | Low 16-bit (`DR7`), High 16-bit (`DR8`) |
| `BKP->DR9..DR10` | Giới hạn số lần thử lại OTA (`<= 3` lần/gói) | `DR9` = fail count, `DR10` = hash 16-bit `(title:version:checksum)` |

---

## Sơ đồ Chân Phần cứng (STM32F103RCT6)

| Chức năng | Ngoại vi | Chân GPIO | Thông số |
| :--- | :--- | :--- | :--- |
| Nguồn Boost 12 V cảm biến | GPIO Output | `PC2` (`ON_OFF_12V`) | `HIGH` bật nguồn 12 V (giữ bật trong Continuous, tắt khi nghỉ) |
| Mực nước 4–20 mA | `ADC1_IN1` | `PA1` | Shunt 150 Ω, dải đo 0–100 cm |
| Điện áp Pin Li-Ion | `ADC2_IN5` | `PA5` | Cầu chia áp hệ số `2.2222`, dải 3.00–4.20 V |
| Cảm biến đất SEM225 | `USART3` (RS485) | `PB10` (TX), `PB11` (RX), `PB1` (`DE/RE`) | `4800 bps`, 8N1, Half-Duplex |
| GPS Quectel L70-R | `UART4` (IT) | `PC10` (TX), `PC11` (RX) | `9600 bps`, nguồn 3.3 V LDO riêng, Standby `$PMTK161,0*28` |
| SIM 4G A7670C | `USART1` + `DMA1_CH5` | `PA9` (TX), `PA10` (RX), `PA11` (`DTR`), `PB12` (`RST`), `PB13` (`PWR`) | `115200 bps`, DMA Circular 256 B -> Ring Buffer 4096 B |
| Thẻ nhớ SD | `SPI1` (Remap + NoJTAG) | `PB3` (SCK), `PB4` (MISO), `PB5` (MOSI), `PB9` (`CS_SD`) | Init `~281 kHz`, chạy `9 MHz` |
| HAL Timebase | `TIM4` | Internal | `1 ms` tick tách khỏi SysTick của FreeRTOS |

---

## Hướng dẫn Build & Nạp Firmware

Hai project CubeIDE dùng chung bố cục `Core`, `Drivers`, `Middlewares` và `FATFS`. Các module ứng dụng nằm trong `DoAn/Core/Libraries`. Thư mục `DoAn/Debug` có Makefile và danh sách object được Git quản lý để build bằng dòng lệnh. `Bootloader/Debug` chỉ chứa đầu ra của build. Các thư mục build thử `Debug-GpsSim-*` có thể dọn sau khi lưu file firmware cần giữ.

### Kiểm tra độ chính xác cảm biến

- Pin và mực nước dùng ADC 12 bit, lấy 20 mẫu, yêu cầu ít nhất 16 mẫu thành công, bỏ 5 cực trị mỗi đầu. `APP_ADC_VDDA_V` mặc định 3,30 V; khi hiệu chuẩn dùng VDDA đo trên bo. Điện áp pin dùng giá trị của lượt đo vừa hoàn thành. Phần trăm pin là ước lượng theo điện áp Li-ion và tải thực tế. Hệ số `APP_BAT_DIVIDER_RATIO` giữ theo phép đo 4,0 V tại pin và 1,8 V tại PA5 đã ghi trong dự án.
- Vòng dòng tại J10 dùng R58 = 150 Ω, nhánh R59 + R61 = 200 kΩ và gain tới PA1 là 0,60. Giá trị danh định tại PA1 lần lượt khoảng 0,360 / 1,079 / 1,799 V cho 4 / 12 / 20 mA. Với đầu dò 0–100 cm tuyến tính, thử ba mức này sẽ thu được 0 / 50 / 100 cm sau khi bộ lọc ổn định. Biến thể [đầu dò 0–1 m của nhà cung cấp](https://thegioi-congnghiep.com/cam-bien-muc-nuoc-dang-chim-chong-tac-chong-an-mon) dùng 4–20 mA, nguồn công bố 12–24 VDC. Khi cấp vòng dòng 12 V tại J10, điện áp còn trên đầu dò xấp xỉ 11,4 V ở 4 mA và 9,0 V ở 20 mA trước khi tính sụt áp cáp. Cần đối chiếu điện áp tại đầu dò và dòng thực ở toàn thang trước khi hiệu chuẩn hai điểm. Trạng thái dòng thấp/cao là chẩn đoán ngoài khoảng cho phép của dự án.
- SEM225 ở địa chỉ 0x02. Mỗi khung Modbus đúng địa chỉ, cấu trúc và CRC cung cấp 9 giá trị đất, kể cả khi N/P/K bằng 0. Telemetry trực tiếp còn có dòng cảm biến nước `water_current_mA` (mA) và độ cao GPS `altitude` (m) khi phép đo tương ứng hợp lệ.

### 1. Biên dịch
Với **bo đầy đủ cảm biến và pin**, chọn project `DoAn` trong STM32CubeIDE, chọn **Project → Build Configurations → Set Active → Release**, rồi **Build Project**. Lấy file `DoAn/Release/DoAn.bin` do CubeIDE sinh ra. Khi chạy, ứng dụng dùng IMEI của modem làm Title OTA. Bản này đọc SEM225, mực nước 4–20 mA và pin, sử dụng GPS, SIM, SD, đồng thời hỗ trợ ba chế độ nguồn và widget ThingsBoard.

Với bo GPS + SIM dùng nguồn ngoài, chọn cấu hình **Debug** và lấy `DoAn/Debug/DoAn.bin`. Các lệnh dưới đây build bootloader và bản bench từ thư mục gốc với GNU Make, shell của Git for Windows (hoặc POSIX shell) và GNU Tools for STM32 14.3.rel1 trong `PATH`.

```powershell
# Build Bootloader -> Bootloader/Debug/Bootloader.bin
make -C Bootloader -j4 all

# Build Application -> DoAn/Debug/DoAn.bin
make -C DoAn/Debug -j4 all
```

### 2. Nạp lên STM32F103RCT6 qua ST-Link
Với bo trắng, nạp bootloader và một ứng dụng theo cấu hình phần cứng bằng STM32CubeProgrammer.

1. `Bootloader/Debug/Bootloader.bin` -> **`0x08000000`**
2. Bản đầy đủ `DoAn/Release/DoAn.bin` hoặc bản bench `DoAn/Debug/DoAn.bin` -> **`0x08008000`**

Nếu bo còn chạy firmware nhận Title cũ, nạp ứng dụng mới một lần bằng ST-Link tại `0x08008000`, giữ bootloader của dự án tại `0x08000000`. Khi kết nối, xem **Latest telemetry → current_fw_title** để lấy IMEI dùng cho các gói sau. Bản đầy đủ đo, gửi dữ liệu và thực hiện OTA ở mọi mức pin, kể cả khi phép đo pin không hợp lệ. `battery_min` chỉ dùng cho cảnh báo.

> Khi debugger đang kết nối, bo giữ SWD hoạt động và chờ đủ `stop_time_sec` bằng phần mềm trong chế độ Stop. Để đo dòng ở Stop Mode, ngắt phiên debug rồi khởi động lại bo.

---

## Khởi động lần đầu

Trên bo đầy đủ chưa có cấu hình SD hợp lệ, firmware bắt đầu ở **Liên tục**, đo pin, bật nguồn 12 V, đọc mực nước và SEM225, xử lý GPS rồi gửi bản tin qua SIM. Lần khởi động đầu bo chờ fix tối đa 180 giây và gửi ngay khi đã có fix. Khi hết hạn mà GPS chưa có fix, bo vẫn gửi các số đo khác với `gps_valid=false`. Trong lần gửi thành công đầu tiên, bo đồng bộ Shared Attributes, nhận các RPC đang chờ và hỏi metadata OTA trước khi gửi bù bản ghi SD. Nếu chưa nhận được phản hồi cấu hình, bo hỏi lại trong lần đồng bộ sau. Firmware chỉ cài gói OTA khi thỏa điều kiện về phiên bản, tiêu đề, pin và kiểm tra gói.

Trong chế độ Liên tục, GPS tiếp tục bắt vệ tinh giữa các lượt đo. Bản tin loại bỏ vị trí nếu quá 3 giây từ câu RMC báo fix hợp lệ gần nhất. Khi thức lại sau lần đã có fix, thời gian chờ mặc định là 45 giây.

Khi khởi động lại với cấu hình SD hợp lệ, bo phục hồi cấu hình đó. Cấu hình Shared trên ThingsBoard được áp dụng khi kết nối lại.

## Cấu hình ThingsBoard & OTA

Thông số kết nối nằm trong [`DoAn/Core/Inc/app_config.h`](DoAn/Core/Inc/app_config.h) và đã được tách theo nhánh `Saty`/`DATN`. Chỉ chỉnh phiên bản firmware hoặc chu kỳ mặc định tại đây; để đổi server, chuyển nhánh Git theo hướng dẫn ở đầu README.

Trên nhánh `DATN`, bridge EMQX cần ánh xạ topic telemetry và các topic attributes/RPC/firmware trong namespace `datn/letienduc029/<device-token>/...` sang topic ThingsBoard tương ứng nếu muốn dùng đầy đủ cấu hình từ xa và OTA. Việc đặt namespace riêng tránh xung đột với thiết bị khác trên broker công cộng.

### Widget điều khiển

1. Trên dashboard, chọn **Edit mode → Add widget → Import widget** và mở [power-control-widget.json](ThingsBoard/power-control-widget.json).
2. Lưu dashboard và thoát Edit mode. Thẻ hiển thị mặc định của firmware. Chọn **Mở cấu hình** rồi chọn thiết bị có sẵn theo tên. Nếu widget đã gán một thiết bị, dùng **Đổi thiết bị** để chọn bo khác.
3. Trong **Điều chỉnh**, chọn chế độ và nhập thông số. **Điền mặc định** điền lại giá trị cho cả ba chế độ. **Lưu cấu hình** ghi Shared Attributes của riêng bo đã chọn.
4. Thông báo cạnh nút Lưu cho biết đang ghi, đã lưu hoặc lỗi. Sau khi lưu, giữ hộp thoại mở để xem khi nào các giá trị bo báo khớp với yêu cầu. Nếu bo đang ngủ, việc này có thể cần đợi đến lần kết nối sau. Tab **Đối chiếu thông số** hiển thị mặc định, giá trị đã lưu và giá trị gần nhất bo báo.

| Chế độ | MCU | SIM A7670C | GPS và 12 V | Kết thúc khoảng nghỉ |
| --- | --- | --- | --- | --- |
| Continuous | Chạy vòng đo và gửi | Giữ hoạt động | GPS hoạt động, 12 V bật | Đo tiếp theo chu kỳ gửi |
| Sleep | Cortex-M3 Sleep (WFI) | Ngắt MQTT, AT+CSCLK=1 và DTR cao | GPS standby, 12 V tắt | Hết giờ hoặc cạnh xuống PA3 (J5 chân 4, UART2 RX mức logic 3,3 V, chung GND) |
| Stop | STM32 Stop | Tắt bằng PWRKEY | GPS standby, 12 V tắt | Hết giờ. RTC đánh thức nội bộ tối đa mỗi 10 giây để nạp watchdog |

| Shared Attribute | Đơn vị và ý nghĩa |
| --- | --- |
| `power_mode` | Mặc định **Liên tục** trên bo chưa có cấu hình. Các giá trị gồm `continuous`, `sleep` hoặc `stop`. RPC số tương ứng là 0, 1, 2. |
| `sleep_time_sec`, `stop_time_sec` | 10–86400 giây, mặc định 1800 giây. Thời gian tính từ khi bắt đầu nghỉ. Widget chỉ mở ô tương ứng với chế độ đã chọn. |
| `wake_time_sec` | 10–86400 giây thức tối thiểu trong chế độ định kỳ, mặc định 10 giây. |
| `samples_per_wake` | 1–100 lượt đo và thử gửi mỗi lần thức, mặc định 1. Lỗi một cảm biến vẫn tính là một lượt, trạng thái hợp lệ nằm trong telemetry. Đủ lượt sớm thì bo chờ hết thời gian thức. Nếu đo lâu, bo hoàn thành các lượt trước khi nghỉ. |
| `send_interval_sec` | 5–3600 giây tính từ đầu lượt đo, mặc định **5 giây**. Nếu modem, SD hoặc OTA mất lâu hơn chu kỳ, lượt kế tiếp bắt đầu sau khi lượt hiện tại hoàn tất. |
| `gps_wait_ms` | 0–45000 ms cho lần thức khi trước đó đã có fix. Lần đầu chưa có fix có thể chờ đến 180 giây. |
| `battery_min`, `moisture_min` | 0–100%, mặc định 0% cho cả hai (tắt cảnh báo thấp). |
| `ph_min`, `ph_max` | Mặc định 0 và 14 (tắt hai ngưỡng). Giới hạn dưới phải nhỏ hơn giới hạn trên. |

Khi bo đang nghỉ, ThingsBoard giữ cấu hình và gói OTA đã gán. Sau khi thức, bo thử lấy lại cấu hình và kiểm tra OTA trong pha truyền khi có mạng. Cạnh xuống PA3 là tín hiệu đánh thức Sleep, độc lập với nội dung byte. Lệnh từ dashboard được xử lý qua MQTT ở lần kết nối. Trong Stop, PA3 không kích hoạt chu kỳ đo.

### Kịch bản demo ba chế độ

Mở **Latest telemetry** của đúng thiết bị, theo dõi `system_mode`, `sample_in_wake`, `wake_count`, `wake_reason` và `gps_valid`. Dùng mẫu trực tiếp có `replayed=false`. Cấp nguồn trước và đặt anten GPS nơi thoáng để có fix. Ngắt phiên debug rồi reset trước khi trình diễn Stop trên phần cứng.

Trên mẫu trực tiếp, `sd_card_ok` cho biết kết quả ghi CSV của chính lượt đo. Theo dõi `soil_valid`, `water_valid`, `gps_valid`, `bat_valid` cùng thời điểm cập nhật của từng số đo. Khi một phép đo lỗi, ThingsBoard có thể vẫn hiển thị giá trị hợp lệ của lượt trước. `sim_csq` là độ mạnh tín hiệu modem từ 0 đến 31; 99 nghĩa là chưa có số đo.

| Bước | Thao tác | Dấu hiệu mong đợi |
| --- | --- | --- |
| 1. Liên tục | Chọn Liên tục, chu kỳ 5 giây. Lưu và quan sát ba mẫu trực tiếp. | `system_mode=0`, `sample_in_wake=0`. GPS và SIM hoạt động, đường 12 V duy trì bật. Khoảng giữa các mẫu gần 5 giây khi mạng đáp ứng kịp. |
| 2. Sleep | Chọn Sleep, nghỉ 60 giây, thức tối thiểu 10 giây, 2 mẫu, chu kỳ 5 giây. Sau khi nhận đủ 2 mẫu và SIM vào nghỉ (DTR cao), tạo một cạnh xuống ở PA3 khoảng 15 giây sau khi bắt đầu nghỉ. Dùng tín hiệu UART mức 3,3 V, chung GND, J5 chân 4. | `system_mode=1`, hai mẫu có `sample_in_wake=1` rồi `2`. Trong lúc nghỉ, GPS standby và 12 V tắt. Cửa sổ thức tiếp theo có `wake_reason=pa3` và `wake_count` tăng. Nếu để hết 60 giây, lý do là `timer`. |
| 3. Stop | Chọn Stop với cùng thông số, thời gian Stop 60 giây. Khi SIM đã tắt và bo đang nghỉ, tạo cùng tín hiệu PA3. | `system_mode=2`. SIM tắt bằng PWRKEY, GPS standby, 12 V tắt. Sau tín hiệu PA3, bo tiếp tục nghỉ đến hạn. Mẫu ở cửa sổ thức kế tiếp có `wake_reason=timer`, `wake_count` tăng và `sample_in_wake` bắt đầu lại từ 1. |
| 4. Trở về Liên tục | Trong một lượt Stop, lưu chế độ Liên tục trên dashboard. | Widget báo đã lưu trên ThingsBoard. Sau khi bo thức theo hẹn và kết nối lại, widget hiển thị giá trị bo báo khớp. Bản tin trực tiếp tiếp theo sau khi áp dụng có `system_mode=0`. |

Bắt đầu đếm 60 giây khi **bo thực sự vào nghỉ**. Thời gian chờ GPS và kết nối lại SIM có thể làm telemetry đến muộn hơn thời điểm bo thức. Có thể theo dõi chân DTR hoặc dòng nguồn để biết thời điểm chuyển trạng thái. Nếu bo báo `wake_reason=rest_setup_failed`, bước chuẩn bị nghỉ đã thất bại và cần kiểm tra SIM/GPS trước khi thử đánh thức.

- **RPC** hỗ trợ `setMode`, `setConfig`, `reboot`.
- **Quy tắc triển khai OTA trên ThingsBoard**:
  - Gói **Firmware → Upload binary file** dùng ảnh nhị phân thô của **ứng dụng** STM32F103RCT6. Build Release của project `DoAn` liên kết tại `0x08008000`. Bootloader đặt riêng tại `0x08000000`. Tên file trên máy có thể đổi.
  - Hai word đầu của file lần lượt là MSP căn 4 byte trong SRAM (lớn hơn `0x20000000` và tối đa `0x2000C000`) và vector reset Thumb trỏ vào phần mã trong ảnh. Mã nhận OTA kiểm tra kích thước từ 16 đến 112.640 byte và đối chiếu số byte tải được với metadata của gói.
  - Chọn Device profile của bo đích và gán gói vào trường **Firmware** của thiết bị. Thiết bị cần bootloader của dự án, ứng dụng đang chạy hỗ trợ OTA, kết nối MQTT và gói tối đa 112640 byte. OTA dùng flash trong, thẻ SD là tùy chọn cho nhật ký.
  - **Title** nhập chính xác IMEI 15 số trong `current_fw_title` của bo đích. Cả hai cấu hình build dùng IMEI của modem A7670C đọc bằng `AT+CGSN`. Chọn file Release cho bo đầy đủ cảm biến.
  - **Version** là nhãn do người tạo gói đặt. Ví dụ lần OTA đầu dùng `version1`, lần sau dùng `version2` hoặc `demo-ngoai-dong`. Có thể dùng khoảng trắng và dấu chấm. Giới hạn 63 byte, loại trừ ký tự điều khiển, dấu nháy kép và dấu gạch chéo ngược. Bo so sánh nhãn chính xác, phân biệt hoa thường. Mỗi đợt mới cần dùng nhãn khác nhãn đang chạy. Trước OTA đầu, ứng dụng nạp bằng ST-Link báo `factory` khi flash chưa có nhãn phù hợp.
  - Giữ **Auto-generate checksum (SHA-256)**. Bo xác minh file tải trước khi chuyển cho bootloader. CRC32 tính nội bộ dùng để kiểm tra Flash. Sau khi khởi động và đối chiếu ảnh trong Flash, bo đọc nhãn đã cài từ flash và gửi `current_fw_version`.
  - OTA qua ThingsBoard ghi từng chunk vào vùng flash dự phòng 110 KiB tại `0x08023800`. Sau khi nhận đủ và checksum khớp, ứng dụng ghi bản ghi pending và reset. Bootloader xác minh vector và CRC32 trước khi cập nhật vùng ứng dụng tại `0x08008000`. File `ota.bin` trên SD thuộc luồng phục hồi của bootloader.
  - Bản GPS + SIM dùng nguồn ngoài. Trên bản đầy đủ, theo dõi `bat_valid`, `bat_voltage` và `battery_percent` để quan sát pin khi chạy OTA.

---

## Gửi bù dữ liệu khi mất mạng

Mỗi lượt đo được ghi lên SD với `sent=0`. Sau khi có kết nối, bo gửi mẫu hiện tại, kiểm tra cấu hình và OTA đến hạn, rồi thử gửi bù các mẫu cũ theo thứ tự. Bo thử một mẫu tồn ngay cả khi chu kỳ đo đã hết thời gian và tối đa 5 mẫu nếu còn thời gian. Mẫu mới ghi từ bản 1.1.2 lưu cả kết quả cảnh báo tại thời điểm đo. Dòng CSV sai định dạng được giữ nguyên để kiểm tra và lượt quét tiếp tục với dòng kế tiếp.

ThingsBoard nhận cờ `replayed=true` cho bản tin bù. Với RTC hợp lệ, bản tin dùng timestamp của lần đo. Nếu RTC chưa có giờ hợp lệ, bản tin mang `rtc_valid=false` và ThingsBoard gán thời điểm nhận. Bo chỉ ghi `sent=1` sau khi modem báo publish MQTT QoS 1 thành công. Mất điện giữa xác nhận và ghi cờ có thể khiến bo gửi lại cùng mẫu.

## Hạn chế hiện tại & Hướng phát triển

- Chưa hỗ trợ tải tiếp chunk OTA bị gián đoạn (`resume download`); khi lỗi mảnh, thiết bị khởi tạo lại vùng flash tạm và tải lại từ chunk 0.
- Chưa có cơ chế tự động Rollback về firmware cũ sau khi đã boot thành công nếu ứng dụng mới bị lỗi logic nghiệp vụ.
- Kết nối MQTT chạy qua cổng `1883` chưa bật TLS và chưa ký số xác thực nguồn gốc gói OTA (SHA-256 của gói dùng để kiểm tra toàn vẹn).
