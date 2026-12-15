# AgriGuard Monitor (`App_DATN`)

Ứng dụng Android giám sát nông nghiệp thông minh (**AgriGuard IoT**), kết nối trực tiếp máy chủ **ThingsBoard** để theo dõi dữ liệu cảm biến đất/nước theo thời gian thực, quản lý nhiều trạm quan trắc trên **Google Maps**, nhận cảnh báo và tư vấn kỹ thuật nông nghiệp qua trợ lý **Gemini AI** hỗ trợ giọng nói Tiếng Việt.

---

## Mục lục

1. [Tính năng chính](#1-tính-năng-chính)
2. [Kiến trúc & Cấu trúc mã nguồn](#2-kiến-trúc--cấu-trúc-mã-nguồn)
3. [Cơ sở dữ liệu cục bộ (Room v5)](#3-cơ-sở-dữ-liệu-cục-bộ-room-v5)
4. [Đồng bộ ThingsBoard & Ánh xạ Telemetry](#4-đồng-bộ-thingsboard--ánh-xạ-telemetry)
5. [Trợ lý AI, TTS Tiếng Việt & Giao diện đa màn hình](#5-trợ-lý-ai-tts-tiếng-việt--giao-diện-đa-màn-hình)
6. [Yêu cầu môi trường & Cài đặt](#6-yêu-cầu-môi-trường--cài-đặt)
7. [Build, Kiểm thử & Debug nhanh](#7-build-kiểm-thử--debug-nhanh)
8. [Hướng dẫn cho lập trình viên tiếp tục phát triển](#8-hướng-dẫn-cho-lập-trình-viên-tiếp-tục-phát-triển)
9. [Lưu ý bảo mật & Xử lý lỗi thường gặp](#9-lưu-ý-bảo-mật--xử-lý-lỗi-thường-gặp)

---

## 1. Tính năng chính

- **Xác thực & Quản lý Server ThingsBoard (`TENANT_ADMIN`)**:
  - Đăng nhập bằng JWT (`X-Authorization: Bearer <token>`), lưu phiên bảo mật trong `EncryptedSharedPreferences` (`SessionManager`) kèm khóa định danh tài khoản (`accountKey`).
  - Đăng ký trực tiếp tài khoản `TENANT_ADMIN` qua ThingsBoard REST API (tạo Tenant → tạo User → kích hoạt mật khẩu → tạo Device mặc định, có rollback Tenant nếu kích hoạt thất bại). Tài khoản tạo từ App đăng nhập được cả trên App và Web UI ThingsBoard.
  - Đổi Server URL linh hoạt tại màn hình Đăng nhập/Đăng ký (`ServerConfigDialogHelper`: ngrok public, `127.0.0.1:9090` qua `adb reverse`, Wi-Fi LAN, Emulator `10.0.2.2:9090`), tự thêm header `ngrok-skip-browser-warning: true` (`ApiClient`).
- **Dashboard 8 chỉ số thời gian thực**:
  - Hiển thị **Độ ẩm đất (`%`)**, **Độ pH**, **Mực nước (`cm`)**, **Nhiệt độ (`°C`)**, **Nitơ N (`mg/kg`)**, **Photpho P (`mg/kg`)**, **Kali K (`mg/kg`)** và **Độ mặn EC (`mS/cm`)**.
  - Tự động làm mới mỗi 5 giây, hiển thị thời gian đo gần nhất, trạng thái `● Trực tuyến` / `● Ngoại tuyến` và hộp thoại chuyển thiết bị khi tài khoản có nhiều trạm đo.
- **Bản đồ Google Maps & Danh sách trạm**:
  - Đồng bộ danh sách thiết bị thuộc Tenant (`api/tenant/deviceInfos`, fallback `api/tenant/devices`), hiển thị `label (name)`, `%` pin và tọa độ GPS thực tế trên bản đồ. Chạm vào thiết bị để chuyển Dashboard sang theo dõi thiết bị đó.
- **Trợ lý nông nghiệp Gemini AI & Giọng nói Tiếng Việt**:
  - Gọi Google Gemini REST API qua `OkHttpClient` với cơ chế tự động fallback qua nhiều model khi gặp HTTP `503`/`404`/`429`.
  - Tư vấn bám sát **loại cây trồng**, **giai đoạn sinh trưởng**, **cách canh tác** và **số liệu cảm biến IoT thực tế** từ Room; câu trả lời ngắn gọn, súc tích (3–5 gạch đầu dòng).
  - Hỗ trợ **Speech-to-Text (`vi-VN`)**, **Text-to-Speech Tiếng Việt** (tự ưu tiên Google TTS `com.google.android.tts` và giọng `vi-VN`), nút **Nghe** / **Sao chép** trên từng phản hồi AI.
  - **Lưu lịch sử chat riêng theo từng tài khoản** vào Room (`chat_messages`), giữ nguyên cuộc trò chuyện khi thoát app, đổi tab hoặc đăng xuất/đăng nhập lại.
- **Cảnh báo & Đồng bộ nền**:
  - Đồng bộ cảnh báo ThingsBoard (`api/alarms`) kết hợp kiểm tra ngưỡng cục bộ; đồng bộ nền mỗi 15 phút bằng `WorkManager` (`SyncWorker`).

---

## 2. Kiến trúc & Cấu trúc mã nguồn

Ứng dụng áp dụng kiến trúc **MVVM + Repository** với Room là **Single Source of Truth**:

```text
ThingsBoard REST API ──► AgriRepositoryImpl ──► Room (AppDatabase v5) ──► LiveData ──► ViewModels ──► UI (Activities / Fragments)
                                                                              ▲
Google Gemini REST API ◄────────────────────── ChatViewModel ─────────────────┘
```

Cấu trúc thư mục chính trong `app/src/main/java/com/example/myapp/`:

```text
├── MainActivity.java                       # BottomNavigation 4 tab, WindowInsets, logout, WorkManager
├── data/
│   ├── local/
│   │   ├── AppDatabase.java                # Room Database v5 (kèm MIGRATION_4_5)
│   │   ├── SessionManager.java             # EncryptedSharedPreferences: JWT, user_email/accountKey, Server URL, active device
│   │   ├── dao/AgriDao.java                # DAO cho sensor_data, alerts, devices, chat_messages
│   │   └── entities/                       # SensorDataEntity, AlertEntity, DeviceEntity, ChatMessageEntity
│   ├── remote/
│   │   ├── ApiClient.java                  # Retrofit + OkHttp Interceptor (JWT, ngrok header, 401 event, logging)
│   │   ├── AgriApiService.java             # API Auth, SysAdmin/Tenant/User/Device ThingsBoard
│   │   ├── ThingsBoardApi.java             # DeviceInfos, Timeseries Keys/Values, Attributes, Alarms
│   │   ├── ThingsBoardParser.java          # Parser & ánh xạ linh hoạt các key cảm biến/GPS/Alarm/Registration
│   │   ├── SingleLiveEvent.java            # LiveData một lần cho sự kiện 401 & TTS
│   │   └── MqttManager.java                # Paho MQTT client dự phòng
│   ├── repository/AgriRepositoryImpl.java  # Điều phối đồng bộ ThingsBoard <-> Room
│   └── worker/SyncWorker.java              # Worker đồng bộ định kỳ 15 phút
├── domain/
│   ├── model/                              # SensorData, DeviceStatus, AlertMessage, ChatMessage
│   └── repository/AgriRepository.java      # Interface Repository & DataCallback
└── ui/
    ├── UiInsetsHelper.java                 # Chuẩn hóa Edge-to-Edge, displayCutout, nav bar và bàn phím IME
    ├── auth/                               # LoginActivity, RegisterActivity, ForgotPasswordActivity, ServerConfigDialogHelper
    ├── fragments/                          # DashboardFragment, DeviceMapFragment, ChatAILocalFragment, AlertFragment,
    │                                       # Adapters, SpeechTextSanitizer, VietnameseTtsHelper
    └── viewmodel/                          # AuthViewModel, DashboardViewModel, DeviceMapViewModel, ChatViewModel, AlertViewModel
```

Tài nguyên thích ứng đa màn hình trong `app/src/main/res/`:
- `values/dimens.xml`, `values-sw360dp/dimens.xml`, `values-sw410dp/dimens.xml`, `values-sw600dp/dimens.xml`, `values-land/dimens.xml`
- `layout/` (dùng chung) và `layout-land/fragment_device_map.xml` (chia 2 cột Bản đồ / Danh sách khi xoay ngang)

---

## 3. Cơ sở dữ liệu cục bộ (Room v5)

`AppDatabase` (`agri_guard_db`, `version = 5`) quản lý 4 bảng:

| Bảng | Entity | Mục đích | Hành vi khi Đăng xuất (`performLogout`) |
| :--- | :--- | :--- | :--- |
| `sensor_data` | `SensorDataEntity` | Dữ liệu 8 chỉ số cảm biến theo thời gian | Xóa sạch để tránh lẫn giữa các tài khoản |
| `alerts` | `AlertEntity` | Danh sách cảnh báo của thiết bị | Xóa sạch |
| `devices` | `DeviceEntity` | Danh sách trạm IoT của Tenant | Xóa sạch |
| `chat_messages` | `ChatMessageEntity` | Lịch sử chat AI theo `accountKey` (index `accountKey`, `timestamp`) | **Giữ nguyên** cho từng tài khoản |

> **Lưu ý khi nâng schema**: Luôn tăng `version` và viết thêm `Migration` tường minh trong `AppDatabase.java` (tham khảo `MIGRATION_4_5`) thay vì chỉ dựa vào `fallbackToDestructiveMigration()`, để người dùng nâng cấp app không bị mất lịch sử trò chuyện AI.

---

## 4. Đồng bộ ThingsBoard & Ánh xạ Telemetry

### Luồng xác định thiết bị thuộc tài khoản
1. Đăng nhập lấy JWT và lưu `user_email` (hoặc tách `sub` từ JWT payload) làm `accountKey` trong `SessionManager`.
2. Gọi `GET api/tenant/deviceInfos?pageSize=50&page=0&sortProperty=createdTime&sortOrder=DESC` (fallback `api/tenant/devices`).
3. Nếu người dùng chưa chọn thiết bị thủ công, `AgriRepositoryImpl` tự ưu tiên thiết bị đang `active = true` và có gói telemetry mới nhất.

### Bảng ánh xạ key Telemetry (`ThingsBoardParser.java`)

| Chỉ số trên App | Key ưu tiên (STM32 / ThingsBoard) | Các biến thể key được hỗ trợ |
| :--- | :--- | :--- |
| **Nhiệt độ (`°C`)** | `soil_temp`, `temp` | `temperature`, `soil_temperature`, `nhiet_do`, `nhietdo`, `temp_c`, `t` |
| **Độ ẩm đất (`%`)** | `soil_moisture`, `humi` | `humidity`, `soil_humi`, `soil_humidity`, `moisture`, `do_am`, `doam`, `hum`, `rh` |
| **Độ pH (`pH`)** | `soil_ph`, `ph` | `ph_value`, `soil_ph_value` |
| **Nitơ N (`mg/kg`)** | `soil_n`, `n` | `nitrogen`, `soil_nitrogen`, `nito` |
| **Photpho P (`mg/kg`)** | `soil_p`, `p` | `phosphorus`, `soil_phosphorus`, `photpho` |
| **Kali K (`mg/kg`)** | `soil_k`, `k` | `potassium`, `soil_potassium`, `kali` |
| **Mực nước (`cm`)** | `water_level_cm`, `water` | `water_level`, `waterlevel`, `muc_nuoc`, `mucnuoc`, `wl` |
| **Độ mặn EC (`mS/cm`)** | `soil_ec`, `ec` | `conductivity`, `do_man` |
| **Pin (`%`)** | `battery_percent`, `battery` | `battery_level`, `batterylevel`, `bat`, `batt`, `pin` |
| **Tọa độ GPS** | `latitude`, `longitude` | `lat`, `lng`, `lon`, `long` |

---

## 5. Trợ lý AI, TTS Tiếng Việt & Giao diện đa màn hình

- **Gemini Model Fallback (`ChatViewModel.java`)**:
  - Thứ tự thử: `gemini-3.8-flash` → `gemini-3.5-flash-lite` → `gemini-3.1-flash-lite` → `gemini-flash-lite-latest` → `gemini-3.7-flash` → `gemini-3.6-flash` → `gemini-3.5-flash` → `gemini-flash-latest`.
  - Khi gửi lịch sử lên Gemini (`extractRecentHistoryForPrompt`), tự động bỏ tin chào mừng mặc định, bỏ marker `__THINKING__`, giới hạn tối đa 20 tin gần nhất và đảm bảo chuỗi gửi lên bắt đầu bằng lượt `user`.
- **Giọng đọc Tiếng Việt (`VietnameseTtsHelper.java` & `SpeechTextSanitizer.java`)**:
  - Quét `INTENT_ACTION_TTS_SERVICE`, ưu tiên khởi tạo `com.google.android.tts` (trước engine mặc định OEM như `com.samsung.SMT`), chọn voice `vi`/`vi-VN` đã cài đặt, chia đoạn văn bản dài theo ranh giới câu (`splitForSpeech`) và dọn Markdown/emoji trước khi đọc.
  - Nếu máy chưa cài gói giọng `vi-VN` khi bấm **Nghe**, ứng dụng sẽ mở `ACTION_INSTALL_TTS_DATA` thay vì đọc sai bằng giọng tiếng Anh.
- **Responsive UI (`UiInsetsHelper.java` + `dimens.xml`)**:
  - Xử lý nhất quán `WindowInsetsCompat` trên cả màn `MainActivity` lẫn Auth (`LoginActivity`, `RegisterActivity`, `ForgotPasswordActivity`).
  - Thẻ cảm biến dùng `autoSizeTextType="uniform"`, các màn Auth dùng `NestedScrollView` (`fillViewport="true"`), bong bóng chat dùng `layout_constrainedWidth` + `layout_constraintWidth_max`, đảm bảo không tràn chữ hoặc che bởi bàn phím/tai thỏ.

---

## 6. Yêu cầu môi trường & Cài đặt

| Thành phần | Giá trị cấu hình hiện tại | Nơi khai báo |
| :--- | :--- | :--- |
| **Ngôn ngữ & Java** | Java 21 (`JavaVersion.VERSION_21`) | `app/build.gradle.kts` |
| **Compile / Target SDK** | `37` | `app/build.gradle.kts` |
| **Min SDK** | `26` (Android 8.0) | `app/build.gradle.kts` |
| **Android Gradle Plugin** | `9.3.3` | `gradle/libs.versions.toml` |
| **Gradle Wrapper** | `9.5.0` | `gradle/wrapper/gradle-wrapper.properties` |
| **JDK / JBR** | Android Studio Embedded JBR | `gradle.properties` |
| **Thư viện chính** | Room `2.6.1`, Retrofit `2.9.0`, OkHttp `4.11.0`, WorkManager `2.9.0`, Security Crypto `1.1.0-alpha06`, Maps `18.2.0`, Material `1.10.0`, Guava `33.3.0-android`, Paho MQTT `1.2.5`, Secrets Gradle Plugin `2.0.1` | `app/build.gradle.kts`, `gradle/libs.versions.toml` |

### Các bước thiết lập cho máy mới

1. **Clone repository:**
   ```bash
   git clone https://github.com/letienduc080404/App_DATN.git
   cd App_DATN
   ```

2. **Tạo file `local.properties` ở thư mục gốc dự án** (tham khảo mẫu trong `local.defaults.properties`):
   ```properties
   sdk.dir=C\:\\Users\\<ten_user>\\AppData\\Local\\Android\\Sdk
   GEMINI_API_KEY=your_actual_gemini_api_key_here
   MAPS_API_KEY=your_actual_google_maps_api_key_here
   SERVER_URL=https://your-thingsboard-or-ngrok-url/
   ```
   > Không điền key thật vào `local.defaults.properties` và không commit `local.properties` lên Git (đã nằm trong `.gitignore`).

3. **Kiểm tra đường dẫn JDK trong `gradle.properties`**:
   - File `gradle.properties` hiện đang chỉ định `org.gradle.java.home=C:/Program Files/Android/Android Studio/jbr` cho Windows.
   - Nếu bạn chạy trên macOS, Linux hoặc cài Android Studio ở thư mục khác, hãy cập nhật lại 2 dòng `org.gradle.java.home` / `org.gradle.java.installations.paths` cho đúng máy bạn (hoặc mở trong Android Studio và chọn **Embedded JDK (JBR)**).

4. **Mở dự án bằng Android Studio**, chờ **Gradle Sync** hoàn tất rồi chạy trên thiết bị thật hoặc Emulator.

---

## 7. Build, Kiểm thử & Debug nhanh

### Build APK Debug
```powershell
# Windows (PowerShell)
.\gradlew.bat :app:assembleDebug

# macOS / Linux
./gradlew :app:assembleDebug
```
File APK xuất ra tại `app/build/outputs/apk/debug/app-debug.apk`.

### Chạy toàn bộ Unit Test (JVM)
```powershell
.\gradlew.bat :app:testDebugUnitTest
```
Bộ test hiện gồm 6 suite (27 test case) trong `app/src/test/java/com/example/myapp/`:
- `ChatHistoryAndPromptTest.java`: định danh `accountKey`, trích JWT `sub`, giới hạn lịch sử gửi Gemini, kiểm tra prompt súc tích & hỏi cây trồng.
- `VietnameseTtsHelperTest.java`: thứ tự ưu tiên engine TTS, chọn giọng `vi-VN`, chia đoạn văn bản dài.
- `SpeechTextSanitizerTest.java`: chuẩn hóa Markdown/emoji/đơn vị trước khi đọc và kiểm tra yêu cầu prompt.
- `ThingsBoardParserTest.java`: parse telemetry STM32/ThingsBoard, attributes, alarms, activation token, lỗi HTTP.
- `ServerUrlConfigTest.java`: chuẩn hóa URL máy chủ (`http`/`https`, dấu `/` cuối, URL mặc định).
- `ExampleUnitTest.java`: kiểm thử cơ bản.

### Kết nối server cục bộ qua cáp USB (tùy chọn khi không dùng ngrok)
```powershell
adb reverse tcp:9090 tcp:9090
```
Sau đó mở hộp thoại cấu hình Server ở màn hình Đăng nhập và chọn `http://127.0.0.1:9090/`.

---

## 8. Hướng dẫn cho lập trình viên tiếp tục phát triển

1. **Thêm chỉ số cảm biến mới**:
   - Thêm trường vào `SensorData`, `SensorDataEntity` (tăng version Room & viết `Migration`), cập nhật `ThingsBoardParser.parseLatestSensorData()`, bổ sung thẻ `<include>` trong `fragment_dashboard.xml` và bind dữ liệu trong `DashboardFragment`.
2. **Thay đổi/mở rộng prompt hoặc danh sách model Gemini**:
   - Chỉnh `SYSTEM_INSTRUCTION`, `WELCOME_MESSAGE` hoặc mảng `models` trong `ChatViewModel.java`.
   - Sau khi sửa prompt, chạy lại `SpeechTextSanitizerTest` và `ChatHistoryAndPromptTest` để đảm bảo không phá vỡ ràng buộc nghiệp vụ.
3. **Thay đổi giao diện cho màn hình mới**:
   - Không hardcode kích thước lớn cố định (`260dp`, chiều cao nút cố định, không scroll); ưu tiên dùng `dimens.xml` theo qualifier (`sw360dp`, `sw600dp`, `land`) và dùng `UiInsetsHelper` cho mọi `Activity` mới.
   - Khi thêm biến thể `layout-land/`, phải giữ nguyên toàn bộ ID & kiểu View để không gãy `ViewBinding`.
4. **Kích hoạt MQTT thời gian thực (tùy chọn)**:
   - Lớp `MqttManager.java` đã được chuẩn bị sẵn Paho MQTT (`1.2.5`); hiện luồng chính đang dùng polling 5s REST qua `DashboardViewModel` để tương thích tốt với ngrok HTTP tunnel.

---

## 9. Lưu ý bảo mật & Xử lý lỗi thường gặp

- **Bảo mật khi đưa lên Production**:
  - `AuthViewModel.register(...)` hiện gọi trực tiếp login SysAdmin ThingsBoard (`sysadmin@thingsboard.org` / `sysadmin`) từ phía client để phục vụ môi trường đồ án/test nhanh. Trước khi phát hành bản chính thức, cần chuyển luồng tạo Tenant/User sang **Backend API riêng** và đổi mật khẩu SysAdmin trên ThingsBoard.
  - `GEMINI_API_KEY` dùng `BuildConfig` thuận tiện khi phát triển; môi trường production nên đi qua backend proxy để kiểm soát hạn mức và bảo vệ khóa API.
- **Lỗi `jlink executable ... does not exist`**: Kiểm tra lại `org.gradle.java.home` trong `gradle.properties` trỏ đúng tới thư mục **JBR** của Android Studio hoặc chạy `.\gradlew.bat --stop` trước khi build lại.
- **Không thấy dữ liệu thiết bị thật**: Kiểm tra đã đăng nhập đúng tài khoản sở hữu thiết bị trên ThingsBoard (tránh nhầm tài khoản demo khác Tenant) và kiểm tra Server URL tại nút góc phải màn hình Đăng nhập.
- **Giọng đọc Chat AI phát giọng tiếng Anh**: Kiểm tra máy đã cài/bật **Google Speech Recognition and Synthesis** (`com.google.android.tts`) và gói dữ liệu Tiếng Việt (`vi-VN`).
