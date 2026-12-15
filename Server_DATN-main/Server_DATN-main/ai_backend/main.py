import os
import time
import logging
from datetime import datetime
from typing import Optional, Dict, Any, List

import psycopg2
from psycopg2.extras import RealDictCursor
from pgvector.psycopg2 import register_vector
from fastapi import FastAPI, HTTPException, status
from pydantic import BaseModel, Field
from openai import AsyncOpenAI
from dotenv import load_dotenv

# Thiết lập logging
logging.basicConfig(level=logging.INFO, format="%(asctime)s - %(name)s - %(levelname)s - %(message)s")
logger = logging.getLogger("iot-agri-backend")

# Tải cấu hình biến môi trường
load_dotenv()

app = FastAPI(
    title="IoT Agri AI Agent Backend",
    description="Hệ thống AI Agent Nông Nghiệp Thông Minh tích hợp Semantic Caching qua pgvector",
    version="1.0.0"
)

# Hàm kết nối PostgreSQL an toàn: Tự động thử lại nếu DB đang khởi động
def get_db_connection():
    max_retries = 5
    for i in range(max_retries):
        try:
            conn = psycopg2.connect(
                host=os.getenv("DB_HOST", "postgres_db"),
                port=os.getenv("DB_PORT", "5432"),
                dbname=os.getenv("DB_NAME", "iot_agri"),
                user=os.getenv("DB_USER", "admin"),
                password=os.getenv("DB_PASSWORD", "secret123"),
                connect_timeout=5
            )
            try:
                register_vector(conn)
            except Exception as ex:
                logger.debug(f"register_vector: {ex}")
            return conn
        except psycopg2.OperationalError as e:
            if i == max_retries - 1:
                logger.error(f"Không thể kết nối đến PostgreSQL sau {max_retries} lần thử: {e}")
                raise e
            time.sleep(2)

# Khởi tạo schema và đảm bảo cấu trúc bảng ai_qa_cache tương thích đầy đủ
def init_db_schema():
    try:
        conn = get_db_connection()
        cursor = conn.cursor()
        cursor.execute("CREATE EXTENSION IF NOT EXISTS vector;")
        
        # Đảm bảo bảng ai_qa_cache có các cột theo chuẩn (question, embedding, answer, crop_type)
        cursor.execute("""
        CREATE TABLE IF NOT EXISTS ai_qa_cache (
            id SERIAL PRIMARY KEY,
            question TEXT,
            embedding vector(1536),
            answer TEXT,
            crop_type VARCHAR(100),
            created_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP
        );
        """)
        
        # Đồng bộ nếu trước đó DB đã tạo bảng với tên cột cũ
        cursor.execute("""
        DO $$
        BEGIN
            IF EXISTS (SELECT 1 FROM information_schema.columns WHERE table_name = 'ai_qa_cache' AND column_name = 'question_vector') THEN
                ALTER TABLE ai_qa_cache ADD COLUMN IF NOT EXISTS question TEXT;
                ALTER TABLE ai_qa_cache ADD COLUMN IF NOT EXISTS embedding vector(1536);
                ALTER TABLE ai_qa_cache ADD COLUMN IF NOT EXISTS answer TEXT;
                ALTER TABLE ai_qa_cache ADD COLUMN IF NOT EXISTS crop_type VARCHAR(100);
                
                UPDATE ai_qa_cache SET embedding = question_vector WHERE embedding IS NULL AND question_vector IS NOT NULL;
                UPDATE ai_qa_cache SET answer = answer_text WHERE answer IS NULL AND answer_text IS NOT NULL;
                UPDATE ai_qa_cache SET crop_type = crop_context WHERE crop_type IS NULL AND crop_context IS NOT NULL;
                UPDATE ai_qa_cache SET question = question_text WHERE question IS NULL AND question_text IS NOT NULL;
            END IF;
        END $$;
        """)
        
        conn.commit()
        cursor.close()
        conn.close()
        logger.info("Đã khởi tạo và xác thực bảng ai_qa_cache với pgvector thành công.")
    except Exception as e:
        logger.warning(f"Lưu ý kiểm tra schema DB (có thể do DB đang khởi động): {e}")

@app.on_event("startup")
def on_startup():
    init_db_schema()

# Hàm lấy OpenAI Client an toàn
def get_openai_client() -> Optional[AsyncOpenAI]:
    api_key = os.getenv("OPENAI_API_KEY", "").strip()
    if not api_key or api_key == "your_openai_api_key_here":
        return None
    return AsyncOpenAI(api_key=api_key)

CROP_THRESHOLDS = {
    "sau rieng": {"ph_min": 5.5, "ph_max": 6.5, "moisture_min": 60.0, "moisture_max": 80.0},
    "ca phe": {"ph_min": 5.0, "ph_max": 6.0, "moisture_min": 50.0, "moisture_max": 70.0}
}

class SensorDataInput(BaseModel):
    device_id: str
    latitude: float
    longitude: float
    ph: float
    moisture: float
    temperature: float
    ec: float
    nitrogen: float
    phosphorus: float
    potassium: float
    timestamp: Optional[str] = None

class AIChatRequest(BaseModel):
    user_id: int
    device_id: str
    question: str
    crop_type: Optional[str] = "sau rieng"

class AIChatResponse(BaseModel):
    source: str
    answer: str
    tokens_saved: bool
    similarity: Optional[float] = None

@app.get("/")
def root():
    return {"status": "online", "message": "IoT Agri Service đang chạy thành công!"}

@app.post("/api/v1/sensors/data", status_code=status.HTTP_201_CREATED)
def receive_sensor_data(data: SensorDataInput):
    conn = None
    try:
        conn = get_db_connection()
        cursor = conn.cursor(cursor_factory=RealDictCursor)
        query = """
        INSERT INTO sensor_logs 
        (device_id, latitude, longitude, ph, moisture, temperature, ec, nitrogen, phosphorus, potassium, recorded_at)
        VALUES (%s, %s, %s, %s, %s, %s, %s, %s, %s, %s, %s) RETURNING id;
        """
        recorded_time = data.timestamp if data.timestamp else datetime.now()
        cursor.execute(query, (
            data.device_id, data.latitude, data.longitude, 
            data.ph, data.moisture, data.temperature, data.ec, 
            data.nitrogen, data.phosphorus, data.potassium, recorded_time
        ))
        log_id = cursor.fetchone()['id']
        conn.commit()

        cursor.execute("SELECT crop_type FROM user_crops WHERE device_id = %s LIMIT 1;", (data.device_id,))
        crop_res = cursor.fetchone()
        crop_type = crop_res['crop_type'].lower() if crop_res else "sau rieng"

        thresholds = CROP_THRESHOLDS.get(crop_type, CROP_THRESHOLDS["sau rieng"])
        alert_triggered = False
        alert_msgs = []

        if data.ph < thresholds["ph_min"] or data.ph > thresholds["ph_max"]:
            alert_triggered = True
            alert_msgs.append(f"pH = {data.ph}")
        if data.moisture < thresholds["moisture_min"] or data.moisture > thresholds["moisture_max"]:
            alert_triggered = True
            alert_msgs.append(f"Moisture = {data.moisture}%")

        cursor.close()

        return {
            "status": "success", 
            "log_id": log_id, 
            "alert": alert_triggered, 
            "notification": f"Báo động đất {crop_type}: {', '.join(alert_msgs)}" if alert_triggered else "Đất bình thường"
        }
    except Exception as e:
        logger.error(f"Lỗi lưu sensor_data: {e}")
        raise HTTPException(status_code=500, detail=str(e))
    finally:
        if conn:
            conn.close()

@app.post("/api/v1/ai/chat", response_model=AIChatResponse)
async def ai_agent_chat(req: AIChatRequest):
    crop_type = req.crop_type.strip().lower() if req.crop_type else "sau rieng"
    user_question = req.question.strip()

    if not user_question:
        raise HTTPException(status_code=400, detail="Câu hỏi không được để trống.")

    # 1. Kiểm tra cấu hình OPENAI_API_KEY
    client = get_openai_client()
    if not client:
        logger.warning("OPENAI_API_KEY chưa được cấu hình. Kích hoạt fallback.")
        return AIChatResponse(
            source="fallback",
            answer="Hệ thống AI chưa được kích hoạt do chưa cài đặt OPENAI_API_KEY hợp lệ. Vui lòng kiểm tra biến môi trường OPENAI_API_KEY trong file .env hoặc docker-compose.yml.",
            tokens_saved=False
        )

    # 2. Quy trình Semantic Caching qua pgvector
    # Bước 1: Chuyển câu hỏi user thành Vector Embedding (text-embedding-3-small, 1536 chiều)
    try:
        emb_res = await client.embeddings.create(
            model="text-embedding-3-small",
            input=user_question
        )
        embedding = emb_res.data[0].embedding
        embedding_str = "[" + ",".join(str(x) for x in embedding) + "]"
    except Exception as e:
        logger.error(f"Lỗi khi gọi OpenAI Embeddings: {e}")
        return AIChatResponse(
            source="fallback",
            answer=f"Không thể kết nối đến dịch vụ OpenAI để xử lý vector embedding: {str(e)}",
            tokens_saved=False
        )

    conn = None
    try:
        conn = get_db_connection()
        cursor = conn.cursor(cursor_factory=RealDictCursor)

        # Bước 2: Truy vấn bảng ai_qa_cache bằng Cosine Similarity qua pgvector (Threshold >= 0.90)
        cache_query = """
        SELECT answer, 1 - (embedding <=> %s::vector) AS similarity 
        FROM ai_qa_cache 
        WHERE crop_type = %s AND (1 - (embedding <=> %s::vector)) >= 0.90 
        ORDER BY similarity DESC 
        LIMIT 1;
        """
        cursor.execute(cache_query, (embedding_str, crop_type, embedding_str))
        cached_row = cursor.fetchone()

        # Bước 3 (Cache HIT): Trả về ngay nếu similarity >= 0.90
        if cached_row and cached_row.get("answer"):
            sim_score = float(cached_row["similarity"])
            logger.info(f"==> Cache HIT (similarity = {sim_score:.4f}) cho câu hỏi: '{user_question}'")
            cursor.close()
            return AIChatResponse(
                source="database_cache",
                answer=cached_row["answer"],
                tokens_saved=True,
                similarity=round(sim_score, 4)
            )

        # Bước 4 (Cache MISS): Không tìm thấy câu hỏi tương đương trong cache
        logger.info(f"==> Cache MISS cho câu hỏi: '{user_question}'. Truy vấn dữ liệu cảm biến mới nhất...")

        # 4.1. Lấy thông tin đo đạc mới nhất của thiết bị device_id từ bảng sensor_logs
        sensor_query = """
        SELECT ph, moisture, temperature, ec, nitrogen, phosphorus, potassium, recorded_at
        FROM sensor_logs
        WHERE device_id = %s
        ORDER BY recorded_at DESC, id DESC
        LIMIT 1;
        """
        cursor.execute(sensor_query, (req.device_id,))
        sensor_data = cursor.fetchone()

        if sensor_data:
            rec_time = sensor_data["recorded_at"].strftime("%d/%m/%Y %H:%M:%S") if isinstance(sensor_data["recorded_at"], datetime) else str(sensor_data["recorded_at"])
            sensor_context = (
                f"- Độ pH đất: {sensor_data['ph']}\n"
                f"- Độ ẩm đất: {sensor_data['moisture']}%\n"
                f"- Nhiệt độ: {sensor_data['temperature']}°C\n"
                f"- Độ dẫn điện EC: {sensor_data['ec']} mS/cm\n"
                f"- Đạm (N): {sensor_data['nitrogen']} mg/kg\n"
                f"- Lân (P): {sensor_data['phosphorus']} mg/kg\n"
                f"- Kali (K): {sensor_data['potassium']} mg/kg\n"
                f"- Thời gian đo: {rec_time}"
            )
        else:
            sensor_context = "Chưa có dữ liệu cảm biến đo đạc thực tế gần đây cho thiết bị này. Hãy phân tích dựa trên thông số kỹ thuật tiêu chuẩn của cây trồng."

        # 4.2. Tạo Prompt gửi đến OpenAI LLM
        system_prompt = f"Bạn là chuyên gia nông nghiệp AI tư vấn kỹ thuật canh tác cho cây {crop_type}. Hãy phân tích thông số đất hiện tại và đưa ra lời khuyên ngắn gọn, chính xác, dễ hiểu."
        user_prompt = f"""Dữ liệu đất và môi trường hiện tại:
{sensor_context}

Câu hỏi của người dùng:
{user_question}"""

        # 4.3. Gọi OpenAI LLM (gpt-4o-mini, temperature=0.3)
        try:
            chat_completion = await client.chat.completions.create(
                model="gpt-4o-mini",
                temperature=0.3,
                messages=[
                    {"role": "system", "content": system_prompt},
                    {"role": "user", "content": user_prompt}
                ]
            )
            llm_answer = chat_completion.choices[0].message.content.strip()
        except Exception as e:
            logger.error(f"Lỗi khi gọi OpenAI Chat Completions: {e}")
            cursor.close()
            return AIChatResponse(
                source="fallback",
                answer=f"Không thể kết nối đến OpenAI LLM để tạo câu trả lời: {str(e)}",
                tokens_saved=False
            )

        # 4.4. Lưu câu hỏi, embedding vector và llm_answer vào bảng ai_qa_cache
        try:
            insert_cache_query = """
            INSERT INTO ai_qa_cache (question, embedding, answer, crop_type, created_at)
            VALUES (%s, %s::vector, %s, %s, %s);
            """
            cursor.execute(insert_cache_query, (user_question, embedding_str, llm_answer, crop_type, datetime.now()))
            conn.commit()
            logger.info("Đã lưu thành công câu hỏi và câu trả lời mới vào ai_qa_cache.")
        except Exception as e:
            logger.warning(f"Lỗi khi lưu dữ liệu vào ai_qa_cache: {e}")
            conn.rollback()

        cursor.close()

        # 4.5. Trả về kết quả từ LLM
        return AIChatResponse(
            source="llm_agent",
            answer=llm_answer,
            tokens_saved=False
        )

    except Exception as e:
        logger.error(f"Lỗi ngoại lệ trong endpoint AI Chat: {e}")
        return AIChatResponse(
            source="fallback",
            answer=f"Hệ thống gặp sự cố trong quá trình xử lý câu hỏi: {str(e)}",
            tokens_saved=False
        )
    finally:
        if conn:
            conn.close()
