#include "SkillLabSkillBehavior.h"
#include "SkillLabSkillRuntimeComponent.h"
#include "SkillLabUnconfirmedSubmissions.h"
#include "SkillLabTargetingService.h"
#include "SkillLabFireballProjectile.h"
#include "SkillLabSkillObservation.h"
#include "HAL/PlatformTime.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"

namespace
{
FString SpatialOffsetSpaceName(const ESkillLabSpatialOffsetSpace Value)
{
	switch (Value)
	{
	case ESkillLabSpatialOffsetSpace::Reference: return TEXT("reference");
	case ESkillLabSpatialOffsetSpace::World: return TEXT("world");
	case ESkillLabSpatialOffsetSpace::ExecutionDirection: return TEXT("execution_direction");
	default: return TEXT("unknown");
	}
}

FString SpatialDirectionName(const ESkillLabSpatialDirection Value)
{
	switch (Value)
	{
	case ESkillLabSpatialDirection::Reference: return TEXT("reference");
	case ESkillLabSpatialDirection::World: return TEXT("world");
	case ESkillLabSpatialDirection::ExecutionDirection: return TEXT("execution_direction");
	default: return TEXT("unknown");
	}
}
}

bool USkillLabLuaSkillBehavior::ExecuteDeclaredAction(FPointExecution& Point)
{
 const auto Production = Point.Production;
 const int32 PointId = Point.Declaration.Id;
 AActor* Selected = Point.Declaration.TargetBinding == ESkillLabSubmissionTargetBinding::Source ? Runtime->GetOwner() : Request.Target.Get();
 if (Definition.Execution == ESkillLabExecutionTemplate::Projectile)
 {
  FVector Start = GetSkillLabProjectileAimPoint(Runtime->GetOwner());
  FQuat SpatialRotation = FQuat::Identity;
  const auto* Spatial = Definition.SpatialDefinitions.FindByPredicate([](const auto& D) { return D.Object == ESkillLabSpatialObject::Projectile; });
  FSkillLabSpatialResolvedReference ResolvedReference;
  if (Spatial)
  {
   const FVector Destination = IsValid(Selected) ? GetSkillLabProjectileAimPoint(Selected) : Request.TargetLocation;
   FTransform Placement; FString Error;
   if (!FSkillLabSpatialTransform::ResolveReference(*Spatial, Runtime->GetOwner(), Selected, Request.RelatedActor.Get(),
    Request.TargetLocation, ResolvedReference, Error)
    || !FSkillLabSpatialTransform::Evaluate(ResolvedReference.WorldTransform, Destination - Start, Spatial->Offset,
     Spatial->OffsetSpace, Spatial->Direction, Spatial->WorldDirection, Placement, Error))
   {
    UE_LOG(LogTemp, Error, TEXT("[SkillLabSpatial] Skill=%s Object=%s: %s"), *Definition.SkillId.ToString(), *Spatial->Name.ToString(), *Error);
    if (Production.Owner.IsValid() && Production.Owner->CanAcceptConfirmedCooldown(Production.Owner->ResourceOwner.Get()))
     Production.Owner->ProductionResults.Confirm(Production.Key, false, TEXT("ProjectileSpatialInvalid"));
    Point.Result.Reason = TEXT("ProjectileSpatialInvalid"); Point.State = EPointState::Resolved; return false;
   }
   Start = Placement.GetLocation();
   SpatialRotation = Placement.GetRotation();
   UE_LOG(LogTemp, Log, TEXT("[SkillLabSpatial] Skill=%s Object=%s Spawn=%s"), *Definition.SkillId.ToString(), *Spatial->Name.ToString(), *Start.ToString());
  }
  auto* Created = GetWorld() ? GetWorld()->SpawnActorDeferred<ASkillLabFireballProjectile>(
   ASkillLabFireballProjectile::StaticClass(), FTransform(FRotator::ZeroRotator, Start), Runtime->GetOwner(),
   Cast<APawn>(Runtime->GetOwner()), ESpawnActorCollisionHandlingMethod::AlwaysSpawn) : nullptr;
  if (!Created)
  {
   if (Production.Owner.IsValid() && Production.Owner->CanAcceptConfirmedCooldown(Production.Owner->ResourceOwner.Get()))
    Production.Owner->ProductionResults.Confirm(Production.Key, false, TEXT("ProjectileSpawnFailed"));
   Point.Result.Reason = TEXT("ProjectileSpawnFailed");
   Point.State = EPointState::Resolved;
   return false;
  }
  Point.Projectile = Created;
  if (Spatial && Spatial->Direction != ESkillLabSpatialDirection::ExecutionDirection) Created->SetSpatialVisualDirection(SpatialRotation);
  Point.State = EPointState::AwaitingAction;
  Point.Result.Reason = TEXT("ProjectilePending");
  Created->OnResolved.BindWeakLambda(this, [this, PointId, Created](AActor* Target, FName Reason)
  { OnProjectileResolved(PointId, Created, Target, Reason); });
  Created->Initialize(Runtime->GetOwner(), Selected, Definition, Request, CastId, Definition.ProjectileParameters, Production);
  Created->FinishSpawning(FTransform(FRotator::ZeroRotator, Start));
  FSkillLabProjectileObservation Observation;
  Observation.Projectile = Created;
  Observation.Caster = Runtime->GetOwner();
  Observation.Target = Selected;
  Observation.Runtime = Runtime;
  Observation.World = GetWorld();
  Observation.SkillId = Definition.SkillId;
  Observation.CastToken.Runtime = Runtime;
  Observation.CastToken.RuntimeGeneration = Runtime->GetRuntimeGeneration();
  Observation.CastToken.CastId = CastId;

  Observation.RequestId = Request.RequestId;
  Observation.CastId = CastId;
  Observation.SubmissionKey = Production.Key;
  Observation.SubmissionPointId = Production.Key.Point;
  Observation.ActorPath = Created->GetPathName();
  Observation.SpawnTransform = Created->GetActorTransform();
  if (Spatial)
  {
   Observation.bHasSpatialDefinition = true;
   Observation.bHasSpatialReference = true;
   Observation.SpatialReferenceTransform = ResolvedReference.WorldTransform;
   Observation.ReferenceIdentity = ResolvedReference.Component.IsValid()
    ? ResolvedReference.Component->GetPathName() : (ResolvedReference.Actor.IsValid() ? ResolvedReference.Actor->GetPathName() : TEXT("request.target_location"));
   Observation.ReferenceType = Spatial->Socket.IsNone() ? (Spatial->Source == ESkillLabSpatialSource::Ground ? TEXT("ground_point") : TEXT("actor_root"))
    : (ResolvedReference.bIsBone ? TEXT("bone") : TEXT("socket"));
   Observation.ReferenceSemantic = ResolvedReference.bIsBone ? TEXT("resolved bone world transform")
    : !Spatial->Socket.IsNone() ? TEXT("resolved socket world transform")
    : Spatial->Source == ESkillLabSpatialSource::Ground ? TEXT("request ground world point") : TEXT("selected reference actor root world transform");
   Observation.ConfiguredOffset = Spatial->Offset;
   Observation.OffsetSpace = SpatialOffsetSpaceName(Spatial->OffsetSpace);
   Observation.DirectionSource = SpatialDirectionName(Spatial->Direction);
   Observation.ConfiguredVisualRotation = Spatial->VisualRotation;
   Observation.SpatialVisualScale = Spatial->VisualScale;
  }
  else
  {
   Observation.bHasSpatialReference = true;
   Observation.SpatialReferenceTransform = FTransform(FQuat::Identity, Start);
   Observation.ReferenceIdentity = Runtime->GetOwner() ? Runtime->GetOwner()->GetPathName() : FString();
   Observation.ReferenceType = TEXT("source_aim_point");
   Observation.ReferenceSemantic = TEXT("point returned by GetSkillLabProjectileAimPoint(caster); relative position uses world axes because no orientation offset is configured");
  }
  Observation.BaseVisualScale = Created->GetEffectiveBaseVisualScale();
  if (const auto* Visual = Created->GetProjectileVisual())
  {
   Observation.bHasVisualTransform = true;
   Observation.VisualTransform = Visual->GetComponentTransform();
   Observation.ActualVisualScale = Visual->GetComponentScale();
   Observation.CombinedVisualScale = Visual->GetRelativeScale3D().X;
   if (const UStaticMesh* Mesh = Visual->GetStaticMesh())
   {
    Observation.VisualResourcePath = Mesh->GetPathName();
    Observation.VisualResourceStatus = TEXT("loaded");
    const FBox Bounds = Mesh->GetBoundingBox();
    Observation.VisualResourceBoundsCenter = Bounds.GetCenter();
    Observation.VisualResourceBoundsExtent = Bounds.GetExtent();
    Observation.bHasVisualResourceBounds = Bounds.IsValid != 0;
    if (Observation.bHasVisualResourceBounds)
    {
     Observation.VisualCenterWorld = Visual->GetComponentTransform().TransformPosition(Bounds.GetCenter());
     Observation.bHasVisualCenterWorld = true;
    }
   }
   else
   {
    Observation.VisualResourceStatus = TEXT("missing");
   }
  }
  if (const auto* Collision = Created->GetCollisionShape())
  {
   Observation.bHasCollisionTransform = true;
   Observation.CollisionTransform = Collision->GetComponentTransform();
   Observation.CollisionRadiusCm = Collision->GetScaledSphereRadius();
  }
  Observation.ObservationWorldTime = GetWorld()->GetTimeSeconds();
  Observation.ObservationWallTime = FPlatformTime::Seconds();
  FSkillLabSkillObservationBus::BroadcastProjectile(Observation);
  const bool bDelivered = Created->ConfirmDelivery();
  Observation.Projectile = Created;
  Observation.SpawnTransform = IsValid(Created) ? Created->GetActorTransform() : Observation.SpawnTransform;
  Observation.bDelivered = true;
  Observation.bDeliveryAccepted = bDelivered;
  Observation.World = GetWorld();
  Observation.ObservationWorldTime = GetWorld()->GetTimeSeconds();
  Observation.ObservationWallTime = FPlatformTime::Seconds();
  Observation.Reason = bDelivered ? NAME_None : FName(TEXT("DeliveryRejected"));
  FSkillLabSkillObservationBus::BroadcastProjectile(Observation);
  if (!bDelivered) Point.State = EPointState::Resolved;
  return bDelivered;
 }
 if (Definition.Execution == ESkillLabExecutionTemplate::GroundArea)
 {
  TArray<AActor*> Targets;
  const bool bQueryComplete = FSkillLabTargetingService::FindAreaTargets(*Runtime, Request.TargetLocation, Definition, Targets);
  const auto Children = Production.Owner.IsValid() ? Production.Owner->ProductionResults.PlanArea(Production.Key, Targets.Num(), bQueryComplete) : TArray<FSkillLabSubmissionKey>();
  bool bAnyApplied = false;
  for (int32 Index = 0; Index < Targets.Num(); ++Index)
  {
   if (!IsCurrent()) break;
   const auto Child = Children.IsValidIndex(Index) ? FSkillLabProductionHandle{Production.Owner, Children[Index]} : FSkillLabProductionHandle();
   const auto Applied = ApplyEffect(Targets[Index], Child);
   bAnyApplied |= Applied.bEffectApplied;
   Point.Result.ActualAmount += Applied.ActualAmount;
   if (!Applied.bEffectApplied && Point.Result.Reason.IsNone()) Point.Result.Reason = Applied.Reason;
  }
  Point.Result.bEffectApplied = bAnyApplied;
  Point.Result.Reason = Targets.Num() > 0 ? (bAnyApplied ? FName(TEXT("AreaHit")) : Point.Result.Reason) : FName(TEXT("AreaEmpty"));
  if (bQueryComplete && Targets.IsEmpty()) ReportMiss(TEXT("AreaEmpty"));
  Point.State = EPointState::Resolved;
  return (bQueryComplete && Targets.IsEmpty()) || bAnyApplied;
 }
 Point.Result = ApplyEffect(Selected, Production);
 Point.State = EPointState::Resolved;
 return Point.Result.bEffectApplied;
}
void USkillLabLuaSkillBehavior::OnProjectileResolved(const int32 PointId, ASkillLabFireballProjectile* Action, AActor* Target, const FName Reason)
{
 auto* Point = Points.Find(PointId);
 if (!Point || Point->Projectile.Get() != Action || !IsCurrent() || Runtime->IsSubmissionIndeterminate(this, CastId)
  || Point->State != EPointState::AwaitingAction) return;
 Point->Result = Action->GetImpactResult();
 Point->State = EPointState::Resolved;
 LastPointId = PointId; LastResponse = Point->Result;
 // 旧 Projectile 脚本无需主动 Finish，动作结束收束原等待；仍检查整组点。
 bFinishRequested = true;
 TryFinish();
}
