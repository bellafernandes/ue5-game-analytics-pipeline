// AnalyticsSubsystem.h
// Source/CoopGame/Analytics/AnalyticsSubsystem.h

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "AnalyticsTypes.h"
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
    //  Ciclo de sessão — chamar do GameMode ou GameInstance
    // -----------------------------------------------------------------

    /** Chama no início da partida (BeginPlay do GameMode). */
    UFUNCTION(BlueprintCallable, Category = "Analytics")
    void OnSessionStart(const FString& MapName, int32 NumPlayers);

    /**
     * Chama ao fim da partida — serializa e envia tudo.
     * @param Result  Resultado da sessão (Victory / Defeat / Abandoned).
     */
    UFUNCTION(BlueprintCallable, Category = "Analytics")
    void OnSessionEnd(ESessionResult Result);

    // -----------------------------------------------------------------
    //  Eventos de combate — chamar do ACoopCharacter ou do GAS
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
    //  Eventos de movimento — chamar do ACoopCharacter
    // -----------------------------------------------------------------

    UFUNCTION(BlueprintCallable, Category = "Analytics|Movement")
    void RecordSlide(const FString& PlayerId);

    UFUNCTION(BlueprintCallable, Category = "Analytics|Movement")
    void RecordCrouchStart(const FString& PlayerId);

    UFUNCTION(BlueprintCallable, Category = "Analytics|Movement")
    void RecordCrouchEnd(const FString& PlayerId);

    /**
     * Atualiza a distância percorrida com base na posição atual.
     * Chamar no Tick do personagem (pode ser a cada 0.1s com um timer
     * para não pesar no Tick principal).
     */
    UFUNCTION(BlueprintCallable, Category = "Analytics|Movement")
    void UpdatePosition(const FString& PlayerId, const FVector& CurrentLocation);

    // -----------------------------------------------------------------
    //  Heatmap — amostrado automaticamente por timer interno
    // -----------------------------------------------------------------

    /**
     * Registra o APawn de cada jogador para amostragem automática.
     * Chamar após o personagem ser criado (OnPossess no PlayerController).
     */
    UFUNCTION(BlueprintCallable, Category = "Analytics|Heatmap")
    void RegisterPlayerPawn(const FString& PlayerId, APawn* Pawn);

    UFUNCTION(BlueprintCallable, Category = "Analytics|Heatmap")
    void UnregisterPlayerPawn(const FString& PlayerId);

    // -----------------------------------------------------------------
    //  Acesso de leitura (para debug / HUD)
    // -----------------------------------------------------------------

    UFUNCTION(BlueprintPure, Category = "Analytics")
    FCombatData GetCombatData(const FString& PlayerId) const;

    UFUNCTION(BlueprintPure, Category = "Analytics")
    FMovementData GetMovementData(const FString& PlayerId) const;

    UFUNCTION(BlueprintPure, Category = "Analytics")
    FSessionData GetCurrentSession() const { return CurrentSession; }

private:

    // -----------------------------------------------------------------
    //  Estado interno
    // -----------------------------------------------------------------

    FSessionData CurrentSession;

    TMap<FString, FCombatData>   CombatMap;
    TMap<FString, FMovementData> MovementMap;
    TArray<FPositionSample>      PositionSamples;

    // Pawn vivo por PlayerId — usado pelo timer de heatmap
    TMap<FString, TWeakObjectPtr<APawn>> RegisteredPawns;

    // Momento em que o crouch começou, por jogador
    TMap<FString, float> CrouchStartTimes;

    bool bSessionActive = false;
    float SessionStartTime = 0.f;

    // -----------------------------------------------------------------
    //  Timers
    // -----------------------------------------------------------------

    FTimerHandle HeatmapTimerHandle;

    // Intervalo de amostragem de posição (segundos)
    static constexpr float HeatmapSampleInterval = 2.f;

    void SamplePositions();

    // -----------------------------------------------------------------
    //  Serialização e envio HTTP
    // -----------------------------------------------------------------

    FString BuildPayloadJSON() const;
    void SendToBackend(const FString& JsonPayload);
    void OnHTTPResponse(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bSuccess);

    // -----------------------------------------------------------------
    //  Helpers
    // -----------------------------------------------------------------

    FCombatData& GetOrCreateCombat(const FString& PlayerId);
    FMovementData& GetOrCreateMovement(const FString& PlayerId);
    float GetSessionElapsed() const;
};