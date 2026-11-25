#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Dom/JsonObject.h"
#include "SkillLabSpatialExportSubsystem.h"
#include "Engine/World.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkillLabSpatialExportScenarioPreparationTest,
	"SkillLab.SpatialExport.ScenarioPreparation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSkillLabSpatialExportScenarioPreparationTest::RunTest(const FString&)
{
	int32 TargetTeam = 0;
	TestTrue(TEXT("Enemy target differs from caster TeamId 1"), USkillLabSpatialExportSubsystem::ResolvePreparedTargetTeamId(1, ESkillLabTargetRelation::Enemy, TargetTeam));
	TestEqual(TEXT("Enemy TeamId 1 maps to TeamId 2"), TargetTeam, 2);
	TestTrue(TEXT("Enemy target differs from caster TeamId 2"), USkillLabSpatialExportSubsystem::ResolvePreparedTargetTeamId(2, ESkillLabTargetRelation::Enemy, TargetTeam));
	TestEqual(TEXT("Enemy TeamId 2 maps to TeamId 1"), TargetTeam, 1);
	TestTrue(TEXT("Ally target shares caster team"), USkillLabSpatialExportSubsystem::ResolvePreparedTargetTeamId(7, ESkillLabTargetRelation::Ally, TargetTeam));
	TestEqual(TEXT("Ally TeamId is preserved"), TargetTeam, 7);
	TestTrue(TEXT("Any relation uses a valid same-team training unit"), USkillLabSpatialExportSubsystem::ResolvePreparedTargetTeamId(7, ESkillLabTargetRelation::Any, TargetTeam));
	TestEqual(TEXT("Any relation preparation is deterministic"), TargetTeam, 7);
	TestFalse(TEXT("Self relation cannot be represented by a separate temporary unit"), USkillLabSpatialExportSubsystem::ResolvePreparedTargetTeamId(1, ESkillLabTargetRelation::Self, TargetTeam));

	FSkillLabSkillDefinition RangeDefinition;
	RangeDefinition.Range = 1200.0f;
	double PreparedDistance = 0.0;
	FString RangeError;
	TestTrue(TEXT("Explicit distance is retained for the formal request to apply its normal range gate"),
		USkillLabSpatialExportSubsystem::ResolvePreparedTargetDistance(RangeDefinition, true, 1300.0, 0.8, PreparedDistance, RangeError));
	TestEqual(TEXT("Explicit distance is preserved for subsequent normal request validation"), PreparedDistance, 1300.0);
	TestTrue(TEXT("Valid ratio distance uses the active range"),
		USkillLabSpatialExportSubsystem::ResolvePreparedTargetDistance(RangeDefinition, false, 0.0, 0.8, PreparedDistance, RangeError));
	TestEqual(TEXT("Ratio distance resolves from the active range"), PreparedDistance, 960.0);

	FSkillLabSkillDefinition Definition;
	Definition.Radius = 300.0f;
	FJsonObject Policy;
	Policy.SetNumberField(TEXT("placement_radius_cm"), 175.0);
	double Radius = 0.0;
	FString Error;
	TestTrue(TEXT("Explicit placement radius is independent of the skill effect radius"),
		USkillLabSpatialExportSubsystem::ResolveAreaPlacementRadius(Definition, 3, Policy, Radius, Error));
	TestEqual(TEXT("Explicit radius is used only as the placement distance"), Radius, 175.0);
	TestEqual(TEXT("Explicit placement does not mutate the skill effect radius"), Definition.Radius, 300.0f);
	Policy.RemoveField(TEXT("placement_radius_cm"));
	TestTrue(TEXT("Definition radius supports ratio placement"),
		USkillLabSpatialExportSubsystem::ResolveAreaPlacementRadius(Definition, 3, Policy, Radius, Error));
	TestEqual(TEXT("Ratio placement uses half the active radius"), Radius, 150.0);

	TStrongObjectPtr<UWorld> WindowWorld(UWorld::CreateWorld(EWorldType::Game, false));
	TStrongObjectPtr<USkillLabSpatialExportSubsystem> WindowSubsystem(NewObject<USkillLabSpatialExportSubsystem>(WindowWorld.Get()));
	WindowSubsystem->bCaptureIPC = true;
	WindowSubsystem->CaptureEnsureWindow(TEXT("event-hit-a"), TEXT("target_hit"), 1.0);
	WindowSubsystem->CaptureEnsureWindow(TEXT("event-hit-b"), TEXT("effect_applied"), 1.15);
	WindowSubsystem->CaptureEnsureWindow(TEXT("event-hit-c"), TEXT("target_hit"), 1.30);
	TestEqual(TEXT("Chain-overlapping events share one union window"), WindowSubsystem->CaptureWindows.Num(), 1);
	if (WindowSubsystem->CaptureWindows.Num() == 1)
	{
		const TSharedPtr<FJsonObject>& Window = WindowSubsystem->CaptureWindows[0];
		TestEqual(TEXT("Union window keeps the first anchor event"), Window->GetStringField(TEXT("anchor_event_id")), FString(TEXT("event-hit-a")));
		TestEqual(TEXT("Union window expands across the chain start"), Window->GetNumberField(TEXT("start_offset_seconds")), -0.1);
		TestEqual(TEXT("Union window expands across the chain end"), Window->GetNumberField(TEXT("end_offset_seconds")), 0.4);
		TestEqual(TEXT("Union window expected frame count covers its full span"), Window->GetIntegerField(TEXT("expected_frame_count")), 16);
	}
	TStrongObjectPtr<USkillLabSpatialExportSubsystem> AbsorbSubsystem(NewObject<USkillLabSpatialExportSubsystem>(WindowWorld.Get()));
	AbsorbSubsystem->bCaptureIPC = true;
	AbsorbSubsystem->CaptureEnsureWindow(TEXT("event-hit-first"), TEXT("target_hit"), 1.0);
	AbsorbSubsystem->CaptureEnsureWindow(TEXT("event-hit-second"), TEXT("target_hit"), 1.25);
	TestEqual(TEXT("Disjoint windows receive unique ids before a later overlap"), AbsorbSubsystem->CaptureWindows.Num(), 2);
	if (AbsorbSubsystem->CaptureWindows.Num() == 2)
		TestTrue(TEXT("Second disjoint impact window has a unique suffix"), AbsorbSubsystem->CaptureWindows[1]->GetStringField(TEXT("window_id")).StartsWith(TEXT("impact-")));
	AbsorbSubsystem->CaptureEnsureWindow(TEXT("event-hit-bridge"), TEXT("target_hit"), 1.15);
	TestEqual(TEXT("Bridge event absorbs both overlapping windows"), AbsorbSubsystem->CaptureWindows.Num(), 1);
	if (AbsorbSubsystem->CaptureWindows.Num() == 1)
	{
		TestEqual(TEXT("Absorbed union preserves the first owner id"), AbsorbSubsystem->CaptureWindows[0]->GetStringField(TEXT("window_id")), FString(TEXT("impact")));
		TestEqual(TEXT("Absorbed union covers both disjoint intervals"), AbsorbSubsystem->CaptureWindows[0]->GetNumberField(TEXT("end_offset_seconds")), 0.35);
	}
	WindowWorld->DestroyWorld(false);

	return true;
}
#endif
