import sqlite3
import pandas as pd
import os

DB_PATH = "analytics.db"
OUTPUT_DIR = "powerbi_export"

os.makedirs(OUTPUT_DIR, exist_ok=True)

conn = sqlite3.connect(DB_PATH)
print(f"Conectado em: {DB_PATH}")


# Sessions ================================

sessions = pd.read_sql_query("SELECT * FROM sessions", conn)

# Converts duration from seconds to minutes
sessions["duration_min"] = (sessions["duration_s"] / 60).round(2)


result_map = {
    "ESessionResult::Victory":   "Victory",
    "ESessionResult::Defeat":    "Defeat",
    "ESessionResult::Abandoned": "Abandoned",
    "ESessionResult::Unknown":   "Unknown",
}
sessions["result_pt"] = sessions["result"].map(result_map).fillna(sessions["result"])

sessions.to_csv(f"{OUTPUT_DIR}/sessions.csv", index=False, encoding="utf-8-sig")
print(f"  sessions.csv — {len(sessions)} lines")


# Combat with calculated KDA ================================

combat = pd.read_sql_query("SELECT * FROM combat", conn)

# KDA = (Kills + Headshots / 2) / max(Deaths, 1)
combat["kda"] = (
    (combat["kills"] + combat["headshots"] / 2) /
    combat["deaths"].clip(lower=1)
).round(2)

# Headshot rate (%)
combat["headshot_rate"] = (
    (combat["headshots"] / combat["kills"].clip(lower=1)) * 100
).round(1)

# Net damage (dealt - taken)
combat["net_damage"] = (combat["damage_dealt"] - combat["damage_taken"]).round(1)

combat.to_csv(f"{OUTPUT_DIR}/combat.csv", index=False, encoding="utf-8-sig")
print(f"  combat.csv — {len(combat)} lines")


# Movement with distance in meters ================================

movement = pd.read_sql_query("SELECT * FROM movement", conn)

# UE uses centimeters - converts to meters
movement["distance_m"] = (movement["distance_cm"] / 100).round(1)

# Time in crouch in minutes
movement["crouch_min"] = (movement["time_in_crouch"] / 60).round(2)

movement.to_csv(f"{OUTPUT_DIR}/movement.csv", index=False, encoding="utf-8-sig")
print(f"  movement.csv — {len(movement)} lines")


# Position samples for heatmap ================================

positions = pd.read_sql_query("SELECT * FROM position_samples", conn)

positions.to_csv(f"{OUTPUT_DIR}/positions.csv", index=False, encoding="utf-8-sig")
print(f"  positions.csv — {len(positions)} lines")


# Consolidated table by player (overview) ================================

if not combat.empty and not movement.empty:
    consolidated = pd.merge(
        combat[["session_id", "player_id", "kills", "deaths", "headshots",
                "damage_dealt", "damage_taken", "kda", "headshot_rate", "net_damage"]],
        movement[["session_id", "player_id", "distance_m", "slide_count",
                  "crouch_count", "crouch_min"]],
        on=["session_id", "player_id"],
        how="outer"
    )

    # List containing the map name and session result
    consolidated = pd.merge(
        consolidated,
        sessions[["session_id", "map_name", "result_pt", "duration_min"]],
        on="session_id",
        how="left"
    )

    consolidated.to_csv(f"{OUTPUT_DIR}/players_consolidated.csv", index=False, encoding="utf-8-sig")
    print(f"  players_consolidated.csv — {len(consolidated)} lines")
else:
    print("  players_consolidated.csv — skipped (insufficient data)")


conn.close()

print(f"\nExport complete! Files in: ./{OUTPUT_DIR}/")