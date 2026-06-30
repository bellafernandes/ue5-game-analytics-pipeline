@echo off
if not exist venv (
    echo Creating a virtual environment...
    python -m venv venv
)

call venv\Scripts\activate.bat

echo Installing dependencies...
pip install -r requirements.txt

echo.
echo Starting backend at http://127.0.0.1:8000
echo Press Ctrl+C to stop.
echo.

uvicorn main:app --reload --host 127.0.0.1 --port 8000