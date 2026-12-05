#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/WorldSettings.h"
#include "SkillLabSkillFacingTurnComponent.h"
#include "SkillLabSkillRuntimeComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSkillLabSkillFacingTurnTest,
	"SkillLab.Presentation.SkillFacingTurn",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSkillLabSkillFacingTurnTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).RequiresHitProxies(false)
		.CreatePhysicsScene(false).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
	if (!TestNotNull(TEXT("test world"), World)) return false;
	if (GEngine) GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	World->InitializeActorsForPlay(FURL());
	World->BeginPlay();
	World->GetWorldSettings()->NotifyBeginPlay();
	ON_SCOPE_EXIT { World->DestroyWorld(false); if (GEngine) GEngine->DestroyWorldContext(World); };

	ACharacter* Character = World->SpawnActor<ACharacter>();
	if (!TestNotNull(TEXT("character"), Character)) return false;
	USkillLabSkillRuntimeComponent* Runtime = NewObject<USkillLabSkillRuntimeComponent>(Character);
	Character->AddInstanceComponent(Runtime);
	Runtime->RegisterComponent();
	USkillLabSkillFacingTurnComponent* Facing = NewObject<USkillLabSkillFacingTurnComponent>(Character);
	Character->AddInstanceComponent(Facing);
	Facing->RegisterComponent();

	UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
	if (!TestNotNull(TEXT("character movement"), Movement)) return false;
	Movement->bOrientRotationToMovement = true;

	FSkillLabCastExecutionToken FirstToken;
	FirstToken.Runtime = Runtime;
	FirstToken.RuntimeGeneration = 3;
	FirstToken.CastId = 10;
	FSkillLabSkillResult Started;
	Started.Event = ESkillLabSkillEvent::Started;
	Started.CastToken = FirstToken;
	Started.bHasFacingDirection = true;
	Started.FacingDirection = FVector(0.0f, 1.0f, 5.0f);
	FSkillLabSkillResult Rejected;
	Rejected.Event = ESkillLabSkillEvent::Rejected;
	Rejected.CastToken = FirstToken;
	Rejected.bHasFacingDirection = true;
	Rejected.FacingDirection = Started.FacingDirection;
	Runtime->OnNativeSkillEvent.Broadcast(Rejected);
	TestFalse(TEXT("rejected request does not start a facing intent"), Facing->HasActiveFacingIntent());
	Runtime->OnNativeSkillEvent.Broadcast(Started);
	TestTrue(TEXT("formal Started event begins the facing intent"), Facing->HasActiveFacingIntent());
	TestFalse(TEXT("skill facing temporarily yields movement-driven yaw"), Movement->bOrientRotationToMovement);
	TestTrue(TEXT("Cast token owns the active intent"), Facing->GetActiveCastToken() == FirstToken);

	Facing->TickComponent(0.05f, LEVELTICK_All, nullptr);
	TestTrue(TEXT("turn advances smoothly without an instantaneous snap"), FMath::IsNearlyEqual(Character->GetActorRotation().Yaw, 45.0f, 1.0f));
	Facing->TickComponent(0.05f, LEVELTICK_All, nullptr);
	TestTrue(TEXT("turn reaches the requested horizontal direction"), FMath::IsNearlyEqual(Character->GetActorRotation().Yaw, 90.0f, 1.0f));

	FSkillLabCastExecutionToken SecondToken = FirstToken;
	SecondToken.CastId = 11;
	TestTrue(TEXT("newer Cast replaces the current facing owner"), Facing->BeginFacing(SecondToken, FVector::ForwardVector));
	Facing->TickComponent(0.05f, LEVELTICK_All, nullptr);
	TestTrue(TEXT("replacement Cast smoothly updates the desired facing"), FMath::IsNearlyEqual(Character->GetActorRotation().Yaw, 45.0f, 1.0f));
	TestFalse(TEXT("older Started event cannot replace a newer Cast"), Facing->BeginFacing(FirstToken, FVector(0.0f, 1.0f, 0.0f)));
	TestFalse(TEXT("old terminal event cannot release the newer facing owner"), Facing->EndFacing(FirstToken));
	TestTrue(TEXT("newer Cast remains active after stale terminal"), Facing->GetActiveCastToken() == SecondToken);

	FSkillLabSkillResult OldTerminal;
	OldTerminal.Event = ESkillLabSkillEvent::Cancelled;
	OldTerminal.CastToken = FirstToken;
	Runtime->OnNativeSkillEvent.Broadcast(OldTerminal);
	TestTrue(TEXT("runtime stale cancellation does not restore movement yaw"), !Movement->bOrientRotationToMovement);

	FSkillLabSkillResult CurrentTerminal;
	CurrentTerminal.Event = ESkillLabSkillEvent::Completed;
	CurrentTerminal.CastToken = SecondToken;
	Runtime->OnNativeSkillEvent.Broadcast(CurrentTerminal);
	TestFalse(TEXT("matching terminal event clears active facing owner"), Facing->HasActiveFacingIntent());
	TestTrue(TEXT("matching terminal event restores movement yaw"), Movement->bOrientRotationToMovement);

	FSkillLabCastExecutionToken ThirdToken = FirstToken;
	ThirdToken.CastId = 12;
	TestTrue(TEXT("next Cast can acquire facing after terminal cleanup"), Facing->BeginFacing(ThirdToken, FVector(0.0f, -1.0f, 0.0f)));
	TestTrue(TEXT("matching cancellation releases the intent"), Facing->EndFacing(ThirdToken));
	TestTrue(TEXT("cancellation restores original movement yaw setting"), Movement->bOrientRotationToMovement);

	FSkillLabCastExecutionToken EndPlayToken = ThirdToken;
	EndPlayToken.CastId = 13;
	TestTrue(TEXT("another Cast can acquire facing before owner cleanup"), Facing->BeginFacing(EndPlayToken, FVector::ForwardVector));
	Character->Destroy();
	TestFalse(TEXT("EndPlay clears its facing override"), Facing->HasActiveFacingIntent());
	TestTrue(TEXT("EndPlay restores movement yaw"), Movement->bOrientRotationToMovement);

	return true;
}

#endif
