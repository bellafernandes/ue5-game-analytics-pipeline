// AnalyticsSubsystem.h
// Source/CoopGame/Analytics/AnalyticsSubsystem.h

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Analytics/AnalyticsTypes.h"
#include "AnalyticsSubsystem.generated.h"

UCLASS()
class COOPGAME_API UAnalyticsSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()

public:

    // -----------------------------------------------------------------
    //  USubsystem interface
    // -----------------------------------------------------------------

    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    // -----------------------------------------------------------------
    //  Ciclo de sessão
    // -----------------------------------------------------------------

    UFUNCTION(BlueprintCallable, Category = "Analytics")
    void OnSessionStart(const FString& MapName, int32 NumPlayers);

    UFUNCTION(BlueprintCallable, Category = "Analytics")
    void OnSessionEnd(ESessionResult Result);

    // -----------------------------------------------------------------
    //  Eventos de combate
    // -----------------------------------------------------------------

    UFUNCTION(BlueprintCallable, Category = "Analytics|Combat")
    void RecordKill(const FString& KillerId, bool bHeadshot);

    UFUNCTION(BlueprintCallable, Category = "Analytics|Combat")
    void RecordDeath(const FString& PlayerId, const FVector& DeathLocation);

    UFUNCTION(BlueprintCallable, Category = "Analytics|Combat")
    void RecordDamageDealt(const FString& AttackerId, float Amount);

    UFUNCTION(BlueprintCallable, Category = "Analytics|Combat")
    void RecordDamageTaken(const FString& VictimId, float Amount);

    // -----------------------------------------------------------------
    //  Eventos de movimento
    // -----------------------------------------------------------------

    UFUNCTION(BlueprintCallable, Category = "Analytics|Movement")
    void RecordSlide(const FString& PlayerId);

    UFUNCTION(BlueprintCallable, Category = "Analytics|Movement")
    void RecordCrouchStart(const FString& PlayerId);

    UFUNCTION(BlueprintCallable, Category = "Analytics|Movement")
    void RecordCrouchEnd(const FString& PlayerId);

    /** Cover — chamar nos nós "Starting using cover" e "Exiting from cover" */
    UFUNCTION(BlueprintCallable, Category = "Analytics|Movement")
    void RecordCoverStart(const FString& PlayerId);

    UFUNCTION(BlueprintCallable, Category = "Analytics|Movement")
    void RecordCoverEnd(const FString& PlayerId);

    UFUNCTION(BlueprintCallable, Category = "Analytics|Movement")
    void UpdatePosition(const FString& PlayerId, const FVector& CurrentLocation);

    // -----------------------------------------------------------------
    //  Heatmap
    // -----------------------------------------------------------------

    /**
     * Registra o pawn para amostragem de posição no heatmap.
     * @param bIsPlayer  true para personagem controlado pelo jogador, false para inimigos/NPCs.
     */
    UFUNCTION(BlueprintCallable, Category = "Analytics|Heatmap")
    void RegisterPlayerPawn(const FString& PlayerId, APawn* Pawn, bool bIsPlayer = false);

    UFUNCTION(BlueprintCallable, Category = "Analytics|Heatmap")
    void UnregisterPlayerPawn(const FString& PlayerId);

    // -----------------------------------------------------------------
    //  Leitura
    // -----------------------------------------------------------------

    UFUNCTION(BlueprintPure, Category = "Analytics")
    FCombatData GetCombatData(const FString& PlayerId) const;

    UFUNCTION(BlueprintPure, Category = "Analytics")
    FMovementData GetMovementData(const FString& PlayerId) const;

    UFUNCTION(BlueprintPure, Category = "Analytics")
    FSessionData GetCurrentSession() const { return CurrentSession; }

private:

    FSessionData CurrentSession;

    TMap<FString, FCombatData>   CombatMap;
    TMap<FString, FMovementData> MovementMap;
    TArray<FPositionSample>      PositionSamples;

    TMap<FString, TWeakObjectPtr<APawn>> RegisteredPawns;

    // IDs dos pawns controlados pelo jogador humano (bIsPlayer = true)
    TSet<FString> PlayerControlledIds;

    TMap<FString, float> CrouchStartTimes;
    TMap<FString, float> CoverStartTimes;

    bool  bSessionActive   = false;
    float SessionStartTime = 0.f;

    FTimerHandle HeatmapTimerHandle;
    FTimerHandle HeartbeatTimerHandle;

    static constexpr float HeatmapSampleInterval = 2.f;
    static constexpr float HeartbeatInterval     = 5.f;

    void SamplePositions();
    void SendHeartbeat();

    FString BuildPayloadJSON() const;
    void SendToBackend(const FString& JsonPayload);
    void OnHTTPResponse(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bSuccess);

    FCombatData&   GetOrCreateCombat(const FString& PlayerId);
    FMovementData& GetOrCreateMovement(const FString& PlayerId);
    float GetSessionElapsed() const;
};