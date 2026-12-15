# IoT Smart Agriculture Platform & AI Agent (Docker)

Hệ thống tích hợp toàn diện gồm:
1. **ThingsBoard Community Edition (Docker)**: Máy chủ quản lý thiết bị IoT, nhận dữ liệu cảm biến thời gian thực, dashboard giám sát và cảnh báo.
2. **PostgreSQL 16 with pgvector (`iot-agri-db`)**: Cơ sở dữ liệu lưu trữ lịch sử cảm biến (`sensor_logs`) và Semantic Cache câu hỏi AI (`ai_qa_cache`).
3. **AI Agent Backend FastAPI (`iot-agri-backend`)**: Máy chủ AI phân tích dữ liệu đất & tư vấn canh tác nông nghiệp, tích hợp Semantic Caching qua vector cosine similarity (OpenAI `text-embedding-3-small` + `gpt-4o-mini`).

---

## 1. Khởi chạy toàn bộ hệ thống

- **Cách 1**: Chạy file `start.bat`
- **Cách 2**: Chạy lệnh trong terminal tại thư mục này:
  ```bash
  docker compose up -d --build
  ```

> *Lưu ý:* Quá trình khởi động lần đầu sẽ mất từ 1 - 3 phút để khởi tạo database và nạp dữ liệu ThingsBoard.
> Xem logs toàn bộ hệ thống:
> ```bash
> docker compose logs -f
> ```

---

## 2. Các cổng dịch vụ & Điểm truy cập (Endpoints)

| Dịch vụ | Cổng (Port) | Đường dẫn truy cập | Mô tả |
| :--- | :--- | :--- | :--- |
| **ThingsBoard Web UI** | `9090` | [http://localhost:9090](http://localhost:9090) | Quản trị thiết bị, Dashboard thời gian thực |
| **AI Backend API** | `8000` | [http://localhost:8000/docs](http://localhost:8000/docs) | Swagger UI tài liệu API AI Chat & Sensor |
| **PostgreSQL (pgvector)** | `5432` | `localhost:5432` (db: `iot_agri`) | Cơ sở dữ liệu Vector & Sensor logs |
| **ThingsBoard MQTT** | `1884` | `mqtt://localhost:1884` | Broker kết nối thiết bị cảm biến |
| **ThingsBoard CoAP** | `5683` | `coap://localhost:5683` | Giao thức truyền tin năng lượng thấp |

### Tài khoản mặc định ThingsBoard:
- **Tenant Administrator:** Email: `tenant@thingsboard.org` | Password: `tenant`
- **System Administrator:** Email: `sysadmin@thingsboard.org` | Password: `sysadmin`
- **Customer User:** Email: `customer@thingsboard.org` | Password: `customer`

---

## 3. Cấu hình biến môi trường trong file `.env`

- `TB_PORT=9090`: Cổng Web UI ThingsBoard
- `TB_MQTT_PORT=1884`: Cổng MQTT Broker
- `DB_HOST=postgres_db`, `DB_PORT=5432`: Kết nối CSDL Postgres
- `OPENAI_API_KEY`: API Key OpenAI để kích hoạt AI Chatbot (`gpt-4o-mini` & `text-embedding-3-small`).

---

## 4. Kiểm thử AI Chatbot (`POST /api/v1/ai/chat`)

Gửi request tư vấn nông nghiệp:
```bash
curl -X POST "http://localhost:8000/api/v1/ai/chat" \
  -H "Content-Type: application/json" \
  -d '{
    "user_id": 1,
    "device_id": "A1_TEST_DEVICE",
    "question": "Đất của tôi có độ ẩm và pH như vậy có phù hợp bón phân đạm không?",
    "crop_type": "sau rieng"
  }'
```

- **Lần đầu (Cache MISS):** AI đọc thông số đất mới nhất từ `sensor_logs`, gửi prompt tới OpenAI `gpt-4o-mini`, lưu câu trả lời vào `ai_qa_cache` và trả về kết quả.
- **Lần sau (Cache HIT):** Nếu câu hỏi tương tự nhau (Similarity >= 0.90), câu trả lời được lấy trực tiếp từ `ai_qa_cache` qua pgvector trong vài mili-giây, tiết kiệm 100% token LLM.

---

## 5. Mô phỏng Dữ liệu Cảm biến (Simulate Sensors)

- Chạy file: `simulate_sensors.bat`
- Tự động sinh ngẫu nhiên 8 thông số cảm biến (`temp, humi, ph, n, p, k, water, ec`) lên ThingsBoard mỗi 3 giây.

---

## 6. Kết nối từ Điện thoại Android (USB hoặc Wi-Fi)

- **Cắm cáp USB**: Chạy file `connect_phone.bat` (tự động forward port 9090, 1884, 8000 vào điện thoại).
- **Wi-Fi LAN**: Sử dụng địa chỉ IP máy tính (ví dụ: `http://10.251.50.94:9090/` và `http://10.251.50.94:8000/`).

---

## 7. Dừng toàn bộ hệ thống

- Chạy file: `stop.bat`
- Hoặc chạy lệnh:
  ```bash
  docker compose down
  ```


