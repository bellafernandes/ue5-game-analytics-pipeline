# Segments players by behavioral profile based on combat and movement data

import sqlite3
import pandas as pd
import os

DB_PATH    = "analytics.db"
OUTPUT_DIR = "powerbi_export"

os.makedirs(OUTPUT_DIR, exist_ok=True)

conn = sqlite3.connect(DB_PATH)


# Loads and prepares the data ================================

combat   = pd.read_sql_query("SELECT * FROM combat", conn)
movement = pd.read_sql_query("SELECT * FROM movement", conn)
sessions = pd.read_sql_query("SELECT session_id, map_name, duration_s FROM sessions", conn)
conn.close()

if combat.empty:
    print("No combat data found. Run the game first.")
    exit()

# Combat derived metrics
combat["kda"] = (
    (combat["kills"] + combat["headshots"] / 2) /
    combat["deaths"].clip(lower=1)
).round(2)

combat["headshot_rate"] = (
    (combat["headshots"] / combat["kills"].clip(lower=1)) * 100
).round(1)

combat["damage_ratio"] = (
    combat["damage_dealt"] / combat["damage_taken"].clip(lower=1)
).round(2)

# Aggregates by player (average across all sessions)
combat_agg = combat.groupby("player_id").agg(
    sessions_played   = ("session_id", "count"),
    avg_kills         = ("kills", "mean"),
    avg_deaths        = ("deaths", "mean"),
    avg_headshots     = ("headshots", "mean"),
    avg_damage_dealt  = ("damage_dealt", "mean"),
    avg_damage_taken  = ("damage_taken", "mean"),
    avg_kda           = ("kda", "mean"),
    avg_headshot_rate = ("headshot_rate", "mean"),
    avg_damage_ratio  = ("damage_ratio", "mean"),
).round(2).reset_index()

# Aggregates movement data by player
if not movement.empty:
    movement["distance_m"] = (movement["distance_cm"] / 100).round(1)
    movement_agg = movement.groupby("player_id").agg(
        avg_distance_m     = ("distance_m", "mean"),
        total_slides       = ("slide_count", "sum"),
        total_crouches     = ("crouch_count", "sum"),
        total_covers       = ("cover_count", "sum"),
        avg_time_in_cover  = ("time_in_cover", "mean"),
        avg_time_in_crouch = ("time_in_crouch", "mean"),
    ).round(2).reset_index()
    df = pd.merge(combat_agg, movement_agg, on="player_id", how="left")
else:
    df = combat_agg.copy()
    df["avg_distance_m"]     = 0.0
    df["total_slides"]       = 0
    df["total_crouches"]     = 0
    df["avg_time_in_crouch"] = 0.0
    df["total_covers"]       = 0
    df["avg_time_in_cover"]  = 0.0


#  0-1 normalization for scoring ================================

def normalize(series):
    rng = series.max() - series.min()
    if rng == 0:
        return pd.Series([0.0] * len(series), index=series.index)
    return (series - series.min()) / rng


df["score_aggression"] = normalize(df["avg_kills"] + df["avg_damage_dealt"])
df["score_precision"]  = normalize(df["avg_headshot_rate"])
df["score_mobility"]   = normalize(df["avg_distance_m"] + df["total_slides"])
df["score_survival"]   = normalize(df["avg_kda"] - df["avg_deaths"])
df["score_stealth"]    = normalize(df["total_covers"] + df["avg_time_in_cover"])

# dominant_score (Highest normalized score of the player)
score_cols = ["score_aggression", "score_precision", "score_mobility", "score_survival", "score_stealth"]
df["dominant_score"] = df[score_cols].max(axis=1).round(2)



# Engagement and Consistency Metrics ================================

# engagement_risk (Based on the ratio of deaths/kills, handling division by zero)
def calculate_engagement_risk(row):
    if row["avg_kills"] == 0:
        return "High" if row["avg_deaths"] > 0 else "Low"
    
    if row["avg_deaths"] > row["avg_kills"] * 2:
        return "High"
    elif row["avg_deaths"] > row["avg_kills"]:
        return "Medium"
    else:
        return "Low"

df["engagement_risk"] = df.apply(calculate_engagement_risk, axis=1)

# session_consistency (Frequency relative to the base average)
mean_sessions = df["sessions_played"].mean() if not df.empty else 1
def calculate_consistency(sessions_played):
    if sessions_played > mean_sessions * 1.2:
        return "High"
    elif sessions_played < mean_sessions * 0.8:
        return "Low"
    else:
        return "Medium"

df["session_consistency"] = df["sessions_played"].apply(calculate_consistency)


# Classification by profile ================================

def classify(row):
    scores = {
        "Rusher":   row["score_aggression"] * 0.5 + row["score_mobility"] * 0.5,
        "Sniper":   row["score_precision"]  * 0.7 + (1 - row["score_mobility"]) * 0.3,
        "Survivor": row["score_survival"]   * 0.6 + row["score_precision"] * 0.4,
        "Stealth":  row["score_stealth"]    * 0.6 + row["score_survival"] * 0.4,
    }

    best_score = max(scores.values())

    if len(set(round(v, 4) for v in scores.values())) == 1:
        return "Casual", 0.0

    if best_score < 0.35:
        return "Casual", best_score

    best_profile = max(scores, key=scores.get)
    return best_profile, round(best_score, 2)


df[["profile", "profile_confidence"]] = df.apply(
    lambda row: pd.Series(classify(row)), axis=1
)


# Descriptions and Action Recommendations ================================

profile_descriptions = {
    "Rusher":   "High aggression and mobility. Goes in first, secures the most kills, deals massive damage.",
    "Sniper":   "High headshot rate, low movement. Prefers distance and precision.",
    "Survivor": "High KDA, balanced. Prioritizes survival without sacrificing damage.",
    "Stealth":  "Uses crouch frequently, moves less. Prefers stealthy approaches.",
    "Casual":   "Varied gameplay style, no dominant trend.",
}

profile_actions = {
    "Rusher":   "Increase combat intensity, optimize spawn points in enclosed spaces, and offer rewards with shotgun/SMG.",
    "Sniper":   "Create long-range sight lines, introduce vertical advantage points, and balance high-caliber ammunition.",
    "Survivor": "Provide tactical utility items, create structured choke points, and design complex defensive scenarios.",
    "Stealth":  "Add alternative flanking routes, implement dynamic cover positioning, and introduce sound dampening mechanics.",
    "Casual":   "Introduce dynamic tutorials, varied loadouts, and track individual metric growth to foster specialization.",
}

df["profile_description"] = df["profile"].map(profile_descriptions)
df["recommended_action"]  = df["profile"].map(profile_actions)


# Exports ================================

output_cols = [
    "player_id", "sessions_played", "session_consistency",
    "avg_kills", "avg_deaths", "avg_headshots",
    "avg_kda", "avg_headshot_rate", "avg_damage_dealt", "avg_damage_taken", "avg_damage_ratio",
    "avg_distance_m", "total_slides", "total_crouches", "avg_time_in_crouch",
    "total_covers", "avg_time_in_cover",
    "score_aggression", "score_precision", "score_mobility", "score_survival", "score_stealth",
    "dominant_score", "profile", "profile_confidence", "engagement_risk", "profile_description", "recommended_action"
]

result = df[output_cols]
result.to_csv(f"{OUTPUT_DIR}/player_segments.csv", index=False, encoding="utf-8-sig")

print(f"Segmentation completed — {len(result)} player(s) classified:\n")
for _, row in result.iterrows():
    conf = f"{row['profile_confidence']:.0%}" if row['profile_confidence'] > 0 else "n/a (single session)"
    print(f"  {row['player_id']:20s} → {row['profile']:10s} "
          f"(confidence: {conf} | Risk: {row['engagement_risk']:6s}) | "
          f"KDA: {row['avg_kda']} | Highest Score: {row['dominant_score']}")

print(f"\nFile generated: ./{OUTPUT_DIR}/player_segments.csv")