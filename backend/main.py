# Game Analytics Backend
# Run: uvicorn main:app --reload

from fastapi import FastAPI, HTTPException
from fastapi.middleware.cors import CORSMiddleware
from pydantic import BaseModel
from typing import Dict, List
import sqlite3
import csv
import os
import threading
import importlib.util
from datetime import datetime, timezone

app = FastAPI(title="Game Analytics", version="1.0.0")

app.add_middleware(
    CORSMiddleware,
    allow_origins=["*"],
    allow_methods=["*"],
    allow_headers=["*"],
)

DB_PATH       = "analytics.db"
SEGMENTS_PATH = "powerbi_export/player_segments.csv"
SEGMENTATION_SCRIPT = "player_segmentation.py"

live_state: dict = {
    "active":           False,
    "session_id":       None,
    "map_name":         None,
    "last_heartbeat":   None,
    "elapsed_s":        0.0,
    "kills":            0,
    "deaths":           0,
    "damage_dealt":     0.0,
    "damage_taken":     0.0,
    "position_samples": 0,
    "combat":           [],
    "movement":         [],
    "positions":        [],
}


# Database ================================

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
            id             INTEGER PRIMARY KEY AUTOINCREMENT,
            session_id     TEXT,
            player_id      TEXT,
            distance_cm    REAL,
            slide_count    INTEGER,
            crouch_count   INTEGER,
            time_in_crouch REAL,
            cover_count    INTEGER DEFAULT 0,
            time_in_cover  REAL    DEFAULT 0
        );
        CREATE TABLE IF NOT EXISTS position_samples (
            id            INTEGER PRIMARY KEY AUTOINCREMENT,
            session_id    TEXT,
            player_id     TEXT,
            x             REAL,
            y             REAL,
            z             REAL,
            session_time  REAL,
            is_player     INTEGER DEFAULT 0
        );
    """)
    conn.commit()
    conn.close()

init_db()


# Automatic segmentation - runs in the background at the end of the session ================================

def run_segmentation():
    #Runs player_segmentation.py in the background without blocking the API
    try:
        spec = importlib.util.spec_from_file_location("player_segmentation", SEGMENTATION_SCRIPT)
        if spec is None:
            print("[Segmentation] Script not found:", SEGMENTATION_SCRIPT)
            return
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        print("[Segmentation] Completed automatically.")
    except SystemExit:
        # player_segmentation.py calls exit() if there are no data, ignore
        pass
    except Exception as e:
        print(f"[Segmentation] Error: {e}")


# Models ================================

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
    last_death_location: List[float]

class MovementModel(BaseModel):
    distance_cm:    float
    slide_count:    int
    crouch_count:   int
    time_in_crouch: float
    cover_count:    int   = 0
    time_in_cover:  float = 0.0

class PositionSample(BaseModel):
    player_id:    str
    x:            float
    y:            float
    z:            float
    session_time: float
    is_player:    bool = False

class AnalyticsPayload(BaseModel):
    session:          SessionModel
    combat:           Dict[str, CombatModel]   = {}
    movement:         Dict[str, MovementModel] = {}
    position_samples: List[PositionSample]     = []

class LiveCombat(BaseModel):
    player_id:           str
    kills:               int        = 0
    deaths:              int        = 0
    headshots:           int        = 0
    damage_dealt:        float      = 0.0
    damage_taken:        float      = 0.0
    last_death_location: List[float] = []

class LiveMovement(BaseModel):
    player_id:    str
    distance_cm:  float = 0.0
    slide_count:  int   = 0
    crouch_count: int   = 0
    cover_count:  int   = 0

class LivePosition(BaseModel):
    player_id:    str
    x:            float
    y:            float
    z:            float
    session_time: float
    is_player:    bool = False

class HeartbeatPayload(BaseModel):
    session_id:       str
    map_name:         str
    elapsed_s:        float
    combat:           List[LiveCombat]    = []
    movement:         List[LiveMovement]  = []
    position_samples: List[LivePosition] = []


# Live Session ================================

@app.post("/heartbeat", status_code=200)
def receive_heartbeat(payload: HeartbeatPayload):
    combat_list   = [c.model_dump() for c in payload.combat]
    movement_list = [m.model_dump() for m in payload.movement]
    pos_list      = [p.model_dump() for p in payload.position_samples]

    for c in combat_list:
        if 'last_death_location' not in c:
            c['last_death_location'] = []

    for c in combat_list:
        loc = c.get("last_death_location", [])
        c["death_x"] = loc[0] if len(loc) > 0 else 0
        c["death_y"] = loc[1] if len(loc) > 1 else 0
        c["death_z"] = loc[2] if len(loc) > 2 else 0

    live_state.update({
        "active":           True,
        "session_id":       payload.session_id,
        "map_name":         payload.map_name,
        "elapsed_s":        payload.elapsed_s,
        "kills":            sum(c["kills"]        for c in combat_list),
        "deaths":           sum(c["deaths"]       for c in combat_list),
        "damage_dealt":     sum(c["damage_dealt"] for c in combat_list),
        "damage_taken":     sum(c["damage_taken"] for c in combat_list),
        "position_samples": len(pos_list),
        "last_heartbeat":   datetime.now(timezone.utc).isoformat(),
        "combat":           combat_list,
        "movement":         movement_list,
        "positions":        pos_list,
    })
    return {"status": "ok"}


@app.get("/live")
def get_live():
    if live_state["last_heartbeat"]:
        last = datetime.fromisoformat(live_state["last_heartbeat"])
        now  = datetime.now(timezone.utc)
        if (now - last).total_seconds() > 10:
            live_state["active"] = False
    return live_state


# Finished Session ================================

@app.post("/session", status_code=201)
def receive_session(payload: AnalyticsPayload):
    conn = get_db()
    try:
        s = payload.session
        conn.execute("INSERT OR REPLACE INTO sessions VALUES (?,?,?,?,?,?,?)", (
            s.session_id, s.map_name, s.start_time,
            s.duration_s, s.player_count, s.result,
            datetime.now(timezone.utc).isoformat()
        ))
        for player_id, cd in payload.combat.items():
            loc = cd.last_death_location
            conn.execute("""
                INSERT INTO combat (session_id,player_id,kills,deaths,headshots,
                damage_dealt,damage_taken,death_x,death_y,death_z)
                VALUES (?,?,?,?,?,?,?,?,?,?)
            """, (s.session_id, player_id, cd.kills, cd.deaths, cd.headshots,
                  cd.damage_dealt, cd.damage_taken,
                  loc[0] if len(loc) > 0 else 0,
                  loc[1] if len(loc) > 1 else 0,
                  loc[2] if len(loc) > 2 else 0))
        for player_id, md in payload.movement.items():
            conn.execute("""
                INSERT INTO movement (session_id,player_id,distance_cm,
                slide_count,crouch_count,time_in_crouch,cover_count,time_in_cover)
                VALUES (?,?,?,?,?,?,?,?)
            """, (s.session_id, player_id, md.distance_cm,
                  md.slide_count, md.crouch_count, md.time_in_crouch,
                  md.cover_count, md.time_in_cover))
        for sample in payload.position_samples:
            conn.execute("""
                INSERT INTO position_samples (session_id,player_id,x,y,z,session_time,is_player)
                VALUES (?,?,?,?,?,?,?)
            """, (s.session_id, sample.player_id,
                  sample.x, sample.y, sample.z, sample.session_time,
                  int(sample.is_player)))
        conn.commit()
        live_state["active"] = False

        # Triggers automatic segmentation in the background
        thread = threading.Thread(target=run_segmentation, daemon=True)
        thread.start()

        return {"status": "ok", "session_id": s.session_id}
    except Exception as e:
        conn.rollback()
        raise HTTPException(status_code=500, detail=str(e))
    finally:
        conn.close()


@app.get("/sessions")
def list_sessions():
    conn = get_db()
    rows = conn.execute("SELECT * FROM sessions ORDER BY received_at DESC").fetchall()
    conn.close()
    return [dict(r) for r in rows]


@app.get("/sessions/{session_id}")
def get_session_detail(session_id: str):
    conn = get_db()
    session = conn.execute("SELECT * FROM sessions WHERE session_id=?", (session_id,)).fetchone()
    if not session:
        raise HTTPException(status_code=404, detail="Session not found")
    combat    = conn.execute("SELECT * FROM combat WHERE session_id=?",           (session_id,)).fetchall()
    movement  = conn.execute("SELECT * FROM movement WHERE session_id=?",         (session_id,)).fetchall()
    positions = conn.execute("SELECT * FROM position_samples WHERE session_id=?", (session_id,)).fetchall()
    conn.close()
    return {
        "session":   dict(session),
        "combat":    [dict(r) for r in combat],
        "movement":  [dict(r) for r in movement],
        "positions": [dict(r) for r in positions],
    }


@app.get("/segments")
def get_segments():
    if not os.path.exists(SEGMENTS_PATH):
        raise HTTPException(status_code=404, detail="Segmentation not yet generated. Play a session first.")
    segments = []
    with open(SEGMENTS_PATH, encoding="utf-8-sig") as f:
        reader = csv.DictReader(f)
        for row in reader:
            for key in ["sessions_played","avg_kills","avg_deaths","avg_headshots",
                        "avg_kda","avg_headshot_rate","avg_damage_dealt","avg_damage_taken",
                        "avg_damage_ratio","avg_distance_m","total_slides","total_crouches",
                        "avg_time_in_crouch","total_covers","avg_time_in_cover",
                        "score_aggression","score_precision","score_mobility",
                        "score_survival","score_stealth","dominant_score","profile_confidence"]:
                try: row[key] = float(row[key])
                except (ValueError, KeyError): pass
            segments.append(row)
    return segments


@app.get("/health")
def health():
    return {
        "status": "running",
        "db": os.path.exists(DB_PATH),
        "segments_available": os.path.exists(SEGMENTS_PATH)
    }