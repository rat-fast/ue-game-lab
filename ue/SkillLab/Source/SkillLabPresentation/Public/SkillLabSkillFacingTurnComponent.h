#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SkillLabSkillTypes.h"
#include "SkillLabSkillFacingTurnComponent.generated.h"

class USkillLabSkillRuntimeComponent;
class UCharacterMovementComponent;

/**
 * Applies a short-lived, Cast-owned facing intent to a character.
 * Call BeginFacing only after the matching skill Started event has been
 * validated by the caller. Runtime terminal events release the intent.
 */
UCLASS(ClassGroup=(SkillLab), meta=(BlueprintSpawnableComponent))
class SKILLLABPRESENTATION_API USkillLabSkillFacingTurnComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USkillLabSkillFacingTurnComponent();
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Starts or updates the active Cast's world-space horizontal facing intent. */
	bool BeginFacing(const FSkillLabCastExecutionToken& CastToken, const FVector& WorldDirection);

	/** Ends the facing intent only when the full Cast identity matches. */
	bool EndFacing(const FSkillLabCastExecutionToken& CastToken);

	bool HasActiveFacingIntent() const { return bHasFacingOverride; }
	const FSkillLabCastExecutionToken& GetActiveCastToken() const { return ActiveCastToken; }

private:
	void HandleSkillEvent(const FSkillLabSkillResult& Result);
	void RestoreBaseFacing();
	bool IsNewerCast(const FSkillLabCastExecutionToken& CastToken) const;

	UPROPERTY(EditDefaultsOnly, Category="SkillLab|Facing", meta=(ClampMin="1.0"))
	float TurnRateDegreesPerSecond = 900.0f;

	UPROPERTY(Transient)
	TObjectPtr<USkillLabSkillRuntimeComponent> SkillRuntime;

	TWeakObjectPtr<UCharacterMovementComponent> CharacterMovement;
	FSkillLabCastExecutionToken ActiveCastToken;
	FVector DesiredDirection = FVector::ForwardVector;
	bool bSavedOrientRotationToMovement = true;
	bool bHasFacingOverride = false;
};
