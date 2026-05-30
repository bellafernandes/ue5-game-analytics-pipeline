# export_to_csv.py
# Exporta os dados do analytics.db para CSVs prontos para o Power BI
#
# Como usar:
#   1. Coloca esse arquivo na mesma pasta do analytics.db
#   2. Roda: python export_to_csv.py
#   3. Os CSVs aparecem na pasta "powerbi_export"

import sqlite3
import pandas as pd
import os

DB_PATH = "analytics.db"
OUTPUT_DIR = "powerbi_export"

os.makedirs(OUTPUT_DIR, exist_ok=True)

conn = sqlite3.connect(DB_PATH)
print(f"Conectado em: {DB_PATH}")


# ============================================================
#  1. Sessões
# ============================================================

sessions = pd.read_sql_query("SELECT * FROM sessions", conn)

# Converte duração de segundos para minutos
sessions["duration_min"] = (sessions["duration_s"] / 60).round(2)

# Traduz resultado para português
result_map = {
    "ESessionResult::Victory":   "Vitória",
    "ESessionResult::Defeat":    "Derrota",
    "ESessionResult::Abandoned": "Abandonada",
    "ESessionResult::Unknown":   "Desconhecido",
}
sessions["result_pt"] = sessions["result"].map(result_map).fillna(sessions["result"])

sessions.to_csv(f"{OUTPUT_DIR}/sessions.csv", index=False, encoding="utf-8-sig")
print(f"  sessions.csv — {len(sessions)} linhas")


# ============================================================
#  2. Combate com KDA calculado
# ============================================================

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

# Net damage (causado - recebido)
combat["net_damage"] = (combat["damage_dealt"] - combat["damage_taken"]).round(1)

combat.to_csv(f"{OUTPUT_DIR}/combat.csv", index=False, encoding="utf-8-sig")
print(f"  combat.csv — {len(combat)} linhas")


# ============================================================
#  3. Movimento com distância em metros
# ============================================================

movement = pd.read_sql_query("SELECT * FROM movement", conn)

# UE usa centímetros — converte para metros
movement["distance_m"] = (movement["distance_cm"] / 100).round(1)

# Tempo em crouch em minutos
movement["crouch_min"] = (movement["time_in_crouch"] / 60).round(2)

movement.to_csv(f"{OUTPUT_DIR}/movement.csv", index=False, encoding="utf-8-sig")
print(f"  movement.csv — {len(movement)} linhas")


# ============================================================
#  4. Amostras de posição para heatmap
# ============================================================

positions = pd.read_sql_query("SELECT * FROM position_samples", conn)

positions.to_csv(f"{OUTPUT_DIR}/positions.csv", index=False, encoding="utf-8-sig")
print(f"  positions.csv — {len(positions)} linhas")


# ============================================================
#  5. Tabela consolidada por jogador (visão geral)
# ============================================================

if not combat.empty and not movement.empty:
    consolidated = pd.merge(
        combat[["session_id", "player_id", "kills", "deaths", "headshots",
                "damage_dealt", "damage_taken", "kda", "headshot_rate", "net_damage"]],
        movement[["session_id", "player_id", "distance_m", "slide_count",
                  "crouch_count", "crouch_min"]],
        on=["session_id", "player_id"],
        how="outer"
    )

    # Junta com nome do mapa e resultado da sessão
    consolidated = pd.merge(
        consolidated,
        sessions[["session_id", "map_name", "result_pt", "duration_min"]],
        on="session_id",
        how="left"
    )

    consolidated.to_csv(f"{OUTPUT_DIR}/players_consolidated.csv", index=False, encoding="utf-8-sig")
    print(f"  players_consolidated.csv — {len(consolidated)} linhas")
else:
    print("  players_consolidated.csv — pulado (sem dados suficientes)")


conn.close()

print(f"\nExportação concluída! Arquivos em: ./{OUTPUT_DIR}/")
print("Agora abra o Power BI e importe os CSVs da pasta 'powerbi_export'.")