#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "SkillLabSkillTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/ObjectKey.h"
#include "SkillLabSpatialExportSubsystem.generated.h"

class AActor;
class USkillLabSkillRuntimeComponent;
class FJsonObject;
class FRunnableThread;
class UAnimSequenceBase;
struct FSkillLabCastExecutionToken;
struct FSkillLabSkillDefinition;
class FSkillLabSpatialExportScenarioPreparationTest;

UCLASS()
class SKILLLAB_API USkillLabSpatialExportSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override;

private:
	friend class FSkillLabSpatialExportAnimationNotifyGenerationTest;
	friend class FSkillLabSpatialExportScenarioPreparationTest;
	friend class FSkillLabSpatialExportCaptureFactsTest;
	struct FCaptureWorldTickBenchmarkRecord
	{
		int64 StepId = 0;
	uint64 GameFrame = 0;
		double StartWall = 0.0;
		double EndWall = 0.0;
		double StartToStartWall = 0.0;
		double StartSim = 0.0;
		double EndSim = 0.0;
		double InputDelta = 0.0;
		double AppDelta = 0.0;
	};

	enum class EState : uint8 { Disabled, WaitingWorld, Warmup, PreRequest, Capturing, PostCastObservation, Finished };
	EState State = EState::Disabled;
	FString Mode;
	FString RunId;
	FString OutputDirectory;
	FString RequestPath;
	TSharedPtr<FJsonObject> Request;
	bool bCaptureIPC = false;
	// Capture IPC uses the measured, time-scaled fixed-step path by default.
	// A/B remain explicit comparison modes via -SkillLabSpatialExportExperiment.
	FString CaptureExperimentMode = TEXT("C-paced");
	bool bCaptureFixedStepApplied = false;
	bool bCaptureIPCRequestReceived = false;
	bool bCaptureIdentitySent = false;
	bool bCaptureOutputDirectoryReady = false;
	bool bCaptureFactsSent = false;
	bool bCaptureProtocolFailed = false;
	bool bCaptureActorsResolved = false;
	bool bCaptureRuntimeResolved = false;
	bool bCaptureScenarioPrepared = false;
	bool bCapturePoseRegistered = false;
	FString CaptureRunToken;
	FThreadSafeBool bCaptureIPCStop = false;
	FRunnableThread* CaptureIPCReaderThread = nullptr;
	TQueue<FString, EQueueMode::Mpsc> CaptureIPCIncoming;
	FCriticalSection CaptureIPCWriteMutex;
	TArray<TSharedPtr<FJsonObject>> CaptureTimeline;
	TArray<TSharedPtr<FJsonObject>> CaptureEffects;
	TArray<TSharedPtr<FJsonObject>> CaptureSpatialObservations;
	TArray<TSharedPtr<FJsonObject>> CaptureEffectiveParameters;
	TArray<TSharedPtr<FJsonObject>> CaptureWindows;
	TArray<TSharedPtr<FJsonObject>> CaptureFrames;
	TArray<FString> CaptureMissingEvents;
	TArray<FString> CaptureLimitations;
	TMap<FString, double> CaptureEventTimes;
	TMap<FString, FString> CaptureEventTypes;
	struct FCaptureFeedbackEvent
	{
		FString EventId;
		ESkillLabSkillEvent Kind;
		int32 RequestId;
		int32 CastId;
		FObjectKey Target;
		FVector TargetLocation;
		FSkillLabSubmissionKey Submission;
		FName EffectInstance;
		double Time;
	};
	struct FCaptureFeedbackPlacement
	{
		double Time = 0.0;
		TSharedPtr<FJsonObject> Spatial;
	};
	TArray<FCaptureFeedbackEvent> CaptureFeedbackEvents;
	TMap<TWeakObjectPtr<class ASkillLabSkillFeedbackActor>, FCaptureFeedbackPlacement> CaptureFeedbackPlacements;
	int32 CaptureFrameIndex = 0;
	double CaptureObservationStart = 0.0;
	double CaptureObservationEnd = 0.0;
	bool bCaptureObservationStarted = false;
	bool bCaptureAuthoritativeTargetOrEffectObserved = false;
	double CapturePreviousTickWall = 0.0;
	double CapturePreviousTickSim = 0.0;
	int32 CaptureBenchmarkLogsRemaining = 80;
	int32 CaptureWorldTickBenchmarkLogsRemaining = 400;
	double CapturePreviousWorldTickWall = 0.0;
	double CapturePreviousWorldTickSim = 0.0;
	double CaptureWorldTickStartWall = 0.0;
	double CaptureWorldTickStartSim = 0.0;
	double CaptureWorldTickInputDelta = 0.0;
	double CaptureWorldTickAppDelta = 0.0;
	double CaptureNextSampleSim = 0.0;
	double CaptureLastCompositeWorldTime = -1.0;
	int64 CaptureWorldStepId = 0;
	int64 CaptureMissedSimSteps = 0;
	TArray<FCaptureWorldTickBenchmarkRecord> CaptureWorldTickTrace;
	FString CaptureLastAnchorEventId;
	TMap<FString, TArray<double>> CaptureWindowFrameTimes;
	TMap<FString, TArray<double>> CaptureWindowScheduledTimes;
	TSet<int64> CaptureQueuedFrameTimeKeys;
	TMap<int32, FString> CaptureFrameOwnerByIndex;
	TMap<int64, TArray<FString>> CaptureLateAnchorEventIds;
	struct FCaptureActorSpatialState
	{
		FTransform Origin;
		TSharedPtr<FJsonObject> Visual;
		TSharedPtr<FJsonObject> Collision;
		TOptional<FTransform> AimPoint;
	};
	struct FCaptureFrameSpatialState
	{
		double WorldTime = 0.0;
		TMap<FObjectKey, FCaptureActorSpatialState> Actors;
	};
	struct FCaptureSpatialBinding
	{
		TWeakObjectPtr<AActor> Object;
		TWeakObjectPtr<AActor> ReferenceActor;
		FObjectKey ObjectKey;
		FObjectKey ReferenceKey;
		TOptional<FTransform> FixedReference;
	};
	TMap<const FJsonObject*, FCaptureSpatialBinding> CaptureSpatialBindings;
	TMap<int32, FCaptureFrameSpatialState> CaptureFrameSpatialStates;
	struct FCaptureAsyncFrameResult
	{
		bool bSuccess = false;
		FString RelativePath;
		FString WindowId;
		FString EventId;
		TArray<FString> EventIds;
		double TimeFromRequest = 0.0;
		double TimeFromAnchor = 0.0;
		int32 FrameIndex = 0;
		int64 ByteCount = 0;
		TSharedPtr<FJsonObject> CameraMetadata;
	};
	TQueue<FCaptureAsyncFrameResult, EQueueMode::Mpsc> CaptureAsyncFrameResults;
	TMap<int32, FCaptureAsyncFrameResult> CaptureAsyncCompletedByIndex;
	int32 CapturePendingAsyncFrames = 0;
	int32 CaptureAsyncQueueHighWater = 0;
	int32 CaptureNextCompletedFrameIndex = 1;
	TArray<TArray<FColor>> CaptureRingImages;
	TArray<double> CaptureRingTimes;
	TArray<TSharedPtr<FJsonObject>> CaptureRingCameraMetadata;
	TArray<FCaptureFrameSpatialState> CaptureRingSpatialStates;
	struct FCapturePendingAnchor
	{
		double TimeFromRequest = 0.0;
		FString EventId;
		FString WindowId;
		TArray<FString> EventIds;
	};
	TArray<FCapturePendingAnchor> CapturePendingAnchors;
	TWeakObjectPtr<AActor> Caster;
	TWeakObjectPtr<AActor> Target;
	TArray<TWeakObjectPtr<AActor>> PreparedTargets;
	FVector PreparedGroundLocation = FVector::ZeroVector;
	double PreparedPlacementRadiusCm = 0.0;
	bool bHasPreparedGroundLocation = false;
	TWeakObjectPtr<AActor> RelatedActor;
	TWeakObjectPtr<USkillLabSkillRuntimeComponent> Runtime;
	FDelegateHandle SkillEventHandle;
	FDelegateHandle ProjectileHandle;
	FDelegateHandle FeedbackHandle;
	FDelegateHandle WorldTickHandle;
	FDelegateHandle WorldTickStartHandle;
	FDelegateHandle AnimationNotifyHandle;
	TWeakObjectPtr<class USkillLabSkillAnimationComponent> AnimationComponent;
	UPROPERTY(Transient) TArray<TObjectPtr<class USceneCaptureComponent2D>> CaptureComponents;
	UPROPERTY(Transient) TArray<TObjectPtr<class UTextureRenderTarget2D>> CaptureTargets;
	TMap<TWeakObjectPtr<class USkeletalMeshComponent>, FDelegateHandle> PoseHandles;
	TMap<TWeakObjectPtr<class USkeletalMeshComponent>, uint64> PoseFinalizedFrames;
	TArray<TWeakObjectPtr<class ASkillLabFireballProjectile>> ObservedProjectiles;
	TMap<TWeakObjectPtr<class ASkillLabFireballProjectile>, FIntPoint> ObservedProjectileIds;
	TMap<TWeakObjectPtr<class ASkillLabFireballProjectile>, FGuid> ObservedProjectileSubmissionIds;
	TMap<TWeakObjectPtr<class ASkillLabFireballProjectile>, FString> ObservedProjectilePaths;
	TSet<FGuid> RemovedProjectileIds;
	TSet<FString> RemovedProjectilePaths;
	TArray<TWeakObjectPtr<class ASkillLabSkillFeedbackActor>> ObservedFeedbackActors;
	TMap<TWeakObjectPtr<class ASkillLabSkillFeedbackActor>, FGuid> ObservedFeedbackSubmissionIds;
	TMap<TWeakObjectPtr<class ASkillLabSkillFeedbackActor>, FString> ObservedFeedbackPaths;
	TSet<FGuid> RemovedFeedbackIds;
	TSet<FString> RemovedFeedbackPaths;
	void ReleaseCaptureResources();
	void FinalizeObservedObjectStates();
	void CaptureViews(const TSharedRef<FJsonObject>& Sample, const TArray<TSharedPtr<FJsonValue>>& Queries);
	void AppendModelSnapshots(TArray<TSharedPtr<FJsonValue>>& Values);
	double SessionStartWall = 0.0;
	FString SessionStartedAt;
	double WarmupStartWorldTime = 0.0;
	double PreRequestStartWall = 0.0;
	double WarmupSeconds = 1.0;
	double PreRequestSeconds = 0.25;
	double DurationSeconds = 0.0;
	double SampleInterval = 1.0 / 30.0;
	double RequestWallTime = 0.0;
	double RequestWorldTime = 0.0;
	double FirstSampleWorldTime = 0.0;
	double LastSampleWorldTime = 0.0;
	double FirstSampleWallTime = 0.0;
	double LastSampleWallTime = 0.0;
	double NextSampleWall = 0.0;
	double PreviousSampleWall = 0.0;
	double TimeoutSeconds = 120.0;
	double PostCastSeconds = 0.0;
	double CastTerminalWallTime = 0.0;
	double RunDeadlineWallTime = 0.0;
	FString TestTargetCategory;
	int32 TestTargetCount = 0;
	int32 SampleIndex = 0;
	int32 RequestStartSampleIndex = 0;
	int32 MissedExpectedSamples = 0;
	int32 RequestId = 0;
	int32 CapturedCastId = 0;
	uint64 CapturedRuntimeGeneration = 0;
	bool bRequestAccepted = false;
	bool bTestMode = false;
	bool bCastTerminalObserved = false;
	bool bPostCastWindowCompleted = false;
	bool bSubmittingRequest = false;
	bool bRuntimeReadyObserved = false;
	bool bProjectileExpected = false;
	bool bConfigurationWriteFailed = false;
	TArray<FString> Errors;
	FString LastError;
	FString CurrentPhase = TEXT("initializing");
	FString FailurePhase;

	bool LoadRequest();
	void AdvanceSession();
	void LogCaptureBenchmarkSummary();
	void Fail(const FString& Error);
	void Finish(bool bComplete);
	void ResolveActorsAndRuntime();
	bool PrepareTestScenario(const FSkillLabSkillDefinition& Definition);
	bool ProjectAndValidatePlacement(const FVector& DesiredGroundPoint, FVector& OutActorLocation, FString& OutReason);
	static bool ResolvePreparedTargetTeamId(int32 CasterTeamId, ESkillLabTargetRelation Relation, int32& OutTargetTeamId);
	static bool ResolvePreparedTargetDistance(const FSkillLabSkillDefinition& Definition, bool bHasExplicitDistance,
		double ExplicitDistance, double Ratio, double& OutDistance, FString& OutError);
	static bool ResolveAreaPlacementRadius(const FSkillLabSkillDefinition& Definition, int32 TargetCount,
		const FJsonObject& Policy, double& OutRadius, FString& OutError);
	void RecordPreparedTargets();
	AActor* ResolveActor(const TSharedPtr<FJsonObject>& Locator, const FString& Label, bool bRequired);
	void WriteConfigurationAndReferences();
	void AppendReferenceQueries(TArray<TSharedPtr<FJsonValue>>& OutValues);
	void SubmitRequest();
	void CaptureSample();
	void RecordSkillEvent(const struct FSkillLabSkillResult& Event);
	void RecordProjectile(const struct FSkillLabProjectileObservation& Observation);
	void RecordFeedbackObservation(const struct FSkillLabFeedbackObservation& Observation);
	void RecordAnimationNotify(const FSkillLabCastExecutionToken& Token, class UAnimSequenceBase* Animation, FGameplayTag EventTag, bool bStateEnd, bool bForwarded);
	void SetPhase(const FString& Phase);
	void AppendJsonLine(const FString& RelativePath, const TSharedRef<FJsonObject>& Object);
	void WriteReceipt(bool bComplete);
	bool LoadCaptureIPCRequest();
	void PollCaptureIPC();
	void StartCaptureIPCReader();
	void StopCaptureIPCReader();
	void SendCaptureIPC(const TSharedRef<FJsonObject>& Message);
	void SendCaptureIdentityReady();
	void SendCaptureFacts(bool bComplete);
	void RecordCaptureSkillEvent(const struct FSkillLabSkillResult& Event);
	void RecordCaptureRequestResult(const struct FSkillLabSkillResult& Event);
	void RecordCaptureProjectile(const struct FSkillLabProjectileObservation& Observation);
	const FCaptureFeedbackEvent* FindCaptureFeedbackEvent(const class ASkillLabSkillFeedbackActor& Actor, double Time, bool& bAmbiguous) const;
	void MatchCaptureFeedbackPlacement(class ASkillLabSkillFeedbackActor& Actor, FCaptureFeedbackPlacement& Placement);
	TSharedPtr<FJsonObject> RecordCaptureSpatialFeedbackActor(class ASkillLabSkillFeedbackActor& Actor, const FString& EventId, double Time);
	void RecordCaptureSkillSpatialObservation(const struct FSkillLabSkillResult& Event, const FString& EventId,
		const FString& EventType, double Time, bool bObservedSpatialPlacement, bool bTerminalFailureWindow);
	void RecordCaptureAnimationNotify(const FSkillLabCastExecutionToken& Token, class UAnimSequenceBase* Animation, FGameplayTag EventTag, bool bStateEnd, bool bForwarded);
	static bool ResolveCaptureEventPosition(const FVector& ExplicitPosition, const AActor* TargetActor, FVector& OutPosition);
	static bool ResolveCaptureEventPosition(const FVector& ExplicitPosition, bool bHasExplicitPosition, const AActor* TargetActor, FVector& OutPosition);
	static void AppendCaptureSpatialDefinitionParameters(const FSkillLabSkillDefinition& Definition, TArray<TSharedPtr<FJsonObject>>& OutParameters);
	void CaptureEnsureWindow(const FString& AnchorEventId, const FString& AnchorEvent, double AnchorTime);
	void CaptureScheduleFrames();
	bool CaptureCompositeFrame(double TimeFromRequest, const FString& EventId, const FString& WindowId, double TimeFromAnchor, TArray<FString> EventIds = {});
	bool CapturePersistPng(const TArray<uint8>& Png, double TimeFromRequest, const FString& EventId, const FString& WindowId, double TimeFromAnchor);
	bool CaptureQueueCompositeFrame(const TArray<FColor>& Composite, double TimeFromRequest, const FString& EventId, const FString& WindowId, double TimeFromAnchor, TSharedPtr<FJsonObject> CameraMetadata = nullptr, TArray<FString> EventIds = {}, const FCaptureFrameSpatialState* SpatialState = nullptr);
	void FlushCapturePendingAnchors();
	void DrainCaptureAsyncFrames(bool bWaitForAll);
	void CaptureFinalizeWindows();
	AActor* ResolveCaptureTargetActor(const FSkillLabSkillResult& Event) const;
	void RegisterCaptureSpatialObservation(const TSharedRef<FJsonObject>& Observation, AActor* Object,
		AActor* ReferenceActor, TOptional<FTransform> FixedReference = {});
	FCaptureFrameSpatialState CaptureFrameSpatialState() const;
	TSharedPtr<FJsonObject> BuildCaptureFrameSpatialSample(const FJsonObject& Observation,
		const FCaptureSpatialBinding& Binding, const FCaptureFrameSpatialState& State, double FrameTime) const;
	void FinalizeCaptureFrameSpatialSamples();
	TArray<TSharedPtr<FJsonValue>> BuildCaptureViews() const;
	TSharedRef<FJsonObject> CaptureNullObject() const;
};
