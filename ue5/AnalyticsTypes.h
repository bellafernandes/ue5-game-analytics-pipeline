// AnalyticsTypes.h
// Source/CoopGame/Analytics/AnalyticsTypes.h

#pragma once

#include "CoreMinimal.h"
#include "AnalyticsTypes.generated.h"


// ---------------------------------------------------------------------------
//  Resultado da sessão
// ---------------------------------------------------------------------------

UENUM(BlueprintType)
enum class ESessionResult : uint8
{
    Unknown     UMETA(DisplayName = "Unknown"),
    Victory     UMETA(DisplayName = "Victory"),
    Defeat      UMETA(DisplayName = "Defeat"),
    Abandoned   UMETA(DisplayName = "Abandoned"),
};


// ---------------------------------------------------------------------------
//  Amostra de posição — coletada por timer a cada 2s
// ---------------------------------------------------------------------------

USTRUCT(BlueprintType)
struct FPositionSample
{
    GENERATED_BODY()

    // Posição no mundo
    UPROPERTY()
    FVector Location = FVector::ZeroVector;

    // Tempo desde o início da sessão (segundos)
    UPROPERTY()
    float SessionTime = 0.f;

    // Útil para filtrar por jogador no heatmap
    UPROPERTY()
    FString PlayerId;
};


// ---------------------------------------------------------------------------
//  Dados de combate acumulados por jogador
// ---------------------------------------------------------------------------

USTRUCT(BlueprintType)
struct FCombatData
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly)
    int32 Kills = 0;

    UPROPERTY(BlueprintReadOnly)
    int32 Deaths = 0;

    UPROPERTY(BlueprintReadOnly)
    int32 Headshots = 0;

    UPROPERTY(BlueprintReadOnly)
    float DamageDealt = 0.f;

    UPROPERTY(BlueprintReadOnly)
    float DamageTaken = 0.f;

    // Posição da última morte — útil para death heatmap
    UPROPERTY(BlueprintReadOnly)
    FVector LastDeathLocation = FVector::ZeroVector;
};


// ---------------------------------------------------------------------------
//  Dados de movimento acumulados por jogador
// ---------------------------------------------------------------------------

USTRUCT(BlueprintType)
struct FMovementData
{
    GENERATED_BODY()

    // Distância total percorrida (cm — unidade padrão do UE)
    UPROPERTY(BlueprintReadOnly)
    float DistanceTraveled = 0.f;

    // Quantas vezes o crouch/slide foi ativado
    UPROPERTY(BlueprintReadOnly)
    int32 SlideCount = 0;

    UPROPERTY(BlueprintReadOnly)
    int32 CrouchCount = 0;

    // Tempo total em crouch (segundos)
    UPROPERTY(BlueprintReadOnly)
    float TimeInCrouch = 0.f;

    // Posição anterior — usada internamente pelo subsystem para calcular delta
    // Não é serializada para o backend
    UPROPERTY(Transient)
    FVector LastKnownLocation = FVector::ZeroVector;
};


// ---------------------------------------------------------------------------
//  Dados gerais da sessão
// ---------------------------------------------------------------------------

USTRUCT(BlueprintType)
struct FSessionData
{
    GENERATED_BODY()

    // ID único por sessão — gerado no início via FGuid
    UPROPERTY()
    FString SessionId;

    UPROPERTY()
    FString MapName;

    // Hora de início em UTC — preenchida em OnSessionStart
    UPROPERTY()
    FString StartTimeISO;

    UPROPERTY()
    float DurationSeconds = 0.f;

    UPROPERTY()
    ESessionResult Result = ESessionResult::Unknown;

    // Número de jogadores que participaram
    UPROPERTY()
    int32 PlayerCount = 0;
};


// ---------------------------------------------------------------------------
//  Payload completo enviado ao backend ao fim da partida
// ---------------------------------------------------------------------------

USTRUCT()
struct FAnalyticsPayload
{
    GENERATED_BODY()

    UPROPERTY()
    FSessionData Session;

    // Chave = PlayerId (NetId como string ou nome local)
    UPROPERTY()
    TMap<FString, FCombatData> CombatPerPlayer;

    UPROPERTY()
    TMap<FString, FMovementData> MovementPerPlayer;

    // Todas as amostras de posição da sessão
    UPROPERTY()
    TArray<FPositionSample> PositionSamples;
};