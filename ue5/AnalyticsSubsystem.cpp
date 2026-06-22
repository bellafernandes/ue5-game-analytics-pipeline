// AnalyticsSubsystem.cpp
// Source/CoopGame/Analytics/AnalyticsSubsystem.cpp

#include "Analytics/AnalyticsSubsystem.h"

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

static const FString BackendURL      = TEXT("http://127.0.0.1:8000/session");
static const FString HeartbeatURL    = TEXT("http://127.0.0.1:8000/heartbeat");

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
    if (UWorld* World = GetWorld())
    {
        World->GetTimerManager().ClearTimer(HeatmapTimerHandle);
        World->GetTimerManager().ClearTimer(HeartbeatTimerHandle);
    }
    Super::Deinitialize();
}

// ============================================================
//  Ciclo de sessão
// ============================================================

void UAnalyticsSubsystem::OnSessionStart(const FString& MapName, int32 NumPlayers)
{
    CurrentSession = FSessionData();
    CombatMap.Empty();
    MovementMap.Empty();
    PositionSamples.Empty();
    RegisteredPawns.Empty();
    CrouchStartTimes.Empty();
    CoverStartTimes.Empty();
    PlayerControlledIds.Empty();

    CurrentSession.SessionId    = FGuid::NewGuid().ToString();
    CurrentSession.MapName      = MapName;
    CurrentSession.StartTimeISO = FDateTime::UtcNow().ToIso8601();
    CurrentSession.PlayerCount  = NumPlayers;

    bSessionActive   = true;
    SessionStartTime = GetWorld()->GetTimeSeconds();

    GetWorld()->GetTimerManager().SetTimer(
        HeatmapTimerHandle, this,
        &UAnalyticsSubsystem::SamplePositions,
        HeatmapSampleInterval, /*bLoop=*/ true);

    GetWorld()->GetTimerManager().SetTimer(
        HeartbeatTimerHandle, this,
        &UAnalyticsSubsystem::SendHeartbeat,
        HeartbeatInterval, /*bLoop=*/ true);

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

    GetWorld()->GetTimerManager().ClearTimer(HeatmapTimerHandle);
    GetWorld()->GetTimerManager().ClearTimer(HeartbeatTimerHandle);

    const float Now = GetWorld()->GetTimeSeconds();

    // Fecha crouches abertos
    for (auto& Pair : CrouchStartTimes)
    {
        GetOrCreateMovement(Pair.Key).TimeInCrouch += (Now - Pair.Value);
    }
    CrouchStartTimes.Empty();

    // Fecha covers abertos
    for (auto& Pair : CoverStartTimes)
    {
        GetOrCreateMovement(Pair.Key).TimeInCover += (Now - Pair.Value);
    }
    CoverStartTimes.Empty();

    CurrentSession.DurationSeconds = GetSessionElapsed();
    CurrentSession.Result          = Result;
    bSessionActive                 = false;

    const FString Json = BuildPayloadJSON();
    SendToBackend(Json);

    UE_LOG(LogTemp, Log, TEXT("AnalyticsSubsystem: session ended. Duration=%.1fs Samples=%d"),
        CurrentSession.DurationSeconds, PositionSamples.Num());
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
        GetOrCreateMovement(PlayerId).TimeInCrouch += (GetWorld()->GetTimeSeconds() - *StartTime);
        CrouchStartTimes.Remove(PlayerId);
    }
}

void UAnalyticsSubsystem::RecordCoverStart(const FString& PlayerId)
{
    if (!bSessionActive) return;
    GetOrCreateMovement(PlayerId).CoverCount++;
    CoverStartTimes.Add(PlayerId, GetWorld()->GetTimeSeconds());
}

void UAnalyticsSubsystem::RecordCoverEnd(const FString& PlayerId)
{
    if (!bSessionActive) return;
    if (float* StartTime = CoverStartTimes.Find(PlayerId))
    {
        GetOrCreateMovement(PlayerId).TimeInCover += (GetWorld()->GetTimeSeconds() - *StartTime);
        CoverStartTimes.Remove(PlayerId);
    }
}

void UAnalyticsSubsystem::UpdatePosition(const FString& PlayerId, const FVector& CurrentLocation)
{
    if (!bSessionActive) return;
    FMovementData& MD = GetOrCreateMovement(PlayerId);
    if (!MD.LastKnownLocation.IsZero())
    {
        MD.DistanceTraveled += FVector::Dist(MD.LastKnownLocation, CurrentLocation);
    }
    MD.LastKnownLocation = CurrentLocation;
}

// ============================================================
//  Heatmap
// ============================================================

void UAnalyticsSubsystem::RegisterPlayerPawn(const FString& PlayerId, APawn* Pawn, bool bIsPlayer)
{
    if (Pawn)
    {
        RegisteredPawns.Add(PlayerId, TWeakObjectPtr<APawn>(Pawn));
        if (bIsPlayer)
        {
            PlayerControlledIds.Add(PlayerId);
        }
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
        Sample.PlayerId    = Pair.Key;
        Sample.Location    = Pair.Value->GetActorLocation();
        Sample.SessionTime = Elapsed;
        Sample.bIsPlayer   = PlayerControlledIds.Contains(Pair.Key);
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
//  Serialização JSON — payload final
// ============================================================

FString UAnalyticsSubsystem::BuildPayloadJSON() const
{
    TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();

    // Session
    TSharedPtr<FJsonObject> SessionObj = MakeShared<FJsonObject>();
    SessionObj->SetStringField(TEXT("session_id"),   CurrentSession.SessionId);
    SessionObj->SetStringField(TEXT("map_name"),     CurrentSession.MapName);
    SessionObj->SetStringField(TEXT("start_time"),   CurrentSession.StartTimeISO);
    SessionObj->SetNumberField(TEXT("duration_s"),   CurrentSession.DurationSeconds);
    SessionObj->SetNumberField(TEXT("player_count"), CurrentSession.PlayerCount);
    SessionObj->SetStringField(TEXT("result"),       UEnum::GetValueAsString(CurrentSession.Result));
    Root->SetObjectField(TEXT("session"), SessionObj);

    // Combat
    TSharedPtr<FJsonObject> CombatObj = MakeShared<FJsonObject>();
    for (const auto& Pair : CombatMap)
    {
        TSharedPtr<FJsonObject> PCD = MakeShared<FJsonObject>();
        PCD->SetNumberField(TEXT("kills"),        Pair.Value.Kills);
        PCD->SetNumberField(TEXT("deaths"),       Pair.Value.Deaths);
        PCD->SetNumberField(TEXT("headshots"),    Pair.Value.Headshots);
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

    // Movement — inclui cover
    TSharedPtr<FJsonObject> MovObj = MakeShared<FJsonObject>();
    for (const auto& Pair : MovementMap)
    {
        TSharedPtr<FJsonObject> PMD = MakeShared<FJsonObject>();
        PMD->SetNumberField(TEXT("distance_cm"),    Pair.Value.DistanceTraveled);
        PMD->SetNumberField(TEXT("slide_count"),    Pair.Value.SlideCount);
        PMD->SetNumberField(TEXT("crouch_count"),   Pair.Value.CrouchCount);
        PMD->SetNumberField(TEXT("time_in_crouch"), Pair.Value.TimeInCrouch);
        PMD->SetNumberField(TEXT("cover_count"),    Pair.Value.CoverCount);
        PMD->SetNumberField(TEXT("time_in_cover"),  Pair.Value.TimeInCover);
        MovObj->SetObjectField(Pair.Key, PMD);
    }
    Root->SetObjectField(TEXT("movement"), MovObj);

    // Position samples
    TArray<TSharedPtr<FJsonValue>> SamplesArr;
    for (const FPositionSample& S : PositionSamples)
    {
        TSharedPtr<FJsonObject> SO = MakeShared<FJsonObject>();
        SO->SetStringField(TEXT("player_id"),    S.PlayerId);
        SO->SetNumberField(TEXT("x"),            S.Location.X);
        SO->SetNumberField(TEXT("y"),            S.Location.Y);
        SO->SetNumberField(TEXT("z"),            S.Location.Z);
        SO->SetNumberField(TEXT("session_time"), S.SessionTime);
        SO->SetBoolField(TEXT("is_player"),      S.bIsPlayer);
        SamplesArr.Add(MakeShared<FJsonValueObject>(SO));
    }
    Root->SetArrayField(TEXT("position_samples"), SamplesArr);

    FString Output;
    TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Output);
    FJsonSerializer::Serialize(Root.ToSharedRef(), Writer);
    return Output;
}

// ============================================================
//  Heartbeat — enviado a cada 5s com breakdown completo
// ============================================================

void UAnalyticsSubsystem::SendHeartbeat()
{
    if (!bSessionActive) return;

    TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
    Root->SetStringField(TEXT("session_id"), CurrentSession.SessionId);
    Root->SetStringField(TEXT("map_name"),   CurrentSession.MapName);
    Root->SetNumberField(TEXT("elapsed_s"),  GetSessionElapsed());

    // Combat array — inclui last_death_location para ícones ao vivo
    TArray<TSharedPtr<FJsonValue>> CombatArr;
    for (auto& Pair : CombatMap)
    {
        TSharedPtr<FJsonObject> C = MakeShared<FJsonObject>();
        C->SetStringField(TEXT("player_id"),   Pair.Key);
        C->SetNumberField(TEXT("kills"),        Pair.Value.Kills);
        C->SetNumberField(TEXT("deaths"),       Pair.Value.Deaths);
        C->SetNumberField(TEXT("headshots"),    Pair.Value.Headshots);
        C->SetNumberField(TEXT("damage_dealt"), Pair.Value.DamageDealt);
        C->SetNumberField(TEXT("damage_taken"), Pair.Value.DamageTaken);
        // Posição da última morte — usada pelo dashboard para ícones ao vivo
        TArray<TSharedPtr<FJsonValue>> DeathLoc;
        DeathLoc.Add(MakeShared<FJsonValueNumber>(Pair.Value.LastDeathLocation.X));
        DeathLoc.Add(MakeShared<FJsonValueNumber>(Pair.Value.LastDeathLocation.Y));
        DeathLoc.Add(MakeShared<FJsonValueNumber>(Pair.Value.LastDeathLocation.Z));
        C->SetArrayField(TEXT("last_death_location"), DeathLoc);
        CombatArr.Add(MakeShared<FJsonValueObject>(C));
    }
    Root->SetArrayField(TEXT("combat"), CombatArr);

    // Movement array — inclui cover
    TArray<TSharedPtr<FJsonValue>> MovArr;
    for (auto& Pair : MovementMap)
    {
        TSharedPtr<FJsonObject> M = MakeShared<FJsonObject>();
        M->SetStringField(TEXT("player_id"),    Pair.Key);
        M->SetNumberField(TEXT("distance_cm"),  Pair.Value.DistanceTraveled);
        M->SetNumberField(TEXT("slide_count"),  Pair.Value.SlideCount);
        M->SetNumberField(TEXT("crouch_count"), Pair.Value.CrouchCount);
        M->SetNumberField(TEXT("cover_count"),  Pair.Value.CoverCount);
        MovArr.Add(MakeShared<FJsonValueObject>(M));
    }
    Root->SetArrayField(TEXT("movement"), MovArr);

    // Position samples
    TArray<TSharedPtr<FJsonValue>> PosArr;
    for (const FPositionSample& S : PositionSamples)
    {
        TSharedPtr<FJsonObject> P = MakeShared<FJsonObject>();
        P->SetStringField(TEXT("player_id"),    S.PlayerId);
        P->SetNumberField(TEXT("x"),            S.Location.X);
        P->SetNumberField(TEXT("y"),            S.Location.Y);
        P->SetNumberField(TEXT("z"),            S.Location.Z);
        P->SetNumberField(TEXT("session_time"), S.SessionTime);
        P->SetBoolField(TEXT("is_player"),      S.bIsPlayer);
        PosArr.Add(MakeShared<FJsonValueObject>(P));
    }
    Root->SetArrayField(TEXT("position_samples"), PosArr);

    FString Output;
    TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Output);
    FJsonSerializer::Serialize(Root.ToSharedRef(), Writer);

    TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request =
        FHttpModule::Get().CreateRequest();
    Request->SetURL(HeartbeatURL);
    Request->SetVerb(TEXT("POST"));
    Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
    Request->SetContentAsString(Output);
    Request->ProcessRequest();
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
    UE_LOG(LogTemp, Log, TEXT("AnalyticsSubsystem: payload sent (%d bytes)."), JsonPayload.Len());
}

void UAnalyticsSubsystem::OnHTTPResponse(
    FHttpRequestPtr Request, FHttpResponsePtr Response, bool bSuccess)
{
    if (bSuccess && Response.IsValid())
        UE_LOG(LogTemp, Log, TEXT("AnalyticsSubsystem: backend responded %d."), Response->GetResponseCode());
    else
        UE_LOG(LogTemp, Warning, TEXT("AnalyticsSubsystem: failed to reach backend. Is it running?"));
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
        return World->GetTimeSeconds() - SessionStartTime;
    return 0.f;
}