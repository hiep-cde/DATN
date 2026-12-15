@echo off
echo ========================================================
echo   KHOI DONG HE THONG THINGSBOARD & IOT AGRI AI AGENT
echo ========================================================
docker compose up -d --build
echo.
echo ========================================================
echo [1] ThingsBoard Web UI : http://localhost:9090
echo [2] AI Backend API Docs: http://localhost:8000/docs
echo [3] PostgreSQL pgvector: Port 5432
echo [4] MQTT Broker        : Port 1884
echo ========================================================
pause

