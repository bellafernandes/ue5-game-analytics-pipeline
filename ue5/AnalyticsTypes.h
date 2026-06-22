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

    UPROPERTY()
    FVector Location = FVector::ZeroVector;

    UPROPERTY()
    float SessionTime = 0.f;

    UPROPERTY()
    FString PlayerId;

    // true = jogador controlado, false = inimigo/NPC
    UPROPERTY()
    bool bIsPlayer = false;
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

    UPROPERTY(BlueprintReadOnly)
    int32 SlideCount = 0;

    UPROPERTY(BlueprintReadOnly)
    int32 CrouchCount = 0;

    UPROPERTY(BlueprintReadOnly)
    float TimeInCrouch = 0.f;

    // Cover — métrica de furtividade
    UPROPERTY(BlueprintReadOnly)
    int32 CoverCount = 0;

    UPROPERTY(BlueprintReadOnly)
    float TimeInCover = 0.f;

    // Campos internos — não serializados
    UPROPERTY(Transient)
    FVector LastKnownLocation = FVector::ZeroVector;

    UPROPERTY(Transient)
    float CrouchStartTime = 0.f;

    UPROPERTY(Transient)
    float CoverStartTime = 0.f;
};


// ---------------------------------------------------------------------------
//  Dados gerais da sessão
// ---------------------------------------------------------------------------

USTRUCT(BlueprintType)
struct FSessionData
{
    GENERATED_BODY()

    UPROPERTY()
    FString SessionId;

    UPROPERTY()
    FString MapName;

    UPROPERTY()
    FString StartTimeISO;

    UPROPERTY()
    float DurationSeconds = 0.f;

    UPROPERTY()
    ESessionResult Result = ESessionResult::Unknown;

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

    UPROPERTY()
    TMap<FString, FCombatData> CombatPerPlayer;

    UPROPERTY()
    TMap<FString, FMovementData> MovementPerPlayer;

    UPROPERTY()
    TArray<FPositionSample> PositionSamples;
};