@echo off
echo Instalando dependencias...
pip install -r requirements.txt

echo.
echo Iniciando backend em http://127.0.0.1:8000
echo Pressione Ctrl+C para parar.
echo.

uvicorn main:app --reload --host 127.0.0.1 --port 8000