#pragma once

#include "CoreMinimal.h"
#include "AnalyticsTypes.generated.h"


//  Session result ==============================================

UENUM(BlueprintType)
enum class ESessionResult : uint8
{
    Unknown     UMETA(DisplayName = "Unknown"),
    Victory     UMETA(DisplayName = "Victory"),
    Defeat      UMETA(DisplayName = "Defeat"),
    Abandoned   UMETA(DisplayName = "Abandoned"),
};


//  Position sample collected by timer every 2 seconds ==================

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

    // true = player-controlled, false = enemy/NPC
    UPROPERTY()
    bool bIsPlayer = false;
};

//  Combat data accumulated per player ===========================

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


//  Movement data accumulated per player =========================

USTRUCT(BlueprintType)
struct FMovementData
{
    GENERATED_BODY()

    // Total distance traveled (cm - standard EU unit)
    UPROPERTY(BlueprintReadOnly)
    float DistanceTraveled = 0.f;

    UPROPERTY(BlueprintReadOnly)
    int32 SlideCount = 0;

    UPROPERTY(BlueprintReadOnly)
    int32 CrouchCount = 0;

    UPROPERTY(BlueprintReadOnly)
    float TimeInCrouch = 0.f;

    // Cover - stealth metric
    UPROPERTY(BlueprintReadOnly)
    int32 CoverCount = 0;

    UPROPERTY(BlueprintReadOnly)
    float TimeInCover = 0.f;

    // Internal fields are not serialized
    UPROPERTY(Transient)
    FVector LastKnownLocation = FVector::ZeroVector;

    UPROPERTY(Transient)
    float CrouchStartTime = 0.f;

    UPROPERTY(Transient)
    float CoverStartTime = 0.f;
};


//  General session data =============================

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


//  Full payload sent to the backend at the end of the match ================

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