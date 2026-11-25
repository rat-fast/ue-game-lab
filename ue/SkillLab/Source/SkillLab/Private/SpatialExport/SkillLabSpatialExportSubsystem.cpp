#include "SkillLabSpatialExportSubsystem.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/DateTime.h"
#include "Misc/EngineVersion.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/SkeletalMesh.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "UnrealClient.h"
#include "SkillLabSkillRuntimeComponent.h"
#include "SkillLabSkillDefinitionProvider.h"
#include "SkillLabSkillObservation.h"
#include "SkillLabSkillTypes.h"
#include "SkillLabSkillAnimationComponent.h"
#include "SkillLabSkillFeedbackActor.h"
#include "SkillLabFireballProjectile.h"
#include "../../SkillLabCharacter.h"
#include "Components/CapsuleComponent.h"
#include "CollisionShape.h"

#include "SkillLabSpatialExportJson.h"
using namespace SkillLabSpatialExport;

void USkillLabSpatialExportSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	const bool bTransientWorld = !GetWorld() || GetWorld()->GetPathName().Contains(TEXT("/Temp/")) || GetWorld()->GetMapName().Contains(TEXT("Untitled"));
	UE_LOG(LogTemp, Warning, TEXT("[SpatialExport] Initialize world=%s map=%s world_type=%d transient=%s commandline=%s"), GetWorld() ? *GetWorld()->GetPathName() : TEXT("<null>"), GetWorld() ? *GetWorld()->GetMapName() : TEXT("<null>"), GetWorld() ? static_cast<int32>(GetWorld()->WorldType) : -1, bTransientWorld ? TEXT("true") : TEXT("false"), FCommandLine::Get());
	if (!bTransientWorld
		&& FParse::Value(FCommandLine::Get(), TEXT("SkillLabSpatialExportMode="), Mode))
	{
		FString IPCMode;
		FParse::Value(FCommandLine::Get(), TEXT("SkillLabSpatialExportIPC="), IPCMode);
		bCaptureIPC = Mode == TEXT("capture") && IPCMode == TEXT("skill_capture_v1");
		UE_LOG(LogTemp, Warning, TEXT("[SpatialExport] mode=%s ipc_mode=%s capture_ipc=%s"), *Mode, *IPCMode, bCaptureIPC ? TEXT("true") : TEXT("false"));
		if (bCaptureIPC)
		{
			FParse::Value(FCommandLine::Get(), TEXT("SkillLabSpatialExportExperiment="), CaptureExperimentMode);
			if (CaptureExperimentMode != TEXT("A") && CaptureExperimentMode != TEXT("B")
				&& CaptureExperimentMode != TEXT("C") && CaptureExperimentMode != TEXT("C-paced"))
			{
				Fail(FString::Printf(TEXT("invalid Capture experiment mode: %s"), *CaptureExperimentMode));
				return;
			}
			if (CaptureExperimentMode.StartsWith(TEXT("C")))
			{
				FApp::SetFixedDeltaTime(1.0 / 30.0);
				FApp::SetUseFixedTimeStep(true);
				if (CaptureExperimentMode == TEXT("C-paced") && GEngine)
				{
					GEngine->bUseFixedFrameRate = true;
					GEngine->FixedFrameRate = 30.0f;
				}
				bCaptureFixedStepApplied = true;
			}
			UE_LOG(LogTemp, Warning, TEXT("[SpatialExport] experiment=%s fixed_step=%s fixed_dt=%.9f paced=%s"), *CaptureExperimentMode,
				bCaptureFixedStepApplied ? TEXT("true") : TEXT("false"), FApp::GetFixedDeltaTime(),
				GEngine && GEngine->bUseFixedFrameRate ? TEXT("true") : TEXT("false"));
		}
		if (!bCaptureIPC)
		{
			FParse::Value(FCommandLine::Get(), TEXT("SkillLabSpatialExportRequest="), RequestPath);
			FParse::Value(FCommandLine::Get(), TEXT("SkillLabSpatialExportOutput="), OutputDirectory);
		}
		State = EState::WaitingWorld;
		int64 LaunchStartUnixMs = 0;
		FString LaunchStartText;
		if (FParse::Value(FCommandLine::Get(), TEXT("SkillLabSpatialExportStartUnixMs="), LaunchStartText))
			LaunchStartUnixMs = FCString::Atoi64(*LaunchStartText);
		const FDateTime UtcNowValue = FDateTime::UtcNow();
		const int64 NowUnixMs = UtcNowValue.ToUnixTimestamp() * 1000 + UtcNowValue.GetMillisecond();
		if (LaunchStartUnixMs <= 0) LaunchStartUnixMs = NowUnixMs;
		const double ElapsedBeforeSubsystem = FMath::Max(0.0, (NowUnixMs - LaunchStartUnixMs) / 1000.0);
		SessionStartWall = FPlatformTime::Seconds() - ElapsedBeforeSubsystem;
		SessionStartedAt = (FDateTime::FromUnixTimestamp(LaunchStartUnixMs / 1000)
			+ FTimespan::FromMilliseconds(LaunchStartUnixMs % 1000)).ToIso8601();
		FParse::Value(FCommandLine::Get(), TEXT("SkillLabSpatialExportRunId="), RunId);
		if (bCaptureIPC)
		{
			StartCaptureIPCReader();
			SetPhase(TEXT("waiting_for_capture_request"));
		}
		else
		{
			SetPhase(TEXT("request_loading"));
			if (!LoadRequest()) Fail(LastError);
			else SetPhase(TEXT("waiting_for_world"));
		}
	}
}

void USkillLabSpatialExportSubsystem::Deinitialize()
{
	StopCaptureIPCReader();
	if (Runtime.IsValid() && SkillEventHandle.IsValid()) Runtime->OnNativeSkillEvent.Remove(SkillEventHandle);
	if (ProjectileHandle.IsValid()) FSkillLabSkillObservationBus::OnProjectileObserved().Remove(ProjectileHandle);
	if (FeedbackHandle.IsValid()) FSkillLabFeedbackObservationBus::OnObserved().Remove(FeedbackHandle);
	FWorldDelegates::OnWorldTickEnd.Remove(WorldTickHandle);
	FWorldDelegates::OnWorldTickStart.Remove(WorldTickStartHandle);
	if (AnimationComponent.IsValid() && AnimationNotifyHandle.IsValid()) AnimationComponent->OnNotifyObserved.Remove(AnimationNotifyHandle);
	ReleaseCaptureResources();
	Super::Deinitialize();
}

void USkillLabSpatialExportSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	UE_LOG(LogTemp, Warning, TEXT("[SpatialExport] OnWorldBeginPlay state=%d request_received=%s deadline=%.3f"), static_cast<int32>(State), bCaptureIPCRequestReceived ? TEXT("true") : TEXT("false"), RunDeadlineWallTime);
	if (State == EState::WaitingWorld && RunDeadlineWallTime > 0.0 && FPlatformTime::Seconds() >= RunDeadlineWallTime)
	{
		Fail(TEXT("UE total wall-clock budget reached while waiting for World BeginPlay"));
		return;
	}
	if (State != EState::Disabled)
	{
		WorldTickStartHandle = FWorldDelegates::OnWorldTickStart.AddLambda([this](UWorld* World, ELevelTick, const float InputDelta)
		{
			if (World != GetWorld() || !bCaptureIPC || !IsTickable()) return;
			FCaptureWorldTickBenchmarkRecord Record;
			Record.StepId = ++CaptureWorldStepId;
			Record.GameFrame = GFrameCounter;
			Record.StartWall = FPlatformTime::Seconds();
			Record.StartSim = World->GetTimeSeconds();
			Record.InputDelta = InputDelta;
			Record.AppDelta = FApp::GetDeltaTime();
			if (CapturePreviousWorldTickWall > 0.0) Record.StartToStartWall = Record.StartWall - CapturePreviousWorldTickWall;
			CapturePreviousWorldTickWall = Record.StartWall;
			CapturePreviousWorldTickSim = Record.StartSim;
			CaptureWorldTickTrace.Add(Record);
		});
		WorldTickHandle = FWorldDelegates::OnWorldTickEnd.AddLambda([this](UWorld* World, ELevelTick, float)
		{
			if (World != GetWorld() || !IsTickable()) return;
			if (bCaptureIPC && !CaptureWorldTickTrace.IsEmpty())
			{
				FCaptureWorldTickBenchmarkRecord& Record = CaptureWorldTickTrace.Last();
				Record.EndWall = FPlatformTime::Seconds();
				Record.EndSim = World->GetTimeSeconds();
			}
			const double CaptureTickStartWall = bCaptureIPC && !CaptureWorldTickTrace.IsEmpty()
				? CaptureWorldTickTrace.Last().StartWall : 0.0;
			if (bCaptureIPC && !CapturePendingAnchors.IsEmpty()) FlushCapturePendingAnchors();
			AdvanceSession();
			if (bCaptureIPC && !CapturePendingAnchors.IsEmpty()) FlushCapturePendingAnchors();
			if (bCaptureIPC && CaptureExperimentMode == TEXT("C-paced") && CaptureTickStartWall > 0.0)
			{
				const double RemainingPacingSeconds = (1.0 / 30.0) - (FPlatformTime::Seconds() - CaptureTickStartWall);
				if (RemainingPacingSeconds > 0.0)
				{
					FPlatformProcess::SleepNoStats(static_cast<float>(RemainingPacingSeconds));
				}
			}
		});
	}
	if (State == EState::WaitingWorld && bCaptureIPCRequestReceived) { State = EState::Warmup; SetPhase(TEXT("warmup")); }
}

bool USkillLabSpatialExportSubsystem::IsTickable() const
{
	return State != EState::Disabled && State != EState::Finished;
}

TStatId USkillLabSpatialExportSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(USkillLabSpatialExportSubsystem, STATGROUP_Tickables);
}

bool USkillLabSpatialExportSubsystem::LoadRequest()
{
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *RequestPath)) { LastError = FString::Printf(TEXT("request file missing: %s"), *RequestPath); return false; }
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Request) || !Request.IsValid())
	{ LastError = TEXT("request JSON is invalid"); return false; }
	Request->TryGetNumberField(TEXT("warmup_seconds"), WarmupSeconds);
	Request->TryGetNumberField(TEXT("pre_request_seconds"), PreRequestSeconds);
	Request->TryGetNumberField(TEXT("duration_seconds"), DurationSeconds);
	Request->TryGetNumberField(TEXT("timeout_seconds"), TimeoutSeconds);
	bTestMode = Request->HasField(TEXT("test_intent"));
	const TSharedPtr<FJsonObject>* Policy = nullptr;
	if (bTestMode)
	{
		double TargetCount = 0.0;
		double PolicyTimeout = 0.0;
		if (!Request->TryGetObjectField(TEXT("effective_test_policy"), Policy) || !Policy || !Policy->IsValid()
			|| !(*Policy)->TryGetStringField(TEXT("target_category"), TestTargetCategory)
			|| !(*Policy)->TryGetNumberField(TEXT("target_count"), TargetCount)
			|| !(*Policy)->TryGetNumberField(TEXT("post_cast_seconds"), PostCastSeconds)
			|| !(*Policy)->TryGetNumberField(TEXT("max_run_seconds"), PolicyTimeout)
			|| !Request->TryGetNumberField(TEXT("timeout_seconds"), TimeoutSeconds))
		{ LastError = TEXT("test request has an invalid effective_test_policy"); return false; }
		if ((TestTargetCategory != TEXT("unit") && TestTargetCategory != TEXT("ground")
			&& TestTargetCategory != TEXT("self") && TestTargetCategory != TEXT("direction"))
			|| !FMath::IsFinite(TargetCount) || TargetCount < 1.0 || TargetCount > MAX_int32
			|| FMath::FloorToDouble(TargetCount) != TargetCount || !FMath::IsFinite(PostCastSeconds) || PostCastSeconds < 0.0
			|| !FMath::IsFinite(TimeoutSeconds) || TimeoutSeconds <= 0.0 || !FMath::IsNearlyEqual(PolicyTimeout, TimeoutSeconds, 0.001))
		{ LastError = TEXT("effective_test_policy target category, count, or observation duration is invalid"); return false; }
		TestTargetCount = static_cast<int32>(TargetCount);
		const double KnownBudget = WarmupSeconds + PreRequestSeconds + PostCastSeconds;
		const double RemainingBudget = FMath::Max(0.0, TimeoutSeconds - KnownBudget);
		const double FinalizationReserve = FMath::Min(5.0, RemainingBudget * 0.5);
		RunDeadlineWallTime = SessionStartWall + TimeoutSeconds - FinalizationReserve;
	}
	else RunDeadlineWallTime = SessionStartWall + TimeoutSeconds;
	double SampleHz = 30.0;
	Request->TryGetNumberField(TEXT("sample_hz"), SampleHz);
	if (SampleHz > 0.0) SampleInterval = 1.0 / SampleHz;
	// Capture IPC owns a fixed 30 Hz observation cadence for event windows. The
	// legacy inspect/capture path keeps its request-configured sampling interval.
	if (bCaptureIPC) SampleInterval = 1.0 / 30.0;
	Request->TryGetStringField(TEXT("run_id"), RunId);
	return true;
}

void USkillLabSpatialExportSubsystem::Tick(float DeltaTime)
{
	if (State == EState::Disabled || State == EState::Finished) return;
	if (bCaptureIPC)
	{
		PollCaptureIPC();
		if (!bCaptureIPCRequestReceived) return;
	}
	if (FPlatformTime::Seconds() >= RunDeadlineWallTime)
	{
		if (Mode == TEXT("capture") && (State == EState::PreRequest || State == EState::Capturing || State == EState::PostCastObservation)
			&& Caster.IsValid()) CaptureSample();
		Fail(FString::Printf(TEXT("UE total wall-clock budget reached during %s"), *CurrentPhase));
		return;
	}
	// 会话在 World tick 末尾推进，等待原 Actor/动画更新完成。
}

void USkillLabSpatialExportSubsystem::AdvanceSession()
{
	UE_LOG(LogTemp, VeryVerbose, TEXT("[SpatialExport] AdvanceSession state=%d request=%s caster=%s runtime=%s"), static_cast<int32>(State), bCaptureIPCRequestReceived ? TEXT("true") : TEXT("false"), Caster.IsValid() ? TEXT("true") : TEXT("false"), Runtime.IsValid() ? TEXT("true") : TEXT("false"));
	if (bCaptureIPC && !bCaptureIPCRequestReceived) return;
	if (bCaptureIPC && CaptureWorldTickBenchmarkLogsRemaining > 0)
	{
		const double WallNow = FPlatformTime::Seconds();
		const double SimNow = GetWorld()->GetTimeSeconds();
		if (CapturePreviousWorldTickWall > 0.0)
			UE_LOG(LogTemp, Warning, TEXT("[SpatialExport] benchmark world_tick thread=GameThread wall=%.6f sim=%.6f wall_dt=%.6f sim_dt=%.6f state=%d"), WallNow - SessionStartWall, SimNow, WallNow - CapturePreviousWorldTickWall, SimNow - CapturePreviousWorldTickSim, static_cast<int32>(State));
		CapturePreviousWorldTickWall = WallNow;
		CapturePreviousWorldTickSim = SimNow;
		--CaptureWorldTickBenchmarkLogsRemaining;
	}
	if (bCaptureIPC && State == EState::WaitingWorld && GetWorld() && GetWorld()->HasBegunPlay())
	{
		State = EState::Warmup;
		SetPhase(TEXT("warmup"));
	}
	if (State == EState::Warmup)
	{
		ResolveActorsAndRuntime();
		if (State == EState::Finished) return;
		if (!Runtime.IsValid() || !Runtime->IsInitialized()) return;
		if (bCaptureIPC && !bCaptureIdentitySent)
		{
			SendCaptureIdentityReady();
			return;
		}
		if (bCaptureIPC && !bCaptureOutputDirectoryReady) return;
		if (!bRuntimeReadyObserved)
		{
			bRuntimeReadyObserved = true;
			WarmupStartWorldTime = GetWorld()->GetTimeSeconds();
		}
		if (GetWorld()->GetTimeSeconds() - WarmupStartWorldTime < WarmupSeconds) return;
		SetPhase(TEXT("configuration"));
		if (!bCaptureIPC)
		{
			WriteConfigurationAndReferences();
			if (bConfigurationWriteFailed) { Fail(TEXT("failed to write configuration or references")); return; }
		}
		if (Mode == TEXT("inspect")) { Finish(true); return; }
		State = EState::PreRequest;
		SetPhase(TEXT("pre_request_sampling"));
		PreRequestStartWall = FPlatformTime::Seconds();
		NextSampleWall = PreRequestStartWall;
		CaptureNextSampleSim = GetWorld()->GetTimeSeconds();
		SkillEventHandle = Runtime->OnNativeSkillEvent.AddLambda([this](const FSkillLabSkillResult& Event) { RecordSkillEvent(Event); });
		ProjectileHandle = FSkillLabSkillObservationBus::OnProjectileObserved().AddUObject(this, &USkillLabSpatialExportSubsystem::RecordProjectile);
		FeedbackHandle = FSkillLabFeedbackObservationBus::OnObserved().AddUObject(this, &USkillLabSpatialExportSubsystem::RecordFeedbackObservation);
		AnimationComponent = Caster->FindComponentByClass<USkillLabSkillAnimationComponent>();
		if (AnimationComponent.IsValid()) AnimationNotifyHandle = AnimationComponent->OnNotifyObserved.AddUObject(this, &USkillLabSpatialExportSubsystem::RecordAnimationNotify);
	}
	if (State == EState::PreRequest)
	{
		if (bCaptureIPC && CaptureExperimentMode != TEXT("A"))
		{
			const double SimNow = GetWorld()->GetTimeSeconds();
			if (SimNow + UE_SMALL_NUMBER >= CaptureNextSampleSim)
			{
				CaptureSample();
				CaptureNextSampleSim += SampleInterval;
				while (CaptureNextSampleSim < SimNow - UE_SMALL_NUMBER)
				{
					CaptureNextSampleSim += SampleInterval;
					++CaptureMissedSimSteps;
				}
			}
		}
		else if (FPlatformTime::Seconds() >= NextSampleWall)
		{
			CaptureSample();
			NextSampleWall += SampleInterval;
		}
		if (FPlatformTime::Seconds() - PreRequestStartWall >= PreRequestSeconds) SubmitRequest();
		return;
	}
	if (State == EState::Capturing || State == EState::PostCastObservation)
	{
		const double Now = FPlatformTime::Seconds();
		if (bCaptureIPC && CaptureExperimentMode != TEXT("A"))
		{
			const double SimNow = GetWorld()->GetTimeSeconds();
			if (SimNow + UE_SMALL_NUMBER >= CaptureNextSampleSim)
			{
				CaptureSample();
				CaptureNextSampleSim += SampleInterval;
				while (CaptureNextSampleSim < SimNow - UE_SMALL_NUMBER)
				{
					CaptureNextSampleSim += SampleInterval;
					++CaptureMissedSimSteps;
				}
			}
		}
		else if (Now >= NextSampleWall)
		{
			CaptureSample();
			NextSampleWall = Now + SampleInterval;
		}
		if (bTestMode)
		{
			if (State == EState::Capturing && bCastTerminalObserved)
			{
				State = EState::PostCastObservation;
				SetPhase(TEXT("post_cast_observation"));
			}
			if (State == EState::PostCastObservation && Now - CastTerminalWallTime >= PostCastSeconds)
			{
				CaptureSample();
				bPostCastWindowCompleted = true;
				Finish(true);
			}
		}
		else if (GetWorld()->GetTimeSeconds() - RequestWorldTime >= DurationSeconds) Finish(true);
	}
}

bool USkillLabSpatialExportSubsystem::ProjectAndValidatePlacement(const FVector& DesiredGroundPoint,
	FVector& OutActorLocation, FString& OutReason)
{
	const float HalfHeight = ASkillLabCharacter::StaticClass()->GetDefaultObject<ASkillLabCharacter>()
		->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight();
	FCollisionQueryParams GroundQuery(SCENE_QUERY_STAT(SkillLabCaptureTargetGround), false);
	GroundQuery.AddIgnoredActor(Caster.Get());
	for (const TWeakObjectPtr<AActor>& Existing : PreparedTargets) if (Existing.IsValid()) GroundQuery.AddIgnoredActor(Existing.Get());
	FHitResult GroundHit;
	const FVector TraceStart = DesiredGroundPoint + FVector::UpVector * 5000.0f;
	const FVector TraceEnd = DesiredGroundPoint - FVector::UpVector * 5000.0f;
	if (!GetWorld()->LineTraceSingleByChannel(GroundHit, TraceStart, TraceEnd, ECC_Visibility, GroundQuery)
		|| FVector::DotProduct(GroundHit.ImpactNormal, FVector::UpVector) < 0.85f)
	{
		OutReason = FString::Printf(TEXT("no walkable ground near %s"), *DesiredGroundPoint.ToCompactString());
		return false;
	}

	OutActorLocation = GroundHit.ImpactPoint + FVector::UpVector * (HalfHeight + 2.0f);
	const FCollisionShape Shape = FCollisionShape::MakeCapsule(48.0f, HalfHeight);
	for (const ECollisionChannel Channel : {ECC_WorldStatic, ECC_WorldDynamic, ECC_Pawn})
	{
		FCollisionQueryParams ClearanceQuery(SCENE_QUERY_STAT(SkillLabCaptureTargetClearance), false);
		ClearanceQuery.AddIgnoredActor(Caster.Get());
		if (GetWorld()->OverlapBlockingTestByChannel(OutActorLocation, FQuat::Identity, Channel, Shape, ClearanceQuery))
		{
			OutReason = FString::Printf(TEXT("capsule clearance blocked at %s on %s"),
				*OutActorLocation.ToCompactString(), *UEnum::GetValueAsString(Channel));
			return false;
		}
	}
	return true;
}

bool USkillLabSpatialExportSubsystem::ResolvePreparedTargetTeamId(const int32 CasterTeamId,
	const ESkillLabTargetRelation Relation, int32& OutTargetTeamId)
{
	switch (Relation)
	{
	case ESkillLabTargetRelation::Enemy:
		OutTargetTeamId = CasterTeamId == 2 ? 1 : 2;
		return OutTargetTeamId != CasterTeamId;
	case ESkillLabTargetRelation::Ally:
	case ESkillLabTargetRelation::Any:
		OutTargetTeamId = CasterTeamId;
		return true;
	default:
		return false;
	}
}

bool USkillLabSpatialExportSubsystem::ResolvePreparedTargetDistance(const FSkillLabSkillDefinition& Definition,
	const bool bHasExplicitDistance, const double ExplicitDistance, const double Ratio, double& OutDistance, FString& OutError)
{
	OutDistance = 0.0;
	if (!bHasExplicitDistance && (!FMath::IsFinite(Ratio) || Ratio <= 0.0 || Ratio >= 1.0))
	{
		OutError = TEXT("forward_range_ratio must be finite and strictly between zero and one");
		return false;
	}
	OutDistance = bHasExplicitDistance ? ExplicitDistance : Ratio * Definition.Range;
	if (!FMath::IsFinite(OutDistance) || OutDistance < 0.0)
	{
		OutError = TEXT("target distance must be finite and nonnegative");
		return false;
	}
	return true;
}

bool USkillLabSpatialExportSubsystem::ResolveAreaPlacementRadius(const FSkillLabSkillDefinition& Definition,
	const int32 TargetCount, const FJsonObject& Policy, double& OutRadius, FString& OutError)
{
	OutRadius = 0.0;
	if (TargetCount <= 1) return true;
	if (Policy.TryGetNumberField(TEXT("placement_radius_cm"), OutRadius))
	{
		if (!FMath::IsFinite(OutRadius) || OutRadius < 0.0)
		{
			OutError = TEXT("placement_radius_cm must be a finite nonnegative distance");
			return false;
		}
		return true;
	}
	if (!FMath::IsFinite(Definition.Radius) || Definition.Radius <= 0.0f)
	{
		OutError = TEXT("active skill definition has no area radius and the request has no placement_radius_cm");
		return false;
	}
	double Ratio = 0.5;
	Policy.TryGetNumberField(TEXT("area_radius_ratio"), Ratio);
	if (!FMath::IsFinite(Ratio) || Ratio <= 0.0 || Ratio >= 1.0)
	{
		OutError = TEXT("area_radius_ratio is invalid");
		return false;
	}
	OutRadius = Definition.Radius * Ratio;
	return true;
}

bool USkillLabSpatialExportSubsystem::PrepareTestScenario(const FSkillLabSkillDefinition& Definition)
{
	if (TestTargetCategory == TEXT("self"))
	{
		if (Definition.TargetShape != ESkillLabTargetShape::Self || TestTargetCount != 1)
		{ LastError = TEXT("self test intent does not match the active skill target shape"); return false; }
		Target = Caster.Get();
		return true;
	}
	if (TestTargetCategory == TEXT("direction"))
	{ LastError = TEXT("direction target preparation is not supported by the active skill definition"); return false; }
	if ((TestTargetCategory == TEXT("unit") && Definition.TargetShape != ESkillLabTargetShape::Unit)
		|| (TestTargetCategory == TEXT("ground") && Definition.TargetShape != ESkillLabTargetShape::Ground))
	{ LastError = TEXT("test target category does not match the accepted skill target shape"); return false; }

	const TSharedPtr<FJsonObject>* PolicyObject = nullptr;
	if (!Request->TryGetObjectField(TEXT("effective_test_policy"), PolicyObject) || !PolicyObject || !PolicyObject->IsValid())
	{ LastError = TEXT("effective_test_policy is unavailable during scenario preparation"); return false; }
	const FJsonObject& Policy = **PolicyObject;
	FVector Direction = Caster->GetActorForwardVector();
	Direction.Z = 0.0f;
	Direction = Direction.GetSafeNormal();
	const TArray<TSharedPtr<FJsonValue>>* DirectionValues = nullptr;
	if (Policy.TryGetArrayField(TEXT("direction_xy"), DirectionValues) && DirectionValues && DirectionValues->Num() == 2)
	{
		Direction = FVector((*DirectionValues)[0]->AsNumber(), (*DirectionValues)[1]->AsNumber(), 0.0f).GetSafeNormal();
	}
	if (Direction.IsNearlyZero()) { LastError = TEXT("test direction is zero"); return false; }

	double Ratio = 0.8;
	Policy.TryGetNumberField(TEXT("forward_range_ratio"), Ratio);
	double ExplicitDistance = 0.0;
	const bool bHasDistance = Policy.TryGetNumberField(TEXT("distance_cm"), ExplicitDistance);
	FVector DesiredGroundPoint = Caster->GetActorLocation();
	FVector GroundCenter = FVector::ZeroVector;
	const FCollisionShape DefaultCapsule = FCollisionShape::MakeCapsule(48.0f,
		ASkillLabCharacter::StaticClass()->GetDefaultObject<ASkillLabCharacter>()->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight());

	if (TestTargetCategory == TEXT("unit"))
	{
		if (TestTargetCount != 1) { LastError = TEXT("unit target_count must be one"); return false; }
		double TargetDistance = 0.0;
		if (!ResolvePreparedTargetDistance(Definition, bHasDistance, ExplicitDistance, Ratio, TargetDistance, LastError)) return false;
		DesiredGroundPoint += Direction * TargetDistance;
		FVector ActorLocation;
		if (!ProjectAndValidatePlacement(DesiredGroundPoint, ActorLocation, LastError)) return false;
		FActorSpawnParameters SpawnParameters;
		SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::DontSpawnIfColliding;
		ASkillLabCharacter* Dummy = GetWorld()->SpawnActor<ASkillLabCharacter>(ASkillLabCharacter::StaticClass(), ActorLocation,
			Direction.Rotation(), SpawnParameters);
		if (!Dummy) { LastError = FString::Printf(TEXT("failed to spawn unit target at %s"), *ActorLocation.ToCompactString()); return false; }
		Dummy->ConfigureAsTrainingDummy();
		int32 TargetTeamId = 0;
		if (!ResolvePreparedTargetTeamId(Runtime->TeamId, Definition.Relation, TargetTeamId))
		{ Dummy->Destroy(); LastError = FString::Printf(TEXT("target relation %s cannot be represented by a temporary unit"), *UEnum::GetValueAsString(Definition.Relation)); return false; }
		if (USkillLabSkillRuntimeComponent* DummyRuntime = Dummy->FindComponentByClass<USkillLabSkillRuntimeComponent>()) DummyRuntime->TeamId = TargetTeamId;
		Dummy->Tags.AddUnique(TEXT("SkillLabHeadlessTestTarget"));
		PreparedTargets.Add(Dummy);
		Target = Dummy;
		return true;
	}

	double GroundDistance = 0.0;
	const TArray<TSharedPtr<FJsonValue>>* Location = nullptr;
	if (Policy.TryGetArrayField(TEXT("ground_location_cm"), Location) && Location && Location->Num() == 3)
	{
		DesiredGroundPoint = FVector((*Location)[0]->AsNumber(), (*Location)[1]->AsNumber(), (*Location)[2]->AsNumber());
		if (DesiredGroundPoint.ContainsNaN()) { LastError = TEXT("ground_location_cm contains a non-finite value"); return false; }
	}
	else
	{
		Ratio = Policy.TryGetNumberField(TEXT("forward_range_ratio"), Ratio) ? Ratio : 0.8;
		if (!ResolvePreparedTargetDistance(Definition, bHasDistance, ExplicitDistance, Ratio, GroundDistance, LastError)) return false;
		DesiredGroundPoint += Direction * GroundDistance;
	}
	FVector CenterActorLocation;
	if (!ProjectAndValidatePlacement(DesiredGroundPoint, CenterActorLocation, LastError)) return false;
	const float HalfHeight = DefaultCapsule.GetCapsuleHalfHeight();
	GroundCenter = CenterActorLocation - FVector::UpVector * (HalfHeight + 2.0f);
	PreparedGroundLocation = GroundCenter;
	bHasPreparedGroundLocation = true;
	double PlacementRadius = 0.0;
	if (!ResolveAreaPlacementRadius(Definition, TestTargetCount, Policy, PlacementRadius, LastError)) return false;
	PreparedPlacementRadiusCm = PlacementRadius;
	if (Definition.Relation == ESkillLabTargetRelation::Self)
	{ LastError = TEXT("GroundArea with Self relation cannot be represented by separate temporary target units"); return false; }
	int32 TargetTeamId = 0;
	if (!ResolvePreparedTargetTeamId(Runtime->TeamId, Definition.Relation, TargetTeamId))
	{ LastError = FString::Printf(TEXT("target relation %s cannot be represented by temporary units"), *UEnum::GetValueAsString(Definition.Relation)); return false; }
	for (int32 Index = 0; Index < TestTargetCount; ++Index)
	{
		const double Angle = TestTargetCount == 1 ? 0.0 : 2.0 * PI * Index / TestTargetCount;
		const FVector Radial = Direction.RotateAngleAxis(FMath::RadiansToDegrees(Angle), FVector::UpVector);
		const FVector DesiredPoint = GroundCenter + (TestTargetCount == 1 ? FVector::ZeroVector : Radial * PlacementRadius);
		FVector ActorLocation;
		if (!ProjectAndValidatePlacement(DesiredPoint, ActorLocation, LastError)) return false;
		if (FVector::Dist2D(GroundCenter, ActorLocation) > Definition.Radius)
		{ LastError = FString::Printf(TEXT("projected area target %d falls outside skill radius"), Index); return false; }
		FActorSpawnParameters SpawnParameters;
		SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::DontSpawnIfColliding;
		ASkillLabCharacter* Dummy = GetWorld()->SpawnActor<ASkillLabCharacter>(ASkillLabCharacter::StaticClass(), ActorLocation,
			Radial.Rotation(), SpawnParameters);
		if (!Dummy) { LastError = FString::Printf(TEXT("failed to spawn area target %d at %s"), Index, *ActorLocation.ToCompactString()); return false; }
		Dummy->ConfigureAsTrainingDummy();
		if (USkillLabSkillRuntimeComponent* DummyRuntime = Dummy->FindComponentByClass<USkillLabSkillRuntimeComponent>()) DummyRuntime->TeamId = TargetTeamId;
		Dummy->Tags.AddUnique(TEXT("SkillLabHeadlessTestTarget"));
		PreparedTargets.Add(Dummy);
	}
	if (PreparedTargets.Num() > 0) Target = PreparedTargets[0];
	return true;
}

void USkillLabSpatialExportSubsystem::RecordPreparedTargets()
{
	TSharedRef<FJsonObject> Record = MakeShared<FJsonObject>();
	Record->SetStringField(TEXT("event"), TEXT("test_targets_prepared"));
	Record->SetStringField(TEXT("target_category"), TestTargetCategory);
	Record->SetNumberField(TEXT("runtime_generation"), Runtime.IsValid() ? static_cast<double>(Runtime->GetRuntimeGeneration()) : 0.0);
	if (bHasPreparedGroundLocation)
		Record->SetArrayField(TEXT("ground_location_cm"), {MakeShared<FJsonValueNumber>(PreparedGroundLocation.X), MakeShared<FJsonValueNumber>(PreparedGroundLocation.Y), MakeShared<FJsonValueNumber>(PreparedGroundLocation.Z)});
	if (TestTargetCategory == TEXT("ground") && TestTargetCount > 1)
		Record->SetNumberField(TEXT("placement_radius_cm"), PreparedPlacementRadiusCm);
	TArray<TSharedPtr<FJsonValue>> Targets;
	for (const TWeakObjectPtr<AActor>& WeakTarget : PreparedTargets)
	{
		AActor* Actor = WeakTarget.Get();
		if (!Actor) continue;
		TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("actor_path"), Actor->GetPathName());
		Entry->SetObjectField(TEXT("transform"), TransformJson(Actor->GetActorTransform()));
		if (USkillLabSkillRuntimeComponent* TargetRuntime = Actor->FindComponentByClass<USkillLabSkillRuntimeComponent>())
		{
			Entry->SetNumberField(TEXT("unit_id"), TargetRuntime->GetUnitId());
			Entry->SetNumberField(TEXT("team_id"), TargetRuntime->TeamId);
			Entry->SetBoolField(TEXT("alive"), TargetRuntime->IsAlive());
		}
		Targets.Add(MakeShared<FJsonValueObject>(Entry));
	}
	Record->SetArrayField(TEXT("targets"), Targets);
	Record->SetNumberField(TEXT("expected_count"), TestTargetCount);
	AppendJsonLine(TEXT("events.jsonl"), Record);
}

AActor* USkillLabSpatialExportSubsystem::ResolveActor(const TSharedPtr<FJsonObject>& Locator, const FString& Label, const bool bRequired)
{
	if (!Locator.IsValid()) return bRequired ? nullptr : nullptr;
	double PlayerIndex = -1.0;
	FString Path;
	if (Locator->TryGetNumberField(TEXT("player_index"), PlayerIndex))
	{
		if (PlayerIndex >= 0.0 && PlayerIndex <= MAX_int32)
			if (APawn* Pawn = UGameplayStatics::GetPlayerPawn(GetWorld(), static_cast<int32>(PlayerIndex))) return Pawn;
		Errors.Add(FString::Printf(TEXT("%s player_index has no Pawn"), *Label));
		return nullptr;
	}
	if (!Locator->TryGetStringField(TEXT("level_actor_path"), Path))
	{
		if (bRequired) Errors.Add(FString::Printf(TEXT("%s locator is missing"), *Label));
		return nullptr;
	}
	TArray<AActor*> Matches;
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
		if (It->GetPathName() == Path) Matches.Add(*It);
	if (Matches.Num() != 1)
	{
		TArray<FString> Candidates;
		const FString RequestedName = FPaths::GetBaseFilename(Path);
		for (TActorIterator<AActor> It(GetWorld()); It && Candidates.Num() < 12; ++It)
			if (It->GetName().Contains(RequestedName, ESearchCase::IgnoreCase)) Candidates.Add(It->GetPathName());
		Errors.Add(FString::Printf(TEXT("%s exact path matched %d actors: %s; candidate_actor_paths=[%s]"),
			*Label, Matches.Num(), *Path, *FString::Join(Candidates, TEXT(", "))));
		return nullptr;
	}
	return Matches[0];
}

void USkillLabSpatialExportSubsystem::ResolveActorsAndRuntime()
{
	if (!Request.IsValid()) { Fail(TEXT("request was not loaded")); return; }
	if (!bCaptureActorsResolved)
	{
		const TSharedPtr<FJsonObject>* CasterLocator = nullptr;
		if (!Request->TryGetObjectField(TEXT("caster"), CasterLocator) || !CasterLocator)
		{ Fail(TEXT("caster locator is missing")); return; }
		Caster = ResolveActor(*CasterLocator, TEXT("caster"), true);
		if (!Caster.IsValid()) { Fail(Errors.IsEmpty() ? TEXT("caster could not be resolved") : Errors.Last()); return; }
		UE_LOG(LogTemp, Warning, TEXT("[SpatialExport] caster resolved path=%s class=%s"), *Caster->GetPathName(), *Caster->GetClass()->GetPathName());
		const TSharedPtr<FJsonObject>* TargetObject = nullptr;
		if (Request->TryGetObjectField(TEXT("target"), TargetObject) && TargetObject && TargetObject->IsValid())
		{
			const TSharedPtr<FJsonObject>* ActorLocator = nullptr;
			if ((*TargetObject)->TryGetObjectField(TEXT("actor"), ActorLocator) && ActorLocator)
			{
				Target = ResolveActor(*ActorLocator, TEXT("target.actor"), false);
				if (!Target.IsValid()) { Fail(Errors.IsEmpty() ? TEXT("target.actor could not be resolved") : Errors.Last()); return; }
			}
		}
		const TSharedPtr<FJsonObject>* RelatedObject = nullptr;
		if (Request->TryGetObjectField(TEXT("related_actor"), RelatedObject) && RelatedObject && RelatedObject->IsValid())
		{
			RelatedActor = ResolveActor(*RelatedObject, TEXT("related_actor"), false);
			if (!RelatedActor.IsValid()) { Fail(Errors.IsEmpty() ? TEXT("related_actor could not be resolved") : Errors.Last()); return; }
		}
		bCaptureActorsResolved = true;
	}
	if (bCaptureIPC && !bCaptureIdentitySent)
	{
		SendCaptureIdentityReady();
		return;
	}
	if (bCaptureIPC && !bCaptureOutputDirectoryReady) return;
	if (!bCaptureRuntimeResolved)
	{
		TArray<USkillLabSkillRuntimeComponent*> Runtimes;
		Caster->GetComponents<USkillLabSkillRuntimeComponent>(Runtimes);
		if (Runtimes.Num() != 1)
		{
			Fail(FString::Printf(TEXT("caster must have exactly one Skill Runtime; found %d"), Runtimes.Num()));
			return;
		}
		Runtime = Runtimes[0];
		bCaptureRuntimeResolved = true;
		UE_LOG(LogTemp, Warning, TEXT("[SpatialExport] runtime resolved path=%s initialized=%s"), *Runtime->GetPathName(), Runtime->IsInitialized() ? TEXT("true") : TEXT("false"));
	}
	FString SelectedSkillId;
	if (Request->TryGetStringField(TEXT("skill_id"), SelectedSkillId) && !SelectedSkillId.IsEmpty())
	{
		TArray<FName> Granted;
		Runtime->GetGrantedSkillIds(Granted);
		FSkillLabSkillDefinition Definition;
		if (!Granted.Contains(FName(*SelectedSkillId)) || !FSkillLabSkillDefinitionProvider::Resolve(FName(*SelectedSkillId), Definition))
		{
			Fail(FString::Printf(TEXT("selected skill is not granted with an active definition: %s"), *SelectedSkillId));
			return;
		}
		bProjectileExpected = Definition.Execution == ESkillLabExecutionTemplate::Projectile;
		if (Definition.TargetShape == ESkillLabTargetShape::Self && !Target.IsValid()) Target = Caster;
		if (bCaptureIPC && !bCaptureOutputDirectoryReady) return;
		if (bTestMode && !bCaptureScenarioPrepared && !PrepareTestScenario(Definition))
		{
			Fail(LastError.IsEmpty() ? TEXT("test scenario preparation failed") : LastError);
			return;
		}
		if (bTestMode) bCaptureScenarioPrepared = true;
	}
	if (bCapturePoseRegistered) return;
	TArray<TWeakObjectPtr<AActor>> ActorsToObserve = {Caster, Target, RelatedActor};
	ActorsToObserve.Append(PreparedTargets);
	for (const auto& Weak : ActorsToObserve) if (AActor* Actor = Weak.Get())
	{
		TArray<USkeletalMeshComponent*> Meshes; Actor->GetComponents(Meshes);
		for (auto* Mesh : Meshes) if (!PoseHandles.Contains(Mesh))
			PoseHandles.Add(Mesh, Mesh->RegisterOnBoneTransformsFinalizedDelegate(FOnBoneTransformsFinalizedMultiCast::FDelegate::CreateLambda([this, WeakMesh = TWeakObjectPtr<USkeletalMeshComponent>(Mesh)]() { PoseFinalizedFrames.Add(WeakMesh, GFrameCounter); })));
	}
	bCapturePoseRegistered = true;
}

void USkillLabSpatialExportSubsystem::SubmitRequest()
{
	SetPhase(TEXT("request_submission"));
	RequestWallTime = FPlatformTime::Seconds();
	RequestWorldTime = GetWorld()->GetTimeSeconds();
	RequestStartSampleIndex = SampleIndex;
	FSkillLabSkillRequest SkillRequest;
	SkillRequest.SkillId = FName(*Request->GetStringField(TEXT("skill_id")));
	SkillRequest.Caster = Caster.Get();
	SkillRequest.Target = Target.Get();
	SkillRequest.RelatedActor = RelatedActor;
	if (bTestMode && TestTargetCategory == TEXT("ground") && bHasPreparedGroundLocation)
	{
		SkillRequest.bHasLocation = true;
		SkillRequest.TargetLocation = PreparedGroundLocation;
	}
	const TSharedPtr<FJsonObject>* TargetObject = nullptr;
	if (Request->TryGetObjectField(TEXT("target"), TargetObject) && TargetObject && TargetObject->IsValid())
	{
		const TArray<TSharedPtr<FJsonValue>>* Ground = nullptr;
		if ((*TargetObject)->TryGetArrayField(TEXT("ground_location"), Ground) && Ground && Ground->Num() == 3)
		{
			SkillRequest.bHasLocation = true;
			SkillRequest.TargetLocation = FVector((*Ground)[0]->AsNumber(), (*Ground)[1]->AsNumber(), (*Ground)[2]->AsNumber());
		}
	}
	bSubmittingRequest = true;
	const FSkillLabSkillResult Result = Runtime->SubmitSkillRequest(SkillRequest);
	bSubmittingRequest = false;
	RequestId = Result.RequestId;
	CapturedCastId = Result.CastId;
	CapturedRuntimeGeneration = Runtime->GetRuntimeGeneration();
	bRequestAccepted = Result.bSuccess || Result.CastId > 0;
	TSharedRef<FJsonObject> Return = MakeShared<FJsonObject>();
	Return->SetStringField(TEXT("event"), TEXT("request_return"));
	Return->SetNumberField(TEXT("request_id"), RequestId);
	Return->SetStringField(TEXT("skill_id"), SkillRequest.SkillId.ToString());
	Return->SetBoolField(TEXT("accepted"), bRequestAccepted);
	Return->SetBoolField(TEXT("released"), Result.bHasReleased);
	Return->SetNumberField(TEXT("cast_id"), Result.CastId);
	Return->SetStringField(TEXT("reason"), Result.Reason.ToString());
	Return->SetNumberField(TEXT("wall_seconds"), FPlatformTime::Seconds() - SessionStartWall);
	AppendJsonLine(TEXT("events.jsonl"), Return);
	if (bCaptureIPC) RecordCaptureRequestResult(Result);
	if (!bRequestAccepted) { Fail(FString::Printf(TEXT("skill request rejected: %s"), *Result.Reason.ToString())); return; }
	State = EState::Capturing;
	SetPhase(TEXT("capture_sampling"));
	NextSampleWall = FPlatformTime::Seconds();
}

void USkillLabSpatialExportSubsystem::AppendJsonLine(const FString& RelativePath, const TSharedRef<FJsonObject>& Object)
{
	if (bCaptureIPC) return;
	const FString Path = FPaths::Combine(OutputDirectory, RelativePath);
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
	if (!FFileHelper::SaveStringToFile(JsonLineText(Object) + TEXT("\n"), *Path,
		FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_Append))
	{
		Errors.AddUnique(FString::Printf(TEXT("failed to append JSONL record: %s"), *RelativePath));
	}
}

void USkillLabSpatialExportSubsystem::Fail(const FString& Error)
{
	if (FailurePhase.IsEmpty()) FailurePhase = CurrentPhase;
	Errors.AddUnique(Error);
	LastError = Error;
	Finish(false);
}

void USkillLabSpatialExportSubsystem::Finish(const bool bComplete)
{
	SetPhase(TEXT("finalizing"));
	if (bCaptureIPC && !CapturePendingAnchors.IsEmpty()) FlushCapturePendingAnchors();
	if (Mode == TEXT("capture")) FinalizeObservedObjectStates();
	if (Runtime.IsValid() && SkillEventHandle.IsValid()) Runtime->OnNativeSkillEvent.Remove(SkillEventHandle);
	if (ProjectileHandle.IsValid()) FSkillLabSkillObservationBus::OnProjectileObserved().Remove(ProjectileHandle);
	if (FeedbackHandle.IsValid()) FSkillLabFeedbackObservationBus::OnObserved().Remove(FeedbackHandle);
	if (bCaptureIPC)
	{
		SendCaptureFacts(bComplete);
	}
	else
	{
		WriteReceipt(bComplete);
	}
	State = EState::Finished;
	FPlatformMisc::RequestExit(false);
}

void USkillLabSpatialExportSubsystem::SetPhase(const FString& Phase)
{
	CurrentPhase = Phase;
	if (bCaptureIPC) return;
	if (OutputDirectory.IsEmpty()) return;
	TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetStringField(TEXT("phase"), CurrentPhase);
	Json->SetNumberField(TEXT("wall_seconds_since_start"), FPlatformTime::Seconds() - SessionStartWall);
	Json->SetStringField(TEXT("updated_at"), UtcNow());
	if (!FFileHelper::SaveStringToFile(JsonText(Json), *FPaths::Combine(OutputDirectory, TEXT("ue_phase.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		Errors.AddUnique(TEXT("failed to write ue_phase.json"));
		UE_LOG(LogTemp, Error, TEXT("[SpatialExport] Failed to write phase checkpoint"));
	}
}

void USkillLabSpatialExportSubsystem::FinalizeObservedObjectStates()
{
	if (bProjectileExpected && ObservedProjectilePaths.IsEmpty())
	{
		TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("event"), TEXT("projectile_not_observed_at_capture_end"));
		Json->SetStringField(TEXT("status"), TEXT("not_observed"));
		Json->SetNumberField(TEXT("request_id"), RequestId);
		Json->SetNumberField(TEXT("cast_id"), CapturedCastId);
		Json->SetNumberField(TEXT("runtime_generation"), static_cast<double>(CapturedRuntimeGeneration));
		AppendJsonLine(TEXT("events.jsonl"), Json);
	}
	for (const auto& Pair : ObservedProjectilePaths)
	{
		if (RemovedProjectilePaths.Contains(Pair.Value)) continue;
		ASkillLabFireballProjectile* Projectile = Pair.Key.Get();
		TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("event"), TEXT("projectile_capture_cutoff"));
		Json->SetStringField(TEXT("actor_path"), Pair.Value);
		Json->SetStringField(TEXT("status"), IsValid(Projectile) ? TEXT("alive_at_capture_end") : TEXT("observation_lost"));
		Json->SetNumberField(TEXT("request_id"), RequestId);
		Json->SetNumberField(TEXT("cast_id"), CapturedCastId);
		Json->SetNumberField(TEXT("runtime_generation"), static_cast<double>(CapturedRuntimeGeneration));
		if (const FGuid* Id = ObservedProjectileSubmissionIds.Find(Pair.Key)) Json->SetStringField(TEXT("submission_key"), Id->ToString());
		if (IsValid(Projectile)) Json->SetObjectField(TEXT("transform"), TransformJson(Projectile->GetActorTransform()));
		AppendJsonLine(TEXT("events.jsonl"), Json);
	}
	for (const auto& Pair : ObservedFeedbackPaths)
	{
		if (RemovedFeedbackPaths.Contains(Pair.Value)) continue;
		ASkillLabSkillFeedbackActor* Actor = Pair.Key.Get();
		TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("event"), TEXT("feedback_capture_cutoff"));
		Json->SetStringField(TEXT("actor_path"), Pair.Value);
		Json->SetStringField(TEXT("status"), IsValid(Actor) ? TEXT("alive_at_capture_end") : TEXT("observation_lost"));
		Json->SetNumberField(TEXT("request_id"), RequestId);
		Json->SetNumberField(TEXT("cast_id"), CapturedCastId);
		Json->SetNumberField(TEXT("runtime_generation"), static_cast<double>(CapturedRuntimeGeneration));
		if (const FGuid* Id = ObservedFeedbackSubmissionIds.Find(Pair.Key)) Json->SetStringField(TEXT("submission_key"), Id->ToString());
		if (IsValid(Actor)) Json->SetObjectField(TEXT("transform"), TransformJson(Actor->GetActorTransform()));
		AppendJsonLine(TEXT("events.jsonl"), Json);
	}
}

void USkillLabSpatialExportSubsystem::WriteReceipt(const bool bComplete)
{
	if (bCaptureIPC) return;
	TSharedRef<FJsonObject> Receipt = MakeShared<FJsonObject>();
	Receipt->SetBoolField(TEXT("complete"), bComplete && Errors.IsEmpty());
	Receipt->SetBoolField(TEXT("request_accepted"), bRequestAccepted);
	Receipt->SetStringField(TEXT("started_at"), SessionStartedAt);
	Receipt->SetStringField(TEXT("ended_at"), UtcNow());
	Receipt->SetStringField(TEXT("phase"), CurrentPhase);
	if (!FailurePhase.IsEmpty()) Receipt->SetStringField(TEXT("failure_phase"), FailurePhase);
	Receipt->SetNumberField(TEXT("sample_count"), SampleIndex);
	Receipt->SetNumberField(TEXT("request_id"), RequestId);
	if (bTestMode)
	{
		Receipt->SetStringField(TEXT("test_target_category"), TestTargetCategory);
		Receipt->SetNumberField(TEXT("prepared_target_count"), PreparedTargets.Num());
		Receipt->SetBoolField(TEXT("cast_terminal_observed"), bCastTerminalObserved);
		Receipt->SetBoolField(TEXT("post_cast_window_completed"), bPostCastWindowCompleted);
		Receipt->SetNumberField(TEXT("post_cast_seconds"), PostCastSeconds);
		Receipt->SetNumberField(TEXT("max_run_seconds"), TimeoutSeconds);
		Receipt->SetStringField(TEXT("completion_stage"), bPostCastWindowCompleted ? TEXT("post_cast_observation_complete")
			: (bCastTerminalObserved ? TEXT("post_cast_observation_incomplete") : (bRequestAccepted ? TEXT("awaiting_cast_terminal") : TEXT("request_not_accepted"))));
	}
	Receipt->SetArrayField(TEXT("errors"), [&]() { TArray<TSharedPtr<FJsonValue>> Values; for (const FString& Error : Errors) Values.Add(MakeShared<FJsonValueString>(Error)); return Values; }());
	TArray<TSharedPtr<FJsonValue>> Limitations;
	if (Mode == TEXT("capture"))
	{

	}
	Receipt->SetArrayField(TEXT("limitations"), Limitations);
	TSharedRef<FJsonObject> Coverage = MakeShared<FJsonObject>();
	Coverage->SetNumberField(TEXT("samples"), SampleIndex);
	Coverage->SetNumberField(TEXT("capture_samples"), FMath::Max(0, SampleIndex - RequestStartSampleIndex));
	Coverage->SetNumberField(TEXT("duration_seconds"), DurationSeconds);
	if (SampleIndex > 0)
	{
		Coverage->SetNumberField(TEXT("sample_coverage_start_world_seconds"), FirstSampleWorldTime);
		Coverage->SetNumberField(TEXT("sample_coverage_end_world_seconds"), LastSampleWorldTime);
		Coverage->SetNumberField(TEXT("sample_coverage_world_duration_seconds"), FMath::Max(0.0, LastSampleWorldTime - FirstSampleWorldTime));
		Coverage->SetNumberField(TEXT("sample_coverage_start_wall_seconds"), FirstSampleWallTime - SessionStartWall);
		Coverage->SetNumberField(TEXT("sample_coverage_end_wall_seconds"), LastSampleWallTime - SessionStartWall);
		Coverage->SetNumberField(TEXT("sample_coverage_wall_duration_seconds"), FMath::Max(0.0, LastSampleWallTime - FirstSampleWallTime));
	}
	else
	{
		for (const TCHAR* Field : {TEXT("sample_coverage_start_world_seconds"), TEXT("sample_coverage_end_world_seconds"),
			TEXT("sample_coverage_world_duration_seconds"), TEXT("sample_coverage_start_wall_seconds"),
			TEXT("sample_coverage_end_wall_seconds"), TEXT("sample_coverage_wall_duration_seconds")})
			Coverage->SetField(Field, MakeShared<FJsonValueNull>());
	}
	if (bRequestAccepted && SampleIndex > RequestStartSampleIndex)
	{
		Coverage->SetNumberField(TEXT("request_coverage_start_world_seconds"), RequestWorldTime);
		Coverage->SetNumberField(TEXT("request_coverage_end_world_seconds"), LastSampleWorldTime);
		Coverage->SetNumberField(TEXT("request_coverage_world_duration_seconds"), FMath::Max(0.0, LastSampleWorldTime - RequestWorldTime));
	}
	else
	{
		Coverage->SetField(TEXT("request_coverage_start_world_seconds"), MakeShared<FJsonValueNull>());
		Coverage->SetField(TEXT("request_coverage_end_world_seconds"), MakeShared<FJsonValueNull>());
		Coverage->SetField(TEXT("request_coverage_world_duration_seconds"), MakeShared<FJsonValueNull>());
	}
	Coverage->SetNumberField(TEXT("missed_expected_samples"), MissedExpectedSamples);
	const double ObservedCoverage = FMath::Max(0.0, LastSampleWorldTime - RequestWorldTime);
	Coverage->SetNumberField(TEXT("actual_sample_hz"), ObservedCoverage > 0.0 ? (SampleIndex - RequestStartSampleIndex) / ObservedCoverage : 0.0);
	Receipt->SetObjectField(TEXT("coverage"), Coverage);
	const FString Path = FPaths::Combine(OutputDirectory, TEXT("ue_receipt.json"));
	const FString Temporary = Path + TEXT(".tmp");
	if (!FFileHelper::SaveStringToFile(JsonText(Receipt), *Temporary)
		|| !IFileManager::Get().Move(*Path, *Temporary, true, true, false, true))
		UE_LOG(LogTemp, Error, TEXT("[SpatialExport] Failed to publish receipt at %s"), *Path);
	if (!Errors.IsEmpty())
	{
		FString Diagnostics;
		for (const FString& Error : Errors) Diagnostics += Error + LINE_TERMINATOR;
		FFileHelper::SaveStringToFile(Diagnostics, *FPaths::Combine(OutputDirectory, TEXT("diagnostics.txt")));
	}
}
