#include "SkillLabSpatialExportSubsystem.h"
#include "SkillLabSpatialExportJson.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Camera/PlayerCameraManager.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/PlayerController.h"
#include "CanvasTypes.h"
#include "CanvasItem.h"
#include "ImageUtils.h"
#include "RenderingThread.h"
#include "RHI.h"
#include "DynamicRHI.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "TextureResource.h"
#include "Async/Async.h"
#include "HAL/PlatformTLS.h"
using namespace SkillLabSpatialExport;

void USkillLabSpatialExportSubsystem::ReleaseCaptureResources()
{
	for (const auto& Pair : PoseHandles) if (Pair.Key.IsValid()) Pair.Key->UnregisterOnBoneTransformsFinalizedDelegate(Pair.Value);
	PoseHandles.Reset();
	for (const TObjectPtr<USceneCaptureComponent2D>& Capture : CaptureComponents) if (Capture) Capture->DestroyComponent();
	CaptureComponents.Reset(); CaptureTargets.Reset();
}

void USkillLabSpatialExportSubsystem::CaptureViews(const TSharedRef<FJsonObject>& Sample, const TArray<TSharedPtr<FJsonValue>>& Queries)
{
	if (!GDynamicRHI || FString(GDynamicRHI->GetName()).Contains(TEXT("Null")))
	{ Errors.AddUnique(TEXT("capture requires real RHI")); return; }
	const auto& Views = Request->GetArrayField(TEXT("views"));
	const auto& Resolution = Request->GetArrayField(TEXT("resolution"));
	const int32 Width = Resolution[0]->AsNumber(), Height = Resolution[1]->AsNumber();
	if (CaptureComponents.IsEmpty()) for (int32 Index = 0; Index < Views.Num(); ++Index)
	{
		auto* TargetTexture = NewObject<UTextureRenderTarget2D>(this);
		TargetTexture->InitCustomFormat(Width, Height, PF_B8G8R8A8, false);
		TargetTexture->UpdateResourceImmediate(true); CaptureTargets.Add(TargetTexture);
		auto* Capture = NewObject<USceneCaptureComponent2D>(this);
		Capture->bCaptureEveryFrame = false; Capture->bCaptureOnMovement = false;
		Capture->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
		Capture->TextureTarget = TargetTexture;
		Capture->bAlwaysPersistRenderingState = true;
		Capture->ShowFlags.SetMotionBlur(false);
		Capture->ShowFlags.SetTemporalAA(false);
		Capture->RegisterComponentWithWorld(GetWorld()); CaptureComponents.Add(Capture);
	}
	// 同一游戏线程阶段先冻结所有相机，然后按顺序提交/同步回读；不运行额外 World tick。
	TArray<FMinimalViewInfo> Cameras;
	for (const auto& Value : Views)
	{
		const auto View = Value->AsObject(); FMinimalViewInfo Camera;
		Camera.AspectRatio = static_cast<float>(Width) / Height;
		if (View->GetStringField(TEXT("type")) == TEXT("game"))
		{
			auto* PC = UGameplayStatics::GetPlayerController(GetWorld(), 0);
			if (!PC || !PC->PlayerCameraManager) { Errors.AddUnique(TEXT("game camera unavailable")); return; }
			Camera = PC->PlayerCameraManager->GetCameraCacheView();
			if (!Camera.bConstrainAspectRatio) Camera.AspectRatio = static_cast<float>(Width) / Height;
		}
		else
		{
			const auto& L = View->GetArrayField(TEXT("location_cm")); const auto& R = View->GetArrayField(TEXT("rotation_deg"));
			Camera.Location = FVector(L[0]->AsNumber(), L[1]->AsNumber(), L[2]->AsNumber());
			Camera.Rotation = FRotator(R[0]->AsNumber(), R[1]->AsNumber(), R[2]->AsNumber()); Camera.FOV = View->GetNumberField(TEXT("fov_deg"));
		}
		Cameras.Add(Camera);
	}
	GetWorld()->SendAllEndOfFrameUpdates(); FlushRenderingCommands();
	TArray<TSharedPtr<FJsonValue>> Images;
	for (int32 Index = 0; Index < Cameras.Num(); ++Index)
	{
		const auto View = Views[Index]->AsObject(); const auto& Camera = Cameras[Index];
		USceneCaptureComponent2D* Capture = CaptureComponents[Index].Get();
		Capture->SetWorldLocationAndRotation(Camera.Location, Camera.Rotation);
		Capture->ProjectionType = ECameraProjectionMode::Perspective; Capture->FOVAngle = Camera.FOV;
		Capture->PostProcessSettings = Camera.PostProcessSettings; Capture->PostProcessBlendWeight = Camera.PostProcessBlendWeight;
		Capture->bUseCustomProjectionMatrix = true; Capture->CustomProjectionMatrix = Camera.CalculateProjectionMatrix();
		Capture->CaptureScene(); FlushRenderingCommands();
		auto* Resource = CaptureTargets[Index]->GameThread_GetRenderTargetResource();
		const FString ViewId = View->GetStringField(TEXT("id"));
		auto SavePixels = [&](const FString& Folder) -> bool
		{
			TArray<FColor> Pixels;
			if (!Resource->ReadPixels(Pixels) || Pixels.Num() != Width * Height) return false;
			for (auto& Pixel : Pixels) Pixel.A = 255;
			TArray64<uint8> Png; FImageUtils::PNGCompressImageArray(Width, Height, Pixels, Png);
			const FString Relative = FString::Printf(TEXT("%s/%s/%06d.png"), *Folder, *ViewId, SampleIndex);
			const FString Path = FPaths::Combine(OutputDirectory, Relative);
			IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
			return !Png.IsEmpty() && FFileHelper::SaveArrayToFile(Png, *Path);
		};
		if (!SavePixels(TEXT("frames"))) { Errors.AddUnique(TEXT("RHI readback/PNG write failed: ") + ViewId); continue; }
		TSharedRef<FJsonObject> Image = MakeShared<FJsonObject>();
		Image->SetStringField(TEXT("view_id"), ViewId); Image->SetStringField(TEXT("type"), View->GetStringField(TEXT("type")));
		Image->SetStringField(TEXT("image"), FString::Printf(TEXT("frames/%s/%06d.png"), *ViewId, SampleIndex));
		Image->SetObjectField(TEXT("camera_transform"), TransformJson(FTransform(Camera.Rotation, Camera.Location)));
		Image->SetNumberField(TEXT("fov_horizontal_deg"), Camera.FOV); Image->SetNumberField(TEXT("aspect_ratio"), Camera.AspectRatio);
		Image->SetBoolField(TEXT("constrain_aspect_ratio"), Camera.bConstrainAspectRatio);
		Image->SetStringField(TEXT("rhi"), GDynamicRHI->GetName());
		Image->SetNumberField(TEXT("game_frame"), static_cast<double>(GFrameCounter));
		Image->SetNumberField(TEXT("capture_request_game_frame"), static_cast<double>(GFrameCounter));
		Image->SetNumberField(TEXT("readback_completed_game_thread_frame"), static_cast<double>(GFrameCounter));
		Image->SetStringField(TEXT("render_capture_id"), FString::Printf(TEXT("%s:%06d:%s"), *RunId, SampleIndex, *ViewId));
		Image->SetStringField(TEXT("engine_gpu_frame_identity"), TEXT("unavailable; render frame is associated by synchronous scene capture and readback request id"));
		Image->SetNumberField(TEXT("world_simulation_time_seconds"), GetWorld()->GetTimeSeconds());
		Image->SetNumberField(TEXT("world_time_seconds"), GetWorld()->GetTimeSeconds());
		Image->SetStringField(TEXT("capture_method"), TEXT("real_world_scene_capture_synchronous_readback"));
		Image->SetStringField(TEXT("render_settings"), TEXT("game camera scene; no HUD; motion blur and temporal AA disabled; output aspect when unconstrained"));
		Image->SetStringField(TEXT("sync"), TEXT("post_world_tick_end_of_frame_updates_flush_capture_flush_readpixels_no_intervening_tick"));
		TArray<TSharedPtr<FJsonValue>> Matrix;
		for (int32 Row = 0; Row < 4; ++Row) for (int32 Col = 0; Col < 4; ++Col) Matrix.Add(MakeShared<FJsonValueNumber>(static_cast<double>(Capture->CustomProjectionMatrix.M[Row][Col])));
		Image->SetArrayField(TEXT("projection_matrix_row_major"), Matrix);
		if (Request->GetBoolField(TEXT("markers")))
		{
			FCanvas Canvas(Resource, nullptr, GetWorld(), GetWorld()->GetFeatureLevel());
			const FMatrix ViewRotation = FInverseRotationMatrix(Camera.Rotation) * FMatrix(FPlane(0,0,1,0), FPlane(1,0,0,0), FPlane(0,1,0,0), FPlane(0,0,0,1));
			const FMatrix ViewProjection = FTranslationMatrix(-Camera.Location) * ViewRotation * Capture->CustomProjectionMatrix;
			auto Project = [&](const FVector& P, FVector2D& Out)
			{
				const FVector4 Clip = ViewProjection.TransformFVector4(FVector4(P, 1)); if (Clip.W <= 0) return false;
				Out = FVector2D((0.5 + Clip.X / Clip.W * 0.5) * Width, (0.5 - Clip.Y / Clip.W * 0.5) * Height); return true;
			};
			for (const auto& Value : Queries)
			{
				const auto Q = Value->AsObject(); const TSharedPtr<FJsonObject>* T = nullptr;
				if (!Q->TryGetObjectField(TEXT("world_transform"), T)) continue;
				const auto& L = (*T)->GetArrayField(TEXT("location_cm")); const auto& R = (*T)->GetArrayField(TEXT("rotation_deg"));
				const FVector Origin(L[0]->AsNumber(), L[1]->AsNumber(), L[2]->AsNumber());
				const FRotator Rot(R[0]->AsNumber(), R[1]->AsNumber(), R[2]->AsNumber()); FVector2D Start;
				if (!Project(Origin, Start)) continue;
				const FColor Colors[] = {FColor::Red, FColor::Green, FColor::Blue};
				for (int32 Axis = 0; Axis < 3; ++Axis)
				{
					FVector Offset = FVector::ZeroVector; Offset[Axis] = 25; FVector2D End;
					if (Project(Origin + Rot.RotateVector(Offset), End)) { FCanvasLineItem Line(Start, End); Line.SetColor(Colors[Axis]); Line.LineThickness = 2; Canvas.DrawItem(Line); }
				}
				FString Name; Q->TryGetStringField(TEXT("name"), Name);
				FCanvasTextItem Label(Start + FVector2D(4,-14), FText::FromString(Name), GEngine->GetSmallFont(), FLinearColor::White); Label.EnableShadow(FLinearColor::Black); Canvas.DrawItem(Label);
			}
			Canvas.Flush_GameThread(); FlushRenderingCommands();
			if (SavePixels(TEXT("marked"))) Image->SetStringField(TEXT("marked_image"), FString::Printf(TEXT("marked/%s/%06d.png"), *ViewId, SampleIndex));
			else Errors.AddUnique(TEXT("marked PNG write failed: ") + ViewId);
			Image->SetStringField(TEXT("marker_policy"), TEXT("query name and local XYZ axes 25cm; overlay without depth occlusion; clean PNG preserved"));
		}
		Images.Add(MakeShared<FJsonValueObject>(Image));
	}
	Sample->SetArrayField(TEXT("views"), Images);
}

TArray<TSharedPtr<FJsonValue>> USkillLabSpatialExportSubsystem::BuildCaptureViews() const
{
	TArray<TSharedPtr<FJsonValue>> Values;
	const TArray<FString> Ids{TEXT("player"), TEXT("front"), TEXT("side"), TEXT("top")};
	const TArray<FString> Horizontal{TEXT(""), TEXT("character_right"), TEXT("character_forward"), TEXT("character_right")};
	const TArray<FString> Vertical{TEXT(""), TEXT("world_up"), TEXT("world_up"), TEXT("character_forward")};
	const TArray<TArray<int32>> Rects{{0,0,640,360},{640,0,640,360},{0,360,640,360},{640,360,640,360}};
	for (int32 Index = 0; Index < 4; ++Index)
	{
		TSharedRef<FJsonObject> View = MakeShared<FJsonObject>();
		View->SetStringField(TEXT("view_id"), Ids[Index]);
		View->SetStringField(TEXT("view_type"), Index == 0 ? TEXT("player_game_view") : TEXT("diagnostic_orthographic"));
		View->SetStringField(TEXT("projection"), Index == 0 ? TEXT("game") : TEXT("orthographic"));
		TArray<TSharedPtr<FJsonValue>> Rect;
		for (const int32 V : Rects[Index]) Rect.Add(MakeShared<FJsonValueNumber>(V));
		View->SetArrayField(TEXT("pane_rect_px"), Rect);
		if (Index == 0)
		{
			View->SetField(TEXT("horizontal_axis"), MakeShared<FJsonValueNull>());
			View->SetField(TEXT("vertical_axis"), MakeShared<FJsonValueNull>());
		}
		else
		{
			View->SetStringField(TEXT("horizontal_axis"), Horizontal[Index]);
			View->SetStringField(TEXT("vertical_axis"), Vertical[Index]);
		}
		View->SetField(TEXT("camera_transform"), MakeShared<FJsonValueNull>());
		View->SetField(TEXT("horizontal_fov_deg"), MakeShared<FJsonValueNull>());
		View->SetField(TEXT("orthographic_width_cm"), MakeShared<FJsonValueNull>());
		Values.Add(MakeShared<FJsonValueObject>(View));
	}
	return Values;
}

bool USkillLabSpatialExportSubsystem::CapturePersistPng(const TArray<uint8>& Png, const double TimeFromRequest, const FString& EventId, const FString& WindowId, const double TimeFromAnchor)
{
	if (!bCaptureOutputDirectoryReady || Png.IsEmpty() || WindowId.IsEmpty()) return false;
	const int64 TimeKey = FMath::RoundToInt64(TimeFromRequest * 1000000.0);
	for (const TSharedPtr<FJsonObject>& Existing : CaptureFrames)
	{
		if (FMath::RoundToInt64(Existing->GetNumberField(TEXT("time_from_request_seconds")) * 1000000.0) == TimeKey)
		{
			const TSharedPtr<FJsonValue>* ExistingEvent = Existing->Values.Find(TEXT("event_id"));
			if (!EventId.IsEmpty() && ExistingEvent && ExistingEvent->IsValid() && (*ExistingEvent)->Type == EJson::Null) Existing->SetStringField(TEXT("event_id"), EventId);
			return true;
		}
	}
	++CaptureFrameIndex;
	const FString Relative = FString::Printf(TEXT("frames/frame-%04d.png"), CaptureFrameIndex);
	const FString Path = FPaths::Combine(OutputDirectory, Relative);
	if (!IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true) || !FFileHelper::SaveArrayToFile(Png, *Path))
	{ CaptureLimitations.AddUnique(TEXT("PNG 写入失败")); return false; }
	TSharedRef<FJsonObject> Frame = MakeShared<FJsonObject>(); Frame->SetStringField(TEXT("file"), Relative); Frame->SetStringField(TEXT("window_id"), WindowId); Frame->SetNumberField(TEXT("frame_index"), CaptureFrameIndex); Frame->SetNumberField(TEXT("time_from_request_seconds"), TimeFromRequest); Frame->SetNumberField(TEXT("time_from_anchor_seconds"), TimeFromAnchor); if (EventId.IsEmpty()) Frame->SetField(TEXT("event_id"), MakeShared<FJsonValueNull>()); else Frame->SetStringField(TEXT("event_id"), EventId); CaptureFrames.Add(Frame); CaptureWindowFrameTimes.FindOrAdd(WindowId).Add(TimeFromAnchor);
	return true;
}

bool USkillLabSpatialExportSubsystem::CaptureCompositeFrame(const double TimeFromRequest, const FString& EventId,
	const FString& WindowId, const double TimeFromAnchor, TArray<FString> EventIds)
{
	if (!GDynamicRHI || FString(GDynamicRHI->GetName()).Contains(TEXT("Null"))) { CaptureLimitations.AddUnique(TEXT("Capture requires a real RHI")); return false; }
	CaptureLastCompositeWorldTime = GetWorld()->GetTimeSeconds();
	const double CompositeStart = FPlatformTime::Seconds();
	if (CaptureComponents.Num() != 4)
	{
		for (int32 Index = 0; Index < 4; ++Index)
		{
			UTextureRenderTarget2D* RenderTarget = NewObject<UTextureRenderTarget2D>(this); RenderTarget->InitCustomFormat(640, 360, PF_B8G8R8A8, false); RenderTarget->UpdateResourceImmediate(true); CaptureTargets.Add(RenderTarget);
			USceneCaptureComponent2D* Capture = NewObject<USceneCaptureComponent2D>(this); Capture->bCaptureEveryFrame = false; Capture->bCaptureOnMovement = false; Capture->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR; Capture->TextureTarget = RenderTarget; Capture->bAlwaysPersistRenderingState = true; Capture->ShowFlags.SetMotionBlur(false); Capture->ShowFlags.SetTemporalAA(false); Capture->RegisterComponentWithWorld(GetWorld()); CaptureComponents.Add(Capture);
		}
	}
	const FVector Origin = Caster.IsValid() ? Caster->GetActorLocation() : FVector::ZeroVector; const FRotator ActorRotation = Caster.IsValid() ? Caster->GetActorRotation() : FRotator::ZeroRotator; const FVector Forward = ActorRotation.Vector().GetSafeNormal(); const FVector Right = FRotationMatrix(ActorRotation).GetUnitAxis(EAxis::Y).GetSafeNormal();
	APlayerController* PC = UGameplayStatics::GetPlayerController(GetWorld(), 0); FMinimalViewInfo Player; if (PC && PC->PlayerCameraManager) Player = PC->PlayerCameraManager->GetCameraCacheView();
	const TArray<FVector> Locations{Player.Location, Origin - Forward * 700.0f, Origin + Right * 700.0f, Origin + FVector::UpVector * 900.0f};
	const TArray<FRotator> Rotations{Player.Rotation, FRotator(0.0f, ActorRotation.Yaw, 0.0f),
		FRotator(0.0f, ActorRotation.Yaw - 90.0f, 0.0f), (Origin - Locations[3]).Rotation()};
	TArray<TArray<FColor>> Images; Images.SetNum(4);
	TArray<FTextureRenderTargetResource*> Resources; Resources.SetNumZeroed(4);
	const double CaptureSubmitStart = FPlatformTime::Seconds();
	for (int32 Index = 0; Index < 4; ++Index)
	{
		USceneCaptureComponent2D* Capture = CaptureComponents[Index]; Capture->SetWorldLocationAndRotation(Locations[Index], Rotations[Index]); Capture->ProjectionType = Index == 0 ? ECameraProjectionMode::Perspective : ECameraProjectionMode::Orthographic; Capture->FOVAngle = Player.FOV; Capture->OrthoWidth = 800.0f; Capture->CaptureScene();
		Resources[Index] = CaptureTargets[Index]->GameThread_GetRenderTargetResource();
	}
	const double CaptureSubmitDone = FPlatformTime::Seconds();
	const TCHAR* ViewIds[] = {TEXT("player"), TEXT("front"), TEXT("side"), TEXT("top")};
	const TCHAR* HorizontalAxes[] = {TEXT(""), TEXT("character_right"), TEXT("character_forward"), TEXT("character_right")};
	const TCHAR* VerticalAxes[] = {TEXT(""), TEXT("world_up"), TEXT("world_up"), TEXT("character_forward")};
	const int32 PaneRects[4][4] = {{0,0,640,360},{640,0,640,360},{0,360,640,360},{640,360,640,360}};
	auto VectorJson = [](const FVector& Value)
	{
		return TArray<TSharedPtr<FJsonValue>>{MakeShared<FJsonValueNumber>(Value.X), MakeShared<FJsonValueNumber>(Value.Y), MakeShared<FJsonValueNumber>(Value.Z)};
	};
	TSharedRef<FJsonObject> CameraMetadata = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> CameraViews;
	for (int32 Index = 0; Index < 4; ++Index)
	{
		TSharedRef<FJsonObject> View = MakeShared<FJsonObject>();
		View->SetStringField(TEXT("view_id"), ViewIds[Index]);
		View->SetStringField(TEXT("projection"), Index == 0 ? TEXT("perspective") : TEXT("orthographic"));
		View->SetArrayField(TEXT("pane_rect_px"), {MakeShared<FJsonValueNumber>(PaneRects[Index][0]), MakeShared<FJsonValueNumber>(PaneRects[Index][1]), MakeShared<FJsonValueNumber>(PaneRects[Index][2]), MakeShared<FJsonValueNumber>(PaneRects[Index][3])});
		TSharedRef<FJsonObject> CameraTransform = MakeShared<FJsonObject>();
		CameraTransform->SetArrayField(TEXT("position_cm"), VectorJson(Locations[Index]));
		CameraTransform->SetArrayField(TEXT("rotation_pitch_yaw_roll_deg"), {MakeShared<FJsonValueNumber>(Rotations[Index].Pitch), MakeShared<FJsonValueNumber>(Rotations[Index].Yaw), MakeShared<FJsonValueNumber>(Rotations[Index].Roll)});
		View->SetObjectField(TEXT("camera_transform"), CameraTransform);
		View->SetStringField(TEXT("horizontal_axis"), HorizontalAxes[Index]);
		View->SetStringField(TEXT("vertical_axis"), VerticalAxes[Index]);
		if (Index == 0)
		{
			View->SetNumberField(TEXT("horizontal_fov_deg"), Player.FOV);
			View->SetField(TEXT("orthographic_width_cm"), MakeShared<FJsonValueNull>());
		}
		else
		{
			View->SetField(TEXT("horizontal_fov_deg"), MakeShared<FJsonValueNull>());
			View->SetNumberField(TEXT("orthographic_width_cm"), CaptureComponents[Index]->OrthoWidth);
		}
		CameraViews.Add(MakeShared<FJsonValueObject>(View));
	}
	CameraMetadata->SetArrayField(TEXT("camera_views"), CameraViews);
	struct FRenderThreadMarker { double EnterSeconds = 0.0; uint32 ThreadId = 0; };
	TSharedRef<FRenderThreadMarker, ESPMode::ThreadSafe> CaptureRenderMarker = MakeShared<FRenderThreadMarker, ESPMode::ThreadSafe>();
	const double CaptureMarkerEnqueue = FPlatformTime::Seconds();
	ENQUEUE_RENDER_COMMAND(SkillLabCaptureSceneMarker)([CaptureRenderMarker](FRHICommandListImmediate&)
	{
		CaptureRenderMarker->EnterSeconds = FPlatformTime::Seconds();
		CaptureRenderMarker->ThreadId = FPlatformTLS::GetCurrentThreadId();
	});
	const double CaptureFlushStart = FPlatformTime::Seconds(); FlushRenderingCommands(); const double CaptureFlushDone = FPlatformTime::Seconds();
	const TCHAR* Labels[] = {TEXT("PLAYER"),TEXT("FRONT"),TEXT("SIDE"),TEXT("TOP")}; const double LabelStart = FPlatformTime::Seconds();
	struct FPendingSpatialProjection { TSharedPtr<FJsonObject> Spatial; TSharedPtr<FJsonObject> Projection; };
	TArray<FPendingSpatialProjection> PendingSpatialProjections;
	auto ProjectOrthographic = [&](const int32 ViewIndex, const FVector& WorldPosition, FVector2D& Out, bool& bOutInFront)
	{
		const FVector CameraLocal = Rotations[ViewIndex].UnrotateVector(WorldPosition - Locations[ViewIndex]);
		bOutInFront = CameraLocal.X > 0.0f;
		const float PixelsPerCm = 640.0f / CaptureComponents[ViewIndex]->OrthoWidth;
		Out = FVector2D(320.0f + CameraLocal.Y * PixelsPerCm, 180.0f - CameraLocal.Z * PixelsPerCm);
		return bOutInFront;
	};
	auto DrawCross = [](FCanvas& Canvas, const FVector2D& Point, const FColor& Color, const bool bDiamond)
	{
		const float Radius = 7.0f;
		if (!bDiamond)
		{
			FCanvasLineItem Horizontal(FVector2D(Point.X - Radius, Point.Y), FVector2D(Point.X + Radius, Point.Y));
			FCanvasLineItem Vertical(FVector2D(Point.X, Point.Y - Radius), FVector2D(Point.X, Point.Y + Radius));
			Horizontal.SetColor(Color); Vertical.SetColor(Color); Horizontal.LineThickness = 3.0f; Vertical.LineThickness = 3.0f;
			Canvas.DrawItem(Horizontal); Canvas.DrawItem(Vertical); return;
		}
		const FVector2D Points[] = {{Point.X, Point.Y - Radius}, {Point.X + Radius, Point.Y}, {Point.X, Point.Y + Radius}, {Point.X - Radius, Point.Y}};
		for (int32 Index = 0; Index < 4; ++Index)
		{
			FCanvasLineItem Line(Points[Index], Points[(Index + 1) % 4]); Line.SetColor(Color); Line.LineThickness = 3.0f; Canvas.DrawItem(Line);
		}
	};
	for (int32 Index = 0; Index < 4; ++Index)
	{
		if (!Resources[Index]) return false;
		FCanvas Canvas(Resources[Index], nullptr, GetWorld(), GetWorld()->GetFeatureLevel());
		FCanvasTextItem Label(FVector2D(12,12), FText::FromString(Labels[Index]), GEngine->GetLargeFont(), FLinearColor::White);
		Label.EnableShadow(FLinearColor::Black); Canvas.DrawItem(Label);
		if (Index > 0)
		{
			const FVector AxisHorizontal = Index == 2 ? Forward : Right;
			const FVector AxisVertical = Index == 3 ? Forward : FVector::UpVector;
			auto DrawAxis = [&](const FVector& Axis, const FVector2D& Start, const TCHAR* Name, const FColor& Color)
			{
				const FVector LocalAxis = Rotations[Index].UnrotateVector(Axis);
				FVector2D Delta(LocalAxis.Y, -LocalAxis.Z);
				if (!Delta.Normalize()) return;
				const FVector2D End = Start + Delta * 42.0f;
				FCanvasLineItem AxisLine(Start, End); AxisLine.SetColor(Color); AxisLine.LineThickness = 3.0f; Canvas.DrawItem(AxisLine);
				const FVector2D Perpendicular(-Delta.Y, Delta.X);
				FCanvasLineItem ArrowLeft(End, End - Delta * 9.0f + Perpendicular * 4.0f);
				FCanvasLineItem ArrowRight(End, End - Delta * 9.0f - Perpendicular * 4.0f);
				ArrowLeft.SetColor(Color); ArrowRight.SetColor(Color); ArrowLeft.LineThickness = 2.0f; ArrowRight.LineThickness = 2.0f;
				Canvas.DrawItem(ArrowLeft); Canvas.DrawItem(ArrowRight);
				FCanvasTextItem AxisLabel(End + FVector2D(4.0f, -8.0f), FText::FromString(Name), GEngine->GetSmallFont(), FLinearColor(Color));
				AxisLabel.EnableShadow(FLinearColor::Black); Canvas.DrawItem(AxisLabel);
			};
			DrawAxis(AxisHorizontal, FVector2D(42.0f, 64.0f), Index == 2 ? TEXT("+X forward") : TEXT("+Y right"), FColor(255, 190, 40));
			DrawAxis(AxisVertical, FVector2D(112.0f, 64.0f), Index == 3 ? TEXT("+X forward") : TEXT("+Z up"), FColor(80, 210, 255));
			const float ScalePixels = 100.0f * 640.0f / CaptureComponents[Index]->OrthoWidth;
			const FVector2D ScaleStart(520.0f, 326.0f), ScaleEnd(520.0f + ScalePixels, 326.0f);
			FCanvasLineItem ScaleBar(ScaleStart, ScaleEnd); ScaleBar.SetColor(FColor::White); ScaleBar.LineThickness = 3.0f; Canvas.DrawItem(ScaleBar);
			for (const float X : {ScaleStart.X, ScaleEnd.X})
			{
				FCanvasLineItem Tick(FVector2D(X, 320.0f), FVector2D(X, 332.0f)); Tick.SetColor(FColor::White); Tick.LineThickness = 2.0f; Canvas.DrawItem(Tick);
			}
			FCanvasTextItem ScaleLabel(FVector2D(520.0f, 298.0f), FText::FromString(TEXT("100 cm")), GEngine->GetSmallFont(), FLinearColor::White);
			ScaleLabel.EnableShadow(FLinearColor::Black); Canvas.DrawItem(ScaleLabel);
			TArray<FVector> DrawnObjectPositions;
			for (const TSharedPtr<FJsonObject>& Spatial : CaptureSpatialObservations)
			{
				FString SpatialEventId; Spatial->TryGetStringField(TEXT("event_id"), SpatialEventId);
				if (!FMath::IsNearlyEqual(Spatial->GetNumberField(TEXT("time_from_request_seconds")), TimeFromRequest, 1e-6)) continue;
				const TArray<TSharedPtr<FJsonValue>>* PositionValues = nullptr;
				if (!Spatial->TryGetArrayField(TEXT("position_cm"), PositionValues) || !PositionValues || PositionValues->Num() != 3) continue;
				const FVector ObjectPosition((*PositionValues)[0]->AsNumber(), (*PositionValues)[1]->AsNumber(), (*PositionValues)[2]->AsNumber());
				FVector2D ObjectPixel; bool bObjectInFront = false;
				ProjectOrthographic(Index, ObjectPosition, ObjectPixel, bObjectInFront);
				FString ObjectBasis;
				Spatial->TryGetStringField(TEXT("object_basis"), ObjectBasis);
				const TSharedPtr<FJsonObject>* ReferenceValue = nullptr;
				const TSharedPtr<FJsonObject>* ReferenceTransformValue = nullptr;
				Spatial->TryGetObjectField(TEXT("reference"), ReferenceValue);
				if (ReferenceValue && ReferenceValue->IsValid()) (*ReferenceValue)->TryGetObjectField(TEXT("world_transform"), ReferenceTransformValue);
				FVector2D ReferencePixel; bool bReferenceInFront = false; bool bHasReference = false;
				if (ReferenceTransformValue && ReferenceTransformValue->IsValid())
				{
					const TArray<TSharedPtr<FJsonValue>>* ReferenceValues = nullptr;
					if ((*ReferenceTransformValue)->TryGetArrayField(TEXT("position_cm"), ReferenceValues) && ReferenceValues && ReferenceValues->Num() == 3)
					{
						const FVector ReferencePosition((*ReferenceValues)[0]->AsNumber(), (*ReferenceValues)[1]->AsNumber(), (*ReferenceValues)[2]->AsNumber());
						bHasReference = ProjectOrthographic(Index, ReferencePosition, ReferencePixel, bReferenceInFront);
					}
				}
				const bool bProjectileOriginObservation = ObjectBasis == TEXT("projectile_actor_origin");
				FString ReferenceType;
				if (ReferenceValue && ReferenceValue->IsValid()) (*ReferenceValue)->TryGetStringField(TEXT("type"), ReferenceType);
				const TArray<TSharedPtr<FJsonValue>>* ReferencePositionValues = nullptr;
				if (ReferenceTransformValue && ReferenceTransformValue->IsValid())
					(*ReferenceTransformValue)->TryGetArrayField(TEXT("position_cm"), ReferencePositionValues);
				const bool bReferenceIsSameActorOrigin = ReferenceTransformValue && ReferenceTransformValue->IsValid()
					&& ReferenceType == TEXT("actor_root") && ReferencePositionValues && ReferencePositionValues->Num() == 3
					&& FVector::DistSquared(ObjectPosition, FVector(
						(*ReferencePositionValues)[0]->AsNumber(), (*ReferencePositionValues)[1]->AsNumber(),
						(*ReferencePositionValues)[2]->AsNumber())) <= 1e-6;
				if (bHasReference && bObjectInFront && !bProjectileOriginObservation && !bReferenceIsSameActorOrigin)
				{
					DrawCross(Canvas, ReferencePixel, FColor(40, 220, 255), true);
				}
				const bool bObjectPositionAlreadyDrawn = DrawnObjectPositions.ContainsByPredicate([&](const FVector& Existing)
				{
					return FVector::DistSquared(Existing, ObjectPosition) <= 1e-4;
				});
				if (bObjectInFront && !bProjectileOriginObservation && !bObjectPositionAlreadyDrawn)
				{
					DrawCross(Canvas, ObjectPixel, FColor(255, 70, 70), true);
					DrawnObjectPositions.Add(ObjectPosition);
				}
				TSharedRef<FJsonObject> Projection = MakeShared<FJsonObject>();
				Projection->SetStringField(TEXT("view_id"), ViewIds[Index]);
				Projection->SetNumberField(TEXT("frame_time_from_request_seconds"), TimeFromRequest);
				Projection->SetStringField(TEXT("event_id"), SpatialEventId);
				Projection->SetStringField(TEXT("coordinate_system"), TEXT("pane_local_pixels"));
				Projection->SetArrayField(TEXT("object_position_px"), {MakeShared<FJsonValueNumber>(ObjectPixel.X), MakeShared<FJsonValueNumber>(ObjectPixel.Y)});
				Projection->SetBoolField(TEXT("object_in_front_of_camera"), bObjectInFront);
				Projection->SetBoolField(TEXT("object_inside_pane"), ObjectPixel.X >= 0 && ObjectPixel.X < 640 && ObjectPixel.Y >= 0 && ObjectPixel.Y < 360);
				if (bHasReference) Projection->SetArrayField(TEXT("reference_position_px"), {MakeShared<FJsonValueNumber>(ReferencePixel.X), MakeShared<FJsonValueNumber>(ReferencePixel.Y)});
				else Projection->SetField(TEXT("reference_position_px"), MakeShared<FJsonValueNull>());
				FPendingSpatialProjection& Pending = PendingSpatialProjections.AddDefaulted_GetRef();
				Pending.Spatial = Spatial; Pending.Projection = Projection;
			}
		}
		Canvas.Flush_GameThread();
		FlushRenderingCommands();
	}
	const double LabelSubmitDone = FPlatformTime::Seconds();
	TSharedRef<FRenderThreadMarker, ESPMode::ThreadSafe> LabelRenderMarker = MakeShared<FRenderThreadMarker, ESPMode::ThreadSafe>();
	const double LabelMarkerEnqueue = FPlatformTime::Seconds();
	ENQUEUE_RENDER_COMMAND(SkillLabCaptureLabelMarker)([LabelRenderMarker](FRHICommandListImmediate&)
	{
		LabelRenderMarker->EnterSeconds = FPlatformTime::Seconds();
		LabelRenderMarker->ThreadId = FPlatformTLS::GetCurrentThreadId();
	});
	const double LabelFlushStart = FPlatformTime::Seconds();
	FlushRenderingCommands(); const double LabelFlushDone = FPlatformTime::Seconds();
	for (int32 Index = 0; Index < 4; ++Index)
	{
		const double ReadStart = FPlatformTime::Seconds();
		if (!Resources[Index]->ReadPixels(Images[Index]) || Images[Index].Num() != 640 * 360) return false;
		const double ReadDone = FPlatformTime::Seconds();
		if (CaptureBenchmarkLogsRemaining > 0) UE_LOG(LogTemp, Warning, TEXT("[SpatialExport] benchmark_readback thread=GameThread step=%lld view=%d sim=%.9f readpixels_block_ms=%.3f pixels=%d gpu_execution_ms=unavailable"), CaptureWorldStepId, Index, TimeFromRequest, (ReadDone - ReadStart) * 1000.0, Images[Index].Num());
	}
	if (CaptureBenchmarkLogsRemaining > 0) UE_LOG(LogTemp, Warning, TEXT("[SpatialExport] benchmark render_stages game_thread sim=%.6f submit_capture_scene_ms=%.3f render_thread_queue_to_marker_ms=%.3f render_thread_id=%u flush_wait_game_thread_ms=%.3f submit_labels_game_thread_ms=%.3f label_render_queue_to_marker_ms=%.3f label_render_thread_id=%u label_flush_wait_game_thread_ms=%.3f"), TimeFromRequest, (CaptureSubmitDone - CaptureSubmitStart) * 1000.0, (CaptureRenderMarker->EnterSeconds - CaptureMarkerEnqueue) * 1000.0, CaptureRenderMarker->ThreadId, (CaptureFlushDone - CaptureFlushStart) * 1000.0, (LabelSubmitDone - LabelStart) * 1000.0, (LabelRenderMarker->EnterSeconds - LabelMarkerEnqueue) * 1000.0, LabelRenderMarker->ThreadId, (LabelFlushDone - LabelFlushStart) * 1000.0);
	const double CompositeCopyStart = FPlatformTime::Seconds();
	TArray<FColor> Composite; Composite.SetNumZeroed(1280 * 720); for (int32 View = 0; View < 4; ++View) { const int32 Ox = (View == 1 || View == 3) ? 640 : 0; const int32 Oy = (View >= 2) ? 360 : 0; for (int32 Y = 0; Y < 360; ++Y) FMemory::Memcpy(&Composite[(Oy + Y) * 1280 + Ox], &Images[View][Y * 640], sizeof(FColor) * 640); }
	const double CompositeCopyDone = FPlatformTime::Seconds();
	const double CompositeDone = FPlatformTime::Seconds();
	if (WindowId.IsEmpty())
	{
		// Keep raw pixels in the bounded ring. PNG compression is deferred until a
		// real event window claims the sample, so the pre-event ring cannot stall the
		// game thread or manufacture a timestamp after the fact.
		CaptureRingImages.Add(MoveTemp(Composite));
		CaptureRingTimes.Add(TimeFromRequest);
		CaptureRingCameraMetadata.Add(CameraMetadata);
		while (CaptureRingTimes.Num() > 8) { CaptureRingTimes.RemoveAt(0); CaptureRingImages.RemoveAt(0); CaptureRingCameraMetadata.RemoveAt(0); }
		if (CaptureBenchmarkLogsRemaining > 0)
			UE_LOG(LogTemp, Warning, TEXT("[SpatialExport] benchmark composite thread=GameThread sim=%.6f cpu_total_ms=%.3f cpu_copy_ms=%.3f png_encode=deferred queue_depth=%d actual_sim_time=%.6f"), TimeFromRequest, (CompositeDone - CompositeStart) * 1000.0, (CompositeCopyDone - CompositeCopyStart) * 1000.0, CapturePendingAsyncFrames, TimeFromRequest);
		if (CaptureBenchmarkLogsRemaining > 0) --CaptureBenchmarkLogsRemaining;
		return true;
	}
	const bool bQueued = CaptureQueueCompositeFrame(Composite, TimeFromRequest, EventId, WindowId, TimeFromAnchor,
		CameraMetadata, MoveTemp(EventIds));
	if (bQueued && !PendingSpatialProjections.IsEmpty())
	{
		const int32 FrameIndex = CaptureFrameIndex;
		const FString FrameId = FString::Printf(TEXT("frame-%04d"), FrameIndex);
		for (FPendingSpatialProjection& Pending : PendingSpatialProjections)
		{
			Pending.Projection->SetStringField(TEXT("frame_id"), FrameId);
			Pending.Projection->SetNumberField(TEXT("frame_index"), FrameIndex);
			TArray<TSharedPtr<FJsonValue>> Existing;
			const TArray<TSharedPtr<FJsonValue>>* ExistingValues = nullptr;
			if (Pending.Spatial->TryGetArrayField(TEXT("diagnostic_projections"), ExistingValues) && ExistingValues)
				Existing = *ExistingValues;
			Existing.Add(MakeShared<FJsonValueObject>(Pending.Projection.ToSharedRef()));
			Pending.Spatial->SetArrayField(TEXT("diagnostic_projections"), Existing);
		}
	}
	if (CaptureBenchmarkLogsRemaining > 0)
		UE_LOG(LogTemp, Warning, TEXT("[SpatialExport] benchmark_composite thread=GameThread step=%lld sim=%.9f total_capture_cpu_ms=%.3f copy_ms=%.3f event=%s window=%s queue_depth=%d png_encode=worker"),
			CaptureWorldStepId, TimeFromRequest, (CompositeDone - CompositeStart) * 1000.0, (CompositeCopyDone - CompositeCopyStart) * 1000.0,
			EventId.IsEmpty() ? TEXT("none") : *EventId, *WindowId, CapturePendingAsyncFrames);
	if (CaptureBenchmarkLogsRemaining > 0) --CaptureBenchmarkLogsRemaining;
	return bQueued;
}

bool USkillLabSpatialExportSubsystem::CaptureQueueCompositeFrame(const TArray<FColor>& Composite, const double TimeFromRequest,
	const FString& EventId, const FString& WindowId, const double TimeFromAnchor,
	TSharedPtr<FJsonObject> CameraMetadata, TArray<FString> EventIds)
{
	if (!bCaptureOutputDirectoryReady || WindowId.IsEmpty() || Composite.Num() != 1280 * 720) return false;
	const int64 TimeKey = FMath::RoundToInt64(TimeFromRequest * 1000000.0);
	if (CaptureQueuedFrameTimeKeys.Contains(TimeKey)) return false;
	CaptureQueuedFrameTimeKeys.Add(TimeKey);
	const int32 FrameIndex = ++CaptureFrameIndex;
	const FString RelativePath = FString::Printf(TEXT("frames/frame-%04d.png"), FrameIndex);
	const FString Path = FPaths::Combine(OutputDirectory, RelativePath);
	CaptureFrameOwnerByIndex.Add(FrameIndex, WindowId);
	CaptureWindowScheduledTimes.FindOrAdd(WindowId).Add(TimeFromRequest);
	const int32 QueueDepthAtEnqueue = CapturePendingAsyncFrames + 1;
	const bool bLogBenchmark = CaptureBenchmarkLogsRemaining > 0;
	++CapturePendingAsyncFrames;
	CaptureAsyncQueueHighWater = FMath::Max(CaptureAsyncQueueHighWater, CapturePendingAsyncFrames);
	TWeakObjectPtr<USkillLabSpatialExportSubsystem> WeakThis(this);
	TArray<FColor> Pixels = Composite;
	Async(EAsyncExecution::ThreadPool, [WeakThis, Pixels = MoveTemp(Pixels), Path, RelativePath, WindowId, EventId, EventIds = MoveTemp(EventIds), TimeFromRequest, TimeFromAnchor, FrameIndex, QueueDepthAtEnqueue, bLogBenchmark, CameraMetadata]() mutable
	{
		const double EncodeStart = FPlatformTime::Seconds();
		TArray64<uint8> Png;
		FImageUtils::PNGCompressImageArray(1280, 720, Pixels, Png);
		const bool bEncoded = !Png.IsEmpty();
		const double EncodeDone = FPlatformTime::Seconds();
		bool bSaved = false;
		const double WriteStart = FPlatformTime::Seconds();
		if (bEncoded)
		{
			IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
			bSaved = FFileHelper::SaveArrayToFile(Png, *Path);
		}
		const double WriteDone = FPlatformTime::Seconds();
		if (USkillLabSpatialExportSubsystem* Self = WeakThis.Get())
		{
			FCaptureAsyncFrameResult Result;
			Result.bSuccess = bSaved;
			Result.RelativePath = RelativePath;
			Result.WindowId = WindowId;
			Result.EventId = EventId;
			Result.EventIds = MoveTemp(EventIds);
			Result.TimeFromRequest = TimeFromRequest;
			Result.TimeFromAnchor = TimeFromAnchor;
			Result.FrameIndex = FrameIndex;
			Result.ByteCount = bSaved ? Png.Num() : 0;
			Result.CameraMetadata = CameraMetadata;
			Self->CaptureAsyncFrameResults.Enqueue(MoveTemp(Result));
			if (bLogBenchmark)
				UE_LOG(LogTemp, Warning, TEXT("[SpatialExport] benchmark png_worker thread_id=%u sim=%.6f encode_ms=%.3f write_ms=%.3f queued_at_submit=%d saved=%s bytes=%lld"), FPlatformTLS::GetCurrentThreadId(), TimeFromRequest, (EncodeDone - EncodeStart) * 1000.0, (WriteDone - WriteStart) * 1000.0, QueueDepthAtEnqueue, bSaved ? TEXT("true") : TEXT("false"), bSaved ? Png.Num() : 0);
		}
	});
	return true;
}

void USkillLabSpatialExportSubsystem::DrainCaptureAsyncFrames(const bool bWaitForAll)
{
	const double DrainStart = FPlatformTime::Seconds();
	const int32 PendingAtDrainStart = CapturePendingAsyncFrames;
	for (;;)
	{
		FCaptureAsyncFrameResult Result;
		bool bDrainedAny = false;
		while (CaptureAsyncFrameResults.Dequeue(Result))
		{
			bDrainedAny = true;
			CapturePendingAsyncFrames = FMath::Max(0, CapturePendingAsyncFrames - 1);
			CaptureAsyncCompletedByIndex.Add(Result.FrameIndex, MoveTemp(Result));
		}
		// Completion order is nondeterministic on the thread pool. Commit only the
		// next reserved index so facts and filenames remain chronological.
		while (FCaptureAsyncFrameResult* Ready = CaptureAsyncCompletedByIndex.Find(CaptureNextCompletedFrameIndex))
		{
			FCaptureAsyncFrameResult Completed = MoveTemp(*Ready);
			CaptureAsyncCompletedByIndex.Remove(CaptureNextCompletedFrameIndex);
			++CaptureNextCompletedFrameIndex;
			if (!Completed.bSuccess)
			{
				CaptureLimitations.AddUnique(FString::Printf(TEXT("异步 PNG 写入失败：%s"), *Completed.RelativePath));
				continue;
			}
			TSharedRef<FJsonObject> Frame = MakeShared<FJsonObject>();
			Frame->SetStringField(TEXT("file"), Completed.RelativePath);
			FString FinalWindowId = Completed.WindowId;
			if (const FString* RemappedOwner = CaptureFrameOwnerByIndex.Find(Completed.FrameIndex)) FinalWindowId = *RemappedOwner;
			Frame->SetStringField(TEXT("window_id"), FinalWindowId);
			Frame->SetNumberField(TEXT("frame_index"), Completed.FrameIndex);
			Frame->SetNumberField(TEXT("time_from_request_seconds"), Completed.TimeFromRequest);
			double FinalAnchor = 0.0;
			for (const TSharedPtr<FJsonObject>& Window : CaptureWindows)
				if (Window->GetStringField(TEXT("window_id")) == FinalWindowId) { FinalAnchor = Window->GetNumberField(TEXT("anchor_time_from_request_seconds")); break; }
			Frame->SetNumberField(TEXT("time_from_anchor_seconds"), Completed.TimeFromRequest - FinalAnchor);
		if (Completed.CameraMetadata.IsValid()) Frame->SetObjectField(TEXT("camera_metadata"), Completed.CameraMetadata);
		else Frame->SetField(TEXT("camera_metadata"), MakeShared<FJsonValueNull>());
			if (Completed.EventId.IsEmpty()) Frame->SetField(TEXT("event_id"), MakeShared<FJsonValueNull>()); else Frame->SetStringField(TEXT("event_id"), Completed.EventId);
			TArray<TSharedPtr<FJsonValue>> EventIdValues;
			TSet<FString> UniqueEventIds;
			for (const FString& EventId : Completed.EventIds)
				if (!EventId.IsEmpty() && !UniqueEventIds.Contains(EventId))
				{
					UniqueEventIds.Add(EventId);
					EventIdValues.Add(MakeShared<FJsonValueString>(EventId));
				}
			if (!Completed.EventId.IsEmpty() && !UniqueEventIds.Contains(Completed.EventId))
				EventIdValues.Add(MakeShared<FJsonValueString>(Completed.EventId));
			Frame->SetArrayField(TEXT("event_ids"), EventIdValues);
			CaptureFrames.Add(Frame);
			CaptureWindowFrameTimes.FindOrAdd(FinalWindowId).Add(Completed.TimeFromRequest - FinalAnchor);
			CaptureFrameOwnerByIndex.Remove(Completed.FrameIndex);
		}
		if (!bWaitForAll || CapturePendingAsyncFrames <= 0) break;
		if (!bDrainedAny) FPlatformProcess::Sleep(0.001f);
	}
	if (bWaitForAll)
		UE_LOG(LogTemp, Warning, TEXT("[SpatialExport] benchmark png_drain thread=GameThread wait_ms=%.3f pending_at_start=%d pending_at_end=%d queue_high_water=%d"),
			(FPlatformTime::Seconds() - DrainStart) * 1000.0, PendingAtDrainStart, CapturePendingAsyncFrames, CaptureAsyncQueueHighWater);
}
