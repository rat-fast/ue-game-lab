#include "SkillLabSkillFacingTurnComponent.h"

#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "SkillLabSkillRuntimeComponent.h"

USkillLabSkillFacingTurnComponent::USkillLabSkillFacingTurnComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

void USkillLabSkillFacingTurnComponent::BeginPlay()
{
	Super::BeginPlay();

	ACharacter* Character = Cast<ACharacter>(GetOwner());
	CharacterMovement = Character ? Character->GetCharacterMovement() : nullptr;
	SkillRuntime = GetOwner() ? GetOwner()->FindComponentByClass<USkillLabSkillRuntimeComponent>() : nullptr;
	if (SkillRuntime)
	{
		SkillRuntime->OnNativeSkillEvent.AddUObject(this, &USkillLabSkillFacingTurnComponent::HandleSkillEvent);
	}

	if (CharacterMovement.IsValid())
	{
		AddTickPrerequisiteComponent(CharacterMovement.Get());
	}
}

void USkillLabSkillFacingTurnComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (SkillRuntime)
	{
		SkillRuntime->OnNativeSkillEvent.RemoveAll(this);
	}
	RestoreBaseFacing();
	Super::EndPlay(EndPlayReason);
}

bool USkillLabSkillFacingTurnComponent::BeginFacing(
	const FSkillLabCastExecutionToken& CastToken,
	const FVector& WorldDirection)
{
	if (!CastToken.IsValid() || !SkillRuntime || CastToken.Runtime.Get() != SkillRuntime
		|| WorldDirection.ContainsNaN() || WorldDirection.IsNearlyZero())
	{
		return false;
	}

	const FVector HorizontalDirection = FVector(WorldDirection.X, WorldDirection.Y, 0.0f).GetSafeNormal();
	if (HorizontalDirection.IsNearlyZero())
	{
		return false;
	}

	if (bHasFacingOverride && !(CastToken == ActiveCastToken) && !IsNewerCast(CastToken))
	{
		return false;
	}

	if (!bHasFacingOverride)
	{
		if (!CharacterMovement.IsValid())
		{
			return false;
		}
		bSavedOrientRotationToMovement = CharacterMovement->bOrientRotationToMovement;
		CharacterMovement->bOrientRotationToMovement = false;
		bHasFacingOverride = true;
	}

	ActiveCastToken = CastToken;
	DesiredDirection = HorizontalDirection;
	SetComponentTickEnabled(true);
	return true;
}

bool USkillLabSkillFacingTurnComponent::EndFacing(const FSkillLabCastExecutionToken& CastToken)
{
	if (!bHasFacingOverride || !(CastToken == ActiveCastToken))
	{
		return false;
	}

	RestoreBaseFacing();
	return true;
}

void USkillLabSkillFacingTurnComponent::TickComponent(
	const float DeltaTime,
	const ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!bHasFacingOverride || DeltaTime <= 0.0f)
	{
		return;
	}

	ACharacter* Character = Cast<ACharacter>(GetOwner());
	if (!Character || !CharacterMovement.IsValid())
	{
		RestoreBaseFacing();
		return;
	}

	const float CurrentYaw = Character->GetActorRotation().Yaw;
	const float DesiredYaw = DesiredDirection.Rotation().Yaw;
	const float DeltaYaw = FMath::FindDeltaAngleDegrees(CurrentYaw, DesiredYaw);
	const float Step = TurnRateDegreesPerSecond * DeltaTime;
	if (FMath::Abs(DeltaYaw) <= Step)
	{
		FRotator NewRotation = Character->GetActorRotation();
		NewRotation.Yaw = FMath::UnwindDegrees(DesiredYaw);
		Character->SetActorRotation(NewRotation);
		SetComponentTickEnabled(false);
		return;
	}

	FRotator NewRotation = Character->GetActorRotation();
	NewRotation.Yaw = FMath::UnwindDegrees(CurrentYaw + FMath::Sign(DeltaYaw) * Step);
	Character->SetActorRotation(NewRotation);
}

void USkillLabSkillFacingTurnComponent::HandleSkillEvent(const FSkillLabSkillResult& Result)
{
	if (Result.Event == ESkillLabSkillEvent::Started && Result.bHasFacingDirection)
	{
		if (!BeginFacing(Result.CastToken, Result.FacingDirection))
		{
			UE_LOG(LogTemp, Warning, TEXT("Skill facing intent could not start for %s Cast %d. The skill will continue."),
				*Result.SkillId.ToString(), Result.CastId);
		}
	}
	else if (Result.Event == ESkillLabSkillEvent::Cancelled || Result.Event == ESkillLabSkillEvent::Completed)
	{
		EndFacing(Result.CastToken);
	}
}

void USkillLabSkillFacingTurnComponent::RestoreBaseFacing()
{
	if (CharacterMovement.IsValid() && bHasFacingOverride)
	{
		CharacterMovement->bOrientRotationToMovement = bSavedOrientRotationToMovement;
	}
	bHasFacingOverride = false;
	ActiveCastToken = FSkillLabCastExecutionToken();
	DesiredDirection = FVector::ForwardVector;
	SetComponentTickEnabled(false);
}

bool USkillLabSkillFacingTurnComponent::IsNewerCast(const FSkillLabCastExecutionToken& CastToken) const
{
	if (CastToken.Runtime != ActiveCastToken.Runtime)
	{
		return false;
	}
	if (CastToken.RuntimeGeneration != ActiveCastToken.RuntimeGeneration)
	{
		return CastToken.RuntimeGeneration > ActiveCastToken.RuntimeGeneration;
	}
	return CastToken.CastId > ActiveCastToken.CastId;
}
