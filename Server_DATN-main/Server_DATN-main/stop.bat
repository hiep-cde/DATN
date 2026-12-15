@echo off
echo Stopping all services (ThingsBoard, AI Backend, PostgreSQL)...
docker compose down
echo All services stopped.
pause

