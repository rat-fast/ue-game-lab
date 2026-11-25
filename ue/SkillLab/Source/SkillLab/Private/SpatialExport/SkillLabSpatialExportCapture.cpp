#include "SkillLabSpatialExportSubsystem.h"
#include "SkillLabSpatialExportJson.h"
#include "SkillLabSkillRuntimeComponent.h"
#include "SkillLabSkillDefinitionProvider.h"
#include "SkillLabSkillObservation.h"
#include "SkillLabCastExecution.h"
#include "SkillLabFireballProjectile.h"
#include "SkillLabSkillFeedbackActor.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Async/Async.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "ImageUtils.h"
#include "RenderingThread.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif
#include <cstdio>
#if PLATFORM_WINDOWS
#include <io.h>
#endif

using namespace SkillLabSpatialExport;

namespace
{
	class FCaptureIPCReader final : public FRunnable
	{
	public:
		FCaptureIPCReader(TQueue<FString, EQueueMode::Mpsc>& InQueue, FThreadSafeBool& InStop)
			: Queue(InQueue), Stop(InStop) {}
		virtual uint32 Run() override
		{
			FString Pending;
			while (!Stop)
			{
#if PLATFORM_WINDOWS
				HANDLE Input = GetStdHandle(STD_INPUT_HANDLE);
				const intptr_t CRuntimeHandle = _get_osfhandle(_fileno(stdin));
				if (CRuntimeHandle != -1) Input = reinterpret_cast<HANDLE>(CRuntimeHandle);
				if (!Input || Input == INVALID_HANDLE_VALUE) break;
				DWORD Available = 0;
				if (!PeekNamedPipe(Input, nullptr, 0, nullptr, &Available, nullptr))
				{
					UE_LOG(LogTemp, Warning, TEXT("[SpatialExport] IPC reader PeekNamedPipe failed error=%u"), GetLastError());
					break;
				}
				if (Available == 0) { FPlatformProcess::SleepNoStats(0.005f); continue; }
				DWORD Read = 0;
				const DWORD Amount = FMath::Min<DWORD>(Available, sizeof(Buffer) - 1);
				if (!ReadFile(Input, Buffer, Amount, &Read, nullptr) || Read == 0) { UE_LOG(LogTemp, Warning, TEXT("[SpatialExport] IPC reader ReadFile failed error=%u read=%u"), GetLastError(), Read); break; }
				Buffer[Read] = 0; Pending += UTF8_TO_TCHAR(Buffer);
#else
				if (std::fgets(Buffer, sizeof(Buffer), stdin) != nullptr) Pending += UTF8_TO_TCHAR(Buffer); else break;
#endif
				int32 Newline = INDEX_NONE;
				while ((Newline = Pending.Find(TEXT("\n"))) != INDEX_NONE)
				{
					FString Line = Pending.Left(Newline); Pending.RightChopInline(Newline + 1); Line.TrimStartAndEndInline(); if (!Line.IsEmpty()) Queue.Enqueue(Line);
				}
			}
			return 0;
		}
	private:
		TQueue<FString, EQueueMode::Mpsc>& Queue;
		FThreadSafeBool& Stop;
		char Buffer[1024 * 1024 + 4] = {};
	};

	static TSharedRef<FJsonValue> NullValue() { return MakeShared<FJsonValueNull>(); }
	static FString EventName(const ESkillLabSkillEvent Event)
	{
		switch (Event)
		{
		case ESkillLabSkillEvent::Rejected: return TEXT("request_rejected");
		case ESkillLabSkillEvent::Started: return TEXT("cast_started");
	case ESkillLabSkillEvent::TargetSelected: return TEXT("target_selected");
		case ESkillLabSkillEvent::Hit: return TEXT("target_hit");
		case ESkillLabSkillEvent::EffectApplied:
		case ESkillLabSkillEvent::BuffApplied: return TEXT("effect_applied");
		case ESkillLabSkillEvent::Cancelled: return TEXT("cast_cancelled");
		case ESkillLabSkillEvent::Completed: return TEXT("cast_completed");
		case ESkillLabSkillEvent::SubmissionCommitted: return TEXT("submission_committed");
		default: return FString();
		}
	}
}

void USkillLabSpatialExportSubsystem::StartCaptureIPCReader()
{
	if (CaptureIPCReaderThread) return;
	bCaptureIPCStop = false;
	CaptureIPCReaderThread = FRunnableThread::Create(new FCaptureIPCReader(CaptureIPCIncoming, bCaptureIPCStop), TEXT("SkillLabCaptureIPC"), 0, TPri_Normal);
	UE_LOG(LogTemp, Warning, TEXT("[SpatialExport] IPC reader started thread=%s"), CaptureIPCReaderThread ? TEXT("true") : TEXT("false"));
}

void USkillLabSpatialExportSubsystem::StopCaptureIPCReader()
{
	bCaptureIPCStop = true;
	if (CaptureIPCReaderThread)
	{
		CaptureIPCReaderThread->Kill(true);
		delete CaptureIPCReaderThread;
		CaptureIPCReaderThread = nullptr;
	}
}

void USkillLabSpatialExportSubsystem::SendCaptureIPC(const TSharedRef<FJsonObject>& Message)
{
	if (!bCaptureIPC) return;
	const FString Line = TEXT("SKILLCAPTURE/1 ") + JsonLineText(Message) + TEXT("\n");
	FTCHARToUTF8 Utf8(*Line);
	FScopeLock Lock(&CaptureIPCWriteMutex);
	std::fwrite(Utf8.Get(), 1, Utf8.Length(), stdout);
	std::fflush(stdout);
}

bool USkillLabSpatialExportSubsystem::LoadCaptureIPCRequest()
{
	FString Line;
	if (!CaptureIPCIncoming.Dequeue(Line)) return false;
	if (Line.Len() > 1024 * 1024) { LastError = TEXT("Capture request exceeds 1 MiB"); return false; }
	TSharedPtr<FJsonObject> Envelope;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Line), Envelope) || !Envelope.IsValid())
	{ LastError = TEXT("Capture request envelope is invalid JSON"); return false; }
	FString Protocol, Type, Token;
	Envelope->TryGetStringField(TEXT("protocol"), Protocol);
	Envelope->TryGetStringField(TEXT("type"), Type);
	Envelope->TryGetStringField(TEXT("run_token"), Token);
	if (Protocol != TEXT("skill_capture_v1") || Type != TEXT("request") || Token.IsEmpty())
	{ LastError = TEXT("Capture request envelope protocol/type/token is invalid"); return false; }
	CaptureRunToken = Token;
	const TSharedPtr<FJsonObject>* RequestValue = nullptr;
	if (!Envelope->TryGetObjectField(TEXT("request"), RequestValue) || !RequestValue || !RequestValue->IsValid())
	{ LastError = TEXT("Capture request object is missing"); return false; }
	Request = *RequestValue;
	Request->TryGetNumberField(TEXT("warmup_seconds"), WarmupSeconds);
	Request->TryGetNumberField(TEXT("pre_request_seconds"), PreRequestSeconds);
	Request->TryGetNumberField(TEXT("duration_seconds"), DurationSeconds);
	Request->TryGetNumberField(TEXT("timeout_seconds"), TimeoutSeconds);
	bTestMode = Request->HasField(TEXT("test_intent"));
	if (bTestMode)
	{
		const TSharedPtr<FJsonObject>* Policy = nullptr; double TargetCount = 0.0; double PolicyTimeout = 0.0;
		if (!Request->TryGetObjectField(TEXT("effective_test_policy"), Policy) || !Policy || !Policy->IsValid()
			|| !(*Policy)->TryGetStringField(TEXT("target_category"), TestTargetCategory)
			|| !(*Policy)->TryGetNumberField(TEXT("target_count"), TargetCount)
			|| !(*Policy)->TryGetNumberField(TEXT("post_cast_seconds"), PostCastSeconds)
			|| !(*Policy)->TryGetNumberField(TEXT("max_run_seconds"), PolicyTimeout))
		{ LastError = TEXT("effective_test_policy is invalid"); return false; }
		TestTargetCount = FMath::Max(1, FMath::RoundToInt(TargetCount));
		if (!FMath::IsFinite(TimeoutSeconds) || TimeoutSeconds <= 0.0 || !FMath::IsNearlyEqual(PolicyTimeout, TimeoutSeconds, 0.001))
		{ LastError = TEXT("Capture timeout is invalid"); return false; }
	}
	double SampleHz = 30.0;
	Request->TryGetNumberField(TEXT("sample_hz"), SampleHz);
	if (SampleHz > 0.0 && FMath::IsFinite(SampleHz)) SampleInterval = 1.0 / SampleHz;
	if (bCaptureIPC) SampleInterval = 1.0 / 30.0;
	Request->TryGetStringField(TEXT("run_id"), RunId);
	if (RunId.IsEmpty()) { LastError = TEXT("Capture run_id is missing"); return false; }
	const double KnownBudget = WarmupSeconds + PreRequestSeconds + (bTestMode ? PostCastSeconds : DurationSeconds);
	RunDeadlineWallTime = SessionStartWall + TimeoutSeconds - FMath::Min(5.0, FMath::Max(0.0, TimeoutSeconds - KnownBudget) * 0.5);
	bCaptureIPCRequestReceived = true;
	UE_LOG(LogTemp, Warning, TEXT("[SpatialExport] IPC request accepted run_id=%s token_length=%d"), *RunId, CaptureRunToken.Len());
	return true;
}

void USkillLabSpatialExportSubsystem::PollCaptureIPC()
{
	if (!bCaptureIPC || State == EState::Finished || bCaptureProtocolFailed) return;
	if (!bCaptureIPCRequestReceived)
	{
		if (LoadCaptureIPCRequest())
		{
			if (GetWorld() && GetWorld()->HasBegunPlay() && State == EState::WaitingWorld) { State = EState::Warmup; SetPhase(TEXT("warmup")); }
		}
		else if (!LastError.IsEmpty()) { bCaptureProtocolFailed = true; Fail(LastError); return; }
		else return;
	}
	FString Line;
	while (CaptureIPCIncoming.Dequeue(Line))
	{
		TSharedPtr<FJsonObject> Envelope;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Line), Envelope) || !Envelope.IsValid()) continue;
		FString Protocol, Type, Token;
		Envelope->TryGetStringField(TEXT("protocol"), Protocol); Envelope->TryGetStringField(TEXT("type"), Type); Envelope->TryGetStringField(TEXT("run_token"), Token);
		if (Protocol != TEXT("skill_capture_v1") || Token != CaptureRunToken) { bCaptureProtocolFailed = true; Fail(TEXT("Capture IPC acknowledgement token mismatch")); return; }
		if (Type == TEXT("output_directory_failed")) { bCaptureProtocolFailed = true; Envelope->TryGetStringField(TEXT("reason"), LastError); Fail(LastError.IsEmpty() ? TEXT("Capture output directory creation failed") : LastError); return; }
		if (Type != TEXT("output_directory_ready")) continue;
		FString AckPath;
		if (!Envelope->TryGetStringField(TEXT("output_dir"), AckPath) || FPaths::IsRelative(AckPath)) { bCaptureProtocolFailed = true; Fail(TEXT("Capture output directory is not absolute")); return; }
		AckPath = FPaths::ConvertRelativePathToFull(AckPath); FPaths::NormalizeFilename(AckPath);
		FString Root = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("Docs/ArtWorkflow/SkillCaptures")));
		FPaths::NormalizeFilename(Root);
		const FString FinalRunId = FPaths::GetCleanFilename(AckPath);
		const FString RunPrefix = RunId.Left(16);
		if (!AckPath.StartsWith(Root + TEXT("/"), ESearchCase::IgnoreCase) || !FinalRunId.StartsWith(RunPrefix, ESearchCase::CaseSensitive)
			|| FinalRunId.Len() != 24)
		{ bCaptureProtocolFailed = true; Fail(TEXT("Capture output directory is outside the allowed root or RunId format")); return; }
		for (int32 Index = 16; Index < FinalRunId.Len(); ++Index)
			if (!FChar::IsHexDigit(FinalRunId[Index])) { bCaptureProtocolFailed = true; Fail(TEXT("Capture output RunId suffix is invalid")); return; }
		OutputDirectory = AckPath; RunId = FinalRunId; bCaptureOutputDirectoryReady = true;
		UE_LOG(LogTemp, Warning, TEXT("[SpatialExport] output directory ack accepted run_id=%s"), *RunId);
	}
}

void USkillLabSpatialExportSubsystem::SendCaptureIdentityReady()
{
	if (bCaptureIdentitySent || !Caster.IsValid() || !Request.IsValid()) return;
	TSharedRef<FJsonObject> Identity = MakeShared<FJsonObject>();
	FString ProjectPath; Request->TryGetStringField(TEXT("project_path"), ProjectPath);
	Identity->SetStringField(TEXT("project"), FPaths::GetBaseFilename(ProjectPath.IsEmpty() ? FApp::GetProjectName() : ProjectPath));
	Identity->SetStringField(TEXT("map"), Request->GetStringField(TEXT("map")));
	Identity->SetStringField(TEXT("full_character_identity"), Caster->GetClass()->GetPathName());
	Identity->SetStringField(TEXT("character_label"), Caster->GetActorNameOrLabel());
	Identity->SetStringField(TEXT("skill_id"), Request->GetStringField(TEXT("skill_id")));
	TSharedRef<FJsonObject> Message = MakeShared<FJsonObject>(); Message->SetStringField(TEXT("protocol"), TEXT("skill_capture_v1")); Message->SetStringField(TEXT("type"), TEXT("identity_ready")); Message->SetStringField(TEXT("run_token"), CaptureRunToken); Message->SetObjectField(TEXT("identity"), Identity); Message->SetStringField(TEXT("run_id"), RunId);
	SendCaptureIPC(Message); bCaptureIdentitySent = true;
	UE_LOG(LogTemp, Warning, TEXT("[SpatialExport] identity_ready emitted run_id=%s pawn=%s"), *RunId, *Caster->GetClass()->GetPathName());
}

void USkillLabSpatialExportSubsystem::CaptureEnsureWindow(const FString& AnchorEventId, const FString& AnchorEvent, const double AnchorTime)
{
	const double Start = AnchorTime - 0.1, End = AnchorTime + 0.1;
	const bool bFailureAnchor = AnchorEvent == TEXT("cast_cancelled") || AnchorEvent == TEXT("cast_failed") || AnchorEvent == TEXT("cast_completed");
	const bool bReleaseAnchor = AnchorEvent == TEXT("object_spawned") || AnchorEvent == TEXT("release_notify") || AnchorEvent == TEXT("submission_committed");
	const FString WindowId = bReleaseAnchor ? TEXT("release") : bFailureAnchor ? TEXT("failure") : TEXT("impact");
	TArray<int32> Overlaps;
	for (int32 Index = 0; Index < CaptureWindows.Num(); ++Index)
	{
		const TSharedPtr<FJsonObject>& Existing = CaptureWindows[Index];
		const double ExistingStart = Existing->GetNumberField(TEXT("anchor_time_from_request_seconds")) + Existing->GetNumberField(TEXT("start_offset_seconds"));
		const double ExistingEnd = Existing->GetNumberField(TEXT("anchor_time_from_request_seconds")) + Existing->GetNumberField(TEXT("end_offset_seconds"));
		if (Start <= ExistingEnd + 1e-6 && End >= ExistingStart - 1e-6) Overlaps.Add(Index);
	}
	if (Overlaps.IsEmpty())
	{
		FString UniqueWindowId = WindowId;
		for (int32 Suffix = 2; CaptureWindows.ContainsByPredicate([&UniqueWindowId](const TSharedPtr<FJsonObject>& Existing)
			{ return Existing->GetStringField(TEXT("window_id")) == UniqueWindowId; }); ++Suffix)
		{
			UniqueWindowId = FString::Printf(TEXT("%s-%d"), *WindowId, Suffix);
		}
		TSharedRef<FJsonObject> Window = MakeShared<FJsonObject>();
		Window->SetStringField(TEXT("window_id"), UniqueWindowId); Window->SetStringField(TEXT("anchor_event"), AnchorEvent); Window->SetStringField(TEXT("anchor_event_id"), AnchorEventId);
		Window->SetNumberField(TEXT("anchor_time_from_request_seconds"), AnchorTime); Window->SetNumberField(TEXT("start_offset_seconds"), -0.1); Window->SetNumberField(TEXT("end_offset_seconds"), 0.1); Window->SetNumberField(TEXT("target_fps"), 30); Window->SetNumberField(TEXT("expected_frame_count"), 7); Window->SetNumberField(TEXT("actual_frame_count"), 0); Window->SetNumberField(TEXT("actual_fps"), 0);
		CaptureWindows.Add(Window); CaptureWindowFrameTimes.Add(UniqueWindowId, {}); CaptureWindowScheduledTimes.Add(UniqueWindowId, {});
	}
	else
	{
		const int32 PrimaryIndex = Overlaps[0];
		const FString PrimaryId = CaptureWindows[PrimaryIndex]->GetStringField(TEXT("window_id"));
		const double PrimaryAnchor = CaptureWindows[PrimaryIndex]->GetNumberField(TEXT("anchor_time_from_request_seconds"));
		double UnionStart = Start, UnionEnd = End;
		for (const int32 Index : Overlaps)
		{
			const TSharedPtr<FJsonObject>& Existing = CaptureWindows[Index];
			UnionStart = FMath::Min(UnionStart, Existing->GetNumberField(TEXT("anchor_time_from_request_seconds")) + Existing->GetNumberField(TEXT("start_offset_seconds")));
			UnionEnd = FMath::Max(UnionEnd, Existing->GetNumberField(TEXT("anchor_time_from_request_seconds")) + Existing->GetNumberField(TEXT("end_offset_seconds")));
		}
		for (int32 OverlapIndex = Overlaps.Num() - 1; OverlapIndex > 0; --OverlapIndex)
		{
			const int32 AbsorbedIndex = Overlaps[OverlapIndex];
			const FString AbsorbedId = CaptureWindows[AbsorbedIndex]->GetStringField(TEXT("window_id"));
			for (const TSharedPtr<FJsonObject>& Frame : CaptureFrames)
				if (Frame->GetStringField(TEXT("window_id")) == AbsorbedId)
				{
					Frame->SetStringField(TEXT("window_id"), PrimaryId);
					Frame->SetNumberField(TEXT("time_from_anchor_seconds"), Frame->GetNumberField(TEXT("time_from_request_seconds")) - PrimaryAnchor);
				}
			if (TArray<double>* AbsorbedTimes = CaptureWindowFrameTimes.Find(AbsorbedId)) CaptureWindowFrameTimes.FindOrAdd(PrimaryId).Append(*AbsorbedTimes);
			if (TArray<double>* AbsorbedScheduled = CaptureWindowScheduledTimes.Find(AbsorbedId)) CaptureWindowScheduledTimes.FindOrAdd(PrimaryId).Append(*AbsorbedScheduled);
			for (TPair<int32, FString>& PendingOwner : CaptureFrameOwnerByIndex)
				if (PendingOwner.Value == AbsorbedId) PendingOwner.Value = PrimaryId;
			for (FCapturePendingAnchor& PendingAnchor : CapturePendingAnchors)
				if (PendingAnchor.WindowId == AbsorbedId) PendingAnchor.WindowId = PrimaryId;
			CaptureWindowFrameTimes.Remove(AbsorbedId);
			CaptureWindowScheduledTimes.Remove(AbsorbedId);
			CaptureWindows.RemoveAt(AbsorbedIndex);
		}
		TSharedPtr<FJsonObject> Primary = CaptureWindows[PrimaryIndex];
		Primary->SetNumberField(TEXT("start_offset_seconds"), UnionStart - PrimaryAnchor);
		Primary->SetNumberField(TEXT("end_offset_seconds"), UnionEnd - PrimaryAnchor);
		const double UnionSpan = UnionEnd - UnionStart;
		Primary->SetNumberField(TEXT("expected_frame_count"), FMath::IsNearlyEqual(UnionSpan, 0.2, 1e-4) ? 7 : FMath::CeilToInt(UnionSpan * 30.0 - 1e-6) + 1);
	}
	const int32 OwnerIndex = Overlaps.IsEmpty() ? CaptureWindows.Num() - 1 : Overlaps[0];
	const FString OwnerWindowId = CaptureWindows[OwnerIndex]->GetStringField(TEXT("window_id"));
	const double OwnerAnchor = CaptureWindows[OwnerIndex]->GetNumberField(TEXT("anchor_time_from_request_seconds"));
	const double OwnerStart = OwnerAnchor + CaptureWindows[OwnerIndex]->GetNumberField(TEXT("start_offset_seconds"));
	for (FCapturePendingAnchor& PendingAnchor : CapturePendingAnchors)
	{
		if (FMath::IsNearlyEqual(PendingAnchor.TimeFromRequest, AnchorTime, 1e-6))
		{
			if (!PendingAnchor.EventIds.Contains(AnchorEventId)) PendingAnchor.EventIds.Add(AnchorEventId);
			PendingAnchor.WindowId = OwnerWindowId;
			return;
		}
	}
	UE_LOG(LogTemp, Warning, TEXT("[SpatialExport] benchmark_anchor event_id=%s event=%s event_sim=%.9f world_time=%.9f step=%lld world_tick_phase=%.9f owner=%s owner_anchor=%.9f"),
		*AnchorEventId, *AnchorEvent, AnchorTime, GetWorld()->GetTimeSeconds(), CaptureWorldStepId,
		GetWorld()->GetTimeSeconds() - FMath::RoundToDouble(GetWorld()->GetTimeSeconds() * 30.0) / 30.0, *OwnerWindowId, OwnerAnchor);
	// A target_hit and its effect_applied callback can share the exact same
	// timestamp. One composite owns that timestamp; both events remain in the
	// timeline, while the frame keeps the first authoritative anchor event.
	if (const TArray<double>* Scheduled = CaptureWindowScheduledTimes.Find(OwnerWindowId))
		for (const double Existing : *Scheduled)
			if (FMath::IsNearlyEqual(Existing, AnchorTime, 1e-5))
			{
				const bool bSameTimestampHasProjection = CaptureSpatialObservations.ContainsByPredicate([&](const TSharedPtr<FJsonObject>& Spatial)
				{
					FString SpatialEventId;
					const TArray<TSharedPtr<FJsonValue>>* Projections = nullptr;
					return Spatial.IsValid() && Spatial->TryGetStringField(TEXT("event_id"), SpatialEventId)
						&& SpatialEventId != AnchorEventId
						&& FMath::IsNearlyEqual(Spatial->GetNumberField(TEXT("time_from_request_seconds")), AnchorTime, 1e-6)
						&& Spatial->TryGetArrayField(TEXT("diagnostic_projections"), Projections)
						&& Projections && !Projections->IsEmpty();
				});
				if (!bSameTimestampHasProjection)
				{
					const bool bHasSpatialWithoutProjection = CaptureSpatialObservations.ContainsByPredicate([&](const TSharedPtr<FJsonObject>& Spatial)
					{
						FString SpatialEventId;
						const TArray<TSharedPtr<FJsonValue>>* Projections = nullptr;
						return Spatial.IsValid() && Spatial->TryGetStringField(TEXT("event_id"), SpatialEventId)
							&& SpatialEventId == AnchorEventId
							&& Spatial->TryGetArrayField(TEXT("diagnostic_projections"), Projections)
							&& Projections && Projections->IsEmpty();
					});
					if (bHasSpatialWithoutProjection)
						CaptureLimitations.AddUnique(TEXT("同刻帧已在空间对象登记前采样，该对象没有同帧诊断投影"));
				}
				return;
			}
	// Preserve pre-event frames from the bounded in-memory ring. Freeze the event
	// sample after this World tick's event callbacks finish so same-time effects
	// and their target observations share the same image and projections.
	for (int32 Index = 0; Index < CaptureRingTimes.Num(); ++Index)
		if (CaptureRingTimes[Index] >= OwnerStart - 1e-5 && CaptureRingTimes[Index] < AnchorTime - 1e-5)
			CaptureQueueCompositeFrame(CaptureRingImages[Index], CaptureRingTimes[Index], FString(), OwnerWindowId,
				CaptureRingTimes[Index] - OwnerAnchor, CaptureRingCameraMetadata.IsValidIndex(Index) ? CaptureRingCameraMetadata[Index] : nullptr);
	FCapturePendingAnchor& PendingAnchor = CapturePendingAnchors.AddDefaulted_GetRef();
	PendingAnchor.TimeFromRequest = AnchorTime;
	PendingAnchor.EventId = AnchorEventId;
	PendingAnchor.WindowId = OwnerWindowId;
	PendingAnchor.EventIds.Add(AnchorEventId);
}

void USkillLabSpatialExportSubsystem::FlushCapturePendingAnchors()
{
	TArray<FCapturePendingAnchor> PendingAnchors = MoveTemp(CapturePendingAnchors);
	CapturePendingAnchors.Reset();
	for (FCapturePendingAnchor& PendingAnchor : PendingAnchors)
	{
		FString FinalWindowId = PendingAnchor.WindowId;
		const bool bWindowExists = CaptureWindows.ContainsByPredicate([&](const TSharedPtr<FJsonObject>& Window)
		{
			return Window->GetStringField(TEXT("window_id")) == FinalWindowId;
		});
		if (!bWindowExists)
		{
			CaptureLimitations.AddUnique(FString::Printf(TEXT("事件帧 %s 的窗口在采样前已不可用"), *PendingAnchor.EventId));
			continue;
		}
		for (const FString& EventId : PendingAnchor.EventIds)
		{
			if (CaptureEventTypes.FindRef(EventId) != TEXT("target_selected")) continue;
			const bool bHasFeedbackObject = CaptureSpatialObservations.ContainsByPredicate([&](const TSharedPtr<FJsonObject>& Spatial)
			{
				FString SpatialEventId, ObjectBasis;
				return Spatial.IsValid() && Spatial->TryGetStringField(TEXT("event_id"), SpatialEventId)
					&& Spatial->TryGetStringField(TEXT("object_basis"), ObjectBasis)
					&& SpatialEventId == EventId && ObjectBasis == TEXT("feedback_actor_origin");
			});
			if (!bHasFeedbackObject)
				CaptureLimitations.AddUnique(TEXT("TargetSelected 空间反馈对象未生成，仅采集了所选地面点"));
		}
		double WindowAnchor = 0.0;
		for (const TSharedPtr<FJsonObject>& Window : CaptureWindows)
			if (Window->GetStringField(TEXT("window_id")) == FinalWindowId)
			{
				WindowAnchor = Window->GetNumberField(TEXT("anchor_time_from_request_seconds"));
				break;
			}
		CaptureCompositeFrame(PendingAnchor.TimeFromRequest, PendingAnchor.EventId, FinalWindowId,
			PendingAnchor.TimeFromRequest - WindowAnchor, MoveTemp(PendingAnchor.EventIds));
	}
}

void USkillLabSpatialExportSubsystem::CaptureScheduleFrames()
{
	if (!bCaptureIPC || !bRequestAccepted) return;
	const double Time = GetWorld()->GetTimeSeconds() - RequestWorldTime;
	for (const TSharedPtr<FJsonObject>& Window : CaptureWindows)
	{
		const FString WindowId = Window->GetStringField(TEXT("window_id"));
		const double Anchor = Window->GetNumberField(TEXT("anchor_time_from_request_seconds"));
		const double ActualOffset = Time - Anchor;
		if (ActualOffset < Window->GetNumberField(TEXT("start_offset_seconds")) - 1e-6
			|| ActualOffset > Window->GetNumberField(TEXT("end_offset_seconds")) + 1e-6) continue;
		const TArray<double>& Times = CaptureWindowFrameTimes.FindChecked(WindowId);
		const TArray<double>& ScheduledTimes = CaptureWindowScheduledTimes.FindChecked(WindowId);
		bool bTooSoon = false;
		for (const double Existing : Times)
			if (ActualOffset - Existing < (1.0 / 30.0) * 0.75) { bTooSoon = true; break; }
		if (!bTooSoon)
			for (const double Existing : ScheduledTimes)
				if (Time - Existing < (1.0 / 30.0) * 0.75) { bTooSoon = true; break; }
		const double TargetOffset = FMath::RoundToDouble(ActualOffset * 30.0) / 30.0;
		const double TargetTime = Anchor + TargetOffset;
		if (!bTooSoon) CaptureCompositeFrame(Time, FString(), WindowId, ActualOffset);
		if (CaptureBenchmarkLogsRemaining > 0) UE_LOG(LogTemp, Warning, TEXT("[SpatialExport] benchmark_sample_decision step=%lld window=%s target_sim=%.9f actual_sim=%.9f target_offset=%.9f actual_offset=%.9f error_ms=%.3f decision=%s reason=%s pending_png=%d"),
			CaptureWorldStepId, *WindowId, TargetTime, Time, TargetOffset, ActualOffset, (Time - TargetTime) * 1000.0,
			bTooSoon ? TEXT("skip") : TEXT("capture"), bTooSoon ? TEXT("min_interval_or_duplicate_schedule") : TEXT("snapshot_current_world_tick"), CapturePendingAsyncFrames);
	}
}

void USkillLabSpatialExportSubsystem::CaptureFinalizeWindows()
{
	for (const TSharedPtr<FJsonObject>& Window : CaptureWindows)
	{
		const FString Id = Window->GetStringField(TEXT("window_id"));
		const double Anchor = Window->GetNumberField(TEXT("anchor_time_from_request_seconds"));
		const double Start = Window->GetNumberField(TEXT("start_offset_seconds"));
		const double Span = Window->GetNumberField(TEXT("end_offset_seconds")) - Start;
		const int32 Expected = FMath::IsNearlyEqual(Span, 0.2, 1e-4) ? 7 : FMath::CeilToInt(Span * 30.0 - 1e-6) + 1;
		Window->SetNumberField(TEXT("expected_frame_count"), Expected);
		TArray<TSharedPtr<FJsonObject>> WindowFrames;
		for (const TSharedPtr<FJsonObject>& Frame : CaptureFrames) if (Frame->GetStringField(TEXT("window_id")) == Id) WindowFrames.Add(Frame);
		WindowFrames.Sort([](const TSharedPtr<FJsonObject>& A, const TSharedPtr<FJsonObject>& B) { return A->GetNumberField(TEXT("time_from_request_seconds")) < B->GetNumberField(TEXT("time_from_request_seconds")); });
		TArray<double>& Times = CaptureWindowFrameTimes.FindChecked(Id);
		Times.Reset();
		for (const TSharedPtr<FJsonObject>& Frame : CaptureFrames)
			if (Frame->GetStringField(TEXT("window_id")) == Id) Times.Add(Frame->GetNumberField(TEXT("time_from_anchor_seconds")));
		Times.Sort();
		Window->SetNumberField(TEXT("actual_frame_count"), Times.Num());
		const double ActualSpan = Times.Num() > 1 ? Times.Last() - Times[0] : 0.0;
		Window->SetNumberField(TEXT("actual_fps"), ActualSpan > 0.0 ? (Times.Num() - 1) / ActualSpan : 0.0);
		if (Times.Num() < 7) CaptureLimitations.AddUnique(FString::Printf(TEXT("窗口 %s 漏帧，实际 %d/7"), *Id, Times.Num()));
	}
}

void USkillLabSpatialExportSubsystem::RecordCaptureSkillEvent(const FSkillLabSkillResult& Event)
{
	const FString Type = EventName(Event.Event); if (Type.IsEmpty()) return;
	const double Time = Event.Event == ESkillLabSkillEvent::Started && RequestId <= 0 ? 0.0 : FMath::Max(0.0, GetWorld()->GetTimeSeconds() - RequestWorldTime);
	const bool bTargetEvidence = Event.TargetUnitId > 0 || IsValid(Event.TargetActor);
	bool bObservedSpatialPlacement = false;
	if (Event.Event == ESkillLabSkillEvent::TargetSelected)
	{
		if (const auto* Execution = Runtime.IsValid() ? Runtime->FindExecutionByCastId(Event.CastId) : nullptr)
		{
			bObservedSpatialPlacement = Execution->ActiveDefinition.SpatialDefinitions.ContainsByPredicate(
				[](const FSkillLabSpatialDefinition& Spatial)
				{
					return Spatial.Object == ESkillLabSpatialObject::Marker && Spatial.Event == TEXT("TargetSelected");
				});
		}
	}
	const bool bTargetEvent = Event.Event == ESkillLabSkillEvent::TargetSelected || Event.Event == ESkillLabSkillEvent::Hit
		|| Event.Event == ESkillLabSkillEvent::EffectApplied || Event.Event == ESkillLabSkillEvent::BuffApplied;
	const bool bSuccessfulTargetEvent = (Event.Event == ESkillLabSkillEvent::TargetSelected && Event.bSuccess)
		|| (Event.Event == ESkillLabSkillEvent::Hit && Event.bSuccess && bTargetEvidence)
		|| ((Event.Event == ESkillLabSkillEvent::EffectApplied || Event.Event == ESkillLabSkillEvent::BuffApplied)
			&& Event.bEffectApplied && bTargetEvidence);
	if (bTargetEvent && !bSuccessfulTargetEvent)
	{
		CaptureLimitations.AddUnique(FString::Printf(TEXT("忽略无效或失败的 %s 事件，等待 Cast 终态窗口：%s"), *Type, Event.Reason.IsNone() ? TEXT("unknown") : *Event.Reason.ToString()));
		return;
	}
	if (Event.Event == ESkillLabSkillEvent::Hit || Event.Event == ESkillLabSkillEvent::EffectApplied
		|| Event.Event == ESkillLabSkillEvent::BuffApplied) bCaptureAuthoritativeTargetOrEffectObserved = true;
	const FString Id = FString::Printf(TEXT("event-%s-%d-%d-%d"), *Type, Event.RequestId, Event.CastId, CaptureTimeline.Num() + 1);
	TSharedRef<FJsonObject> Item = MakeShared<FJsonObject>(); Item->SetStringField(TEXT("event_id"), Id); Item->SetStringField(TEXT("event_type"), Type); Item->SetNumberField(TEXT("time_from_request_seconds"), Time); Item->SetNumberField(TEXT("request_id"), Event.RequestId); Item->SetNumberField(TEXT("cast_id"), Event.CastId);
	if (Event.TargetUnitId > 0) Item->SetNumberField(TEXT("target_id"), Event.TargetUnitId); else Item->SetField(TEXT("target_id"), NullValue());
	Item->SetStringField(TEXT("result"), Event.Reason.IsNone() ? (Event.bEffectApplied ? TEXT("effect_applied") : Type) : Event.Reason.ToString()); CaptureTimeline.Add(Item); CaptureEventTimes.Add(Id, Time); CaptureEventTypes.Add(Id, Type);
	if (IsValid(Event.TargetActor) && Event.Event != ESkillLabSkillEvent::TargetSelected) Item->SetStringField(TEXT("target_actor_path"), Event.TargetActor->GetPathName());
	else Item->SetField(TEXT("target_actor_path"), NullValue());
	if (Event.SubmissionKey.IsSet()) Item->SetStringField(TEXT("submission_id"), Event.SubmissionKey.Id.ToString());
	else Item->SetField(TEXT("submission_id"), NullValue());
	if (!Event.EffectInstanceId.IsNone()) Item->SetStringField(TEXT("effect_instance_id"), Event.EffectInstanceId.ToString());
	else Item->SetField(TEXT("effect_instance_id"), NullValue());
	if (!Event.EffectOperationId.IsNone()) Item->SetStringField(TEXT("effect_operation_id"), Event.EffectOperationId.ToString());
	else Item->SetField(TEXT("effect_operation_id"), NullValue());
	if (Event.Event == ESkillLabSkillEvent::Started)
	{
		if (const auto* Execution = Runtime.IsValid() ? Runtime->FindExecutionByCastId(Event.CastId) : nullptr)
		{
			const FSkillLabSkillDefinition& Definition = Execution->ActiveDefinition;
			auto AddParameter = [this](const FString& Name, const FString& Label, const TSharedPtr<FJsonValue>& Value, const FString& Unit, const FString& Meaning)
			{
				TSharedRef<FJsonObject> P = MakeShared<FJsonObject>(); P->SetStringField(TEXT("name"), Name); P->SetStringField(TEXT("label"), Label); P->SetField(TEXT("value"), Value); if (Unit.IsEmpty()) P->SetField(TEXT("unit"), NullValue()); else P->SetStringField(TEXT("unit"), Unit); P->SetStringField(TEXT("meaning"), Meaning); P->SetStringField(TEXT("source"), TEXT("本次接受的有效技能定义")); CaptureEffectiveParameters.Add(P);
			};
			AddParameter(TEXT("cost"), TEXT("技能消耗"), MakeShared<FJsonValueNumber>(Definition.Cost), TEXT("resource"), TEXT("本次技能实际消耗"));
			AddParameter(TEXT("cooldown"), TEXT("冷却时间"), MakeShared<FJsonValueNumber>(Definition.Cooldown), TEXT("s"), TEXT("本次技能实际冷却"));
			AddParameter(TEXT("range_cm"), TEXT("技能范围"), MakeShared<FJsonValueNumber>(Definition.Range), TEXT("cm"), TEXT("本次技能有效范围"));
			if (Definition.Radius > 0.0f) AddParameter(TEXT("radius_cm"), TEXT("技能半径"), MakeShared<FJsonValueNumber>(Definition.Radius), TEXT("cm"), TEXT("本次技能有效半径"));
			TArray<TSharedPtr<FJsonObject>> SpatialParameters;
			AppendCaptureSpatialDefinitionParameters(Definition, SpatialParameters);
			CaptureEffectiveParameters.Append(SpatialParameters);
		}
	}
	if (Event.Event == ESkillLabSkillEvent::EffectApplied || Event.Event == ESkillLabSkillEvent::BuffApplied)
	{
		bool bDuplicateEffect = false;
		for (const TSharedPtr<FJsonObject>& Existing : CaptureEffects)
		{
			FString ExistingInstance, ExistingSubmission, ExistingOperation;
			Existing->TryGetStringField(TEXT("effect_instance_id"), ExistingInstance);
			Existing->TryGetStringField(TEXT("submission_id"), ExistingSubmission);
			Existing->TryGetStringField(TEXT("effect_operation_id"), ExistingOperation);
			const bool bSameInstance = !Event.EffectInstanceId.IsNone() && ExistingInstance == Event.EffectInstanceId.ToString();
			const bool bSameOperation = !Event.EffectOperationId.IsNone() && ExistingOperation == Event.EffectOperationId.ToString();
			const bool bSameSubmissionAndTarget = Event.SubmissionKey.IsSet()
				&& ExistingSubmission == Event.SubmissionKey.Id.ToString()
				&& Existing->GetStringField(TEXT("target_actor_path")) == (IsValid(Event.TargetActor) ? Event.TargetActor->GetPathName() : FString());
			if (bSameInstance || bSameOperation || bSameSubmissionAndTarget) { bDuplicateEffect = true; break; }
		}
		if (!bDuplicateEffect)
		{
			TSharedRef<FJsonObject> Effect = MakeShared<FJsonObject>();
			Effect->SetStringField(TEXT("event_id"), Id); Effect->SetNumberField(TEXT("request_id"), Event.RequestId); Effect->SetNumberField(TEXT("cast_id"), Event.CastId);
			if (Event.TargetUnitId > 0) Effect->SetNumberField(TEXT("target_id"), Event.TargetUnitId); else Effect->SetField(TEXT("target_id"), NullValue());
			if (IsValid(Event.TargetActor)) Effect->SetStringField(TEXT("target_actor_path"), Event.TargetActor->GetPathName()); else Effect->SetField(TEXT("target_actor_path"), NullValue());
			if (Event.SubmissionKey.IsSet()) Effect->SetStringField(TEXT("submission_id"), Event.SubmissionKey.Id.ToString()); else Effect->SetField(TEXT("submission_id"), NullValue());
			if (!Event.EffectInstanceId.IsNone()) Effect->SetStringField(TEXT("effect_instance_id"), Event.EffectInstanceId.ToString()); else Effect->SetField(TEXT("effect_instance_id"), NullValue());
			if (!Event.EffectOperationId.IsNone()) Effect->SetStringField(TEXT("effect_operation_id"), Event.EffectOperationId.ToString()); else Effect->SetField(TEXT("effect_operation_id"), NullValue());
			Effect->SetStringField(TEXT("effect_type"), UEnum::GetValueAsString(Event.Effect));
			if (Event.bEffectApplied)
			{
				Effect->SetNumberField(TEXT("requested_amount"), Event.RequestedAmount); Effect->SetNumberField(TEXT("actual_amount"), Event.ActualAmount); Effect->SetNumberField(TEXT("value_before"), Event.HealthBefore); Effect->SetNumberField(TEXT("value_after"), Event.HealthAfter);
			}
			else
			{
				Effect->SetField(TEXT("requested_amount"), NullValue()); Effect->SetField(TEXT("actual_amount"), NullValue()); Effect->SetField(TEXT("value_before"), NullValue()); Effect->SetField(TEXT("value_after"), NullValue());
			}
			Effect->SetNumberField(TEXT("time_from_request_seconds"), Time); CaptureEffects.Add(Effect);
		}
	}
	for (const TWeakObjectPtr<ASkillLabSkillFeedbackActor>& Feedback : ObservedFeedbackActors)
	{
		ASkillLabSkillFeedbackActor* Actor = Feedback.Get();
		if (!IsValid(Actor) || Actor->GetObservedRequestId() != Event.RequestId || Actor->GetObservedCastId() != Event.CastId
			|| Actor->GetObservedBindingName().IsNone()) continue;
		const FString ObservedEvent = Actor->GetObservedEventName().ToString();
		const bool bMatchesType = (Type == TEXT("target_selected") && ObservedEvent.Contains(TEXT("TargetSelected")))
			|| (Type == TEXT("target_hit") && ObservedEvent.Contains(TEXT("Hit")))
			|| (Type == TEXT("effect_applied") && (ObservedEvent.Contains(TEXT("EffectApplied")) || ObservedEvent.Contains(TEXT("BuffApplied"))));
		if (!bMatchesType) continue;
		const bool bAlreadyRecorded = CaptureSpatialObservations.ContainsByPredicate([&](const TSharedPtr<FJsonObject>& Spatial)
		{
			FString ExistingEvent, ExistingObject;
			return Spatial.IsValid() && Spatial->TryGetStringField(TEXT("event_id"), ExistingEvent)
				&& Spatial->TryGetStringField(TEXT("object_id"), ExistingObject)
				&& ExistingEvent == Id && ExistingObject == Actor->GetPathName();
		});
		if (!bAlreadyRecorded) RecordCaptureSpatialFeedbackActor(Actor, Event, Id, Time);
	}
	if (Type == TEXT("submission_committed"))
	{
		bool bHasReleaseAnchor = false;
		for (const TPair<FString, FString>& Existing : CaptureEventTypes)
			if (Existing.Key != Id && (Existing.Value == TEXT("object_spawned") || Existing.Value == TEXT("release_notify") || Existing.Value == TEXT("submission_committed"))) { bHasReleaseAnchor = true; break; }
		if (!bHasReleaseAnchor) CaptureEnsureWindow(Id, Type, Time);
	}
	const bool bTerminalFailureWindow = (Type == TEXT("cast_completed") || Type == TEXT("cast_cancelled") || Type == TEXT("cast_failed"))
		&& !bCaptureAuthoritativeTargetOrEffectObserved;
	RecordCaptureSkillSpatialObservation(Event, Id, Type, Time, bObservedSpatialPlacement, bTerminalFailureWindow);
	if (bObservedSpatialPlacement || Type == TEXT("target_hit") || Type == TEXT("effect_applied") || bTerminalFailureWindow)
		CaptureEnsureWindow(Id, Type, Time);
}

void USkillLabSpatialExportSubsystem::RecordCaptureRequestResult(const FSkillLabSkillResult& Event)
{
	const FString Type = Event.bSuccess || Event.CastId > 0 ? TEXT("request_accepted") : TEXT("request_rejected");
	const FString Id = FString::Printf(TEXT("event-%s-%d"), *Type, CaptureTimeline.Num() + 1);
	TSharedRef<FJsonObject> Item = MakeShared<FJsonObject>(); Item->SetStringField(TEXT("event_id"), Id); Item->SetStringField(TEXT("event_type"), Type); Item->SetNumberField(TEXT("time_from_request_seconds"), 0.0); Item->SetNumberField(TEXT("request_id"), Event.RequestId); Item->SetNumberField(TEXT("cast_id"), Event.CastId); Item->SetField(TEXT("target_id"), NullValue()); Item->SetStringField(TEXT("result"), Type == TEXT("request_accepted") ? TEXT("accepted") : Event.Reason.ToString()); Item->SetField(TEXT("target_actor_path"), NullValue()); Item->SetField(TEXT("submission_id"), NullValue()); Item->SetField(TEXT("effect_instance_id"), NullValue()); Item->SetField(TEXT("effect_operation_id"), NullValue()); CaptureTimeline.Insert(Item, 0); CaptureEventTimes.Add(Id, 0.0); CaptureEventTypes.Add(Id, Type);
}

void USkillLabSpatialExportSubsystem::RecordCaptureAnimationNotify(const FSkillLabCastExecutionToken& Token, UAnimSequenceBase* Animation, const FGameplayTag EventTag, const bool bStateEnd, const bool bForwarded)
{
	if (!bForwarded || !bRequestAccepted || Token.CastId != CapturedCastId) return;
	const double Time = FMath::Max(0.0, GetWorld()->GetTimeSeconds() - RequestWorldTime); const FString Id = FString::Printf(TEXT("event-release_notify-%d"), CaptureTimeline.Num() + 1);
	TSharedRef<FJsonObject> Item = MakeShared<FJsonObject>(); Item->SetStringField(TEXT("event_id"), Id); Item->SetStringField(TEXT("event_type"), TEXT("release_notify")); Item->SetNumberField(TEXT("time_from_request_seconds"), Time); Item->SetNumberField(TEXT("request_id"), RequestId); Item->SetNumberField(TEXT("cast_id"), CapturedCastId); Item->SetField(TEXT("target_id"), NullValue()); Item->SetStringField(TEXT("result"), TEXT("forwarded")); Item->SetField(TEXT("target_actor_path"), NullValue()); Item->SetField(TEXT("submission_id"), NullValue()); Item->SetField(TEXT("effect_instance_id"), NullValue()); Item->SetField(TEXT("effect_operation_id"), NullValue()); CaptureTimeline.Add(Item); CaptureEventTimes.Add(Id, Time); CaptureEventTypes.Add(Id, TEXT("release_notify"));
	bool bHasReleaseAnchor = false;
	for (const TPair<FString, FString>& Existing : CaptureEventTypes)
		if (Existing.Key != Id && (Existing.Value == TEXT("object_spawned") || Existing.Value == TEXT("release_notify") || Existing.Value == TEXT("submission_committed"))) { bHasReleaseAnchor = true; break; }
	if (!bHasReleaseAnchor) CaptureEnsureWindow(Id, TEXT("release_notify"), Time);
}

void USkillLabSpatialExportSubsystem::LogCaptureBenchmarkSummary()
{
	if (!bCaptureIPC || CaptureWorldTickTrace.IsEmpty()) return;
	TArray<double> WallIntervals, TickBodyMs, SimIntervals;
	for (const FCaptureWorldTickBenchmarkRecord& Tick : CaptureWorldTickTrace)
	{
		// StartToStartWall is recorded at WorldTickStart. Recompute from the
		// adjacent trace entries so AdvanceSession cannot alter the statistic.
		const int32 TickIndex = &Tick - CaptureWorldTickTrace.GetData();
		if (TickIndex > 0)
		{
			const double StartInterval = Tick.StartWall - CaptureWorldTickTrace[TickIndex - 1].StartWall;
			if (StartInterval > 0.0) WallIntervals.Add(StartInterval * 1000.0);
		}
		if (Tick.EndWall >= Tick.StartWall) TickBodyMs.Add((Tick.EndWall - Tick.StartWall) * 1000.0);
		if (Tick.EndSim >= Tick.StartSim) SimIntervals.Add(Tick.EndSim - Tick.StartSim);
	}
	auto Quantile = [](TArray<double>& Values, const double Q)
	{
		if (Values.IsEmpty()) return 0.0;
		Values.Sort();
		return Values[FMath::Clamp(FMath::CeilToInt((Values.Num() - 1) * Q), 0, Values.Num() - 1)];
	};
	const double WallP50 = Quantile(WallIntervals, 0.50), WallP95 = Quantile(WallIntervals, 0.95), WallP99 = Quantile(WallIntervals, 0.99), WallMax = WallIntervals.IsEmpty() ? 0.0 : WallIntervals.Last();
	const double BodyP50 = Quantile(TickBodyMs, 0.50), BodyP95 = Quantile(TickBodyMs, 0.95), BodyP99 = Quantile(TickBodyMs, 0.99), BodyMax = TickBodyMs.IsEmpty() ? 0.0 : TickBodyMs.Last();
	const double SimP50 = Quantile(SimIntervals, 0.50), SimP95 = Quantile(SimIntervals, 0.95), SimP99 = Quantile(SimIntervals, 0.99), SimMax = SimIntervals.IsEmpty() ? 0.0 : SimIntervals.Last();
	UE_LOG(LogTemp, Warning, TEXT("[SpatialExport] benchmark_summary mode=%s fixed_step=%s paced=%s world_ticks=%d sim_steps_missed=%lld sample_interval=%.9f world_start_to_start_ms[p50/p95/p99/max]=%.3f/%.3f/%.3f/%.3f world_body_ms[p50/p95/p99/max]=%.3f/%.3f/%.3f/%.3f world_sim_dt_s[p50/p95/p99/max]=%.9f/%.9f/%.9f/%.9f png_queue_high_water=%d gpu_timestamp=unavailable"),
		*CaptureExperimentMode, bCaptureFixedStepApplied ? TEXT("true") : TEXT("false"), GEngine && GEngine->bUseFixedFrameRate ? TEXT("true") : TEXT("false"),
		CaptureWorldTickTrace.Num(), CaptureMissedSimSteps, SampleInterval, WallP50, WallP95, WallP99, WallMax, BodyP50, BodyP95, BodyP99, BodyMax,
		SimP50, SimP95, SimP99, SimMax, CaptureAsyncQueueHighWater);
	for (const FCaptureWorldTickBenchmarkRecord& Tick : CaptureWorldTickTrace)
		UE_LOG(LogTemp, Warning, TEXT("[SpatialExport] benchmark_world_tick step=%lld wall_start=%.6f wall_end=%.6f wall_start_to_start_ms=%.3f sim_start=%.9f sim_end=%.9f sim_delta=%.9f input_delta=%.9f app_delta=%.9f game_frame=%llu"),
			Tick.StepId, Tick.StartWall - SessionStartWall, Tick.EndWall - SessionStartWall, Tick.StartToStartWall * 1000.0,
			Tick.StartSim, Tick.EndSim, Tick.EndSim - Tick.StartSim, Tick.InputDelta, Tick.AppDelta, static_cast<unsigned long long>(Tick.GameFrame));
	for (const TSharedPtr<FJsonObject>& Window : CaptureWindows)
	{
		const FString WindowId = Window->GetStringField(TEXT("window_id"));
		const double Anchor = Window->GetNumberField(TEXT("anchor_time_from_request_seconds"));
		const double Start = Window->GetNumberField(TEXT("start_offset_seconds"));
		const double End = Window->GetNumberField(TEXT("end_offset_seconds"));
		const int32 Expected = Window->GetIntegerField(TEXT("expected_frame_count"));
		TSet<int32> UsedFrames;
		for (int32 Slot = 0; Slot < Expected; ++Slot)
		{
			const double TargetOffset = Expected == 1 ? Start : Start + (End - Start) * Slot / (Expected - 1);
			const double TargetTime = Anchor + TargetOffset;
			const TSharedPtr<FJsonObject>* Closest = nullptr;
			double ClosestError = TNumericLimits<double>::Max();
			for (const TSharedPtr<FJsonObject>& Frame : CaptureFrames)
			{
				if (Frame->GetStringField(TEXT("window_id")) != WindowId) continue;
				const int32 FrameIndex = static_cast<int32>(Frame->GetNumberField(TEXT("frame_index")));
				if (UsedFrames.Contains(FrameIndex)) continue;
				const double Error = FMath::Abs(Frame->GetNumberField(TEXT("time_from_request_seconds")) - TargetTime);
				if (Error < ClosestError) { ClosestError = Error; Closest = &Frame; }
			}
			if (Closest)
			{
				UsedFrames.Add(static_cast<int32>((*Closest)->GetNumberField(TEXT("frame_index"))));
				UE_LOG(LogTemp, Warning, TEXT("[SpatialExport] benchmark_slot window=%s slot=%d/%d target_sim=%.9f target_offset=%.9f actual_sim=%.9f actual_offset=%.9f error_ms=%.3f frame=%d anchor=%s"),
					*WindowId, Slot + 1, Expected, TargetTime, TargetOffset, (*Closest)->GetNumberField(TEXT("time_from_request_seconds")),
					(*Closest)->GetNumberField(TEXT("time_from_anchor_seconds")), ((*Closest)->GetNumberField(TEXT("time_from_request_seconds")) - TargetTime) * 1000.0,
					static_cast<int32>((*Closest)->GetNumberField(TEXT("frame_index"))), (*Closest)->GetStringField(TEXT("event_id")) == Window->GetStringField(TEXT("anchor_event_id")) ? TEXT("true") : TEXT("false"));
			}
			else
				UE_LOG(LogTemp, Warning, TEXT("[SpatialExport] benchmark_slot window=%s slot=%d/%d target_sim=%.9f target_offset=%.9f actual_sim=missing error=unavailable reason=no_unique_png"), *WindowId, Slot + 1, Expected, TargetTime, TargetOffset);
		}
	}
}

void USkillLabSpatialExportSubsystem::SendCaptureFacts(const bool bComplete)
{
	if (!bCaptureIPC || bCaptureFactsSent || !bCaptureOutputDirectoryReady) return;
	DrainCaptureAsyncFrames(true);
	CaptureFinalizeWindows();
	LogCaptureBenchmarkSummary();
	if (!Errors.IsEmpty())
	{
		const FString Phase = FailurePhase.IsEmpty() ? CurrentPhase : FailurePhase;
		for (const FString& Error : Errors)
			CaptureLimitations.AddUnique(FString::Printf(TEXT("UE failure phase=%s: %s"), *Phase, *Error));
	}
	bool bAccepted = false, bRelease = false, bImpact = false;
	for (const TSharedPtr<FJsonObject>& Event : CaptureTimeline)
	{
		const FString Type = Event->GetStringField(TEXT("event_type"));
		bAccepted |= Type == TEXT("request_accepted"); bRelease |= Type == TEXT("object_spawned") || Type == TEXT("release_notify"); bImpact |= Type == TEXT("target_hit") || Type == TEXT("effect_applied");
	}
	if (!bAccepted) CaptureMissingEvents.AddUnique(TEXT("未观察到 request_accepted"));
	if (!bRelease) CaptureMissingEvents.AddUnique(TEXT("未观察到 object_spawned 或 release_notify"));
	if (!bImpact && bAccepted) CaptureMissingEvents.AddUnique(TEXT("未观察到 target_hit/effect_applied"));
	TSharedRef<FJsonObject> Facts = MakeShared<FJsonObject>(); Facts->SetNumberField(TEXT("schema_version"), 1); Facts->SetStringField(TEXT("run_id"), RunId); Facts->SetStringField(TEXT("status"), bComplete && CaptureLimitations.IsEmpty() && Errors.IsEmpty() ? TEXT("complete") : TEXT("partial")); Facts->SetStringField(TEXT("started_at"), SessionStartedAt); Facts->SetStringField(TEXT("ended_at"), UtcNow());
	TSharedRef<FJsonObject> Identity = MakeShared<FJsonObject>(); FString ProjectPath; Request->TryGetStringField(TEXT("project_path"), ProjectPath); Identity->SetStringField(TEXT("project"), FPaths::GetBaseFilename(ProjectPath.IsEmpty() ? FApp::GetProjectName() : ProjectPath)); Identity->SetStringField(TEXT("map"), Request->GetStringField(TEXT("map"))); Identity->SetStringField(TEXT("character_id"), Caster.IsValid() ? Caster->GetClass()->GetPathName() : FString()); Identity->SetStringField(TEXT("character_label"), Caster.IsValid() ? Caster->GetActorNameOrLabel() : FString()); Identity->SetStringField(TEXT("skill_id"), Request->GetStringField(TEXT("skill_id"))); Facts->SetObjectField(TEXT("identity"), Identity);
	TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>(); FString Category, Intent; const TSharedPtr<FJsonObject>* TestIntent = nullptr; if (Request->TryGetObjectField(TEXT("test_intent"), TestIntent) && TestIntent && TestIntent->IsValid()) { (*TestIntent)->TryGetStringField(TEXT("target_category"), Category); (*TestIntent)->TryGetStringField(TEXT("intent"), Intent); } if (Category.IsEmpty()) Req->SetField(TEXT("target_category"), NullValue()); else Req->SetStringField(TEXT("target_category"), Category); if (Intent.IsEmpty()) { Req->SetField(TEXT("intent"), NullValue()); CaptureLimitations.AddUnique(TEXT("本次输入未提供自然语言测试意图，判断目的只能依据 target_category/overrides")); } else Req->SetStringField(TEXT("intent"), Intent); TSharedRef<FJsonObject> Overrides = MakeShared<FJsonObject>(); if (TestIntent && *TestIntent) for (const auto& Pair : (*TestIntent)->Values) Overrides->SetField(Pair.Key, Pair.Value); Req->SetObjectField(TEXT("overrides"), Overrides); Facts->SetObjectField(TEXT("request"), Req);
	Facts->SetArrayField(TEXT("effective_parameters"), [&](){ TArray<TSharedPtr<FJsonValue>> A; for (const auto& V : CaptureEffectiveParameters) A.Add(MakeShared<FJsonValueObject>(V)); return A; }());
	Facts->SetArrayField(TEXT("timeline"), [&](){ TArray<TSharedPtr<FJsonValue>> A; for (const auto& V : CaptureTimeline) A.Add(MakeShared<FJsonValueObject>(V)); return A; }()); Facts->SetArrayField(TEXT("effects"), [&](){ TArray<TSharedPtr<FJsonValue>> A; for (const auto& V : CaptureEffects) A.Add(MakeShared<FJsonValueObject>(V)); return A; }()); Facts->SetArrayField(TEXT("spatial_observations"), [&](){ TArray<TSharedPtr<FJsonValue>> A; for (const auto& V : CaptureSpatialObservations) A.Add(MakeShared<FJsonValueObject>(V)); return A; }());
	TSharedRef<FJsonObject> Capture = MakeShared<FJsonObject>(); Capture->SetArrayField(TEXT("views"), BuildCaptureViews()); Capture->SetArrayField(TEXT("composite_resolution"), {MakeShared<FJsonValueNumber>(1280), MakeShared<FJsonValueNumber>(720)}); auto ToArray = [](const TArray<TSharedPtr<FJsonObject>>& Values){ TArray<TSharedPtr<FJsonValue>> A; for (const auto& V : Values) A.Add(MakeShared<FJsonValueObject>(V)); return A; }; Capture->SetArrayField(TEXT("windows"), ToArray(CaptureWindows)); Capture->SetArrayField(TEXT("frames"), ToArray(CaptureFrames)); if (bCaptureObservationStarted) { Capture->SetNumberField(TEXT("observation_started_at_seconds"), CaptureObservationStart); Capture->SetNumberField(TEXT("observation_ended_at_seconds"), CaptureObservationEnd); } else { Capture->SetField(TEXT("observation_started_at_seconds"), NullValue()); Capture->SetField(TEXT("observation_ended_at_seconds"), NullValue()); } Facts->SetObjectField(TEXT("capture"), Capture);
	TArray<TSharedPtr<FJsonValue>> Missing; for (const FString& V : CaptureMissingEvents) Missing.Add(MakeShared<FJsonValueString>(V)); Facts->SetArrayField(TEXT("missing_events"), Missing); TArray<TSharedPtr<FJsonValue>> Limits; for (const FString& V : CaptureLimitations) Limits.Add(MakeShared<FJsonValueString>(V)); Facts->SetArrayField(TEXT("limitations"), Limits); TSharedRef<FJsonObject> Storage = MakeShared<FJsonObject>(); Storage->SetNumberField(TEXT("file_count"), CaptureFrames.Num() + 2); Storage->SetNumberField(TEXT("total_bytes"), 0); Storage->SetNumberField(TEXT("frame_count"), CaptureFrames.Num()); Storage->SetNumberField(TEXT("frame_bytes"), 0); Facts->SetObjectField(TEXT("storage"), Storage);
	UE_LOG(LogTemp, Warning, TEXT("[SpatialExport] facts publish timeline=%d windows=%d frames=%d pending_async=%d next_frame=%d"), CaptureTimeline.Num(), CaptureWindows.Num(), CaptureFrames.Num(), CapturePendingAsyncFrames, CaptureNextCompletedFrameIndex);
	for (const TSharedPtr<FJsonObject>& Frame : CaptureFrames)
		UE_LOG(LogTemp, Warning, TEXT("[SpatialExport] facts frame index=%d window=%s time=%.6f anchor=%.6f"), static_cast<int32>(Frame->GetNumberField(TEXT("frame_index"))), *Frame->GetStringField(TEXT("window_id")), Frame->GetNumberField(TEXT("time_from_request_seconds")), Frame->GetNumberField(TEXT("time_from_anchor_seconds")));
	TSharedRef<FJsonObject> Message = MakeShared<FJsonObject>(); Message->SetStringField(TEXT("protocol"), TEXT("skill_capture_v1")); Message->SetStringField(TEXT("type"), TEXT("facts")); Message->SetStringField(TEXT("run_token"), CaptureRunToken); Message->SetObjectField(TEXT("facts"), Facts); SendCaptureIPC(Message); bCaptureFactsSent = true;
}
