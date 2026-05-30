// AnalyticsSubsystem.cpp
// Source/CoopGame/Analytics/AnalyticsSubsystem.cpp

#include "AnalyticsSubsystem.h"

#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Misc/DateTime.h"
#include "Misc/Guid.h"
#include "GameFramework/Pawn.h"
#include "Engine/World.h"
#include "TimerManager.h"

// URL do backend local — troque a porta se necessário
static const FString BackendURL = TEXT("http://127.0.0.1:8000/session");

// ============================================================
//  USubsystem interface
// ============================================================

void UAnalyticsSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    UE_LOG(LogTemp, Log, TEXT("AnalyticsSubsystem: initialized."));
}

void UAnalyticsSubsystem::Deinitialize()
{
    // Garante que o timer é limpo se o subsystem for destruído durante sessão
    if (UWorld* World = GetWorld())
    {
        World->GetTimerManager().ClearTimer(HeatmapTimerHandle);
    }
    Super::Deinitialize();
}

// ============================================================
//  Ciclo de sessão
// ============================================================

void UAnalyticsSubsystem::OnSessionStart(const FString& MapName, int32 NumPlayers)
{
    // Reseta tudo
    CurrentSession = FSessionData();
    CombatMap.Empty();
    MovementMap.Empty();
    PositionSamples.Empty();
    RegisteredPawns.Empty();
    CrouchStartTimes.Empty();

    // Preenche sessão
    CurrentSession.SessionId = FGuid::NewGuid().ToString();
    CurrentSession.MapName = MapName;
    CurrentSession.StartTimeISO = FDateTime::UtcNow().ToIso8601();
    CurrentSession.PlayerCount = NumPlayers;

    bSessionActive = true;
    SessionStartTime = GetWorld()->GetTimeSeconds();

    // Inicia timer de heatmap
    GetWorld()->GetTimerManager().SetTimer(
        HeatmapTimerHandle,
        this,
        &UAnalyticsSubsystem::SamplePositions,
        HeatmapSampleInterval,
        /*bLoop=*/ true
    );

    UE_LOG(LogTemp, Log, TEXT("AnalyticsSubsystem: session started [%s] on %s"),
        *CurrentSession.SessionId, *MapName);
}

void UAnalyticsSubsystem::OnSessionEnd(ESessionResult Result)
{
    if (!bSessionActive)
    {
        UE_LOG(LogTemp, Warning, TEXT("AnalyticsSubsystem: OnSessionEnd called but no session active."));
        return;
    }

    // Para o heatmap
    GetWorld()->GetTimerManager().ClearTimer(HeatmapTimerHandle);

    // Fecha crouches ainda abertos
    const float Now = GetWorld()->GetTimeSeconds();
    for (auto& Pair : CrouchStartTimes)
    {
        FMovementData& MD = GetOrCreateMovement(Pair.Key);
        MD.TimeInCrouch += (Now - Pair.Value);
    }
    CrouchStartTimes.Empty();

    // Finaliza sessão
    CurrentSession.DurationSeconds = GetSessionElapsed();
    CurrentSession.Result = Result;
    bSessionActive = false;

    // Serializa e envia
    const FString Json = BuildPayloadJSON();
    SendToBackend(Json);

    UE_LOG(LogTemp, Log, TEXT("AnalyticsSubsystem: session ended. Duration=%.1fs Result=%d Samples=%d"),
        CurrentSession.DurationSeconds, (int32)Result, PositionSamples.Num());
}

// ============================================================
//  Eventos de combate
// ============================================================

void UAnalyticsSubsystem::RecordKill(const FString& KillerId, bool bHeadshot)
{
    if (!bSessionActive) return;

    FCombatData& CD = GetOrCreateCombat(KillerId);
    CD.Kills++;
    if (bHeadshot) CD.Headshots++;
}

void UAnalyticsSubsystem::RecordDeath(const FString& PlayerId, const FVector& DeathLocation)
{
    if (!bSessionActive) return;

    FCombatData& CD = GetOrCreateCombat(PlayerId);
    CD.Deaths++;
    CD.LastDeathLocation = DeathLocation;
}

void UAnalyticsSubsystem::RecordDamageDealt(const FString& AttackerId, float Amount)
{
    if (!bSessionActive) return;
    GetOrCreateCombat(AttackerId).DamageDealt += Amount;
}

void UAnalyticsSubsystem::RecordDamageTaken(const FString& VictimId, float Amount)
{
    if (!bSessionActive) return;
    GetOrCreateCombat(VictimId).DamageTaken += Amount;
}

// ============================================================
//  Eventos de movimento
// ============================================================

void UAnalyticsSubsystem::RecordSlide(const FString& PlayerId)
{
    if (!bSessionActive) return;
    GetOrCreateMovement(PlayerId).SlideCount++;
}

void UAnalyticsSubsystem::RecordCrouchStart(const FString& PlayerId)
{
    if (!bSessionActive) return;

    GetOrCreateMovement(PlayerId).CrouchCount++;
    CrouchStartTimes.Add(PlayerId, GetWorld()->GetTimeSeconds());
}

void UAnalyticsSubsystem::RecordCrouchEnd(const FString& PlayerId)
{
    if (!bSessionActive) return;

    if (float* StartTime = CrouchStartTimes.Find(PlayerId))
    {
        FMovementData& MD = GetOrCreateMovement(PlayerId);
        MD.TimeInCrouch += (GetWorld()->GetTimeSeconds() - *StartTime);
        CrouchStartTimes.Remove(PlayerId);
    }
}

void UAnalyticsSubsystem::UpdatePosition(const FString& PlayerId, const FVector& CurrentLocation)
{
    if (!bSessionActive) return;

    FMovementData& MD = GetOrCreateMovement(PlayerId);

    // Na primeira chamada LastKnownLocation é zero — ignora o delta espúrio
    if (!MD.LastKnownLocation.IsZero())
    {
        MD.DistanceTraveled += FVector::Dist(MD.LastKnownLocation, CurrentLocation);
    }

    MD.LastKnownLocation = CurrentLocation;
}

// ============================================================
//  Heatmap
// ============================================================

void UAnalyticsSubsystem::RegisterPlayerPawn(const FString& PlayerId, APawn* Pawn)
{
    if (Pawn)
    {
        RegisteredPawns.Add(PlayerId, TWeakObjectPtr<APawn>(Pawn));
    }
}

void UAnalyticsSubsystem::UnregisterPlayerPawn(const FString& PlayerId)
{
    RegisteredPawns.Remove(PlayerId);
}

void UAnalyticsSubsystem::SamplePositions()
{
    const float Elapsed = GetSessionElapsed();

    for (auto& Pair : RegisteredPawns)
    {
        if (!Pair.Value.IsValid()) continue;

        FPositionSample Sample;
        Sample.PlayerId = Pair.Key;
        Sample.Location = Pair.Value->GetActorLocation();
        Sample.SessionTime = Elapsed;

        PositionSamples.Add(Sample);
    }
}

// ============================================================
//  Leitura
// ============================================================

FCombatData UAnalyticsSubsystem::GetCombatData(const FString& PlayerId) const
{
    const FCombatData* Found = CombatMap.Find(PlayerId);
    return Found ? *Found : FCombatData();
}

FMovementData UAnalyticsSubsystem::GetMovementData(const FString& PlayerId) const
{
    const FMovementData* Found = MovementMap.Find(PlayerId);
    return Found ? *Found : FMovementData();
}

// ============================================================
//  Serialização JSON
// ============================================================

FString UAnalyticsSubsystem::BuildPayloadJSON() const
{
    TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();

    // -- Session --
    TSharedPtr<FJsonObject> SessionObj = MakeShared<FJsonObject>();
    SessionObj->SetStringField(TEXT("session_id"), CurrentSession.SessionId);
    SessionObj->SetStringField(TEXT("map_name"), CurrentSession.MapName);
    SessionObj->SetStringField(TEXT("start_time"), CurrentSession.StartTimeISO);
    SessionObj->SetNumberField(TEXT("duration_s"), CurrentSession.DurationSeconds);
    SessionObj->SetNumberField(TEXT("player_count"), CurrentSession.PlayerCount);
    SessionObj->SetStringField(TEXT("result"), UEnum::GetValueAsString(CurrentSession.Result));
    Root->SetObjectField(TEXT("session"), SessionObj);

    // -- Combat --
    TSharedPtr<FJsonObject> CombatObj = MakeShared<FJsonObject>();
    for (const auto& Pair : CombatMap)
    {
        TSharedPtr<FJsonObject> PCD = MakeShared<FJsonObject>();
        PCD->SetNumberField(TEXT("kills"), Pair.Value.Kills);
        PCD->SetNumberField(TEXT("deaths"), Pair.Value.Deaths);
        PCD->SetNumberField(TEXT("headshots"), Pair.Value.Headshots);
        PCD->SetNumberField(TEXT("damage_dealt"), Pair.Value.DamageDealt);
        PCD->SetNumberField(TEXT("damage_taken"), Pair.Value.DamageTaken);

        TArray<TSharedPtr<FJsonValue>> DeathLoc;
        DeathLoc.Add(MakeShared<FJsonValueNumber>(Pair.Value.LastDeathLocation.X));
        DeathLoc.Add(MakeShared<FJsonValueNumber>(Pair.Value.LastDeathLocation.Y));
        DeathLoc.Add(MakeShared<FJsonValueNumber>(Pair.Value.LastDeathLocation.Z));
        PCD->SetArrayField(TEXT("last_death_location"), DeathLoc);

        CombatObj->SetObjectField(Pair.Key, PCD);
    }
    Root->SetObjectField(TEXT("combat"), CombatObj);

    // -- Movement --
    TSharedPtr<FJsonObject> MovObj = MakeShared<FJsonObject>();
    for (const auto& Pair : MovementMap)
    {
        TSharedPtr<FJsonObject> PMD = MakeShared<FJsonObject>();
        PMD->SetNumberField(TEXT("distance_cm"), Pair.Value.DistanceTraveled);
        PMD->SetNumberField(TEXT("slide_count"), Pair.Value.SlideCount);
        PMD->SetNumberField(TEXT("crouch_count"), Pair.Value.CrouchCount);
        PMD->SetNumberField(TEXT("time_in_crouch"), Pair.Value.TimeInCrouch);
        MovObj->SetObjectField(Pair.Key, PMD);
    }
    Root->SetObjectField(TEXT("movement"), MovObj);

    // -- Position samples --
    TArray<TSharedPtr<FJsonValue>> SamplesArr;
    for (const FPositionSample& S : PositionSamples)
    {
        TSharedPtr<FJsonObject> SO = MakeShared<FJsonObject>();
        SO->SetStringField(TEXT("player_id"), S.PlayerId);
        SO->SetNumberField(TEXT("x"), S.Location.X);
        SO->SetNumberField(TEXT("y"), S.Location.Y);
        SO->SetNumberField(TEXT("z"), S.Location.Z);
        SO->SetNumberField(TEXT("session_time"), S.SessionTime);
        SamplesArr.Add(MakeShared<FJsonValueObject>(SO));
    }
    Root->SetArrayField(TEXT("position_samples"), SamplesArr);

    // Serializa
    FString Output;
    TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Output);
    FJsonSerializer::Serialize(Root.ToSharedRef(), Writer);
    return Output;
}

// ============================================================
//  HTTP
// ============================================================

void UAnalyticsSubsystem::SendToBackend(const FString& JsonPayload)
{
    TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request =
        FHttpModule::Get().CreateRequest();

    Request->SetURL(BackendURL);
    Request->SetVerb(TEXT("POST"));
    Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
    Request->SetContentAsString(JsonPayload);
    Request->OnProcessRequestComplete().BindUObject(
        this, &UAnalyticsSubsystem::OnHTTPResponse);

    Request->ProcessRequest();

    UE_LOG(LogTemp, Log, TEXT("AnalyticsSubsystem: payload sent (%d bytes)."),
        JsonPayload.Len());
}

void UAnalyticsSubsystem::OnHTTPResponse(
    FHttpRequestPtr Request, FHttpResponsePtr Response, bool bSuccess)
{
    if (bSuccess && Response.IsValid())
    {
        UE_LOG(LogTemp, Log, TEXT("AnalyticsSubsystem: backend responded %d."),
            Response->GetResponseCode());
    }
    else
    {
        UE_LOG(LogTemp, Warning,
            TEXT("AnalyticsSubsystem: failed to reach backend. Is it running?"));
    }
}

// ============================================================
//  Helpers
// ============================================================

FCombatData& UAnalyticsSubsystem::GetOrCreateCombat(const FString& PlayerId)
{
    return CombatMap.FindOrAdd(PlayerId);
}

FMovementData& UAnalyticsSubsystem::GetOrCreateMovement(const FString& PlayerId)
{
    return MovementMap.FindOrAdd(PlayerId);
}

float UAnalyticsSubsystem::GetSessionElapsed() const
{
    if (UWorld* World = GetWorld())
    {
        return World->GetTimeSeconds() - SessionStartTime;
    }
    return 0.f;
}