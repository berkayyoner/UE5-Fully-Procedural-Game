#include "Dev/AedirHairProbe.h"

#include "Aedir.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/WorldSettings.h"
#include "GameFramework/Pawn.h"
#include "GroomAsset.h"
#include "GroomComponent.h"
#include "GroomInstance.h"
#include "GroomResources.h"
#include "HAL/IConsoleManager.h"
#include "HairStrandsDatas.h"
#include "Misc/App.h"
#include "NiagaraComponent.h"
#include "RHIGPUReadback.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RenderingThread.h"
#include "UObject/UObjectIterator.h"

// For tests: aedir.HairStall <ms> holds the game thread once that long, a single hitch.
static FAutoConsoleCommand CAedirHairStall(TEXT("aedir.HairStall"), TEXT("Holds the game thread once for the given milliseconds (a single hitch)."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		const float Ms = Args.IsValidIndex(0) ? FCString::Atof(*Args[0]) : 500.f;
		UE_LOG(LogAedir, Display, TEXT("[HairProbe] stall %.0f ms at %.3f"), Ms, FPlatformTime::Seconds());
		FPlatformProcess::Sleep(FMath::Clamp(Ms, 0.f, 5000.f) * 0.001f);
	}));

// For tests: aedir.HairProbeMark <name> logs where a test's phase starts.
static FAutoConsoleCommand CAedirHairProbeMark(TEXT("aedir.HairProbeMark"), TEXT("Logs a named mark with the real time, to split a hair test into phases."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		UE_LOG(LogAedir, Display, TEXT("[HairProbe] mark %s at %.3f"), Args.IsValidIndex(0) ? *Args[0] : TEXT("-"), FPlatformTime::Seconds());
	}));

static TAutoConsoleVariable<int32> CVarAedirHairProbeLog(TEXT("aedir.HairProbeLog"), 0, TEXT("Logs every frame how the simulated hair near the view hangs and moves, read back from the graphics card: tip to root distance against the styled hang, tip speed about the root and root speed in cm per real second."));

// For measuring what thinner hair on NPCs saves, with no asset touched: the engine's own thinning by size on screen, set on
// each NPC's drawn groom only. The player's hair is never part of it.
static TAutoConsoleVariable<float> CVarAedirHairNpcAutoLod(TEXT("aedir.HairNpcAutoLod"), -2.f, TEXT("Trial: NPC strands are thinned by their size on screen, with this added to the share kept (-1 to 1); below -1 off, each groom's own LODs."));
static TAutoConsoleVariable<int32> CVarAedirHairNpcShadow(TEXT("aedir.HairNpcShadow"), 1, TEXT("Trial: NPC strands cast shadows (1) or not (0)."));

// For measuring: how many strands each groom draws now, of how many, and its size on screen.
static FAutoConsoleCommandWithWorld CAedirHairLodInfo(TEXT("aedir.HairLodInfo"), TEXT("Logs for every groom its distance from the view, LOD, size on screen and the strands and points drawn of all it has."),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		const APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
		if (!Controller || !Controller->PlayerCameraManager)
		{
			return;
		}
		const FVector Eye = Controller->PlayerCameraManager->GetCameraLocation();
		for (TObjectIterator<UGroomComponent> It; It; ++It)
		{
			UGroomComponent* Hair = *It;
			if (!Hair || Hair->GetWorld() != World || !Hair->IsRegistered())
			{
				continue;
			}
			for (int32 Group = 0; Group < static_cast<int32>(Hair->GetGroupCount()); ++Group)
			{
				FHairGroupInstance* Instance = Hair->GetGroupInstance(Group);
				if (!Instance || !Instance->HairGroupPublicData)
				{
					continue;
				}
				const FString Label = FString::Printf(TEXT("%s %s group %d, %.1f m off, %d LODs, seen lately %d"), *GetNameSafe(Hair->GetOwner()), *GetNameSafe(Hair->GroomAsset), Group,
					FVector::Dist(Hair->Bounds.Origin, Eye) / 100.0, Hair->GetNumLODs(), Hair->WasRecentlyRendered(0.5f) ? 1 : 0);
				TRefCountPtr<FHairGroupInstance> Held(Instance);
				ENQUEUE_RENDER_COMMAND(AedirHairLodInfo)([Held, Label](FRHICommandListImmediate&)
				{
					const FHairGroupPublicData& Data = *Held->HairGroupPublicData;
					UE_LOG(LogAedir, Display, TEXT("[HairLod] %s: LOD %.2f, screen %.3f, thinned by size %d (bias %.2f), strands %u of %u, points %u of %u, width x%.2f"), *Label, Held->Debug.LODPredictedIndex,
						Data.DebugScreenSize, Data.bAutoLOD ? 1 : 0, Data.AutoLODBias, Data.ContinuousLODCurveCount, Data.RestCurveCount, Data.ContinuousLODPointCount, Data.RestPointCount, Data.ContinuousLODCoverageScale);
				});
			}
		}
	}));

// One frame's copy of a groom's guide strands on its way back from the graphics card.
struct FAedirHairProbeFrame
{
	TUniquePtr<FRHIGPUBufferReadback> Positions;
	TUniquePtr<FRHIGPUBufferReadback> Offset;
	uint32 Bytes = 0;
	double RealTime = 0.0;
	float RealSeconds = 0.f;
	float GameSeconds = 0.f;
	float Dilation = 1.f;
	bool bSimulating = false;
	bool bNiagaraActive = false;
};

struct FAedirHairProbeState
{
	FString Label;
	// The styled hang, read once: which point starts and ends each strand, and where it lies.
	TUniquePtr<FRHIGPUBufferReadback> RestReadback;
	uint32 RestBytes = 0;
	FVector3f RestOffset = FVector3f::ZeroVector;
	TArray<int32> Roots;
	TArray<int32> Tips;
	TArray<float> RestLengths;
	// What was read last, to tell the speeds.
	TArray<FVector3f> LastRootToTip;
	TArray<FVector3f> LastRoots;
	double LastRealTime = -1.0;
	TArray<FAedirHairProbeFrame> Pending;
};

namespace
{
	FVector3f HairProbePoint(const FPackedHairVertex& Vertex, const FVector3f& Offset)
	{
		return FVector3f(Vertex.X.GetFloat(), Vertex.Y.GetFloat(), Vertex.Z.GetFloat()) + Offset;
	}

	// On the render thread: the strands' ends taken from the styled hang once it has come back.
	void HairProbeReadRest(FAedirHairProbeState& State)
	{
		if (!State.RestReadback || !State.RestReadback->IsReady())
		{
			return;
		}
		const int32 Count = State.RestBytes / sizeof(FPackedHairVertex);
		const FPackedHairVertex* Points = static_cast<const FPackedHairVertex*>(State.RestReadback->Lock(State.RestBytes));
		int32 Root = INDEX_NONE;
		for (int32 Index = 0; Points && Index < Count; ++Index)
		{
			if (Points[Index].Type == HAIR_CONTROLPOINT_START)
			{
				Root = Index;
			}
			else if (Points[Index].Type == HAIR_CONTROLPOINT_END && Root != INDEX_NONE)
			{
				State.Roots.Add(Root);
				State.Tips.Add(Index);
				State.RestLengths.Add(FVector3f::Dist(HairProbePoint(Points[Root], State.RestOffset), HairProbePoint(Points[Index], State.RestOffset)));
				Root = INDEX_NONE;
			}
		}
		State.RestReadback->Unlock();
		State.RestReadback.Reset();
	}

	// On the render thread: one frame's strands measured against the styled hang and the frame before.
	void HairProbeMeasure(FAedirHairProbeState& State, FAedirHairProbeFrame& Frame)
	{
		const int32 Count = Frame.Bytes / sizeof(FPackedHairVertex);
		const FVector4f* OffsetData = static_cast<const FVector4f*>(Frame.Offset->Lock(sizeof(FVector4f)));
		const FVector3f Offset = OffsetData ? FVector3f(OffsetData->X, OffsetData->Y, OffsetData->Z) : FVector3f::ZeroVector;
		Frame.Offset->Unlock();
		const FPackedHairVertex* Points = static_cast<const FPackedHairVertex*>(Frame.Positions->Lock(Frame.Bytes));
		const int32 Strands = State.Roots.Num();
		TArray<FVector3f> RootToTip;
		TArray<FVector3f> Roots;
		RootToTip.SetNumUninitialized(Strands);
		Roots.SetNumUninitialized(Strands);
		double LengthSum = 0.0;
		double RestSum = 0.0;
		float MostStretch = 0.f;
		int32 Broken = 0;
		float MostOverCm = 0.f;
		int32 Overstretched = 0;
		for (int32 Strand = 0; Points && Strand < Strands; ++Strand)
		{
			if (State.Tips[Strand] >= Count)
			{
				RootToTip[Strand] = FVector3f::ZeroVector;
				Roots[Strand] = FVector3f::ZeroVector;
				continue;
			}
			Roots[Strand] = HairProbePoint(Points[State.Roots[Strand]], Offset);
			RootToTip[Strand] = HairProbePoint(Points[State.Tips[Strand]], Offset) - Roots[Strand];
			// A point the solver has not written (or lost) is left out and counted.
			if (!FMath::IsFinite(RootToTip[Strand].X + RootToTip[Strand].Y + RootToTip[Strand].Z + Roots[Strand].X + Roots[Strand].Y + Roots[Strand].Z))
			{
				RootToTip[Strand] = FVector3f::ZeroVector;
				Roots[Strand] = FVector3f::ZeroVector;
				++Broken;
				continue;
			}
			const float Length = RootToTip[Strand].Size();
			LengthSum += Length;
			RestSum += State.RestLengths[Strand];
			if (State.RestLengths[Strand] > 0.1f)
			{
				MostStretch = FMath::Max(MostStretch, Length / State.RestLengths[Strand]);
			}
			// A strand of some length that reaches well past its styled hang is being pulled apart: it cannot get there by bending.
			if (State.RestLengths[Strand] >= 1.f)
			{
				const float Over = Length - State.RestLengths[Strand];
				MostOverCm = FMath::Max(MostOverCm, Over);
				Overstretched += Over > State.RestLengths[Strand] * 0.25f ? 1 : 0;
			}
		}
		Frame.Positions->Unlock();

		// Speeds over the real time between the two frames read.
		const float Seconds = State.LastRealTime >= 0.0 ? static_cast<float>(Frame.RealTime - State.LastRealTime) : 0.f;
		float TipSum = 0.f;
		float TipMost = 0.f;
		float RootMost = 0.f;
		const bool bSpeeds = Seconds > 1e-5f && State.LastRootToTip.Num() == Strands;
		for (int32 Strand = 0; bSpeeds && Strand < Strands; ++Strand)
		{
			if (RootToTip[Strand].IsZero() || State.LastRootToTip[Strand].IsZero())
			{
				continue;
			}
			const float Tip = (RootToTip[Strand] - State.LastRootToTip[Strand]).Size() / Seconds;
			TipSum += Tip;
			TipMost = FMath::Max(TipMost, Tip);
			RootMost = FMath::Max(RootMost, (Roots[Strand] - State.LastRoots[Strand]).Size() / Seconds);
		}
		const int32 Good = FMath::Max(Strands - Broken, 1);
		UE_LOG(LogAedir, Display, TEXT("[HairProbe] t %.3f %s: %d strands (%d unread), tip-root %.2f cm (styled %.2f, most stretch %.2f, %d strands over 1.25x, most past styled %.2f cm), tip speed about root avg %.1f max %.1f cm/s, root max %.1f cm/s, real %.4f s, game %.5f s, dilation %.4f, sim %d niagara %d"),
			Frame.RealTime, *State.Label, Strands, Broken, LengthSum / Good, RestSum / Good, MostStretch, Overstretched, MostOverCm,
			bSpeeds ? TipSum / Good : 0.f, TipMost, RootMost, Frame.RealSeconds, Frame.GameSeconds, Frame.Dilation, Frame.bSimulating ? 1 : 0, Frame.bNiagaraActive ? 1 : 0);
		State.LastRootToTip = MoveTemp(RootToTip);
		State.LastRoots = MoveTemp(Roots);
		State.LastRealTime = Frame.RealTime;
	}
}

void UAedirHairProbe::Deinitialize()
{
	States.Reset();
	FlushRenderingCommands();
	Super::Deinitialize();
}

void UAedirHairProbe::TryNpcLod()
{
	const float Bias = CVarAedirHairNpcAutoLod.GetValueOnGameThread();
	const bool bThin = Bias >= -1.f;
	const bool bShadow = CVarAedirHairNpcShadow.GetValueOnGameThread() != 0;
	if (!bThin && bShadow && !bNpcTrialOn)
	{
		return;
	}
	bNpcTrialOn = bThin || !bShadow;
	for (TObjectIterator<UGroomComponent> It; It; ++It)
	{
		UGroomComponent* Hair = *It;
		const APawn* Body = Hair && Hair->GetWorld() == GetWorld() && Hair->IsRegistered() ? Cast<APawn>(Hair->GetOwner()) : nullptr;
		if (!Body || Body->IsPlayerControlled() || !Hair->GroomAsset)
		{
			continue;
		}
		if (Hair->CastShadow != bShadow)
		{
			Hair->SetCastShadow(bShadow);
		}
		for (int32 Group = 0; Group < static_cast<int32>(Hair->GetGroupCount()); ++Group)
		{
			FHairGroupInstance* Instance = Hair->GetGroupInstance(Group);
			if (!Instance || !Instance->HairGroupPublicData)
			{
				continue;
			}
			// Off again, the groom goes back to what its asset says.
			const bool bAuto = bThin || Hair->GroomAsset->GetLODMode() == EGroomLODMode::Auto;
			const float Added = bThin ? Bias : Hair->GroomAsset->GetAutoLODBias(Group);
			TRefCountPtr<FHairGroupInstance> Held(Instance);
			ENQUEUE_RENDER_COMMAND(AedirHairNpcLod)([Held, bAuto, Added](FRHICommandListImmediate&)
			{
				Held->HairGroupPublicData->bAutoLOD = bAuto;
				Held->HairGroupPublicData->AutoLODBias = Added;
			});
		}
	}
}

void UAedirHairProbe::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	TryNpcLod();
	UWorld* World = GetWorld();
	if (CVarAedirHairProbeLog.GetValueOnGameThread() == 0 || !World || !World->IsGameWorld() || !FApp::CanEverRender())
	{
		return;
	}
	const APlayerController* Controller = World->GetFirstPlayerController();
	if (!Controller || !Controller->PlayerCameraManager)
	{
		return;
	}
	const FVector Eye = Controller->PlayerCameraManager->GetCameraLocation();
	const double RealTime = FPlatformTime::Seconds();
	const float RealSeconds = static_cast<float>(FApp::GetDeltaTime());
	const float Dilation = World->GetWorldSettings() ? World->GetWorldSettings()->GetEffectiveTimeDilation() : 1.f;

	for (TObjectIterator<UGroomComponent> It; It; ++It)
	{
		UGroomComponent* Hair = *It;
		if (!Hair || Hair->GetWorld() != World || !Hair->IsRegistered() || FVector::DistSquared(Hair->GetComponentLocation(), Eye) > FMath::Square(HairProbeRangeCm))
		{
			continue;
		}
		for (int32 Group = 0; Group < static_cast<int32>(Hair->GetGroupCount()); ++Group)
		{
			FHairGroupInstance* Instance = Hair->GetGroupInstance(Group);
			if (!Instance || !Instance->Guides.bIsSimulationEnable || !Instance->Guides.RestResource || !Instance->Guides.DeformedResource)
			{
				UE_CLOG(Instance && Hair->SimulationSettings.SolverSettings.bEnableSimulation && GFrameCounter % 30 == 0, LogAedir, Display, TEXT("[HairProbe] %s group %d not read: simulation %d rest %d deformed %d, forced lod %d"),
					*GetNameSafe(Hair->GetOwner()), Group, Instance->Guides.bIsSimulationEnable ? 1 : 0, Instance->Guides.RestResource ? 1 : 0, Instance->Guides.DeformedResource ? 1 : 0, Hair->GetForcedLOD());
				continue;
			}
			TSharedPtr<FAedirHairProbeState, ESPMode::ThreadSafe>& State = States.FindOrAdd(Hair);
			if (!State)
			{
				State = MakeShared<FAedirHairProbeState, ESPMode::ThreadSafe>();
				State->Label = FString::Printf(TEXT("%s %s"), *GetNameSafe(Hair->GetOwner()), *GetNameSafe(Hair->GroomAsset));
			}
			const UNiagaraComponent* Niagara = Hair->GetNiagaraComponent(Group);
			FAedirHairProbeFrame Frame;
			Frame.RealTime = RealTime;
			Frame.RealSeconds = RealSeconds;
			Frame.GameSeconds = DeltaTime;
			Frame.Dilation = Dilation;
			Frame.bSimulating = Hair->SimulationSettings.SolverSettings.bEnableSimulation || !Hair->SimulationSettings.bOverrideSettings;
			Frame.bNiagaraActive = Niagara && Niagara->IsActive();
			TRefCountPtr<FHairGroupInstance> Held(Instance);
			ENQUEUE_RENDER_COMMAND(AedirHairProbe)([State = State, Held, Frame = MoveTemp(Frame)](FRHICommandListImmediate& RHICmdList) mutable
			{
				FHairStrandsRestResource* Rest = Held->Guides.RestResource;
				FHairStrandsDeformedResource* Deformed = Held->Guides.DeformedResource;
				// The frames that have come back are measured in their order.
				HairProbeReadRest(*State);
				while (!State->Roots.IsEmpty() && !State->Pending.IsEmpty() && State->Pending[0].Positions->IsReady() && State->Pending[0].Offset->IsReady())
				{
					HairProbeMeasure(*State, State->Pending[0]);
					State->Pending.RemoveAt(0);
				}
				if (State->Pending.Num() > 8)
				{
					UE_LOG(LogAedir, Display, TEXT("[HairProbe] %s: a frame's copy did not come back in time (%d waiting, strands known %d)"), *State->Label, State->Pending.Num(), State->Roots.Num());
					State->Pending.RemoveAt(0);
				}
				const FRDGExternalBuffer& Positions = Deformed->GetBuffer(FHairStrandsDeformedResource::Current);
				const FRDGExternalBuffer& Offset = Deformed->GetPositionOffsetBuffer(FHairStrandsDeformedResource::Current);
				if (!Positions.Buffer || !Offset.Buffer || !Rest->PositionBuffer.Buffer)
				{
					UE_CLOG(GFrameCounterRenderThread % 30 == 0, LogAedir, Display, TEXT("[HairProbe] %s: no buffers to read (positions %d offset %d rest %d)"), *State->Label, Positions.Buffer ? 1 : 0, Offset.Buffer ? 1 : 0, Rest->PositionBuffer.Buffer ? 1 : 0);
					return;
				}
				FRDGBuilder GraphBuilder(RHICmdList);
				if (State->Roots.IsEmpty() && !State->RestReadback)
				{
					State->RestReadback = MakeUnique<FRHIGPUBufferReadback>(TEXT("AedirHairProbeRest"));
					State->RestBytes = Rest->PositionBuffer.Buffer->GetSize();
					State->RestOffset = FVector3f(Rest->GetPositionOffset());
					AddEnqueueCopyPass(GraphBuilder, State->RestReadback.Get(), GraphBuilder.RegisterExternalBuffer(Rest->PositionBuffer.Buffer), State->RestBytes);
				}
				Frame.Bytes = Positions.Buffer->GetSize();
				Frame.Positions = MakeUnique<FRHIGPUBufferReadback>(TEXT("AedirHairProbePositions"));
				Frame.Offset = MakeUnique<FRHIGPUBufferReadback>(TEXT("AedirHairProbeOffset"));
				AddEnqueueCopyPass(GraphBuilder, Frame.Positions.Get(), GraphBuilder.RegisterExternalBuffer(Positions.Buffer), Frame.Bytes);
				AddEnqueueCopyPass(GraphBuilder, Frame.Offset.Get(), GraphBuilder.RegisterExternalBuffer(Offset.Buffer), sizeof(FVector4f));
				GraphBuilder.Execute();
				State->Pending.Add(MoveTemp(Frame));
			});
			// One group per groom is enough to follow it.
			break;
		}
	}
}
