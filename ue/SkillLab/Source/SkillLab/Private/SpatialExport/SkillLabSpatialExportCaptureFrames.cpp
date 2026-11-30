#include "SkillLabSpatialExportSubsystem.h"
#include "SkillLabSpatialExportJson.h"
#include "SkillLabFireballProjectile.h"
#include "SkillLabProjectileTypes.h"
#include "SkillLabSkillFeedbackActor.h"
#include "SkillLabSkillRuntimeComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"

using SkillLabSpatialExport::CaptureTransformJson;
using SkillLabSpatialExport::CaptureVectorJson;

namespace
{
	TSharedRef<FJsonObject> MissingComponent(const TCHAR* Status)
	{
		TSharedRef<FJsonObject> Value = MakeShared<FJsonObject>();
		Value->SetStringField(TEXT("status"), Status);
		Value->SetField(TEXT("world_transform"), MakeShared<FJsonValueNull>());
		return Value;
	}

	TSharedRef<FJsonObject> SampleComponent(const USceneComponent& Component)
	{
		TSharedRef<FJsonObject> Value = MakeShared<FJsonObject>();
		Value->SetStringField(TEXT("status"), TEXT("available"));
		Value->SetStringField(TEXT("component_id"), Component.GetPathName());
		Value->SetObjectField(TEXT("world_transform"), CaptureTransformJson(Component.GetComponentTransform()));
		return Value;
	}

	void SetLocalMeshBounds(FJsonObject& Sample, const FBox& Bounds)
	{
		Sample.SetArrayField(TEXT("local_bounds_center_cm"), CaptureVectorJson(Bounds.GetCenter()));
		Sample.SetArrayField(TEXT("local_bounds_extent_cm"), CaptureVectorJson(Bounds.GetExtent()));
	}

	TSharedRef<FJsonObject> SampleVisual(const UStaticMeshComponent* Component)
	{
		if (!IsValid(Component))
			return MissingComponent(TEXT("unavailable"));

		TSharedRef<FJsonObject> Value = SampleComponent(*Component);
		if (const UStaticMesh* Mesh = Component->GetStaticMesh())
			SetLocalMeshBounds(*Value, Mesh->GetBoundingBox());
		return Value;
	}

	TSharedRef<FJsonObject> SampleCharacterVisual(const ACharacter& Character)
	{
		if (Character.IsHidden())
			return MissingComponent(TEXT("unavailable"));

		const auto IsVisibleMesh = [](const UMeshComponent* Mesh)
		{
			return IsValid(Mesh) && Mesh->IsRegistered() && Mesh->IsVisible();
		};
		const auto HasSkeletalVisual = [&](const USkeletalMeshComponent* Mesh)
		{
			return IsVisibleMesh(Mesh) && IsValid(Mesh->GetSkeletalMeshAsset());
		};
		const USkeletalMeshComponent* SkeletalVisual = Character.GetMesh();
		if (!HasSkeletalVisual(SkeletalVisual))
		{
			TInlineComponentArray<USkeletalMeshComponent*> Meshes;
			Character.GetComponents(Meshes);
			const auto* Found = Meshes.FindByPredicate(HasSkeletalVisual);
			SkeletalVisual = Found ? *Found : nullptr;
		}
		if (SkeletalVisual)
		{
			TSharedRef<FJsonObject> Sample = SampleComponent(*SkeletalVisual);
			SetLocalMeshBounds(*Sample, SkeletalVisual->GetSkeletalMeshAsset()->GetBounds().GetBox());
			return Sample;
		}

		// Use the largest visible static part as the primary visual for multipart targets.
		TInlineComponentArray<UStaticMeshComponent*> Meshes;
		Character.GetComponents(Meshes);
		const UStaticMeshComponent* StaticVisual = nullptr;
		double LargestVolume = -1.0;
		for (const UStaticMeshComponent* Mesh : Meshes)
		{
			if (!IsVisibleMesh(Mesh) || !IsValid(Mesh->GetStaticMesh()))
				continue;

			const FVector ScaledSize = Mesh->GetStaticMesh()->GetBoundingBox().GetSize() * Mesh->GetComponentScale().GetAbs();
			const double Volume = ScaledSize.X * ScaledSize.Y * ScaledSize.Z;
			if (Volume > LargestVolume)
			{
				LargestVolume = Volume;
				StaticVisual = Mesh;
			}
		}
		return SampleVisual(StaticVisual);
	}

	bool ReadVector(const FJsonObject& Value, const TCHAR* Field, FVector& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* Parts = nullptr;
		if (!Value.TryGetArrayField(Field, Parts) || Parts->Num() != 3)
			return false;
		Out = FVector((*Parts)[0]->AsNumber(), (*Parts)[1]->AsNumber(), (*Parts)[2]->AsNumber());
		return true;
	}

	void AppendFrameProjections(const FJsonObject& Frame, const FJsonObject& Sample, TArray<TSharedPtr<FJsonValue>>& Projections)
	{
		const TSharedPtr<FJsonObject>* Origin = nullptr;
		const TSharedPtr<FJsonObject>* CameraMetadata = nullptr;
		FVector ObjectPosition;
		if (!Sample.TryGetObjectField(TEXT("actor_origin"), Origin) || !ReadVector(**Origin, TEXT("position_cm"), ObjectPosition)
			|| !Frame.TryGetObjectField(TEXT("camera_metadata"), CameraMetadata))
			return;

		const FJsonObject& Reference = *Sample.GetObjectField(TEXT("reference"));
		const TSharedPtr<FJsonObject>* ReferenceTransform = nullptr;
		FVector ReferencePosition;
		const bool bHasReference = Reference.TryGetObjectField(TEXT("world_transform"), ReferenceTransform)
			&& ReadVector(**ReferenceTransform, TEXT("position_cm"), ReferencePosition);
		for (const TSharedPtr<FJsonValue>& ViewValue : (*CameraMetadata)->GetArrayField(TEXT("camera_views")))
		{
			const FJsonObject& View = *ViewValue->AsObject();
			if (View.GetStringField(TEXT("projection")) != TEXT("orthographic"))
				continue;
			const FJsonObject& Transform = *View.GetObjectField(TEXT("camera_transform"));
			FVector Location, Angles;
			if (!ReadVector(Transform, TEXT("position_cm"), Location) || !ReadVector(Transform, TEXT("rotation_pitch_yaw_roll_deg"), Angles))
				continue;

			const auto& Pane = View.GetArrayField(TEXT("pane_rect_px"));
			const double Width = Pane[2]->AsNumber(), Height = Pane[3]->AsNumber();
			const double PixelsPerCm = Width / View.GetNumberField(TEXT("orthographic_width_cm"));
			const FRotator Rotation(Angles.X, Angles.Y, Angles.Z);
			const auto Project = [&](const FVector& Position, FVector2D& Pixel)
			{
				const FVector Local = Rotation.UnrotateVector(Position - Location);
				Pixel = FVector2D(Width * 0.5 + Local.Y * PixelsPerCm, Height * 0.5 - Local.Z * PixelsPerCm);
				return Local.X > 0.0;
			};
			FVector2D ObjectPixel, ReferencePixel;
			const bool bObjectInFront = Project(ObjectPosition, ObjectPixel);
			TSharedRef<FJsonObject> Projection = MakeShared<FJsonObject>();
			Projection->SetStringField(TEXT("view_id"), View.GetStringField(TEXT("view_id")));
			Projection->SetStringField(TEXT("frame_id"), Frame.GetStringField(TEXT("frame_id")));
			Projection->SetNumberField(TEXT("frame_index"), Frame.GetIntegerField(TEXT("frame_index")));
			Projection->SetNumberField(TEXT("frame_time_from_request_seconds"), Frame.GetNumberField(TEXT("time_from_request_seconds")));
			Projection->SetStringField(TEXT("event_id"), Sample.GetStringField(TEXT("event_id")));
			Projection->SetStringField(TEXT("coordinate_system"), TEXT("pane_local_pixels"));
			Projection->SetArrayField(TEXT("object_position_px"), {MakeShared<FJsonValueNumber>(ObjectPixel.X), MakeShared<FJsonValueNumber>(ObjectPixel.Y)});
			Projection->SetBoolField(TEXT("object_in_front_of_camera"), bObjectInFront);
			Projection->SetBoolField(TEXT("object_inside_pane"), ObjectPixel.X >= 0 && ObjectPixel.X < Width && ObjectPixel.Y >= 0 && ObjectPixel.Y < Height);
			if (bHasReference && Project(ReferencePosition, ReferencePixel))
				Projection->SetArrayField(TEXT("reference_position_px"), {MakeShared<FJsonValueNumber>(ReferencePixel.X), MakeShared<FJsonValueNumber>(ReferencePixel.Y)});
			else
				Projection->SetField(TEXT("reference_position_px"), MakeShared<FJsonValueNull>());
			Projections.Add(MakeShared<FJsonValueObject>(Projection));
		}
	}
}

AActor* USkillLabSpatialExportSubsystem::ResolveCaptureTargetActor(const FSkillLabSkillResult& Event) const
{
	if (IsValid(Event.TargetActor) && Event.TargetActor->GetWorld() == GetWorld())
		return Event.TargetActor;
	if (Event.TargetUnitId <= 0)
		return nullptr;

	TArray<TWeakObjectPtr<AActor>> Candidates = {Caster, Target, RelatedActor};
	Candidates.Append(PreparedTargets);
	AActor* Match = nullptr;
	for (const TWeakObjectPtr<AActor>& Candidate : Candidates)
	{
		AActor* Actor = Candidate.Get();
		if (!Actor || Actor == Match || Actor->GetWorld() != GetWorld())
			continue;
		const USkillLabSkillRuntimeComponent* ActorRuntime = Actor->FindComponentByClass<USkillLabSkillRuntimeComponent>();
		if (ActorRuntime && ActorRuntime->GetUnitId() == Event.TargetUnitId)
		{
			if (Match)
				return nullptr;
			Match = Actor;
		}
	}
	return Match;
}

void USkillLabSpatialExportSubsystem::RegisterCaptureSpatialObservation(const TSharedRef<FJsonObject>& Observation,
	AActor* Object, AActor* ReferenceActor, TOptional<FTransform> FixedReference)
{
	CaptureSpatialObservations.Add(Observation);
	FCaptureSpatialBinding& Binding = CaptureSpatialBindings.Add(&Observation.Get());
	Binding.Object = Object;
	Binding.ObjectKey = FObjectKey(Object);
	Binding.ReferenceActor = ReferenceActor;
	Binding.ReferenceKey = FObjectKey(ReferenceActor);
	Binding.FixedReference = MoveTemp(FixedReference);
}

USkillLabSpatialExportSubsystem::FCaptureFrameSpatialState USkillLabSpatialExportSubsystem::CaptureFrameSpatialState() const
{
	FCaptureFrameSpatialState FrameState;
	FrameState.WorldTime = GetWorld()->GetTimeSeconds();
	const auto AddActor = [&](AActor* Actor)
	{
		if (!IsValid(Actor) || Actor->GetWorld() != GetWorld() || Actor->IsActorBeingDestroyed())
			return;
		const FObjectKey Key(Actor);
		if (FrameState.Actors.Contains(Key))
			return;

		FCaptureActorSpatialState& Snapshot = FrameState.Actors.Add(Key);
		Snapshot.Origin = Actor->GetActorTransform();
		if (Actor == Caster.Get())
			Snapshot.AimPoint = FTransform(FQuat::Identity, GetSkillLabProjectileAimPoint(Actor));
		if (const ASkillLabFireballProjectile* Projectile = Cast<ASkillLabFireballProjectile>(Actor))
		{
			Snapshot.Visual = SampleVisual(Projectile->GetProjectileVisual());
			if (const USphereComponent* Sphere = Projectile->GetCollisionShape())
			{
				TSharedRef<FJsonObject> Collision = SampleComponent(*Sphere);
				Collision->SetNumberField(TEXT("sphere_radius_cm"), Sphere->GetScaledSphereRadius());
				Snapshot.Collision = Collision;
			}
			else
				Snapshot.Collision = MissingComponent(TEXT("unavailable"));
		}
		else if (const ASkillLabSkillFeedbackActor* Feedback = Cast<ASkillLabSkillFeedbackActor>(Actor))
		{
			TArray<UStaticMeshComponent*> Meshes;
			Feedback->GetComponents(Meshes);
			UStaticMeshComponent* const* Mesh = Meshes.FindByPredicate([](const UStaticMeshComponent* Component)
			{
				return IsValid(Component) && Component->IsVisible() && Component->GetStaticMesh();
			});
			Snapshot.Visual = SampleVisual(Mesh ? *Mesh : nullptr);
		}
		else if (const ACharacter* Character = Cast<ACharacter>(Actor))
		{
			Snapshot.Visual = SampleCharacterVisual(*Character);
			const UCapsuleComponent* Capsule = Character->GetCapsuleComponent();
			if (IsValid(Capsule) && Capsule->IsRegistered())
			{
				float Radius, HalfHeight;
				Capsule->GetScaledCapsuleSize(Radius, HalfHeight);
				Snapshot.Collision = SampleComponent(*Capsule);
				Snapshot.Collision->SetNumberField(TEXT("capsule_radius_cm"), Radius);
				Snapshot.Collision->SetNumberField(TEXT("capsule_half_height_cm"), HalfHeight);
			}
		}
	};

	// Before the event, retain only actors already known to this Capture. Bind later
	// observations to these frozen states using the actual event actor's object key.
	AddActor(Caster.Get());
	AddActor(Target.Get());
	AddActor(RelatedActor.Get());
	for (const auto& Actor : PreparedTargets)
		AddActor(Actor.Get());
	for (const auto& Projectile : ObservedProjectiles)
		AddActor(Projectile.Get());
	for (const auto& Feedback : ObservedFeedbackActors)
	{
		if (const ASkillLabSkillFeedbackActor* Actor = Feedback.Get(); Actor && !Actor->GetObservedBindingName().IsNone())
			AddActor(Feedback.Get());
	}
	for (const auto& Pair : CaptureSpatialBindings)
	{
		AddActor(Pair.Value.Object.Get());
		AddActor(Pair.Value.ReferenceActor.Get());
	}
	return FrameState;
}

TSharedPtr<FJsonObject> USkillLabSpatialExportSubsystem::BuildCaptureFrameSpatialSample(const FJsonObject& Observation,
	const FCaptureSpatialBinding& Binding, const FCaptureFrameSpatialState& FrameState, const double FrameTime) const
{
	FString ObjectId;
	if (!Observation.TryGetStringField(TEXT("object_id"), ObjectId) || ObjectId.IsEmpty())
		return nullptr;

	const double SampleTime = FrameState.WorldTime - RequestWorldTime;
	const bool bBeforeEvent = SampleTime < Observation.GetNumberField(TEXT("time_from_request_seconds")) - 1e-6;
	const FString Basis = Observation.GetStringField(TEXT("object_basis"));
	const FCaptureActorSpatialState* Object = FrameState.Actors.Find(Binding.ObjectKey);
	if (!Object && bBeforeEvent)
		return nullptr;
	const bool bUseFixedOrigin = Basis == TEXT("selected_ground_point") && Binding.FixedReference.IsSet();
	const bool bAvailable = Object || bUseFixedOrigin;
	TSharedRef<FJsonObject> Sample = MakeShared<FJsonObject>();
	Sample->SetStringField(TEXT("event_id"), Observation.GetStringField(TEXT("event_id")));
	Sample->SetStringField(TEXT("event_type"), Observation.GetStringField(TEXT("event_type")));
	Sample->SetStringField(TEXT("object_id"), ObjectId);
	Sample->SetStringField(TEXT("object_basis"), Basis);
	Sample->SetStringField(TEXT("run_id"), RunId);
	Sample->SetNumberField(TEXT("time_from_request_seconds"), SampleTime);
	Sample->SetNumberField(TEXT("world_simulation_time_seconds"), FrameState.WorldTime);
	Sample->SetStringField(TEXT("measurement"), FMath::IsNearlyEqual(SampleTime, FrameTime, 1e-6)
		? TEXT("same_world_tick_before_scene_capture") : TEXT("approximate_scene_capture_time"));
	Sample->SetStringField(TEXT("status"), bAvailable ? TEXT("available") : TEXT("unavailable"));
	Sample->SetStringField(TEXT("actor_origin_status"), Object ? TEXT("available") : bUseFixedOrigin ? TEXT("not_applicable") : TEXT("unavailable"));
	if (bAvailable)
		Sample->SetObjectField(TEXT("actor_origin"), CaptureTransformJson(Object ? Object->Origin : *Binding.FixedReference));
	else
	{
		Sample->SetField(TEXT("actor_origin"), MakeShared<FJsonValueNull>());
		Sample->SetStringField(TEXT("missing_reason"), TEXT("object_not_observed_at_frame_time"));
	}
	const bool bProjectile = Basis == TEXT("projectile_actor_origin");
	const bool bFeedback = Basis == TEXT("feedback_actor_origin");
	const bool bTarget = Basis == TEXT("target_actor_origin");
	Sample->SetObjectField(TEXT("visual"), Object && Object->Visual.IsValid() ? Object->Visual
		: MissingComponent(bProjectile || bFeedback || bTarget ? TEXT("unavailable") : TEXT("not_applicable")));
	Sample->SetObjectField(TEXT("collision"), Object && Object->Collision.IsValid() ? Object->Collision
		: MissingComponent(bProjectile || bTarget ? TEXT("unavailable") : TEXT("not_applicable")));

	const TSharedPtr<FJsonObject>* EventReference = nullptr;
	FString ReferenceType, ReferenceIdentity;
	if (Observation.TryGetObjectField(TEXT("reference"), EventReference))
	{
		(*EventReference)->TryGetStringField(TEXT("type"), ReferenceType);
		(*EventReference)->TryGetStringField(TEXT("identity"), ReferenceIdentity);
	}
	const FCaptureActorSpatialState* ReferenceActor = FrameState.Actors.Find(Binding.ReferenceKey);
	const FTransform* ReferenceTransform = nullptr;
	if (ReferenceType == TEXT("actor_root") && ReferenceActor)
		ReferenceTransform = &ReferenceActor->Origin;
	else if (ReferenceType == TEXT("source_aim_point") && ReferenceActor && ReferenceActor->AimPoint.IsSet())
		ReferenceTransform = &ReferenceActor->AimPoint.GetValue();
	else if (ReferenceType == TEXT("ground_point") && !bBeforeEvent && Binding.FixedReference.IsSet())
		ReferenceTransform = &Binding.FixedReference.GetValue();

	TSharedRef<FJsonObject> Reference = MissingComponent(EventReference ? TEXT("unavailable") : TEXT("not_applicable"));
	if (!ReferenceType.IsEmpty())
		Reference->SetStringField(TEXT("type"), ReferenceType);
	if (!ReferenceIdentity.IsEmpty())
		Reference->SetStringField(TEXT("identity"), ReferenceIdentity);
	if (ReferenceTransform)
	{
		Reference->SetStringField(TEXT("status"), TEXT("available"));
		Reference->SetStringField(TEXT("measurement"), ReferenceType == TEXT("ground_point") ? TEXT("fixed_reference") : TEXT("same_world_tick"));
		Reference->SetObjectField(TEXT("world_transform"), CaptureTransformJson(*ReferenceTransform));
	}
	Sample->SetObjectField(TEXT("reference"), Reference);
	return Sample;
}

void USkillLabSpatialExportSubsystem::FinalizeCaptureFrameSpatialSamples()
{
	for (const TSharedPtr<FJsonObject>& Frame : CaptureFrames)
	{
		Frame->SetArrayField(TEXT("spatial_samples"), {});
		const int64 TimeKey = FMath::RoundToInt64(Frame->GetNumberField(TEXT("time_from_request_seconds")) * 1000000.0);
		if (const TArray<FString>* LateEvents = CaptureLateAnchorEventIds.Find(TimeKey))
		{
			TArray<TSharedPtr<FJsonValue>> EventIds = Frame->GetArrayField(TEXT("event_ids"));
			for (const FString& EventId : *LateEvents)
				if (!EventIds.ContainsByPredicate([&](const TSharedPtr<FJsonValue>& Entry) { return Entry->AsString() == EventId; }))
					EventIds.Add(MakeShared<FJsonValueString>(EventId));
			FString Primary;
			if (!Frame->TryGetStringField(TEXT("event_id"), Primary))
				Frame->SetStringField(TEXT("event_id"), EventIds[0]->AsString());
			Frame->SetArrayField(TEXT("event_ids"), MoveTemp(EventIds));
		}
	}

	for (const TSharedPtr<FJsonObject>& Observation : CaptureSpatialObservations)
	{
		const FCaptureSpatialBinding& Binding = CaptureSpatialBindings.FindChecked(Observation.Get());
		TArray<TSharedPtr<FJsonValue>> References, Projections;
		for (const TSharedPtr<FJsonObject>& Frame : CaptureFrames)
		{
			const int32 FrameIndex = Frame->GetIntegerField(TEXT("frame_index"));
			const double FrameTime = Frame->GetNumberField(TEXT("time_from_request_seconds"));
			const FCaptureFrameSpatialState* FrameState = CaptureFrameSpatialStates.Find(FrameIndex);
			TSharedRef<FJsonObject> Reference = MakeShared<FJsonObject>();
			Reference->SetStringField(TEXT("frame_id"), Frame->GetStringField(TEXT("frame_id")));
			Reference->SetNumberField(TEXT("frame_index"), FrameIndex);
			Reference->SetNumberField(TEXT("frame_time_from_request_seconds"), FrameTime);
			const TSharedPtr<FJsonObject> Sample = FrameState ? BuildCaptureFrameSpatialSample(*Observation, Binding, *FrameState, FrameTime) : nullptr;
			if (Sample)
			{
				const double SampleTime = Sample->GetNumberField(TEXT("time_from_request_seconds"));
				Reference->SetNumberField(TEXT("sample_time_from_request_seconds"), SampleTime);
				Reference->SetNumberField(TEXT("time_delta_seconds"), SampleTime - FrameTime);
				Reference->SetStringField(TEXT("measurement"), Sample->GetStringField(TEXT("measurement")));
				TArray<TSharedPtr<FJsonValue>> FrameSamples = Frame->GetArrayField(TEXT("spatial_samples"));
				FrameSamples.Add(MakeShared<FJsonValueObject>(Sample));
				Frame->SetArrayField(TEXT("spatial_samples"), MoveTemp(FrameSamples));
				AppendFrameProjections(*Frame, *Sample, Projections);
				if (!FMath::IsNearlyEqual(SampleTime, FrameTime, 1e-6))
					CaptureLimitations.AddUnique(TEXT("空间样本模拟时刻与 PNG 请求时刻存在差值，已保留实际时刻和差值"));
			}
			else
			{
				Reference->SetField(TEXT("sample_time_from_request_seconds"), MakeShared<FJsonValueNull>());
				Reference->SetField(TEXT("time_delta_seconds"), MakeShared<FJsonValueNull>());
				Reference->SetStringField(TEXT("status"), TEXT("not_sampled"));
				Reference->SetStringField(TEXT("measurement"), TEXT("no_object_snapshot_at_frame_time"));
			}
			References.Add(MakeShared<FJsonValueObject>(Reference));
		}
		Observation->SetArrayField(TEXT("frame_samples"), MoveTemp(References));
		Observation->SetArrayField(TEXT("diagnostic_projections"), MoveTemp(Projections));
	}
}
