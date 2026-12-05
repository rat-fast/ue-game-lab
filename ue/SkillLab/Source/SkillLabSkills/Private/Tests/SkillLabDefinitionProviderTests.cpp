#if WITH_DEV_AUTOMATION_TESTS

#include "Abilities/GameplayAbility.h"
#include "Misc/AutomationTest.h"
#include "SkillLabSkillBehavior.h"
#include "SkillLabSkillDefinitionProvider.h"

namespace
{
	FString MakeJson(const FString& SkillId = TEXT("Skill_Test"), const FString& ExtraFields = FString())
	{
		return FString::Printf(TEXT(R"({"skills":[{"id":"%s","luaScript":"fixture.lua","cost":10,"cooldown":1,"magnitude":20,"powerCoefficient":0.5,"range":900,"windup":0.25,"recovery":0.2%s}]})"),
			*SkillId, *ExtraFields);
	}

	TMap<FString, FString> MakeLua(const FString& Declaration = TEXT(""))
	{
		TMap<FString, FString> Sources;
		Sources.Add(TEXT("fixture.lua"), Declaration.IsEmpty()
			? TEXT("SkillLabSkill_Define(\"targetShape\",\"Unit\",\"relation\",\"Enemy\",\"effect\",\"Damage\",\"execution\",\"InstantTarget\")\nfunction OnSkillCast(context) SkillLabSkill_RequestAction(); SkillLabSkill_Finish() end")
			: Declaration);
		return Sources;
	}

	bool ParseFixture(const FString& Json, const TMap<FString, FString>& Sources,
		TMap<FName, FSkillLabSkillDefinition>& OutDefinitions, FString& OutError)
	{
		return FSkillLabSkillDefinitionProvider::ParseCatalogText(Json, Sources, OutDefinitions, OutError);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSkillLabDefinitionProviderValidationTest,
	"SkillLab.Skills.DefinitionValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSkillLabDefinitionProviderValidationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FString Error;
	TMap<FName, FSkillLabSkillDefinition> Definitions;
	const FString ValidLua = TEXT("SkillLabSkill_Define(\"targetShape\",\"Ground\",\"relation\",\"Enemy\",\"effect\",\"Damage\",\"execution\",\"GroundArea\")\nfunction OnSkillCast(context) SkillLabSkill_RequestAction(); SkillLabSkill_Finish() end");
	const FString GroundJson = MakeJson(TEXT("Skill_AreaFixture"), TEXT(",\"radius\":350"));
	TestTrue(TEXT("Lua declaration and JSON numbers form one normalized definition"), ParseFixture(GroundJson, MakeLua(ValidLua), Definitions, Error));
	const FSkillLabSkillDefinition* Ground = Definitions.Find(TEXT("Skill_AreaFixture"));
	TestNotNull(TEXT("Normalized definition is present"), Ground);
	if (Ground)
	{
		TestEqual(TEXT("Lua owns target shape"), Ground->TargetShape, ESkillLabTargetShape::Ground);
		TestEqual(TEXT("Lua owns relation"), Ground->Relation, ESkillLabTargetRelation::Enemy);
		TestEqual(TEXT("Lua owns effect category"), Ground->Effect, ESkillLabEffectKind::Damage);
		TestEqual(TEXT("Lua selects an allowlisted execution template"), Ground->Execution, ESkillLabExecutionTemplate::GroundArea);
		TestEqual(TEXT("JSON range reaches normalized definition"), Ground->Range, 900.0f);
		TestEqual(TEXT("JSON radius reaches normalized definition"), Ground->Radius, 350.0f);
		TestTrue(TEXT("Only shared runtime classes are assigned"), Ground->AbilityClass && Ground->BehaviorClass);
	}

	Definitions.Reset();
	Error.Reset();
	const FString FacingGroundJson = MakeJson(TEXT("Skill_FacingGroundFixture"), TEXT(",\"radius\":350,\"facingPolicy\":\"Direction\""));
	TestTrue(TEXT("Ground direction-facing policy parses"), ParseFixture(FacingGroundJson, MakeLua(ValidLua), Definitions, Error));
	if (const FSkillLabSkillDefinition* FacingGround = Definitions.Find(TEXT("Skill_FacingGroundFixture")))
	{
		TestEqual(TEXT("Ground definition retains direction-facing policy"), FacingGround->FacingPolicy, ESkillLabFacingPolicy::Direction);
	}

	const FString FacingUnitJson = MakeJson(TEXT("Skill_FacingUnitFixture"), TEXT(",\"facingPolicy\":\"Target\""));
	Error.Reset();
	Definitions.Reset();
	TestTrue(TEXT("Unit target-facing policy parses"), ParseFixture(FacingUnitJson, MakeLua(), Definitions, Error));
	if (const FSkillLabSkillDefinition* FacingUnit = Definitions.Find(TEXT("Skill_FacingUnitFixture")))
	{
		TestEqual(TEXT("Unit definition retains target-facing policy"), FacingUnit->FacingPolicy, ESkillLabFacingPolicy::Target);
	}

	const FString ProjectileLua = TEXT("SkillLabSkill_Define(\"targetShape\",\"Unit\",\"relation\",\"Enemy\",\"effect\",\"Damage\",\"execution\",\"Projectile\")\nfunction OnSkillCast(context) SkillLabSkill_RequestAction(); SkillLabSkill_Finish() end");
	const FString ProjectileJson = MakeJson(TEXT("Skill_ProjectileFixture"), TEXT(",\"projectileSpeed\":1250,\"projectileCollisionRadius\":18,\"projectileLifetime\":5,\"projectileVisualScale\":0.62,\"projectileInterceptOtherUnits\":true"));
	Error.Reset();
	Definitions.Reset();
	TestTrue(TEXT("Projectile JSON tuning is accepted"), ParseFixture(ProjectileJson, MakeLua(ProjectileLua), Definitions, Error));
	if (const FSkillLabSkillDefinition* Projectile = Definitions.Find(TEXT("Skill_ProjectileFixture")))
	{
		TestEqual(TEXT("Projectile speed is normalized"), Projectile->ProjectileParameters.Speed, 1250.0f);
		TestEqual(TEXT("Projectile collision radius is normalized"), Projectile->ProjectileParameters.CollisionRadius, 18.0f);
		TestEqual(TEXT("Projectile lifetime is normalized"), Projectile->ProjectileParameters.Lifetime, 5.0f);
		TestEqual(TEXT("Projectile visual scale is normalized"), Projectile->ProjectileParameters.VisualScale, 0.62f);
		TestTrue(TEXT("Projectile interception choice is normalized"), Projectile->ProjectileParameters.bInterceptOtherUnits);
	}

	auto ExpectRejected = [&](const TCHAR* Label, const FString& Json, const FString& Lua, const FString& ErrorFragment = FString())
	{
		TMap<FName, FSkillLabSkillDefinition> Candidate;
		FString LocalError;
		const bool bAccepted = ParseFixture(Json, MakeLua(Lua), Candidate, LocalError);
		TestFalse(Label, bAccepted);
		TestTrue(FString::Printf(TEXT("%s reports a diagnostic"), Label), !LocalError.IsEmpty());
		if (!ErrorFragment.IsEmpty()) TestTrue(FString::Printf(TEXT("%s identifies the failure"), Label), LocalError.Contains(ErrorFragment));
	};
	const FString UnitLua = MakeLua()[TEXT("fixture.lua")];
	ExpectRejected(TEXT("Target-facing policy requires a unit target"),
		MakeJson(TEXT("Skill_InvalidFacing"), TEXT(",\"radius\":350,\"facingPolicy\":\"Target\"")), ValidLua, TEXT("requires Unit"));
	ExpectRejected(TEXT("Direction-facing policy requires a ground target"),
		MakeJson(TEXT("Skill_InvalidFacing"), TEXT(",\"facingPolicy\":\"Direction\"")), UnitLua, TEXT("requires Ground"));
	ExpectRejected(TEXT("Unknown facing policy is rejected"),
		MakeJson(TEXT("Skill_InvalidFacing"), TEXT(",\"facingPolicy\":\"Camera\"")), UnitLua, TEXT("facingPolicy"));

	const FString SpatialLua = UnitLua + TEXT("\nSkillLabSkill_Spatial(\"heal\",\"Marker\",\"Hit\",\"Target\",\"World\",\"Reference\",\"Once\",\"KeepRotation\")");
	const FString SpatialJson = MakeJson(TEXT("Skill_Test"), TEXT(",\"spatial\":{\"heal\":{\"offset\":[1,2,3],\"visualScale\":2}}"));
	TestTrue(TEXT("Spatial Lua and JSON normalize together"), ParseFixture(SpatialJson, MakeLua(SpatialLua), Definitions, Error));
	if (const auto* D = Definitions.Find(TEXT("Skill_Test")))
	{
		TestEqual(TEXT("One spatial object"), D->SpatialDefinitions.Num(), 1);
		if (D->SpatialDefinitions.Num()) TestTrue(TEXT("Configured offset retained"), D->SpatialDefinitions[0].Offset.Equals(FVector(1,2,3)));
	}
	ExpectRejected(TEXT("Missing spatial JSON is rejected"), MakeJson(), SpatialLua, TEXT("spatial.heal"));
	ExpectRejected(TEXT("Invalid spatial scale is rejected"), SpatialJson.Replace(TEXT("\"visualScale\":2"), TEXT("\"visualScale\":0")), SpatialLua, TEXT("visualScale"));
	ExpectRejected(TEXT("Unknown spatial binding is rejected"), SpatialJson.Replace(TEXT("\"heal\":"), TEXT("\"other\":")), SpatialLua, TEXT("other"));
	{
		TMap<FName, FSkillLabSkillDefinition> SeparateStateRules;
		FString LocalError;
		TestTrue(TEXT("Activation block and interrupt sources can be declared separately"), ParseFixture(
			MakeJson(TEXT("Skill_Test"), TEXT(",\"blockedBy\":[\"State.SkillLab.Dead\"],\"interruptBy\":[]")), MakeLua(), SeparateStateRules, LocalError));
		if (const FSkillLabSkillDefinition* StateRules = SeparateStateRules.Find(TEXT("Skill_Test")))
		{
			TestEqual(TEXT("Activation block remains present"), StateRules->BlockedByTags.Num(), 1);
			TestEqual(TEXT("Explicit empty interrupt list stays empty"), StateRules->InterruptedByTags.Num(), 0);
		}
	}
	const FString RulesLua = UnitLua.Replace(TEXT("\"execution\",\"InstantTarget\""), TEXT("\"execution\",\"InstantTarget\",\"combatRules\",\"Missing\",\"recoveryRules\",\"Missing\""));
	ExpectRejected(TEXT("Unknown rule profile is rejected"), MakeJson(), RulesLua, TEXT("unknown combatRules"));
	ExpectRejected(TEXT("Unknown window profile is rejected"), MakeJson(TEXT("Skill_Test"), TEXT(",\"ruleWindows\":[{\"id\":\"Window\",\"beginEvent\":\"SkillLab.Event.Window.Open\",\"endEvent\":\"SkillLab.Event.Window.Close\",\"rules\":\"Missing\"}]")), UnitLua, TEXT("ruleWindows"));
	ExpectRejected(TEXT("Invalid skill category is rejected"), MakeJson(), UnitLua.Replace(TEXT("\"execution\",\"InstantTarget\""), TEXT("\"execution\",\"InstantTarget\",\"category\",\"Other\"")), TEXT("category"));
	ExpectRejected(TEXT("Unknown ability category tag is rejected"), MakeJson(), UnitLua.Replace(TEXT("\"execution\",\"InstantTarget\""), TEXT("\"execution\",\"InstantTarget\",\"categoryTag\",\"Ability.SkillLab.Unknown\"")), TEXT("categoryTag"));
	ExpectRejected(TEXT("Event tags cannot be used as ability categories"), MakeJson(), UnitLua.Replace(TEXT("\"execution\",\"InstantTarget\""), TEXT("\"execution\",\"InstantTarget\",\"categoryTag\",\"SkillLab.Event.Cast\"")), TEXT("categoryTag"));
	ExpectRejected(TEXT("Independent preparation requires a release event"), MakeJson(), UnitLua.Replace(TEXT("\"execution\",\"InstantTarget\""), TEXT("\"execution\",\"InstantTarget\",\"windupEnd\",\"Timer\"")), TEXT("independent windup"));
	ExpectRejected(TEXT("Completion wait requires an active timeout"), MakeJson(TEXT("Skill_Test"), TEXT(",\"completionEventTag\":\"SkillLab.Event.Cast.Complete\"")), UnitLua, TEXT("completionEventTag"));
	const FString RuleProfile = TEXT(R"({"id":"TestProfile","skill":"Buffer","dodge":"CancelAndActivate","movement":"Continue","userCancel":"Continue","normalHit":"Continue","heavyHit":"Interrupt","unknownHit":"Continue"})");
	const FString WithRules = MakeJson().Replace(TEXT("{\"skills\":"), *(FString(TEXT("{\"combatRules\":[")) + RuleProfile + TEXT("],\"skills\":")));
	ExpectRejected(TEXT("Continue is invalid for the skill request decision"), WithRules.Replace(TEXT("\"Buffer\""), TEXT("\"Continue\"")), UnitLua, TEXT("invalid decision 'Continue' for skill"));
	ExpectRejected(TEXT("A hit reaction cannot reject already settled damage"), WithRules.Replace(TEXT("\"normalHit\":\"Continue\""), TEXT("\"normalHit\":\"Reject\"")), UnitLua, TEXT("invalid decision"));
	const FString DuplicateRules = WithRules.Replace(*RuleProfile, *(RuleProfile + TEXT(",") + RuleProfile));
	ExpectRejected(TEXT("Duplicate shared rule profile is rejected"), DuplicateRules, UnitLua, TEXT("duplicated"));
	ExpectRejected(TEXT("Unknown JSON fields are rejected"), MakeJson(TEXT("Skill_Test"), TEXT(",\"unexpected\":1")), UnitLua, TEXT("unknown JSON field"));
	ExpectRejected(TEXT("Missing required range is rejected"), TEXT(R"({"skills":[{"id":"Skill_Test","luaScript":"fixture.lua","cost":1,"cooldown":0,"magnitude":1,"windup":0,"recovery":0}]})"), UnitLua, TEXT("range"));
	ExpectRejected(TEXT("JSON cannot duplicate Lua-owned classification"), MakeJson(TEXT("Skill_Test"), TEXT(",\"targetShape\":\"Unit\"")), UnitLua, TEXT("unknown JSON field"));
	ExpectRejected(TEXT("Duplicate Lua declaration keys are rejected"), MakeJson(), MakeLua(TEXT("SkillLabSkill_Define(\"targetShape\",\"Unit\",\"targetShape\",\"Ground\",\"relation\",\"Enemy\",\"effect\",\"Damage\",\"execution\",\"InstantTarget\")\nfunction OnSkillCast() end"))[TEXT("fixture.lua")], TEXT("duplicate Lua declaration field"));
	ExpectRejected(TEXT("Unknown Lua declaration fields are rejected"), MakeJson(), MakeLua(TEXT("SkillLabSkill_Define(\"targetShape\",\"Unit\",\"relation\",\"Enemy\",\"effect\",\"Damage\",\"execution\",\"InstantTarget\",\"abilityClass\",\"Anything\")\nfunction OnSkillCast() end"))[TEXT("fixture.lua")], TEXT("unknown Lua declaration field"));
	ExpectRejected(TEXT("Missing Lua declarations are rejected"), MakeJson(), TEXT("function OnSkillCast() end"), TEXT("missing SkillLabSkill_Define"));
	ExpectRejected(TEXT("Lua evaluation errors are rejected"), MakeJson(), TEXT("SkillLabSkill_Define(\"targetShape\",\"Unit\")\nerror(\"fixture error\")\nfunction OnSkillCast() end"), TEXT("evaluation failed"));
	ExpectRejected(TEXT("Unknown Lua classification is rejected"), MakeJson(), MakeLua(TEXT("SkillLabSkill_Define(\"targetShape\",\"Actor\",\"relation\",\"Enemy\",\"effect\",\"Damage\",\"execution\",\"InstantTarget\")\nfunction OnSkillCast() end"))[TEXT("fixture.lua")], TEXT("unknown targetShape"));
	ExpectRejected(TEXT("Wrong Lua declaration value types are rejected"), MakeJson(), TEXT("SkillLabSkill_Define(\"targetShape\",42,\"relation\",\"Enemy\",\"effect\",\"Damage\",\"execution\",\"InstantTarget\")\nfunction OnSkillCast() end"), TEXT("must contain strings"));
	ExpectRejected(TEXT("Invalid Lua target/execution combinations are rejected"), MakeJson(TEXT("Skill_Test"), TEXT(",\"radius\":350")), MakeLua(TEXT("SkillLabSkill_Define(\"targetShape\",\"Ground\",\"relation\",\"Enemy\",\"effect\",\"Damage\",\"execution\",\"InstantTarget\")\nfunction OnSkillCast() end"))[TEXT("fixture.lua")], TEXT("GroundArea"));
	ExpectRejected(TEXT("Nonfinite JSON values are rejected"), MakeJson().Replace(TEXT("\"powerCoefficient\":0.5"), TEXT("\"powerCoefficient\":1e400")), UnitLua, TEXT("finite"));
	ExpectRejected(TEXT("Out-of-range JSON values are rejected"), MakeJson().Replace(TEXT("\"range\":900"), TEXT("\"range\":100001")), UnitLua, TEXT("finite number"));
	ExpectRejected(TEXT("Wrong JSON number types are rejected"), MakeJson().Replace(TEXT("\"range\":900"), TEXT("\"range\":\"900\"")), UnitLua, TEXT("finite number"));
	ExpectRejected(TEXT("Duplicate JSON fields are rejected"),
		TEXT(R"({"skills":[{"id":"Skill_Test","luaScript":"fixture.lua","cost":10,"cooldown":1,"magnitude":20,"powerCoefficient":0.5,"range":900,"range":901,"windup":0.25,"recovery":0.2}]})"),
		UnitLua, TEXT("duplicate JSON field"));
	ExpectRejected(TEXT("Duplicate skill IDs are rejected"), TEXT(R"({"skills":[{"id":"Skill_Test","luaScript":"fixture.lua","cost":10,"cooldown":1,"magnitude":20,"powerCoefficient":0.5,"range":900,"windup":0.25,"recovery":0.2},{"id":"Skill_Test","luaScript":"fixture.lua","cost":10,"cooldown":1,"magnitude":20,"powerCoefficient":0.5,"range":900,"windup":0.25,"recovery":0.2}]})"), UnitLua, TEXT("duplicate skill id"));

	TMap<FName, FSkillLabSkillDefinition> Previous;
	Error.Reset();
	TestTrue(TEXT("Previous candidate catalog fixture parses"), ParseFixture(MakeJson(), MakeLua(), Previous, Error));
	const FString PreviousId = TEXT("Skill_Test");
	TMap<FName, FSkillLabSkillDefinition> Replacement = Previous;
	Error.Reset();
	TestFalse(TEXT("Invalid candidate does not parse"), ParseFixture(MakeJson(TEXT("Skill_Bad")).Replace(TEXT("\"range\":900"), TEXT("\"range\":-1")), MakeLua(), Replacement, Error));
	TestTrue(TEXT("Caller retains its prior complete catalog after candidate rejection"), Replacement.Contains(FName(*PreviousId)));
	TestFalse(TEXT("Rejected candidate was not partially exposed"), Replacement.Contains(TEXT("Skill_Bad")));
	return true;
}

#endif
