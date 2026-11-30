#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Engine/TargetPoint.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "../../../SkillLabCharacter.h"
#include "SkillLabSkillFeedbackActor.h"
#include "SkillLabSpatialExportSubsystem.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkillLabSpatialExportCaptureFactsTest,
	"SkillLab.SpatialExport.CaptureFactsProjection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSkillLabSpatialExportCaptureFactsTest::RunTest(const FString&)
{
	TStrongObjectPtr<UWorld> World(UWorld::CreateWorld(EWorldType::Game, false));
	AActor* TargetA = World->SpawnActor<ATargetPoint>(ATargetPoint::StaticClass(), FTransform(FVector(125.0, -40.0, 90.0)));
	AActor* TargetB = World->SpawnActor<ATargetPoint>(ATargetPoint::StaticClass(), FTransform(FVector(620.0, 55.0, 90.0)));
	TestNotNull(TEXT("First target actor exists"), TargetA);
	TestNotNull(TEXT("Second target actor exists"), TargetB);
	if (TargetA && TargetB)
	{
		FVector HitPosition = FVector::ZeroVector;
		FVector EffectPosition = FVector::ZeroVector;
		FVector OtherTargetPosition = FVector::ZeroVector;
		TestTrue(TEXT("Hit position resolves from target actor when result location is default zero"),
			USkillLabSpatialExportSubsystem::ResolveCaptureEventPosition(FVector::ZeroVector, TargetA, HitPosition));
		TestTrue(TEXT("Effect position resolves from the same authoritative target actor"),
			USkillLabSpatialExportSubsystem::ResolveCaptureEventPosition(FVector::ZeroVector, TargetA, EffectPosition));
		TestTrue(TEXT("Different UnitId actor resolves its own world position"),
			USkillLabSpatialExportSubsystem::ResolveCaptureEventPosition(FVector::ZeroVector, TargetB, OtherTargetPosition));
		TestTrue(TEXT("Hit and Effect positions agree"), HitPosition.Equals(EffectPosition));
		TestTrue(TEXT("Different target positions remain distinct"), !HitPosition.Equals(OtherTargetPosition));
		TestTrue(TEXT("First target location is retained"), HitPosition.Equals(FVector(125.0, -40.0, 90.0)));
		TestTrue(TEXT("Second target location is retained"), OtherTargetPosition.Equals(FVector(620.0, 55.0, 90.0)));
	}
	FVector UnknownPosition = FVector::ZeroVector;
	TestFalse(TEXT("Default zero without an actor is unknown"),
		USkillLabSpatialExportSubsystem::ResolveCaptureEventPosition(FVector::ZeroVector, nullptr, UnknownPosition));
	TestTrue(TEXT("Explicit nonzero position remains usable without an actor"),
		USkillLabSpatialExportSubsystem::ResolveCaptureEventPosition(FVector(1.0, 2.0, 3.0), nullptr, UnknownPosition));
	TestTrue(TEXT("Explicit location is preserved"), UnknownPosition.Equals(FVector(1.0, 2.0, 3.0)));

	TStrongObjectPtr<USkillLabSpatialExportSubsystem> EmptyAreaSubsystem(NewObject<USkillLabSpatialExportSubsystem>(World.Get()));
	EmptyAreaSubsystem->bCaptureIPC = true;
	FSkillLabSkillResult EmptyHit;
	EmptyHit.Event = ESkillLabSkillEvent::Hit;
	EmptyHit.RequestId = 1;
	EmptyHit.CastId = 1;
	EmptyHit.Reason = TEXT("AreaEmpty");
	EmptyAreaSubsystem->RecordCaptureSkillEvent(EmptyHit);
	TestEqual(TEXT("AreaEmpty does not become a target_hit timeline event"), EmptyAreaSubsystem->CaptureTimeline.Num(), 0);
	FSkillLabSkillResult EmptyTerminal;
	EmptyTerminal.Event = ESkillLabSkillEvent::Completed;
	EmptyTerminal.RequestId = 1;
	EmptyTerminal.CastId = 1;
	EmptyTerminal.Reason = TEXT("AreaEmpty");
	EmptyAreaSubsystem->RecordCaptureSkillEvent(EmptyTerminal);
	TestEqual(TEXT("AreaEmpty uses the authoritative cast terminal"), EmptyAreaSubsystem->CaptureTimeline.Num(), 1);
	TestEqual(TEXT("AreaEmpty creates a failure window"), EmptyAreaSubsystem->CaptureWindows.Num(), 1);
	if (EmptyAreaSubsystem->CaptureWindows.Num() == 1)
	{
		TestEqual(TEXT("Failure window anchor is cast_completed"), EmptyAreaSubsystem->CaptureWindows[0]->GetStringField(TEXT("anchor_event")), FString(TEXT("cast_completed")));
		TestEqual(TEXT("Failure window id is failure"), EmptyAreaSubsystem->CaptureWindows[0]->GetStringField(TEXT("window_id")), FString(TEXT("failure")));
	}

	TStrongObjectPtr<USkillLabSpatialExportSubsystem> QueueSubsystem(NewObject<USkillLabSpatialExportSubsystem>(World.Get()));
	QueueSubsystem->bCaptureIPC = true;
	QueueSubsystem->bCaptureOutputDirectoryReady = true;
	QueueSubsystem->OutputDirectory = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SpatialExportCaptureFactsQueueTest"));
	TSharedRef<FJsonObject> QueueWindow = MakeShared<FJsonObject>();
	QueueWindow->SetStringField(TEXT("window_id"), TEXT("impact"));
	QueueWindow->SetStringField(TEXT("anchor_event"), TEXT("target_hit"));
	QueueWindow->SetStringField(TEXT("anchor_event_id"), TEXT("event-hit-a"));
	QueueWindow->SetNumberField(TEXT("anchor_time_from_request_seconds"), 1.0);
	QueueWindow->SetNumberField(TEXT("start_offset_seconds"), -0.1);
	QueueWindow->SetNumberField(TEXT("end_offset_seconds"), 0.1);
	QueueWindow->SetNumberField(TEXT("expected_frame_count"), 7);
	QueueSubsystem->CaptureWindows.Add(QueueWindow);
	QueueSubsystem->CaptureWindowFrameTimes.Add(TEXT("impact"), {});
	QueueSubsystem->CaptureWindowScheduledTimes.Add(TEXT("impact"), {});
	TArray<FColor> QueuePixels;
	QueuePixels.SetNumZeroed(1280 * 720);
	QueueSubsystem->Target = TargetA;
	QueueSubsystem->CaptureRingImages.Add(QueuePixels);
	QueueSubsystem->CaptureRingTimes.Add(1.0);
	QueueSubsystem->CaptureRingCameraMetadata.Add(nullptr);
	QueueSubsystem->CaptureRingSpatialStates.Add(QueueSubsystem->CaptureFrameSpatialState());
	QueueSubsystem->CaptureRingSpatialStates.Last().WorldTime = 1.0;
	QueueSubsystem->CaptureEnsureWindow(TEXT("event-hit-b"), TEXT("target_hit"), 1.1);
	TestEqual(TEXT("Event window queues the pre-event pixels"), QueueSubsystem->CaptureFrameIndex, 1);
	const auto* RingState = QueueSubsystem->CaptureFrameSpatialStates.Find(1);
	TestTrue(TEXT("Pre-event pixels carry the same tick's target state into the PNG queue"),
		RingState && RingState->WorldTime == 1.0 && RingState->Actors.Contains(FObjectKey(TargetA)));
	TestFalse(TEXT("Duplicate simulated microsecond timestamp is rejected"), QueueSubsystem->CaptureQueueCompositeFrame(QueuePixels, 1.0000004, FString(), TEXT("impact"), 0.0000004));
	TestTrue(TEXT("Next unique simulated timestamp receives the next frame index"), QueueSubsystem->CaptureQueueCompositeFrame(QueuePixels, 1.1, FString(), TEXT("impact"), 0.1));
	QueueSubsystem->DrainCaptureAsyncFrames(true);
	TestEqual(TEXT("Unique queue timestamps produce two committed frames"), QueueSubsystem->CaptureFrames.Num(), 2);
	if (QueueSubsystem->CaptureFrames.Num() == 2)
	{
		TestEqual(TEXT("First committed frame keeps index one"), QueueSubsystem->CaptureFrames[0]->GetIntegerField(TEXT("frame_index")), 1);
		TestEqual(TEXT("Second committed frame keeps index two"), QueueSubsystem->CaptureFrames[1]->GetIntegerField(TEXT("frame_index")), 2);
	}
	TestEqual(TEXT("Completed async frame map is empty after drain"), QueueSubsystem->CaptureAsyncCompletedByIndex.Num(), 0);
	TestEqual(TEXT("Pending owner map is empty after commit"), QueueSubsystem->CaptureFrameOwnerByIndex.Num(), 0);
	IFileManager::Get().DeleteDirectory(*QueueSubsystem->OutputDirectory, false, true);

	FVector ExplicitOrigin = FVector(1.0, 1.0, 1.0);
	TestTrue(TEXT("Explicit TargetSelected world origin remains a measured point"),
		USkillLabSpatialExportSubsystem::ResolveCaptureEventPosition(FVector::ZeroVector, true, nullptr, ExplicitOrigin));
	TestTrue(TEXT("Explicit world-origin coordinates are preserved"), ExplicitOrigin.Equals(FVector::ZeroVector));

	TStrongObjectPtr<USkillLabSpatialExportSubsystem> ResultSubsystem(NewObject<USkillLabSpatialExportSubsystem>(World.Get()));
	ResultSubsystem->bCaptureIPC = true;
	FSkillLabSkillResult BlockedHit;
	BlockedHit.Event = ESkillLabSkillEvent::Hit; BlockedHit.bSuccess = false; BlockedHit.TargetUnitId = 7; BlockedHit.TargetActor = TargetA; BlockedHit.Reason = TEXT("Blocked"); BlockedHit.RequestId = 1; BlockedHit.CastId = 1;
	ResultSubsystem->RecordCaptureSkillEvent(BlockedHit);
	TestEqual(TEXT("Actor-backed Blocked result is not a target hit"), ResultSubsystem->CaptureTimeline.Num(), 0);
	FSkillLabSkillResult ZeroEffect;
	ZeroEffect.Event = ESkillLabSkillEvent::EffectApplied; ZeroEffect.bEffectApplied = true; ZeroEffect.TargetUnitId = 7; ZeroEffect.TargetActor = TargetA; ZeroEffect.ActualAmount = 0.0f; ZeroEffect.HealthBefore = 100.0f; ZeroEffect.HealthAfter = 100.0f; ZeroEffect.RequestId = 1; ZeroEffect.CastId = 1;
	ResultSubsystem->RecordCaptureSkillEvent(ZeroEffect);
	TestEqual(TEXT("Authoritative zero effect is retained"), ResultSubsystem->CaptureEffects.Num(), 1);
	if (ResultSubsystem->CaptureEffects.Num() == 1)
	{
		TestEqual(TEXT("Zero actual amount is serialized as known zero"), ResultSubsystem->CaptureEffects[0]->GetNumberField(TEXT("actual_amount")), 0.0);
		TestEqual(TEXT("Zero effect preserves known health before"), ResultSubsystem->CaptureEffects[0]->GetNumberField(TEXT("value_before")), 100.0);
		TestEqual(TEXT("Zero effect preserves known health after"), ResultSubsystem->CaptureEffects[0]->GetNumberField(TEXT("value_after")), 100.0);
	}

	TStrongObjectPtr<USkillLabSpatialExportSubsystem> FeedbackSubsystem(NewObject<USkillLabSpatialExportSubsystem>(World.Get()));
	FeedbackSubsystem->bCaptureIPC = true;
	FeedbackSubsystem->Caster = TargetB;
	FeedbackSubsystem->RequestId = 1;
	FeedbackSubsystem->CapturedCastId = 1;
	ASkillLabSkillFeedbackActor* Marker = World->SpawnActor<ASkillLabSkillFeedbackActor>();
	if (!TestNotNull(TEXT("Feedback actor exists"), Marker))
	{
		World->DestroyWorld(false);
		return false;
	}
	FSkillLabSkillResult BurningStarted = ZeroEffect;
	BurningStarted.Event = ESkillLabSkillEvent::BuffApplied;
	BurningStarted.SourceActor = TargetB;
	BurningStarted.Reason = TEXT("BurningStarted");
	BurningStarted.SubmissionKey.Id = FGuid::NewGuid();
	BurningStarted.SubmissionKey.Operation = 1;
	BurningStarted.EffectInstanceId = TEXT("burn-1");
	BurningStarted.EffectOperationId = TEXT("operation-1");
	FSkillLabSkillResult DamageApplied = BurningStarted;
	DamageApplied.Event = ESkillLabSkillEvent::EffectApplied;
	DamageApplied.Reason = TEXT("DamageOverTimeApplied");
	FeedbackSubsystem->RecordCaptureSkillEvent(DamageApplied);

	Marker->SetObservationSource(BurningStarted, TEXT("buff_marker"));
	FSkillLabFeedbackObservation Created;
	Created.Actor = Marker;
	Created.Event = TEXT("feedback_created");
	Created.WorldTimeSeconds = World->GetTimeSeconds();
	FeedbackSubsystem->RecordFeedbackObservation(Created);
	TestTrue(TEXT("Capture receives BuffApplied feedback before its skill callback"), FeedbackSubsystem->CaptureFeedbackPlacements.Contains(Marker));
	bool bAmbiguous = false;
	TestNull(TEXT("Matching target and effect identity cannot turn EffectApplied into BuffApplied"),
		FeedbackSubsystem->FindCaptureFeedbackEvent(*Marker, 0.0, bAmbiguous));
	TestFalse(TEXT("Different raw event kind is not an ambiguous candidate"), bAmbiguous);

	FSkillLabSkillResult OtherTarget = BurningStarted;
	OtherTarget.TargetActor = TargetB;
	OtherTarget.TargetUnitId = 8;
	FeedbackSubsystem->RecordCaptureSkillEvent(OtherTarget);
	FSkillLabSkillResult OtherSubmission = BurningStarted;
	OtherSubmission.SubmissionKey.Id = FGuid::NewGuid();
	OtherSubmission.SubmissionKey.Operation = 2;
	FeedbackSubsystem->RecordCaptureSkillEvent(OtherSubmission);
	FSkillLabSkillResult OtherInstance = BurningStarted;
	OtherInstance.EffectInstanceId = TEXT("burn-2");
	FeedbackSubsystem->RecordCaptureSkillEvent(OtherInstance);
	TestNull(TEXT("Target, submission and effect instance must all agree"),
		FeedbackSubsystem->FindCaptureFeedbackEvent(*Marker, 0.0, bAmbiguous));

	FeedbackSubsystem->RecordCaptureSkillEvent(BurningStarted);
	const auto* FeedbackMatch = FeedbackSubsystem->FindCaptureFeedbackEvent(*Marker, 0.0, bAmbiguous);
	if (TestNotNull(TEXT("The exact BuffApplied event resolves"), FeedbackMatch))
	{
		TestEqual(TEXT("The raw event selects BurningStarted"), FeedbackMatch->EventId,
			FeedbackSubsystem->CaptureTimeline.Last()->GetStringField(TEXT("event_id")));
		TestEqual(TEXT("BuffApplied still has the public effect_applied type"),
			FeedbackSubsystem->CaptureTimeline.Last()->GetStringField(TEXT("event_type")), FString(TEXT("effect_applied")));
	}
	FeedbackSubsystem->RecordCaptureSkillEvent(BurningStarted);
	TestNull(TEXT("Indistinguishable events do not produce an arbitrary match"),
		FeedbackSubsystem->FindCaptureFeedbackEvent(*Marker, 0.0, bAmbiguous));
	TestTrue(TEXT("The ambiguous match is reported"), bAmbiguous);

	FSkillLabSkillResult GroundSelected;
	GroundSelected.Event = ESkillLabSkillEvent::TargetSelected;
	GroundSelected.bSuccess = true;
	GroundSelected.RequestId = 1;
	GroundSelected.CastId = 1;
	GroundSelected.SourceActor = TargetB;
	GroundSelected.TargetLocation = FVector(20.0, 40.0, 0.0);
	FeedbackSubsystem->RecordCaptureSkillEvent(GroundSelected);
	Marker->SetObservationSource(GroundSelected, TEXT("ground_marker"));
	FeedbackMatch = FeedbackSubsystem->FindCaptureFeedbackEvent(*Marker, 0.0, bAmbiguous);
	if (TestNotNull(TEXT("TargetSelected ground marker resolves after its skill callback"), FeedbackMatch))
		TestEqual(TEXT("Ground marker retains TargetSelected"), FeedbackMatch->EventId,
			FeedbackSubsystem->CaptureTimeline.Last()->GetStringField(TEXT("event_id")));
	GroundSelected.TargetLocation.X += 100.0;
	Marker->SetObservationSource(GroundSelected, TEXT("ground_marker"));
	TestNull(TEXT("A different ground point cannot claim the TargetSelected event"),
		FeedbackSubsystem->FindCaptureFeedbackEvent(*Marker, 0.0, bAmbiguous));

	TStrongObjectPtr<USkillLabSpatialExportSubsystem> ReleaseSubsystem(NewObject<USkillLabSpatialExportSubsystem>(World.Get()));
	ReleaseSubsystem->bCaptureIPC = true;
	FSkillLabSkillResult ReleaseSubmission;
	ReleaseSubmission.Event = ESkillLabSkillEvent::SubmissionCommitted;
	ReleaseSubmission.RequestId = 1;
	ReleaseSubmission.CastId = 1;
	ReleaseSubsystem->RecordCaptureSkillEvent(ReleaseSubmission);
	TestEqual(TEXT("Non-projectile submission is a release anchor"), ReleaseSubsystem->CaptureWindows.Num(), 1);
	if (ReleaseSubsystem->CaptureWindows.Num() == 1)
	{
		TestEqual(TEXT("Submission release window uses release id"), ReleaseSubsystem->CaptureWindows[0]->GetStringField(TEXT("window_id")), FString(TEXT("release")));
		TestEqual(TEXT("Submission release window keeps authoritative event"), ReleaseSubsystem->CaptureWindows[0]->GetStringField(TEXT("anchor_event")), FString(TEXT("submission_committed")));
	}

	FSkillLabSkillDefinition Definition;
	Definition.Execution = ESkillLabExecutionTemplate::Projectile;
	FSkillLabSpatialDefinition Projectile;
	Projectile.Name = TEXT("tempSpatialProjectile");
	Projectile.Object = ESkillLabSpatialObject::Projectile;
	Projectile.Event = TEXT("Release");
	Projectile.Offset = FVector(80.0, 0.0, 70.0);
	Definition.SpatialDefinitions.Add(Projectile);
	TArray<TSharedPtr<FJsonObject>> Parameters;
	USkillLabSpatialExportSubsystem::AppendCaptureSpatialDefinitionParameters(Definition, Parameters);
	TestEqual(TEXT("Spatial definition projects effective transform, visual, and collision parameters"), Parameters.Num(), 7);
	const TSharedPtr<FJsonObject>* OffsetParameter = Parameters.FindByPredicate([](const TSharedPtr<FJsonObject>& Parameter)
	{
		FString Name; return Parameter.IsValid() && Parameter->TryGetStringField(TEXT("name"), Name)
			&& Name == TEXT("spatial_tempSpatialProjectile_offset_cm");
	});
	if (OffsetParameter && OffsetParameter->IsValid())
	{
		TestEqual(TEXT("Parameter source is the accepted definition"), (*OffsetParameter)->GetStringField(TEXT("source")), FString(TEXT("本次接受的有效技能定义")));
		TestEqual(TEXT("Parameter unit is centimeters"), (*OffsetParameter)->GetStringField(TEXT("unit")), FString(TEXT("cm")));
		const TArray<TSharedPtr<FJsonValue>>& Value = (*OffsetParameter)->GetArrayField(TEXT("value"));
		TestEqual(TEXT("X offset comes from the supplied definition"), Value[0]->AsNumber(), 80.0);
		TestEqual(TEXT("Y offset comes from the supplied definition"), Value[1]->AsNumber(), 0.0);
		TestEqual(TEXT("Z offset comes from the supplied definition"), Value[2]->AsNumber(), 70.0);
	}
	FActorSpawnParameters SpawnParameters;
	SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ASkillLabCharacter* FrameTargetA = World->SpawnActor<ASkillLabCharacter>(
		ASkillLabCharacter::StaticClass(), FTransform(FVector(125.0, -40.0, 90.0)), SpawnParameters);
	if (!TestNotNull(TEXT("Training character target spawned"), FrameTargetA))
	{
		World->DestroyWorld(false);
		return false;
	}
	FrameTargetA->ConfigureAsTrainingDummy();
	UCapsuleComponent* Capsule = FrameTargetA->GetCapsuleComponent();
	const UStaticMeshComponent* TrainingBody = FindObjectFast<UStaticMeshComponent>(FrameTargetA, FName(TEXT("TrainingDummyBody")));
	if (!TestNotNull(TEXT("Training character capsule exists"), Capsule)
		|| !TestNotNull(TEXT("Training character body exists"), TrainingBody)
		|| !TestNotNull(TEXT("Training character body mesh exists"), TrainingBody->GetStaticMesh().Get()))
	{
		World->DestroyWorld(false);
		return false;
	}
	const FString CapsulePath = Capsule->GetPathName();
	const FString TrainingBodyPath = TrainingBody->GetPathName();
	const FBox TrainingBodyBounds = TrainingBody->GetStaticMesh()->GetBoundingBox();
	FrameTargetA->SetActorScale3D(FVector(1.25));
	Capsule->SetCapsuleSize(32.0f, 60.0f, false);

	TStrongObjectPtr<USkillLabSpatialExportSubsystem> FrameSubsystem(NewObject<USkillLabSpatialExportSubsystem>(World.Get()));
	FrameSubsystem->RunId = TEXT("frame-association-test");
	FrameSubsystem->Target = FrameTargetA;
	FrameSubsystem->PreparedTargets.Add(TargetB);
	const auto CaptureState = [&](int32 Index, double Time)
	{
		USkillLabSpatialExportSubsystem::FCaptureFrameSpatialState State = FrameSubsystem->CaptureFrameSpatialState();
		State.WorldTime = Time;
		FrameSubsystem->CaptureFrameSpatialStates.Add(Index, MoveTemp(State));
	};
	const auto CompleteFrame = [&](int32 Index, double Time, bool bSuccess, const TArray<FString>& Events = {})
	{
		USkillLabSpatialExportSubsystem::FCaptureAsyncFrameResult Result;
		Result.FrameIndex = Index;
		Result.RelativePath = FString::Printf(TEXT("frames/frame-%04d.png"), Index);
		Result.WindowId = TEXT("impact");
		Result.TimeFromRequest = Time;
		Result.bSuccess = bSuccess;
		Result.EventIds = Events;
		FrameSubsystem->CaptureAsyncFrameResults.Enqueue(MoveTemp(Result));
		FrameSubsystem->DrainCaptureAsyncFrames(false);
	};

	CaptureState(1, 0.4);
	CompleteFrame(1, 0.4, true);
	FrameTargetA->SetActorLocation(FVector(200.0, -40.0, 90.0));
	Capsule->SetCapsuleSize(36.0f, 68.0f, false);
	TargetB->SetActorLocation(FVector(700.0, 55.0, 90.0));

	FSkillLabSkillResult Hit;
	Hit.Event = ESkillLabSkillEvent::Hit;
	Hit.TargetActor = FrameTargetA;
	Hit.TargetUnitId = 7;
	FrameSubsystem->RecordCaptureSkillSpatialObservation(Hit, TEXT("event-hit-a"), TEXT("target_hit"), 0.5, false, false);
	Hit.TargetActor = TargetB;
	Hit.TargetUnitId = 8;
	FrameSubsystem->RecordCaptureSkillSpatialObservation(Hit, TEXT("event-hit-b"), TEXT("target_hit"), 0.5, false, false);
	FrameSubsystem->RecordCaptureSkillSpatialObservation(Hit, TEXT("event-effect-b"), TEXT("effect_applied"), 0.5, false, false);

	AActor* LateObject = World->SpawnActor<ATargetPoint>(ATargetPoint::StaticClass(), FTransform(FVector(960.0, 0.0, 90.0)));
	TSharedRef<FJsonObject> LateObservation = MakeShared<FJsonObject>();
	LateObservation->SetStringField(TEXT("event_id"), TEXT("event-spawn"));
	LateObservation->SetStringField(TEXT("event_type"), TEXT("object_spawned"));
	LateObservation->SetStringField(TEXT("object_id"), LateObject->GetPathName());
	LateObservation->SetStringField(TEXT("object_basis"), TEXT("projectile_actor_origin"));
	LateObservation->SetNumberField(TEXT("time_from_request_seconds"), 0.5);
	FrameSubsystem->RegisterCaptureSpatialObservation(LateObservation, LateObject, nullptr);
	CaptureState(2, 0.5);

	FrameTargetA->SetActorLocation(FVector(250.0, -40.0, 90.0));
	Capsule->SetCapsuleSize(40.0f, 76.0f, false);
	FrameTargetA->SetActorHiddenInGame(true);
	TargetB->SetActorLocation(FVector(750.0, 55.0, 90.0));
	LateObject->Destroy();
	CaptureState(3, 0.53);
	CaptureState(4, 0.6);
	CompleteFrame(4, 0.6, true);
	CompleteFrame(3, 0.53, false);
	TestEqual(TEXT("Out-of-order completions wait for the anchor"), FrameSubsystem->CaptureFrames.Num(), 1);
	FrameSubsystem->CaptureLateAnchorEventIds.Add(500000, {TEXT("event-effect-b")});
	CompleteFrame(2, 0.5, true, {TEXT("event-hit-a"), TEXT("event-hit-b"), TEXT("event-spawn")});

	// Later actor state must never leak into already captured pixels.
	FrameTargetA->SetActorLocation(FVector(999.0, -40.0, 90.0));
	Capsule->SetCapsuleSize(48.0f, 92.0f, false);
	FrameTargetA->SetActorHiddenInGame(false);
	TargetB->SetActorLocation(FVector(999.0, 55.0, 90.0));
	FrameSubsystem->FinalizeCaptureFrameSpatialSamples();
	const auto& Frames = FrameSubsystem->CaptureFrames;
	TestEqual(TEXT("Only the three successfully written PNGs publish facts"), Frames.Num(), 3);
	if (Frames.Num() == 3)
	{
		TestEqual(TEXT("The same anchor retains all same-time events"), Frames[1]->GetArrayField(TEXT("event_ids")).Num(), 4);
		TestEqual(TEXT("Failed frame index is absent"), Frames[2]->GetIntegerField(TEXT("frame_index")), 4);
		TestFalse(TEXT("Failed frame drops its private snapshot"), FrameSubsystem->CaptureFrameSpatialStates.Contains(3));
		const double SampleTimes[] = {0.4, 0.5, 0.6};
		const double ExpectedX[][3] = {{125.0, 620.0, 620.0}, {200.0, 700.0, 700.0}, {250.0, 750.0, 750.0}};
		const FString EventIds[] = {TEXT("event-hit-a"), TEXT("event-hit-b"), TEXT("event-effect-b")};
		const FString UnitIds[] = {TEXT("7"), TEXT("8"), TEXT("8")};
		const FString ActorPaths[] = {FrameTargetA->GetPathName(), TargetB->GetPathName(), TargetB->GetPathName()};
		const double CapsuleRadii[] = {40.0, 45.0, 50.0};
		const double CapsuleHalfHeights[] = {75.0, 85.0, 95.0};
		for (int32 FrameIndex = 0; FrameIndex < Frames.Num(); ++FrameIndex)
		{
			const auto& Samples = Frames[FrameIndex]->GetArrayField(TEXT("spatial_samples"));
			TestEqual(TEXT("Pre-spawn frame has only target samples"), Samples.Num(), FrameIndex == 0 ? 3 : 4);
			for (int32 TargetIndex = 0; TargetIndex < UE_ARRAY_COUNT(EventIds) && Samples.IsValidIndex(TargetIndex); ++TargetIndex)
			{
				const FJsonObject& Sample = *Samples[TargetIndex]->AsObject();
				// These are separate Hit/Effect observations even when they use the same actor.
				TestEqual(TEXT("Spatial sample keeps the anchor event"), Sample.GetStringField(TEXT("event_id")), EventIds[TargetIndex]);
				TestEqual(TEXT("Spatial sample keeps its numeric unit identity"), Sample.GetStringField(TEXT("object_id")), UnitIds[TargetIndex]);
				TestEqual(TEXT("Spatial sample uses the original frame time"), Sample.GetNumberField(TEXT("world_simulation_time_seconds")), SampleTimes[FrameIndex]);
				TestEqual(TEXT("Spatial sample records an available object"), Sample.GetStringField(TEXT("status")), FString(TEXT("available")));
				const auto& Origin = Sample.GetObjectField(TEXT("actor_origin"));
				const auto& Reference = Sample.GetObjectField(TEXT("reference"));
				TestEqual(TEXT("Spatial sample uses its own frozen actor location"), Origin->GetArrayField(TEXT("position_cm"))[0]->AsNumber(), ExpectedX[FrameIndex][TargetIndex]);
				TestEqual(TEXT("Reference retains the authoritative actor path"), Reference->GetStringField(TEXT("identity")), ActorPaths[TargetIndex]);
				TestEqual(TEXT("Reference uses the same frozen transform"), Reference->GetObjectField(TEXT("world_transform"))->GetArrayField(TEXT("position_cm"))[0]->AsNumber(), ExpectedX[FrameIndex][TargetIndex]);
				const auto& Visual = Sample.GetObjectField(TEXT("visual"));
				const auto& Collision = Sample.GetObjectField(TEXT("collision"));
				if (TargetIndex == 0)
				{
					TestEqual(TEXT("Character capsule keeps its component identity"), Collision->GetStringField(TEXT("component_id")), CapsulePath);
					TestEqual(TEXT("Frame has its original scaled capsule radius"), Collision->GetNumberField(TEXT("capsule_radius_cm")), CapsuleRadii[FrameIndex]);
					TestEqual(TEXT("Frame has its original scaled capsule half height"), Collision->GetNumberField(TEXT("capsule_half_height_cm")), CapsuleHalfHeights[FrameIndex]);
					const TSharedPtr<FJsonObject>* CollisionTransform = nullptr;
					if (TestTrue(TEXT("Character capsule has a readable frame transform"), Collision->TryGetObjectField(TEXT("world_transform"), CollisionTransform)))
						TestEqual(TEXT("Capsule transform is frozen with the target"), (*CollisionTransform)->GetArrayField(TEXT("position_cm"))[0]->AsNumber(), ExpectedX[FrameIndex][TargetIndex]);
					if (FrameIndex < 2)
					{
						TestEqual(TEXT("Visible training body supplies the visual"), Visual->GetStringField(TEXT("component_id")), TrainingBodyPath);
						const TSharedPtr<FJsonObject>* VisualTransform = nullptr;
						if (TestTrue(TEXT("Training body has a readable frame transform"), Visual->TryGetObjectField(TEXT("world_transform"), VisualTransform)))
							TestEqual(TEXT("Training body transform is frozen with the target"), (*VisualTransform)->GetArrayField(TEXT("position_cm"))[0]->AsNumber(), ExpectedX[FrameIndex][TargetIndex]);
						const TArray<TSharedPtr<FJsonValue>>* Center = nullptr;
						const TArray<TSharedPtr<FJsonValue>>* Extent = nullptr;
						if (TestTrue(TEXT("Visual snapshot has local resource bounds"),
							Visual->TryGetArrayField(TEXT("local_bounds_center_cm"), Center) && Center->Num() == 3
							&& Visual->TryGetArrayField(TEXT("local_bounds_extent_cm"), Extent) && Extent->Num() == 3))
						{
							TestEqual(TEXT("Local bounds retain the mesh center"), (*Center)[2]->AsNumber(), TrainingBodyBounds.GetCenter().Z);
							TestEqual(TEXT("Local bounds retain the unscaled mesh extent"), (*Extent)[2]->AsNumber(), TrainingBodyBounds.GetExtent().Z);
						}
					}
					else
						TestEqual(TEXT("A hidden target frame has unavailable visual"), Visual->GetStringField(TEXT("status")), FString(TEXT("unavailable")));
				}
				else
				{
					TestEqual(TEXT("Target without visual has unavailable visual"), Visual->GetStringField(TEXT("status")), FString(TEXT("unavailable")));
					TestEqual(TEXT("Target without capsule has unavailable collision"), Collision->GetStringField(TEXT("status")), FString(TEXT("unavailable")));
				}
			}
		}
		const auto& LateRefs = LateObservation->GetArrayField(TEXT("frame_samples"));
		TestEqual(TEXT("Late observation references only successful PNGs"), LateRefs.Num(), 3);
		if (LateRefs.Num() == 3)
		{
			TestEqual(TEXT("Frame before object creation has no object sample"), LateRefs[0]->AsObject()->GetStringField(TEXT("status")), FString(TEXT("not_sampled")));
			TestEqual(TEXT("Force-completed later PNG retains its own frame ID"), LateRefs[2]->AsObject()->GetStringField(TEXT("frame_id")), FString(TEXT("frame-0004")));
		}
		const auto& AnchorSamples = Frames[1]->GetArrayField(TEXT("spatial_samples"));
		const auto& PostSamples = Frames[2]->GetArrayField(TEXT("spatial_samples"));
		if (AnchorSamples.Num() == 4 && PostSamples.Num() == 4)
		{
			TestEqual(TEXT("Live spawned object is sampled at its anchor"), AnchorSamples[3]->AsObject()->GetStringField(TEXT("status")), FString(TEXT("available")));
			TestEqual(TEXT("Destroyed object does not inherit its last transform"), PostSamples[3]->AsObject()->GetStringField(TEXT("status")), FString(TEXT("unavailable")));
		}
	}
	World->DestroyWorld(false);
	return true;
}
#endif
