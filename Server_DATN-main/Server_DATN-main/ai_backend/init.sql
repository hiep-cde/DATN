CREATE EXTENSION IF NOT EXISTS vector;

CREATE TABLE IF NOT EXISTS sensor_logs (
    id SERIAL PRIMARY KEY,
    device_id VARCHAR(50),
    latitude DOUBLE PRECISION,
    longitude DOUBLE PRECISION,
    ph FLOAT,
    moisture FLOAT,
    temperature FLOAT,
    ec FLOAT,
    nitrogen FLOAT,
    phosphorus FLOAT,
    potassium FLOAT,
    recorded_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP
);

CREATE TABLE IF NOT EXISTS user_crops (
    user_id SERIAL PRIMARY KEY,
    device_id VARCHAR(50),
    crop_type VARCHAR(100),
    planting_date DATE,
    location_address TEXT
);

CREATE TABLE IF NOT EXISTS ai_qa_cache (
    id SERIAL PRIMARY KEY,
    question TEXT,
    embedding vector(1536),
    answer TEXT,
    crop_type VARCHAR(100),
    created_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP
);
