#pragma once

#include "CoreMinimal.h"
#include "SkillLabSkillTypes.h"
#include "SkillLabSpatialTransform.h"

class ASkillLabFireballProjectile;

struct SKILLLABSKILLS_API FSkillLabProjectileObservation
{
	TWeakObjectPtr<ASkillLabFireballProjectile> Projectile;
	TWeakObjectPtr<AActor> Caster;
	TWeakObjectPtr<AActor> Target;
	TWeakObjectPtr<USkillLabSkillRuntimeComponent> Runtime;
	TWeakObjectPtr<UWorld> World;
	FName SkillId = NAME_None;
	FSkillLabCastExecutionToken CastToken;
	FSkillLabSubmissionKey SubmissionKey;
	FString ActorPath;
	int32 RequestId = 0;
	int32 CastId = 0;
	uint64 SubmissionPointId = 0;
	FTransform SpawnTransform = FTransform::Identity;
	FTransform SpatialReferenceTransform = FTransform::Identity;
	FTransform VisualTransform = FTransform::Identity;
	FTransform CollisionTransform = FTransform::Identity;
	FVector ConfiguredOffset = FVector::ZeroVector;
	FVector VisualResourceBoundsCenter = FVector::ZeroVector;
	FVector VisualResourceBoundsExtent = FVector::ZeroVector;
	FVector VisualCenterWorld = FVector::ZeroVector;
	FVector ActualVisualScale = FVector::OneVector;
	FRotator ConfiguredVisualRotation = FRotator::ZeroRotator;
	FString ReferenceIdentity;
	FString ReferenceType;
	FString ReferenceSemantic;
	FString OffsetSpace;
	FString DirectionSource;
	FString VisualResourcePath;
	FString VisualResourceStatus = TEXT("not_observed");
	float BaseVisualScale = 0.0f;
	float SpatialVisualScale = 0.0f;
	float CombinedVisualScale = 0.0f;
	float CollisionRadiusCm = 0.0f;
	bool bHasSpatialReference = false;
	bool bHasSpatialDefinition = false;
	bool bHasVisualTransform = false;
	bool bHasCollisionTransform = false;
	bool bHasVisualResourceBounds = false;
	bool bHasVisualCenterWorld = false;
	double ObservationWorldTime = 0.0;
	double ObservationWallTime = 0.0;
	bool bDelivered = false;
	bool bDeliveryAccepted = false;
	bool bRemoved = false;
	FName Reason = NAME_None;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FSkillLabProjectileObserved, const FSkillLabProjectileObservation&);

class SKILLLABSKILLS_API FSkillLabSkillObservationBus
{
public:
	static FSkillLabProjectileObserved& OnProjectileObserved();
	static void BroadcastProjectile(const FSkillLabProjectileObservation& Observation);
};
