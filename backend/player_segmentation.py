# player_segmentation.py
# Segmenta jogadores por perfil de comportamento com base nos dados de combate e movimento
#
# Como usar:
#   1. Coloca esse arquivo na mesma pasta do analytics.db
#   2. Roda: python player_segmentation.py
#   3. O CSV aparece na pasta "powerbi_export"

import sqlite3
import pandas as pd
import os

DB_PATH    = "analytics.db"
OUTPUT_DIR = "powerbi_export"

os.makedirs(OUTPUT_DIR, exist_ok=True)

conn = sqlite3.connect(DB_PATH)

# ============================================================
#  Carrega e prepara os dados
# ============================================================

combat   = pd.read_sql_query("SELECT * FROM combat", conn)
movement = pd.read_sql_query("SELECT * FROM movement", conn)
sessions = pd.read_sql_query("SELECT session_id, map_name, duration_s FROM sessions", conn)
conn.close()

if combat.empty:
    print("Nenhum dado de combate encontrado. Rode o jogo primeiro.")
    exit()

# Métricas derivadas de combate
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

# Agrega por jogador (média entre todas as sessões)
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

# Agrega movimento por jogador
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


# ============================================================
#  Normalização 0-1 para scoring
#
#  Com um único jogador, max == min e o range é zero.
#  Retornamos 0.0 em vez de 0.5 para não inflar scores
#  artificialmente e forçar uma classificação incorreta.
# ============================================================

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


# ============================================================
#  Classificação por perfil
# ============================================================
#
#  Rusher   → alta agressividade e mobilidade
#  Sniper   → alta precisão (headshot rate), baixa mobilidade
#  Survivor → alto KDA, baixas mortes
#  Stealth  → muito crouch, movimento lento, cover
#  Casual   → sem tendência dominante ou dados insuficientes

def classify(row):
    scores = {
        "Rusher":   row["score_aggression"] * 0.5 + row["score_mobility"] * 0.5,
        "Sniper":   row["score_precision"]  * 0.7 + (1 - row["score_mobility"]) * 0.3,
        "Survivor": row["score_survival"]   * 0.6 + row["score_precision"] * 0.4,
        "Stealth":  row["score_stealth"]    * 0.6 + row["score_survival"] * 0.4,
    }

    best_score = max(scores.values())

    # Todos os scores iguais = jogador único sem referência comparativa
    if len(set(round(v, 4) for v in scores.values())) == 1:
        return "Casual", 0.0

    # Nenhum perfil se destaca o suficiente
    if best_score < 0.35:
        return "Casual", best_score

    best_profile = max(scores, key=scores.get)
    return best_profile, round(best_score, 2)


df[["profile", "profile_confidence"]] = df.apply(
    lambda row: pd.Series(classify(row)), axis=1
)


# ============================================================
#  Descrições dos perfis
# ============================================================

profile_descriptions = {
    "Rusher":   "Alta agressividade e mobilidade. Entra primeiro, morre mais, causa muito dano.",
    "Sniper":   "Alta taxa de headshot, pouco movimento. Prefere distância e precisão.",
    "Survivor": "Alto KDA, equilibrado. Prioriza sobrevivência sem abrir mão do dano.",
    "Stealth":  "Usa muito crouch, movimenta-se menos. Prefere abordagem furtiva.",
    "Casual":   "Padrão de jogo variado, sem tendência dominante.",
}

df["profile_description"] = df["profile"].map(profile_descriptions)


# ============================================================
#  Exporta
# ============================================================

output_cols = [
    "player_id", "sessions_played",
    "avg_kills", "avg_deaths", "avg_headshots",
    "avg_kda", "avg_headshot_rate", "avg_damage_dealt", "avg_damage_taken", "avg_damage_ratio",
    "avg_distance_m", "total_slides", "total_crouches", "avg_time_in_crouch",
    "total_covers", "avg_time_in_cover",
    "score_aggression", "score_precision", "score_mobility", "score_survival", "score_stealth",
    "profile", "profile_confidence", "profile_description",
]

result = df[output_cols]
result.to_csv(f"{OUTPUT_DIR}/player_segments.csv", index=False, encoding="utf-8-sig")

print(f"Segmentação concluída — {len(result)} jogador(es) classificado(s):\n")
for _, row in result.iterrows():
    conf = f"{row['profile_confidence']:.0%}" if row['profile_confidence'] > 0 else "n/a (sessão única)"
    print(f"  {row['player_id']:20s} → {row['profile']:10s} "
          f"(confiança: {conf}) | "
          f"KDA: {row['avg_kda']} | Headshot rate: {row['avg_headshot_rate']}%")

print(f"\nArquivo gerado: ./{OUTPUT_DIR}/player_segments.csv")
print("Importe no Power BI para visualizar os perfis.")