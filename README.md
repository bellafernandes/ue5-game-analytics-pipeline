# Game Analytics Pipeline — Unreal Engine 5

An end-to-end analytics pipeline built from scratch for a third-person shooter game in Unreal Engine 5. Covers data collection in C++, a REST ingestion backend, a local dashboard, and player behavior segmentation with Python.

---

## Architecture

```
UE5 (C++)                  Backend (Python)         Visualization
─────────────────          ─────────────────        ──────────────────
UAnalyticsSubsystem   →    FastAPI + SQLite    →    HTML Dashboard
  Session tracking    POST /session            →    Power BI (CSV export)
  Combat events                                →    Player Segmentation
  Movement events
  Position sampling
  (heatmap, 2s interval)
```

---

## Features

- **Session tracking** — map name, duration, result (Victory / Defeat / Abandoned)
- **Combat events** — kills, deaths, headshots, damage dealt/received, death location
- **Movement tracking** — distance traveled, slide and crouch counts, time in crouch
- **Heatmap sampling** — player position recorded every 2 seconds via timer (not Tick)
- **REST ingestion** — full session payload sent via HTTP POST on session end
- **SQLite persistence** — structured relational storage across 4 tables
- **CSV export** — Pandas pipeline with derived metrics (KDA, headshot rate, net damage)
- **Player segmentation** — scoring model classifying players as Rusher, Sniper, Survivor, Stealth, or Casual
- **Standalone dashboard** — single HTML file with session list, metrics, bar charts, and position heatmap

---

## Project Structure

```
├── ue5/
│   ├── AnalyticsTypes.h          # FStructs: FSessionData, FCombatData, FMovementData, FPositionSample
│   ├── AnalyticsSubsystem.h      # GameInstance Subsystem — public API
│   └── AnalyticsSubsystem.cpp    # Timer management, JSON serialization, HTTP dispatch
│
├── backend/
│   ├── main.py                   # FastAPI server — POST /session, GET /sessions
│   ├── export_to_csv.py          # Exports SQLite tables to CSV for Power BI
│   ├── player_segmentation.py    # Behavior scoring and profile classification
│   ├── requirements.txt
│   └── start.bat                 # Windows: installs deps and starts server
│
├── dashboard/
│   └── index.html                # Standalone dashboard (no build step required)
│
└── README.md
```

---

## Tech Stack

| Layer | Technology | Reason |
|---|---|---|
| Data collection | C++ / Unreal Engine 5 | Native game integration, zero overhead |
| Ingestion | FastAPI (Python) | Async, lightweight, auto-generated docs |
| Storage | SQLite | Zero-config local persistence |
| Transformation | Pandas | Derived metrics and aggregations |
| Visualization | HTML Canvas + Chart.js | No build step, runs anywhere |
| BI | Power BI Desktop | Industry-standard reporting tool |

---

## Key Engineering Decisions

**Sampling over streaming for position data**
Player position is recorded every 2 seconds via a timer rather than every frame. A 1-hour session at 60fps would generate ~216,000 samples — the 2s interval produces ~1,800, which is sufficient for heatmap density without bloating the payload.

**Single payload on session end**
Instead of sending individual events in real time, all data is accumulated in memory during the session and dispatched as a single JSON payload when the session ends. This avoids network overhead during gameplay and keeps the backend simple.

**GameInstance Subsystem**
The subsystem persists across level transitions and is accessible from any Blueprint or C++ class via `GetGameInstance()->GetSubsystem<UAnalyticsSubsystem>()`. No singleton pattern required.

**`Transient` on internal state**
Fields used only for runtime calculation (e.g. `LastKnownLocation` for delta distance) are marked `Transient` to prevent accidental replication or serialization.

**Player segmentation as scoring, not rules**
Each player receives a normalized score (0–1) across five dimensions: aggression, precision, mobility, survival, and stealth. The profile is assigned based on the highest weighted score, with a confidence value exposed for downstream filtering.

---

## Getting Started

### Backend

```bash
cd backend
python -m pip install -r requirements.txt
python -m uvicorn main:app --reload --host 127.0.0.1 --port 8000
```

Or on Windows:
```
.\start.bat
```

Health check: `http://127.0.0.1:8000/health`

### Dashboard

Open `dashboard/index.html` directly in any browser. No build step required.

### UE5 Integration

1. Copy `ue5/` files to `Source/YourGame/Analytics/`
2. Add to `YourGame.Build.cs`:
```csharp
PublicDependencyModuleNames.AddRange(new string[]
{
    "HTTP", "Json", "JsonUtilities"
});
```
3. Call `OnSessionStart` from `GameMode::BeginPlay`
4. Call `OnSessionEnd` from `GameMode::EndPlay`
5. Call `RegisterPlayerPawn` after the character is possessed
6. Wire combat events (`RecordKill`, `RecordDeath`, `RecordDamageDealt`, `RecordDamageTaken`) from Blueprint or C++

### Data Export

```bash
cd backend
python export_to_csv.py          # exports sessions, combat, movement, positions, consolidated
python player_segmentation.py    # generates player_segments.csv with profile classification
```

CSV files are written to `backend/powerbi_export/` and can be imported directly into Power BI Desktop.

---

## API Reference

| Method | Route | Description |
|---|---|---|
| `POST` | `/session` | Receives full session payload from UE5 |
| `GET` | `/sessions` | Lists all recorded sessions |
| `GET` | `/sessions/{id}` | Full session detail including position samples |
| `GET` | `/health` | Backend status check |

---

## Player Profiles

| Profile | Dominant traits |
|---|---|
| **Rusher** | High aggression, high mobility, accepts deaths |
| **Sniper** | High headshot rate, low movement |
| **Survivor** | High KDA, balanced damage, low deaths |
| **Stealth** | High crouch usage, slower movement |
| **Casual** | No dominant tendency across dimensions |

---

## What's Next

- PostgreSQL migration for multi-session scale
- Docker Compose setup for one-command deployment
- Anomaly detection for identifying outlier sessions
- Session replay from position samples