#include "SkillLabSpatialExportSubsystem.h"
#include "SkillLabSkillRuntimeComponent.h"
#include "SkillLabSkillObservation.h"
#include "SkillLabCastExecution.h"
#include "SkillLabSpatialExportJson.h"
#include "SkillLabFireballProjectile.h"
#include "SkillLabSkillFeedbackActor.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Dom/JsonObject.h"

namespace
{
	static TSharedRef<FJsonValue> NullValue() { return MakeShared<FJsonValueNull>(); }
	using SkillLabSpatialExport::CaptureTransformJson;
	static FString OffsetSpaceName(const ESkillLabSpatialOffsetSpace Value)
	{
		switch (Value)
		{
		case ESkillLabSpatialOffsetSpace::Reference: return TEXT("reference");
		case ESkillLabSpatialOffsetSpace::World: return TEXT("world");
		case ESkillLabSpatialOffsetSpace::ExecutionDirection: return TEXT("execution_direction");
		default: return TEXT("unknown");
		}
	}
	static FString DirectionSourceName(const ESkillLabSpatialDirection Value)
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

bool USkillLabSpatialExportSubsystem::ResolveCaptureEventPosition(const FVector& ExplicitPosition, const AActor* TargetActor, FVector& OutPosition)
{
	return ResolveCaptureEventPosition(ExplicitPosition, !ExplicitPosition.IsNearlyZero(), TargetActor, OutPosition);
}

bool USkillLabSpatialExportSubsystem::ResolveCaptureEventPosition(const FVector& ExplicitPosition, const bool bHasExplicitPosition,
	const AActor* TargetActor, FVector& OutPosition)
{
	if (IsValid(TargetActor))
	{
		OutPosition = TargetActor->GetActorLocation();
		return true;
	}
	if (bHasExplicitPosition)
	{
		OutPosition = ExplicitPosition;
		return true;
	}
	return false;
}

void USkillLabSpatialExportSubsystem::AppendCaptureSpatialDefinitionParameters(const FSkillLabSkillDefinition& Definition,
	TArray<TSharedPtr<FJsonObject>>& OutParameters)
{
	auto AddParameter = [&OutParameters](const FString& Name, const FString& Label, const TSharedPtr<FJsonValue>& Value,
		const FString& Unit, const FString& Meaning)
	{
		TSharedRef<FJsonObject> Parameter = MakeShared<FJsonObject>();
		Parameter->SetStringField(TEXT("name"), Name); Parameter->SetStringField(TEXT("label"), Label);
		Parameter->SetField(TEXT("value"), Value);
		if (Unit.IsEmpty()) Parameter->SetField(TEXT("unit"), NullValue()); else Parameter->SetStringField(TEXT("unit"), Unit);
		Parameter->SetStringField(TEXT("meaning"), Meaning); Parameter->SetStringField(TEXT("source"), TEXT("本次接受的有效技能定义"));
		OutParameters.Add(Parameter);
	};
	for (const FSkillLabSpatialDefinition& Spatial : Definition.SpatialDefinitions)
	{
		TArray<TSharedPtr<FJsonValue>> Offset;
		Offset.Add(MakeShared<FJsonValueNumber>(Spatial.Offset.X));
		Offset.Add(MakeShared<FJsonValueNumber>(Spatial.Offset.Y));
		Offset.Add(MakeShared<FJsonValueNumber>(Spatial.Offset.Z));
		const FString Name = FString::Printf(TEXT("spatial_%s_offset_cm"), *Spatial.Name.ToString());
		const FString Label = FString::Printf(TEXT("%s 空间偏移"), *Spatial.Name.ToString());
		const FString Meaning = FString::Printf(TEXT("本次执行实际使用的 spatial object=%d/event=%s 空间定义偏移，offset_space=%d"),
			static_cast<int32>(Spatial.Object), *Spatial.Event.ToString(), static_cast<int32>(Spatial.OffsetSpace));
		AddParameter(Name, Label, MakeShared<FJsonValueArray>(MoveTemp(Offset)), TEXT("cm"), Meaning);
		AddParameter(FString::Printf(TEXT("spatial_%s_offset_space"), *Spatial.Name.ToString()), TEXT("空间偏移坐标空间"),
			MakeShared<FJsonValueString>(OffsetSpaceName(Spatial.OffsetSpace)), TEXT(""), TEXT("本次求值采用的偏移坐标空间"));
		AddParameter(FString::Printf(TEXT("spatial_%s_direction_source"), *Spatial.Name.ToString()), TEXT("空间方向来源"),
			MakeShared<FJsonValueString>(DirectionSourceName(Spatial.Direction)), TEXT(""), TEXT("本次求值采用的方向来源"));
		AddParameter(FString::Printf(TEXT("spatial_%s_visual_rotation_deg"), *Spatial.Name.ToString()), TEXT("视觉旋转修正"),
			MakeShared<FJsonValueArray>(TArray<TSharedPtr<FJsonValue>>{MakeShared<FJsonValueNumber>(Spatial.VisualRotation.Pitch),
				MakeShared<FJsonValueNumber>(Spatial.VisualRotation.Yaw), MakeShared<FJsonValueNumber>(Spatial.VisualRotation.Roll)}),
			TEXT("degree"), TEXT("空间对象视觉组件的相对旋转修正"));
		AddParameter(FString::Printf(TEXT("spatial_%s_visual_scale"), *Spatial.Name.ToString()), TEXT("空间对象视觉比例"),
			MakeShared<FJsonValueNumber>(Spatial.VisualScale), TEXT("ratio"), TEXT("空间对象定义应用的视觉比例因子"));
	}
	if (Definition.Execution == ESkillLabExecutionTemplate::Projectile)
	{
		AddParameter(TEXT("projectile_visual_base_scale"), TEXT("投射物基础视觉比例"),
			MakeShared<FJsonValueNumber>(Definition.ProjectileParameters.VisualScale), TEXT("ratio"), TEXT("投射物视觉组件初始化时使用的基础比例"));
		AddParameter(TEXT("projectile_collision_radius_cm"), TEXT("投射物碰撞半径"),
			MakeShared<FJsonValueNumber>(Definition.ProjectileParameters.CollisionRadius), TEXT("cm"), TEXT("碰撞球半径，与视觉资源尺寸分别记录"));
	}
}

void USkillLabSpatialExportSubsystem::RecordCaptureProjectile(const FSkillLabProjectileObservation& Observation)
{
	if (Observation.bRemoved || !Observation.Projectile.IsValid()) return;
	const double Time = FMath::Max(0.0, Observation.ObservationWorldTime - RequestWorldTime);
	for (const TSharedPtr<FJsonObject>& Existing : CaptureTimeline)
		if (Existing->GetStringField(TEXT("event_type")) == TEXT("object_spawned")
			&& Existing->GetNumberField(TEXT("request_id")) == Observation.RequestId
			&& Existing->GetNumberField(TEXT("cast_id")) == Observation.CastId
			&& FMath::IsNearlyEqual(Existing->GetNumberField(TEXT("time_from_request_seconds")), Time, 1e-5)) return;
	const FString Id = FString::Printf(TEXT("event-object_spawned-%d-%d-%d"), Observation.RequestId, Observation.CastId, CaptureTimeline.Num() + 1);
	TSharedRef<FJsonObject> Item = MakeShared<FJsonObject>();
	Item->SetStringField(TEXT("event_id"), Id); Item->SetStringField(TEXT("event_type"), TEXT("object_spawned"));
	Item->SetNumberField(TEXT("time_from_request_seconds"), Time); Item->SetNumberField(TEXT("request_id"), Observation.RequestId);
	Item->SetNumberField(TEXT("cast_id"), Observation.CastId); Item->SetField(TEXT("target_id"), NullValue());
	Item->SetStringField(TEXT("result"), TEXT("projectile_created")); Item->SetField(TEXT("target_actor_path"), NullValue());
	Item->SetField(TEXT("submission_id"), MakeShared<FJsonValueString>(Observation.SubmissionKey.Id.ToString()));
	Item->SetField(TEXT("effect_instance_id"), NullValue()); Item->SetField(TEXT("effect_operation_id"), NullValue()); CaptureTimeline.Add(Item);
	CaptureEventTimes.Add(Id, Time); CaptureEventTypes.Add(Id, TEXT("object_spawned"));

	auto Vector = [](const FVector& Value)
	{
		return TArray<TSharedPtr<FJsonValue>>{
			MakeShared<FJsonValueNumber>(Value.X), MakeShared<FJsonValueNumber>(Value.Y), MakeShared<FJsonValueNumber>(Value.Z)};
	};
	auto Rotation = [](const FRotator& Value)
	{
		return TArray<TSharedPtr<FJsonValue>>{
			MakeShared<FJsonValueNumber>(Value.Pitch), MakeShared<FJsonValueNumber>(Value.Yaw), MakeShared<FJsonValueNumber>(Value.Roll)};
	};
	auto Transform = [&](const FTransform& Value)
	{
		TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetArrayField(TEXT("position_cm"), Vector(Value.GetLocation()));
		Json->SetArrayField(TEXT("rotation_pitch_yaw_roll_deg"), Rotation(Value.Rotator()));
		Json->SetArrayField(TEXT("scale"), Vector(Value.GetScale3D()));
		return Json;
	};
	const FVector ObjectPosition = Observation.SpawnTransform.GetLocation();
	const FRotator ObjectRotation = Observation.SpawnTransform.Rotator();
	TSharedRef<FJsonObject> Spatial = MakeShared<FJsonObject>();
	Spatial->SetStringField(TEXT("event_id"), Id); Spatial->SetStringField(TEXT("event_type"), TEXT("object_spawned"));
	Spatial->SetNumberField(TEXT("time_from_request_seconds"), Time);
	if (Observation.ActorPath.IsEmpty()) Spatial->SetField(TEXT("object_id"), NullValue());
	else Spatial->SetStringField(TEXT("object_id"), Observation.ActorPath);
	Spatial->SetStringField(TEXT("object_basis"), TEXT("projectile_actor_origin"));
	Spatial->SetArrayField(TEXT("position_cm"), Vector(ObjectPosition));
	Spatial->SetArrayField(TEXT("rotation_pitch_yaw_roll_deg"), Rotation(ObjectRotation));
	Spatial->SetArrayField(TEXT("direction_vector"), Vector(Observation.SpawnTransform.GetRotation().GetForwardVector()));
	Spatial->SetStringField(TEXT("coordinate_space"), TEXT("world"));
	Spatial->SetStringField(TEXT("reference_description"), Observation.ReferenceSemantic);
	TSharedRef<FJsonObject> Reference = MakeShared<FJsonObject>();
	if (Observation.bHasSpatialReference)
	{
		Reference->SetStringField(TEXT("identity"), Observation.ReferenceIdentity);
		Reference->SetStringField(TEXT("type"), Observation.ReferenceType);
		Reference->SetStringField(TEXT("semantic"), Observation.ReferenceSemantic);
		Reference->SetObjectField(TEXT("world_transform"), Transform(Observation.SpatialReferenceTransform));
		Reference->SetNumberField(TEXT("time_from_request_seconds"), Time);
		Reference->SetNumberField(TEXT("time_delta_seconds"), 0.0);
		Reference->SetStringField(TEXT("measurement"), TEXT("same_observation_callback"));
		const FVector RelativePosition = Observation.SpatialReferenceTransform.GetRotation().UnrotateVector(
			ObjectPosition - Observation.SpatialReferenceTransform.GetLocation());
		const FQuat RelativeRotation = Observation.SpatialReferenceTransform.GetRotation().Inverse() * Observation.SpawnTransform.GetRotation();
		TSharedRef<FJsonObject> Relative = MakeShared<FJsonObject>();
		Relative->SetArrayField(TEXT("position_cm"), Vector(RelativePosition));
		Relative->SetArrayField(TEXT("rotation_pitch_yaw_roll_deg"), Rotation(RelativeRotation.Rotator()));
		Spatial->SetObjectField(TEXT("reference"), Reference);
		Spatial->SetObjectField(TEXT("relative_transform"), Relative);
	}
	else
	{
		Reference->SetField(TEXT("identity"), NullValue()); Reference->SetStringField(TEXT("type"), TEXT("unavailable"));
		Reference->SetStringField(TEXT("semantic"), TEXT("no resolved reference was observed"));
		Reference->SetField(TEXT("world_transform"), NullValue()); Reference->SetField(TEXT("time_from_request_seconds"), NullValue());
		Reference->SetField(TEXT("time_delta_seconds"), NullValue()); Reference->SetStringField(TEXT("measurement"), TEXT("missing"));
		Spatial->SetObjectField(TEXT("reference"), Reference); Spatial->SetField(TEXT("relative_transform"), NullValue());
		CaptureLimitations.AddUnique(TEXT("Projectile spawn reference transform unavailable; relative transform is null"));
	}
	TSharedRef<FJsonObject> Configuration = MakeShared<FJsonObject>();
	Configuration->SetBoolField(TEXT("spatial_definition_configured"), Observation.bHasSpatialDefinition);
	if (Observation.bHasSpatialDefinition)
	{
		Configuration->SetArrayField(TEXT("offset_cm"), Vector(Observation.ConfiguredOffset));
		Configuration->SetStringField(TEXT("offset_space"), Observation.OffsetSpace);
		Configuration->SetStringField(TEXT("direction_source"), Observation.DirectionSource);
		Configuration->SetArrayField(TEXT("visual_rotation_pitch_yaw_roll_deg"), Rotation(Observation.ConfiguredVisualRotation));
		Configuration->SetNumberField(TEXT("base_visual_scale"), Observation.BaseVisualScale);
		Configuration->SetNumberField(TEXT("spatial_visual_scale"), Observation.SpatialVisualScale);
		Configuration->SetNumberField(TEXT("combined_visual_scale"), Observation.CombinedVisualScale);
	}
	else
	{
		Configuration->SetField(TEXT("offset_cm"), NullValue()); Configuration->SetStringField(TEXT("offset_status"), TEXT("not_configured"));
		Configuration->SetField(TEXT("spatial_visual_scale"), NullValue());
		Configuration->SetNumberField(TEXT("base_visual_scale"), Observation.BaseVisualScale);
		Configuration->SetNumberField(TEXT("combined_visual_scale"), Observation.CombinedVisualScale);
	}
	Spatial->SetObjectField(TEXT("effective_configuration"), Configuration);
	TSharedRef<FJsonObject> Visual = MakeShared<FJsonObject>();
	Visual->SetStringField(TEXT("resource_status"), Observation.VisualResourceStatus);
	if (Observation.VisualResourcePath.IsEmpty()) Visual->SetField(TEXT("resource_path"), NullValue());
	else Visual->SetStringField(TEXT("resource_path"), Observation.VisualResourcePath);
	if (Observation.bHasVisualTransform)
	{
		Visual->SetObjectField(TEXT("component_transform"), Transform(Observation.VisualTransform));
		Visual->SetArrayField(TEXT("actual_world_scale"), Vector(Observation.ActualVisualScale));
	}
	else Visual->SetField(TEXT("component_transform"), NullValue());
	if (Observation.bHasVisualResourceBounds)
	{
		Visual->SetArrayField(TEXT("resource_local_bounds_center_cm"), Vector(Observation.VisualResourceBoundsCenter));
		Visual->SetArrayField(TEXT("resource_local_bounds_extent_cm"), Vector(Observation.VisualResourceBoundsExtent));
		Visual->SetArrayField(TEXT("visual_center_world_cm"), Vector(Observation.VisualCenterWorld));
		Visual->SetStringField(TEXT("visual_center_basis"), TEXT("loaded_static_mesh_local_bounds_center_transformed_to_world"));
		Visual->SetStringField(TEXT("size_basis"), TEXT("loaded_static_mesh_local_bounds"));
	}
	else
	{
		Visual->SetField(TEXT("resource_local_bounds_center_cm"), NullValue());
		Visual->SetField(TEXT("resource_local_bounds_extent_cm"), NullValue());
		Visual->SetField(TEXT("visual_center_world_cm"), NullValue());
		Visual->SetStringField(TEXT("visual_center_basis"), TEXT("unknown"));
		Visual->SetStringField(TEXT("size_basis"), Observation.VisualResourceStatus);
	}
	Spatial->SetObjectField(TEXT("visual"), Visual);
	TSharedRef<FJsonObject> Collision = MakeShared<FJsonObject>();
	if (Observation.bHasCollisionTransform)
	{
		Collision->SetNumberField(TEXT("sphere_radius_cm"), Observation.CollisionRadiusCm);
		Collision->SetObjectField(TEXT("transform"), Transform(Observation.CollisionTransform));
	}
	else
	{
		Collision->SetField(TEXT("sphere_radius_cm"), NullValue()); Collision->SetField(TEXT("transform"), NullValue());
	}
	Spatial->SetObjectField(TEXT("collision"), Collision);
	Spatial->SetField(TEXT("diagnostic_projections"), MakeShared<FJsonValueArray>(TArray<TSharedPtr<FJsonValue>>{}));
	Spatial->SetField(TEXT("frame_samples"), MakeShared<FJsonValueArray>(TArray<TSharedPtr<FJsonValue>>{}));
	AActor* ReferenceActor = Observation.ReferenceType == TEXT("actor_root") || Observation.ReferenceType == TEXT("source_aim_point")
		? FindObject<AActor>(nullptr, *Observation.ReferenceIdentity) : nullptr;
	const TOptional<FTransform> FixedReference = Observation.ReferenceType == TEXT("ground_point")
		? TOptional<FTransform>(Observation.SpatialReferenceTransform) : TOptional<FTransform>();
	RegisterCaptureSpatialObservation(Spatial, Observation.Projectile.Get(), ReferenceActor, FixedReference);
	CaptureEnsureWindow(Id, TEXT("object_spawned"), Time);
}

const USkillLabSpatialExportSubsystem::FCaptureFeedbackEvent* USkillLabSpatialExportSubsystem::FindCaptureFeedbackEvent(
	const ASkillLabSkillFeedbackActor& Actor, const double Time, bool& bAmbiguous) const
{
	bAmbiguous = false;
	const FName ObservedKind = Actor.GetObservedEventName();
	const FObjectKey TargetKey(Actor.GetObservedTargetActor());
	const FSkillLabSubmissionKey& Submission = Actor.GetObservedSubmissionKey();
	const FCaptureFeedbackEvent* Match = nullptr;
	for (const FCaptureFeedbackEvent& Candidate : CaptureFeedbackEvents)
	{
		if (Candidate.RequestId != Actor.GetObservedRequestId() || Candidate.CastId != Actor.GetObservedCastId()
			|| !FMath::IsNearlyEqual(Candidate.Time, Time, 1e-6)
			|| ObservedKind != FName(*UEnum::GetValueAsString(Candidate.Kind))
			|| Candidate.Target != TargetKey || Candidate.EffectInstance != Actor.GetObservedEffectInstanceId()
			|| Candidate.Submission.IsSet() != Submission.IsSet()
			|| (Submission.IsSet() && !(Candidate.Submission == Submission)))
			continue;
		if (TargetKey == FObjectKey()
			&& (Candidate.Kind != ESkillLabSkillEvent::TargetSelected || !Actor.HasObservedTargetLocation()
				|| !Candidate.TargetLocation.Equals(Actor.GetObservedTargetLocation())))
			continue;
		if (Match)
		{
			bAmbiguous = true;
			return nullptr;
		}
		Match = &Candidate;
	}
	return Match;
}

void USkillLabSpatialExportSubsystem::MatchCaptureFeedbackPlacement(ASkillLabSkillFeedbackActor& Actor,
	FCaptureFeedbackPlacement& Placement)
{
	bool bAmbiguous;
	const FCaptureFeedbackEvent* Match = FindCaptureFeedbackEvent(Actor, Placement.Time, bAmbiguous);
	if (bAmbiguous)
	{
		// Another indistinguishable event can arrive after a provisional match in the same tick.
		if (Placement.Spatial)
		{
			CaptureSpatialBindings.Remove(Placement.Spatial.Get());
			CaptureSpatialObservations.RemoveSingle(Placement.Spatial);
			Placement.Spatial.Reset();
		}
		CaptureLimitations.AddUnique(FString::Printf(TEXT("空间反馈对象 %s 的原始事件归属有歧义"), *Actor.GetPathName()));
	}
	if (!Match || Placement.Spatial)
		return;

	Placement.Spatial = RecordCaptureSpatialFeedbackActor(Actor, Match->EventId, Match->Time);
	if (Placement.Spatial)
		CaptureEnsureWindow(Match->EventId, CaptureEventTypes.FindRef(Match->EventId), Match->Time);
}

TSharedPtr<FJsonObject> USkillLabSpatialExportSubsystem::RecordCaptureSpatialFeedbackActor(ASkillLabSkillFeedbackActor& Actor,
	const FString& EventId, const double Time)
{
	const auto* Execution = Runtime.IsValid() ? Runtime->FindExecutionByCastId(Actor.GetObservedCastId()) : nullptr;
	if (!Execution) return nullptr;
	const FSkillLabSpatialDefinition* SpatialDefinition = Execution->ActiveDefinition.SpatialDefinitions.FindByPredicate(
		[&Actor](const FSkillLabSpatialDefinition& Candidate)
		{
			return Candidate.Object == ESkillLabSpatialObject::Marker && Candidate.Name == Actor.GetObservedBindingName();
		});
	if (!SpatialDefinition) return nullptr;
	FSkillLabSpatialResolvedReference ResolvedReference;
	FString ReferenceError;
	const bool bHasReference = FSkillLabSpatialTransform::ResolveReference(*SpatialDefinition,
		Actor.GetObservedSourceActor(), Actor.GetObservedTargetActor(), Actor.GetObservedRelatedActor(), Actor.GetObservedTargetLocation(), ResolvedReference, ReferenceError);
	const FTransform ObjectTransform = Actor.GetActorTransform();
	auto Vector = [](const FVector& Value)
	{
		return TArray<TSharedPtr<FJsonValue>>{MakeShared<FJsonValueNumber>(Value.X), MakeShared<FJsonValueNumber>(Value.Y), MakeShared<FJsonValueNumber>(Value.Z)};
	};
	auto Rotation = [](const FRotator& Value)
	{
		return TArray<TSharedPtr<FJsonValue>>{MakeShared<FJsonValueNumber>(Value.Pitch), MakeShared<FJsonValueNumber>(Value.Yaw), MakeShared<FJsonValueNumber>(Value.Roll)};
	};
	auto Transform = [&](const FTransform& Value)
	{
		TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetArrayField(TEXT("position_cm"), Vector(Value.GetLocation()));
		Json->SetArrayField(TEXT("rotation_pitch_yaw_roll_deg"), Rotation(Value.Rotator()));
		Json->SetArrayField(TEXT("scale"), Vector(Value.GetScale3D()));
		return Json;
	};
	TSharedRef<FJsonObject> Spatial = MakeShared<FJsonObject>();
	Spatial->SetStringField(TEXT("event_id"), EventId);
	Spatial->SetStringField(TEXT("event_type"), CaptureEventTypes.FindRef(EventId));
	Spatial->SetNumberField(TEXT("time_from_request_seconds"), Time);
	Spatial->SetStringField(TEXT("object_id"), Actor.GetPathName());
	Spatial->SetStringField(TEXT("object_basis"), TEXT("feedback_actor_origin"));
	Spatial->SetArrayField(TEXT("position_cm"), Vector(ObjectTransform.GetLocation()));
	Spatial->SetArrayField(TEXT("rotation_pitch_yaw_roll_deg"), Rotation(ObjectTransform.Rotator()));
	Spatial->SetArrayField(TEXT("direction_vector"), Vector(ObjectTransform.GetRotation().GetForwardVector()));
	Spatial->SetStringField(TEXT("coordinate_space"), TEXT("world"));
	Spatial->SetStringField(TEXT("reference_description"), bHasReference ? TEXT("resolved by the same FSkillLabSpatialTransform reference selector used for spatial placement") : ReferenceError);
	if (bHasReference)
	{
		TSharedRef<FJsonObject> Reference = MakeShared<FJsonObject>();
		Reference->SetStringField(TEXT("identity"), ResolvedReference.Component.IsValid()
			? ResolvedReference.Component->GetPathName() : ResolvedReference.Actor.IsValid()
				? ResolvedReference.Actor->GetPathName() : TEXT("request.target_location"));
		Reference->SetStringField(TEXT("type"), SpatialDefinition->Socket.IsNone()
			? (SpatialDefinition->Source == ESkillLabSpatialSource::Ground ? TEXT("ground_point") : TEXT("actor_root"))
			: ResolvedReference.bIsBone ? TEXT("bone") : TEXT("socket"));
		Reference->SetStringField(TEXT("semantic"), SpatialDefinition->Socket.IsNone()
			? (SpatialDefinition->Source == ESkillLabSpatialSource::Ground ? TEXT("actual selected ground world point") : TEXT("resolved source/target actor root world transform"))
			: ResolvedReference.bIsBone ? TEXT("resolved bone world transform") : TEXT("resolved socket world transform"));
		Reference->SetObjectField(TEXT("world_transform"), Transform(ResolvedReference.WorldTransform));
		Reference->SetNumberField(TEXT("time_from_request_seconds"), Time);
		Reference->SetNumberField(TEXT("time_delta_seconds"), 0.0);
		Reference->SetStringField(TEXT("measurement"), TEXT("same_skill_event_world_tick"));
		Spatial->SetObjectField(TEXT("reference"), Reference);
		const FVector RelativePosition = ResolvedReference.WorldTransform.GetRotation().UnrotateVector(
			ObjectTransform.GetLocation() - ResolvedReference.WorldTransform.GetLocation());
		const FQuat RelativeRotation = ResolvedReference.WorldTransform.GetRotation().Inverse() * ObjectTransform.GetRotation();
		TSharedRef<FJsonObject> Relative = MakeShared<FJsonObject>();
		Relative->SetArrayField(TEXT("position_cm"), Vector(RelativePosition));
		Relative->SetArrayField(TEXT("rotation_pitch_yaw_roll_deg"), Rotation(RelativeRotation.Rotator()));
		Spatial->SetObjectField(TEXT("relative_transform"), Relative);
	}
	else
	{
		TSharedRef<FJsonObject> Reference = MakeShared<FJsonObject>();
		Reference->SetField(TEXT("identity"), NullValue());
		Reference->SetStringField(TEXT("type"), TEXT("unavailable"));
		Reference->SetStringField(TEXT("semantic"), ReferenceError);
		Reference->SetField(TEXT("world_transform"), NullValue());
		Reference->SetField(TEXT("time_from_request_seconds"), NullValue());
		Reference->SetField(TEXT("time_delta_seconds"), NullValue());
		Reference->SetStringField(TEXT("measurement"), TEXT("missing"));
		Spatial->SetObjectField(TEXT("reference"), Reference);
		Spatial->SetField(TEXT("relative_transform"), NullValue());
		CaptureLimitations.AddUnique(FString::Printf(TEXT("空间反馈对象 %s 的实际参照不可用：%s"), *Actor.GetPathName(), *ReferenceError));
	}
	TSharedRef<FJsonObject> Configuration = MakeShared<FJsonObject>();
	Configuration->SetBoolField(TEXT("spatial_definition_configured"), true);
	Configuration->SetArrayField(TEXT("offset_cm"), Vector(SpatialDefinition->Offset));
	Configuration->SetStringField(TEXT("offset_space"), OffsetSpaceName(SpatialDefinition->OffsetSpace));
	Configuration->SetStringField(TEXT("direction_source"), DirectionSourceName(SpatialDefinition->Direction));
	Configuration->SetArrayField(TEXT("visual_rotation_pitch_yaw_roll_deg"), Rotation(SpatialDefinition->VisualRotation));
	Configuration->SetField(TEXT("base_visual_scale"), NullValue());
	Configuration->SetStringField(TEXT("base_visual_scale_status"), TEXT("not_applicable_for_feedback_actor"));
	Configuration->SetNumberField(TEXT("spatial_visual_scale"), SpatialDefinition->VisualScale);
	Configuration->SetField(TEXT("combined_visual_scale"), NullValue());
	Spatial->SetObjectField(TEXT("effective_configuration"), Configuration);
	TSharedRef<FJsonObject> Visual = MakeShared<FJsonObject>();
	TArray<UStaticMeshComponent*> Components;
	Actor.GetComponents(Components);
	const UStaticMeshComponent* VisualComponent = nullptr;
	for (const UStaticMeshComponent* Component : Components)
		if (IsValid(Component) && Component->IsVisible() && Component->GetStaticMesh()) { VisualComponent = Component; break; }
	if (VisualComponent)
	{
		const UStaticMesh* Mesh = VisualComponent->GetStaticMesh();
		const FBox Bounds = Mesh->GetBoundingBox();
		Visual->SetStringField(TEXT("resource_status"), TEXT("loaded"));
		Visual->SetStringField(TEXT("resource_path"), Mesh->GetPathName());
		Visual->SetObjectField(TEXT("component_transform"), Transform(VisualComponent->GetComponentTransform()));
		Visual->SetArrayField(TEXT("actual_world_scale"), Vector(VisualComponent->GetComponentScale()));
		if (Bounds.IsValid != 0)
		{
			Visual->SetArrayField(TEXT("resource_local_bounds_center_cm"), Vector(Bounds.GetCenter()));
			Visual->SetArrayField(TEXT("resource_local_bounds_extent_cm"), Vector(Bounds.GetExtent()));
			Visual->SetArrayField(TEXT("visual_center_world_cm"), Vector(VisualComponent->GetComponentTransform().TransformPosition(Bounds.GetCenter())));
			Visual->SetStringField(TEXT("visual_center_basis"), TEXT("loaded_static_mesh_local_bounds_center_transformed_to_world"));
			Visual->SetStringField(TEXT("size_basis"), TEXT("loaded_static_mesh_local_bounds"));
		}
		else
		{
			Visual->SetField(TEXT("resource_local_bounds_center_cm"), NullValue()); Visual->SetField(TEXT("resource_local_bounds_extent_cm"), NullValue());
			Visual->SetField(TEXT("visual_center_world_cm"), NullValue()); Visual->SetStringField(TEXT("visual_center_basis"), TEXT("unknown"));
			Visual->SetStringField(TEXT("size_basis"), TEXT("bounds_unavailable"));
		}
	}
	else
	{
		Visual->SetStringField(TEXT("resource_status"), TEXT("missing"));
		Visual->SetField(TEXT("resource_path"), NullValue()); Visual->SetField(TEXT("component_transform"), NullValue());
		Visual->SetField(TEXT("actual_world_scale"), NullValue()); Visual->SetField(TEXT("resource_local_bounds_center_cm"), NullValue());
		Visual->SetField(TEXT("resource_local_bounds_extent_cm"), NullValue()); Visual->SetField(TEXT("visual_center_world_cm"), NullValue());
		Visual->SetStringField(TEXT("visual_center_basis"), TEXT("unknown")); Visual->SetStringField(TEXT("size_basis"), TEXT("missing_visual_component"));
		CaptureLimitations.AddUnique(FString::Printf(TEXT("空间反馈对象 %s 没有可取得的可见 StaticMeshComponent"), *Actor.GetPathName()));
	}
	Spatial->SetObjectField(TEXT("visual"), Visual);
	TSharedRef<FJsonObject> Collision = MakeShared<FJsonObject>();
	Collision->SetField(TEXT("sphere_radius_cm"), NullValue()); Collision->SetField(TEXT("transform"), NullValue());
	Collision->SetStringField(TEXT("status"), TEXT("not_applicable_for_feedback_actor"));
	Spatial->SetObjectField(TEXT("collision"), Collision);
	Spatial->SetArrayField(TEXT("diagnostic_projections"), {});
	Spatial->SetArrayField(TEXT("frame_samples"), {});
	const TOptional<FTransform> FixedReference = bHasReference && SpatialDefinition->Source == ESkillLabSpatialSource::Ground
		? TOptional<FTransform>(ResolvedReference.WorldTransform) : TOptional<FTransform>();
	RegisterCaptureSpatialObservation(Spatial, &Actor, ResolvedReference.Actor.Get(), FixedReference);
	return Spatial;
}

void USkillLabSpatialExportSubsystem::RecordCaptureSkillSpatialObservation(const FSkillLabSkillResult& Event,
	const FString& EventId, const FString& EventType, const double Time, const bool bObservedSpatialPlacement,
	const bool bTerminalFailureWindow)
{
	if (!bObservedSpatialPlacement && EventType != TEXT("target_hit") && EventType != TEXT("effect_applied")
		&& !bTerminalFailureWindow) return;

	const bool bHasFeedbackObject = CaptureSpatialObservations.ContainsByPredicate([&](const TSharedPtr<FJsonObject>& Spatial)
	{
		FString ExistingEvent, ObjectBasis;
		return Spatial.IsValid() && Spatial->TryGetStringField(TEXT("event_id"), ExistingEvent)
			&& Spatial->TryGetStringField(TEXT("object_basis"), ObjectBasis)
			&& ExistingEvent == EventId && ObjectBasis == TEXT("feedback_actor_origin");
	});
	if (Event.Event == ESkillLabSkillEvent::TargetSelected && (bHasFeedbackObject || bObservedSpatialPlacement)) return;

	AActor* TargetActor = ResolveCaptureTargetActor(Event);
	TSharedRef<FJsonObject> Spatial = MakeShared<FJsonObject>();
	Spatial->SetStringField(TEXT("event_id"), EventId);
	Spatial->SetStringField(TEXT("event_type"), EventType);
	Spatial->SetNumberField(TEXT("time_from_request_seconds"), Time);
	if (Event.Event == ESkillLabSkillEvent::TargetSelected)
		Spatial->SetStringField(TEXT("object_id"), FString::Printf(TEXT("ground:%s"), *EventId));
	else if (Event.TargetUnitId > 0) Spatial->SetStringField(TEXT("object_id"), FString::FromInt(Event.TargetUnitId));
	else if (IsValid(TargetActor)) Spatial->SetStringField(TEXT("object_id"), TargetActor->GetPathName());
	else Spatial->SetField(TEXT("object_id"), NullValue());

	FVector Position = FVector::ZeroVector;
	const bool bHasActorPosition = IsValid(TargetActor);
	const bool bHasPosition = USkillLabSpatialExportSubsystem::ResolveCaptureEventPosition(
		Event.TargetLocation, Event.Event == ESkillLabSkillEvent::TargetSelected, TargetActor, Position);
	if (bHasPosition)
		Spatial->SetArrayField(TEXT("position_cm"), {MakeShared<FJsonValueNumber>(Position.X), MakeShared<FJsonValueNumber>(Position.Y), MakeShared<FJsonValueNumber>(Position.Z)});
	else
	{
		Spatial->SetField(TEXT("position_cm"), NullValue());
		CaptureLimitations.AddUnique(FString::Printf(TEXT("事件 %s 没有可用的权威目标位置"), *EventId));
	}
	Spatial->SetStringField(TEXT("object_basis"), Event.Event == ESkillLabSkillEvent::TargetSelected ? TEXT("selected_ground_point") : TEXT("target_actor_origin"));
	if (bHasActorPosition)
	{
		const FTransform ObjectTransform = TargetActor->GetActorTransform();
		Spatial->SetArrayField(TEXT("rotation_pitch_yaw_roll_deg"), {MakeShared<FJsonValueNumber>(ObjectTransform.Rotator().Pitch), MakeShared<FJsonValueNumber>(ObjectTransform.Rotator().Yaw), MakeShared<FJsonValueNumber>(ObjectTransform.Rotator().Roll)});
		TSharedRef<FJsonObject> Reference = MakeShared<FJsonObject>();
		Reference->SetStringField(TEXT("identity"), TargetActor->GetPathName());
		Reference->SetStringField(TEXT("type"), TEXT("actor_root"));
		Reference->SetStringField(TEXT("semantic"), TEXT("runtime target actor root world transform; object basis is actor origin"));
		Reference->SetObjectField(TEXT("world_transform"), CaptureTransformJson(ObjectTransform));
		Reference->SetNumberField(TEXT("time_from_request_seconds"), Time);
		Reference->SetNumberField(TEXT("time_delta_seconds"), 0.0);
		Reference->SetStringField(TEXT("measurement"), TEXT("same_observation_callback"));
		Spatial->SetObjectField(TEXT("reference"), Reference);
		TSharedRef<FJsonObject> Relative = MakeShared<FJsonObject>();
		Relative->SetArrayField(TEXT("position_cm"), {MakeShared<FJsonValueNumber>(0), MakeShared<FJsonValueNumber>(0), MakeShared<FJsonValueNumber>(0)});
		Relative->SetArrayField(TEXT("rotation_pitch_yaw_roll_deg"), {MakeShared<FJsonValueNumber>(0), MakeShared<FJsonValueNumber>(0), MakeShared<FJsonValueNumber>(0)});
		Spatial->SetObjectField(TEXT("relative_transform"), Relative);
		Spatial->SetStringField(TEXT("reference_description"), TEXT("target actor origin, same event observation"));
	}
	else if (Event.Event == ESkillLabSkillEvent::TargetSelected && bHasPosition)
	{
		Spatial->SetArrayField(TEXT("rotation_pitch_yaw_roll_deg"), {MakeShared<FJsonValueNumber>(0), MakeShared<FJsonValueNumber>(0), MakeShared<FJsonValueNumber>(0)});
		TSharedRef<FJsonObject> Reference = MakeShared<FJsonObject>();
		Reference->SetStringField(TEXT("identity"), TEXT("request.target_location"));
		Reference->SetStringField(TEXT("type"), TEXT("ground_point"));
		Reference->SetStringField(TEXT("semantic"), TEXT("actual selected ground world point; object origin is the same point"));
		Reference->SetObjectField(TEXT("world_transform"), CaptureTransformJson(FTransform(FQuat::Identity, Position)));
		Reference->SetNumberField(TEXT("time_from_request_seconds"), Time);
		Reference->SetNumberField(TEXT("time_delta_seconds"), 0.0);
		Reference->SetStringField(TEXT("measurement"), TEXT("same_observation_callback"));
		Spatial->SetObjectField(TEXT("reference"), Reference);
		TSharedRef<FJsonObject> Relative = MakeShared<FJsonObject>();
		Relative->SetArrayField(TEXT("position_cm"), {MakeShared<FJsonValueNumber>(0), MakeShared<FJsonValueNumber>(0), MakeShared<FJsonValueNumber>(0)});
		Relative->SetArrayField(TEXT("rotation_pitch_yaw_roll_deg"), {MakeShared<FJsonValueNumber>(0), MakeShared<FJsonValueNumber>(0), MakeShared<FJsonValueNumber>(0)});
		Spatial->SetObjectField(TEXT("relative_transform"), Relative);
		Spatial->SetStringField(TEXT("reference_description"), TEXT("selected ground world point"));
	}
	else
	{
		Spatial->SetField(TEXT("rotation_pitch_yaw_roll_deg"), NullValue());
		Spatial->SetStringField(TEXT("reference_description"), bHasPosition
			? TEXT("explicit event world position; no separate reference transform available") : TEXT("target position unavailable"));
		Spatial->SetField(TEXT("reference"), NullValue());
		Spatial->SetField(TEXT("relative_transform"), NullValue());
	}
	Spatial->SetField(TEXT("direction_vector"), NullValue());
	Spatial->SetField(TEXT("effective_configuration"), NullValue());
	Spatial->SetField(TEXT("visual"), NullValue());
	Spatial->SetField(TEXT("collision"), NullValue());
	Spatial->SetArrayField(TEXT("diagnostic_projections"), {});
	Spatial->SetArrayField(TEXT("frame_samples"), {});
	if (bHasPosition) Spatial->SetStringField(TEXT("coordinate_space"), TEXT("world"));
	else Spatial->SetField(TEXT("coordinate_space"), NullValue());
	const TOptional<FTransform> FixedReference = !bHasActorPosition && Event.Event == ESkillLabSkillEvent::TargetSelected && bHasPosition
		? TOptional<FTransform>(FTransform(FQuat::Identity, Position)) : TOptional<FTransform>();
	RegisterCaptureSpatialObservation(Spatial, TargetActor, TargetActor, FixedReference);
}
