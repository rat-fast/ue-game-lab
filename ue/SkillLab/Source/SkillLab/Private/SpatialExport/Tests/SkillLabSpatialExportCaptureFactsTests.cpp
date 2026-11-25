#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "Engine/TargetPoint.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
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
	TestTrue(TEXT("First simulated timestamp enters the PNG queue"), QueueSubsystem->CaptureQueueCompositeFrame(QueuePixels, 1.0, TEXT("event-hit-a"), TEXT("impact"), 0.0));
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
	World->DestroyWorld(false);
	return true;
}
#endif
