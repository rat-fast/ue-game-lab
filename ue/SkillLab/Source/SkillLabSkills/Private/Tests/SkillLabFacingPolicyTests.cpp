#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "SkillLabCombatTestFixture.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSkillLabFacingPolicyStartedSnapshotTest,
	"SkillLab.Skills.FacingPolicyStartedSnapshot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSkillLabFacingPolicyStartedSnapshotTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FSkillLabCombatTestFixture Fixture(this);
	const FString Catalog = TEXT(R"({"skills":[
		{"id":"FacingTarget","luaScript":"unit.lua","facingPolicy":"Target","cost":0,"cooldown":0,"magnitude":1,"range":1000,"active":5,"completionEventTag":"SkillLab.Event.Cast.Complete"},
		{"id":"FacingDirection","luaScript":"ground.lua","facingPolicy":"Direction","cost":0,"cooldown":0,"magnitude":1,"range":1000,"radius":100,"active":5,"completionEventTag":"SkillLab.Event.Cast.Complete"}
	]})");
	const FString UnitLua = TEXT("SkillLabSkill_Define(\"targetShape\",\"Unit\",\"relation\",\"Any\",\"effect\",\"Damage\",\"execution\",\"InstantTarget\")\nfunction OnSkillCast(context) end");
	const FString GroundLua = TEXT("SkillLabSkill_Define(\"targetShape\",\"Ground\",\"relation\",\"Any\",\"effect\",\"Damage\",\"execution\",\"GroundArea\")\nfunction OnSkillCast(context) end");
	if (!Fixture.LoadCatalog(Catalog, {{TEXT("unit.lua"), UnitLua}, {TEXT("ground.lua"), GroundLua}})) return false;

	auto TargetCaster = Fixture.MakeUnit(FVector::ZeroVector);
	auto TargetActor = Fixture.MakeUnit(FVector(0.0f, 200.0f, 0.0f));
	FSkillLabSkillResult TargetStarted;
	const FDelegateHandle TargetHandle = TargetCaster.Runtime->OnNativeSkillEvent.AddLambda([&](const FSkillLabSkillResult& Result)
	{
		if (Result.Event == ESkillLabSkillEvent::Started) TargetStarted = Result;
	});
	ON_SCOPE_EXIT { TargetCaster.Runtime->OnNativeSkillEvent.Remove(TargetHandle); };
	const FSkillLabSkillResult TargetRequest = Fixture.Submit(TargetCaster, TEXT("FacingTarget"), TargetActor.Actor);
	TestTrue(TEXT("target-facing request is formally accepted"), TargetRequest.bSuccess);
	TestEqual(TEXT("target-facing intent is published only with its Started event"), TargetStarted.Event, ESkillLabSkillEvent::Started);
	TestTrue(TEXT("Started carries the complete accepted Cast token"), TargetStarted.CastToken == TargetRequest.CastToken);
	TestTrue(TEXT("Started carries a resolved target direction"), TargetStarted.bHasFacingDirection);
	TestTrue(TEXT("target direction uses the accepted target snapshot"), TargetStarted.FacingDirection.Equals(FVector::RightVector, 0.001f));

	auto GroundCaster = Fixture.MakeUnit(FVector(500.0f, 0.0f, 0.0f));
	FSkillLabSkillResult DirectionStarted;
	const FDelegateHandle DirectionHandle = GroundCaster.Runtime->OnNativeSkillEvent.AddLambda([&](const FSkillLabSkillResult& Result)
	{
		if (Result.Event == ESkillLabSkillEvent::Started) DirectionStarted = Result;
	});
	ON_SCOPE_EXIT { GroundCaster.Runtime->OnNativeSkillEvent.Remove(DirectionHandle); };
	const FSkillLabSkillResult DirectionRequest = Fixture.Submit(GroundCaster, TEXT("FacingDirection"), nullptr,
		FVector(500.0f, -400.0f, 0.0f));
	TestTrue(TEXT("confirmed-direction request is formally accepted"), DirectionRequest.bSuccess);
	TestEqual(TEXT("direction-facing intent is published with Started"), DirectionStarted.Event, ESkillLabSkillEvent::Started);
	TestTrue(TEXT("direction-facing intent preserves its Cast token"), DirectionStarted.CastToken == DirectionRequest.CastToken);
	TestTrue(TEXT("Started carries the confirmed direction snapshot"), DirectionStarted.bHasFacingDirection);
	TestTrue(TEXT("confirmed ground direction remains stable in the event"), DirectionStarted.FacingDirection.Equals(-FVector::RightVector, 0.001f));
	return true;
}

#endif
