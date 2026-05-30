# main.py — Analytics Backend para CoopGame
# Rode com: uvicorn main:app --reload

from fastapi import FastAPI, HTTPException
from fastapi.middleware.cors import CORSMiddleware
from pydantic import BaseModel
from typing import Dict, List, Optional, Any
import sqlite3
import json
import os
from datetime import datetime

app = FastAPI(title="CoopGame Analytics", version="1.0.0")

# Permite que o dashboard React (localhost:3000) acesse o backend
app.add_middleware(
    CORSMiddleware,
    allow_origins=["*"],
    allow_methods=["*"],
    allow_headers=["*"],
)

DB_PATH = "analytics.db"


# ============================================================
#  Banco de dados
# ============================================================

def get_db():
    conn = sqlite3.connect(DB_PATH)
    conn.row_factory = sqlite3.Row
    return conn


def init_db():
    conn = get_db()
    conn.executescript("""
        CREATE TABLE IF NOT EXISTS sessions (
            session_id    TEXT PRIMARY KEY,
            map_name      TEXT,
            start_time    TEXT,
            duration_s    REAL,
            player_count  INTEGER,
            result        TEXT,
            received_at   TEXT
        );

        CREATE TABLE IF NOT EXISTS combat (
            id            INTEGER PRIMARY KEY AUTOINCREMENT,
            session_id    TEXT,
            player_id     TEXT,
            kills         INTEGER,
            deaths        INTEGER,
            headshots     INTEGER,
            damage_dealt  REAL,
            damage_taken  REAL,
            death_x       REAL,
            death_y       REAL,
            death_z       REAL
        );

        CREATE TABLE IF NOT EXISTS movement (
            id            INTEGER PRIMARY KEY AUTOINCREMENT,
            session_id    TEXT,
            player_id     TEXT,
            distance_cm   REAL,
            slide_count   INTEGER,
            crouch_count  INTEGER,
            time_in_crouch REAL
        );

        CREATE TABLE IF NOT EXISTS position_samples (
            id            INTEGER PRIMARY KEY AUTOINCREMENT,
            session_id    TEXT,
            player_id     TEXT,
            x             REAL,
            y             REAL,
            z             REAL,
            session_time  REAL
        );
    """)
    conn.commit()
    conn.close()


init_db()


# ============================================================
#  Modelos de entrada (espelham o JSON do UE5)
# ============================================================

class SessionModel(BaseModel):
    session_id:   str
    map_name:     str
    start_time:   str
    duration_s:   float
    player_count: int
    result:       str

class CombatModel(BaseModel):
    kills:               int
    deaths:              int
    headshots:           int
    damage_dealt:        float
    damage_taken:        float
    last_death_location: List[float]  # [X, Y, Z]

class MovementModel(BaseModel):
    distance_cm:    float
    slide_count:    int
    crouch_count:   int
    time_in_crouch: float

class PositionSample(BaseModel):
    player_id:    str
    x:            float
    y:            float
    z:            float
    session_time: float

class AnalyticsPayload(BaseModel):
    session:          SessionModel
    combat:           Dict[str, CombatModel]   = {}
    movement:         Dict[str, MovementModel] = {}
    position_samples: List[PositionSample]     = []


# ============================================================
#  Endpoints
# ============================================================

@app.post("/session", status_code=201)
def receive_session(payload: AnalyticsPayload):
    """Recebe o payload completo do UE5 ao fim de uma sessão."""
    conn = get_db()
    try:
        s = payload.session

        # Sessão
        conn.execute("""
            INSERT OR REPLACE INTO sessions
            VALUES (?, ?, ?, ?, ?, ?, ?)
        """, (
            s.session_id, s.map_name, s.start_time,
            s.duration_s, s.player_count, s.result,
            datetime.utcnow().isoformat()
        ))

        # Combate por jogador
        for player_id, cd in payload.combat.items():
            loc = cd.last_death_location
            conn.execute("""
                INSERT INTO combat
                (session_id, player_id, kills, deaths, headshots,
                 damage_dealt, damage_taken, death_x, death_y, death_z)
                VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
            """, (
                s.session_id, player_id,
                cd.kills, cd.deaths, cd.headshots,
                cd.damage_dealt, cd.damage_taken,
                loc[0] if len(loc) > 0 else 0,
                loc[1] if len(loc) > 1 else 0,
                loc[2] if len(loc) > 2 else 0,
            ))

        # Movimento por jogador
        for player_id, md in payload.movement.items():
            conn.execute("""
                INSERT INTO movement
                (session_id, player_id, distance_cm,
                 slide_count, crouch_count, time_in_crouch)
                VALUES (?, ?, ?, ?, ?, ?)
            """, (
                s.session_id, player_id,
                md.distance_cm, md.slide_count,
                md.crouch_count, md.time_in_crouch
            ))

        # Amostras de posição
        for sample in payload.position_samples:
            conn.execute("""
                INSERT INTO position_samples
                (session_id, player_id, x, y, z, session_time)
                VALUES (?, ?, ?, ?, ?, ?)
            """, (
                s.session_id, sample.player_id,
                sample.x, sample.y, sample.z, sample.session_time
            ))

        conn.commit()
        return {"status": "ok", "session_id": s.session_id}

    except Exception as e:
        conn.rollback()
        raise HTTPException(status_code=500, detail=str(e))
    finally:
        conn.close()


@app.get("/sessions")
def list_sessions():
    """Lista todas as sessões para o dashboard."""
    conn = get_db()
    rows = conn.execute(
        "SELECT * FROM sessions ORDER BY received_at DESC"
    ).fetchall()
    conn.close()
    return [dict(r) for r in rows]


@app.get("/sessions/{session_id}")
def get_session_detail(session_id: str):
    """Retorna dados completos de uma sessão específica."""
    conn = get_db()

    session = conn.execute(
        "SELECT * FROM sessions WHERE session_id = ?", (session_id,)
    ).fetchone()

    if not session:
        raise HTTPException(status_code=404, detail="Session not found")

    combat = conn.execute(
        "SELECT * FROM combat WHERE session_id = ?", (session_id,)
    ).fetchall()

    movement = conn.execute(
        "SELECT * FROM movement WHERE session_id = ?", (session_id,)
    ).fetchall()

    positions = conn.execute(
        "SELECT * FROM position_samples WHERE session_id = ?", (session_id,)
    ).fetchall()

    conn.close()

    return {
        "session":  dict(session),
        "combat":   [dict(r) for r in combat],
        "movement": [dict(r) for r in movement],
        "positions":[dict(r) for r in positions],
    }


@app.get("/health")
def health():
    return {"status": "running", "db": os.path.exists(DB_PATH)}