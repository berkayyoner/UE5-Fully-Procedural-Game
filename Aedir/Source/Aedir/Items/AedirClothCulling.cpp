#include "Items/AedirClothCulling.h"

#include "Aedir.h"
#include "Camera/PlayerCameraManager.h"
#include "ChaosCloth/ChaosClothConfig.h"
#include "ClothingAsset.h"
#include "ClothingSimulationInteractor.h"
#include "Components/SkeletalMeshComponent.h"
#include "Creature/AedirCreature.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "TimerManager.h"

namespace
{
	TAutoConsoleVariable<int32> CVarAedirClothCull(TEXT("aedir.ClothCull"), 1, TEXT("Cloth far off or out of sight lies still (1), or every cloth is simulated always (0)."));
	TAutoConsoleVariable<int32> CVarAedirClothCoarse(TEXT("aedir.ClothCoarse"), 1, TEXT("Moving cloth of far bodies is solved with fewer steps (1), every body's cloth but the player's is (2, to measure), or all cloth is solved finely (0)."));
	TAutoConsoleVariable<int32> CVarAedirClothNpcCount(TEXT("aedir.ClothNpcCount"), 1, TEXT("With many bodies about, only the nearest keep their cloth moving, the rest resting in the skinned pose (1), or every body's does (0)."));
	TAutoConsoleVariable<int32> CVarAedirBraiesCloth(TEXT("aedir.BraiesCloth"), 0, TEXT("The braies' cloth moves (1), or rests in the skinned pose on every body, the player's too (0)."));
	TAutoConsoleVariable<int32> CVarAedirClothCullLog(TEXT("aedir.ClothCullLog"), 0, TEXT("Logs each cloth stilled and woken (1)."));

	enum class EClothWant : uint8 { Fine, Coarse, Hold, Rest };
}

void UAedirClothCulling::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (InWorld.IsGameWorld() && InWorld.GetNetMode() != NM_DedicatedServer)
	{
		InWorld.GetTimerManager().SetTimer(SortTimer, this, &UAedirClothCulling::Sort, ClothCullCheckSeconds, true);
		FTimerManagerTimerParameters EveryFrame;
		EveryFrame.bLoop = true;
		EveryFrame.bMaxOncePerFrame = true;
		InWorld.GetTimerManager().SetTimer(BlendTimer, FTimerDelegate::CreateUObject(this, &UAedirClothCulling::Blend), 0.001f, EveryFrame);
	}
}

void UAedirClothCulling::Deinitialize()
{
	RestoreAll();
	Super::Deinitialize();
}

void UAedirClothCulling::Wake(USkeletalMeshComponent* Mesh) const
{
	// Only what this stilled and nobody has woken since.
	if (!Mesh->IsClothingSimulationSuspended())
	{
		return;
	}
	Mesh->ResumeClothingSimulation();
	if (bClothCullWakeFromPose)
	{
		Mesh->ForceClothNextUpdateTeleportAndReset();
	}
}

void UAedirClothCulling::Rest(USkeletalMeshComponent* Mesh)
{
	Rested.Add(Mesh);
	Culled.Remove(Mesh);
	// Held cloth blends from where it was held; it stops being solved once wholly in the skinned pose.
	Blending.Add(Mesh, 0.f);
}

void UAedirClothCulling::Unrest(USkeletalMeshComponent* Mesh, bool bAtOnce)
{
	Rested.Remove(Mesh);
	// Started afresh from the pose, which is where the resting cloth is shown, so it blends out without a jump.
	Mesh->ResumeClothingSimulation();
	Mesh->ForceClothNextUpdateTeleportAndReset();
	if (bAtOnce)
	{
		Mesh->ClothBlendWeight = 1.f;
		Blending.Remove(Mesh);
	}
	else
	{
		Blending.Add(Mesh, 1.f);
	}
}

void UAedirClothCulling::Blend()
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	const double Now = World->GetTimeSeconds();
	const float Step = LastBlendTime < 0.0 ? 0.f : static_cast<float>(Now - LastBlendTime) / FMath::Max(ClothRestBlendSeconds, 0.01f);
	LastBlendTime = Now;
	for (auto It = Blending.CreateIterator(); It; ++It)
	{
		USkeletalMeshComponent* Mesh = It->Key.Get();
		if (!Mesh)
		{
			It.RemoveCurrent();
			continue;
		}
		const float Target = It->Value;
		Mesh->ClothBlendWeight = FMath::Clamp(Mesh->ClothBlendWeight + FMath::Sign(Target - Mesh->ClothBlendWeight) * FMath::Min(Step, FMath::Abs(Target - Mesh->ClothBlendWeight)), 0.f, 1.f);
		if (FMath::IsNearlyEqual(Mesh->ClothBlendWeight, Target))
		{
			Mesh->ClothBlendWeight = Target;
			if (Target <= 0.f && Rested.Contains(Mesh) && !Mesh->IsClothingSimulationSuspended())
			{
				Mesh->SuspendClothingSimulation();
			}
			It.RemoveCurrent();
		}
	}
}

void UAedirClothCulling::SetCoarse(USkeletalMeshComponent* Mesh, bool bCoarse) const
{
	UClothingSimulationInteractor* Simulation = Mesh->GetClothingSimulationInteractor();
	const USkeletalMesh* Model = Mesh->GetSkeletalMeshAsset();
	const UClothingAssetCommon* Asset = Model && !Model->GetMeshClothingAssets().IsEmpty() ? Cast<UClothingAssetCommon>(Model->GetMeshClothingAssets()[0]) : nullptr;
	const UChaosClothSharedSimConfig* Own = Asset ? Asset->GetClothConfig<UChaosClothSharedSimConfig>() : nullptr;
	if (!Simulation || !Own)
	{
		return;
	}
	// Set back to the garment's own numbers rather than reloading its settings, which would drop what others changed (the soil's wet weight).
	Simulation->SetNumSubsteps(bCoarse ? FMath::Min(ClothCoarseSubsteps, Own->SubdivisionCount) : Own->SubdivisionCount);
	Simulation->SetMaxNumIterations(bCoarse ? FMath::Min(ClothCoarseMaxIterations, Own->MaxIterationCount) : Own->MaxIterationCount);
	Simulation->SetNumIterations(bCoarse ? FMath::Min(Own->IterationCount, ClothCoarseMaxIterations) : Own->IterationCount);
	UE_CLOG(CVarAedirClothCullLog.GetValueOnGameThread() != 0, LogAedir, Display, TEXT("[ClothCull] %s's own steps: %d substeps, %d passes (at most %d)"), *Model->GetName(), Own->SubdivisionCount, Own->IterationCount, Own->MaxIterationCount);
}

void UAedirClothCulling::RestoreAll()
{
	for (const TWeakObjectPtr<USkeletalMeshComponent>& Entry : Coarse)
	{
		if (USkeletalMeshComponent* Mesh = Entry.Get())
		{
			SetCoarse(Mesh, false);
		}
	}
	Coarse.Reset();
	for (const TWeakObjectPtr<USkeletalMeshComponent>& Entry : TSet<TWeakObjectPtr<USkeletalMeshComponent>>(Rested))
	{
		if (USkeletalMeshComponent* Mesh = Entry.Get())
		{
			Unrest(Mesh, true);
		}
	}
	Rested.Reset();
	Blending.Reset();
	for (const TWeakObjectPtr<USkeletalMeshComponent>& Entry : Culled)
	{
		if (USkeletalMeshComponent* Mesh = Entry.Get())
		{
			Wake(Mesh);
		}
	}
	Culled.Reset();
}

void UAedirClothCulling::Sort()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	const APlayerController* Controller = World->GetFirstPlayerController();
	if (!Controller || !Controller->PlayerCameraManager)
	{
		return;
	}
	const FVector Eye = Controller->PlayerCameraManager->GetCameraLocation();
	const bool bCull = CVarAedirClothCull.GetValueOnGameThread() != 0;
	const bool bCount = CVarAedirClothNpcCount.GetValueOnGameThread() != 0;
	const bool bBraiesOn = CVarAedirBraiesCloth.GetValueOnGameThread() != 0;
	const float NearSquared = FMath::Square(ClothCullDistanceMinMax.X);
	const float FarSquared = FMath::Square(FMath::Max(ClothCullDistanceMinMax.X, ClothCullDistanceMinMax.Y));
	const bool bLog = CVarAedirClothCullLog.GetValueOnGameThread() != 0;
	const int32 CoarseMode = CVarAedirClothCoarse.GetValueOnGameThread();
	const float CoarseNearSquared = CoarseMode == 2 ? -1.f : FMath::Square(ClothCoarseDistanceMinMax.X);
	const float CoarseFarSquared = CoarseMode == 2 ? -1.f : FMath::Square(FMath::Max(ClothCoarseDistanceMinMax.X, ClothCoarseDistanceMinMax.Y));
	const int32 FineCount = FMath::Max(ClothSimNpcCountMinMax.X, 0);
	const int32 MovingCount = FMath::Max(ClothSimNpcCountMinMax.Y, FineCount);

	for (auto It = Culled.CreateIterator(); It; ++It)
	{
		// Gone, or woken by someone else: no longer this one's to wake.
		if (!It->IsValid() || !(*It)->IsClothingSimulationSuspended())
		{
			It.RemoveCurrent();
		}
	}
	for (auto It = Coarse.CreateIterator(); It; ++It)
	{
		if (!It->IsValid())
		{
			It.RemoveCurrent();
		}
	}
	for (auto It = Rested.CreateIterator(); It; ++It)
	{
		if (!It->IsValid())
		{
			It.RemoveCurrent();
		}
	}

	// Every body with cloth, and the place of each one nobody plays among those near and in sight, nearest first.
	struct FBodyCloth
	{
		const AAedirCreature* Body = nullptr;
		float Distance = 0.f;
		bool bPlayer = false;
		bool bUnseen = false;
		int32 Rank = INDEX_NONE;
		TArray<USkeletalMeshComponent*, TInlineAllocator<4>> Meshes;
	};
	TArray<FBodyCloth> Bodies;
	TArray<AActor*> Actors;
	for (TActorIterator<AAedirCreature> It(World); It; ++It)
	{
		FBodyCloth Entry;
		Entry.Body = *It;
		const USkeletalMeshComponent* BodyMesh = It->GetMesh();
		Entry.bPlayer = It->IsPlayerControlled();
		Entry.Distance = BodyMesh ? FVector::Dist(BodyMesh->GetComponentLocation(), Eye) : 0.f;
		Entry.bUnseen = bCull && !Entry.bPlayer && BodyMesh && !BodyMesh->WasRecentlyRendered(ClothCullUnseenSeconds);
		Actors.Reset();
		Actors.Add(*It);
		It->GetAttachedActors(Actors, false, true);
		for (AActor* Actor : Actors)
		{
			TInlineComponentArray<USkeletalMeshComponent*> Meshes(Actor);
			for (USkeletalMeshComponent* Mesh : Meshes)
			{
				const USkeletalMesh* Model = Mesh ? Mesh->GetSkeletalMeshAsset() : nullptr;
				if (Model && !Model->GetMeshClothingAssets().IsEmpty())
				{
					Entry.Meshes.Add(Mesh);
				}
			}
		}
		if (!Entry.Meshes.IsEmpty())
		{
			Bodies.Add(MoveTemp(Entry));
		}
	}
	TArray<FBodyCloth*> Ranked;
	for (FBodyCloth& Entry : Bodies)
	{
		if (!Entry.bPlayer && !Entry.bUnseen && !(bCull && Entry.Distance * Entry.Distance > FarSquared))
		{
			Ranked.Add(&Entry);
		}
	}
	Ranked.Sort([](const FBodyCloth& A, const FBodyCloth& B) { return A.Distance < B.Distance; });
	for (int32 Index = 0; Index < Ranked.Num(); ++Index)
	{
		Ranked[Index]->Rank = Index;
	}
	// The distance of the first body left out of the fine group and of the moving group: to come back in, one must be nearer
	// than that by the slack.
	const float FineEdge = Ranked.IsValidIndex(FineCount) ? Ranked[FineCount]->Distance - ClothSimSwapSlackCm : TNumericLimits<float>::Max();
	const float MovingEdge = Ranked.IsValidIndex(MovingCount) ? Ranked[MovingCount]->Distance - ClothSimSwapSlackCm : TNumericLimits<float>::Max();

	for (const FBodyCloth& Entry : Bodies)
	{
		for (USkeletalMeshComponent* Mesh : Entry.Meshes)
		{
			const USkeletalMesh* Model = Mesh->GetSkeletalMeshAsset();
			const bool bCulled = Culled.Contains(Mesh);
			const bool bRested = Rested.Contains(Mesh);
			const bool bWasCoarse = Coarse.Contains(Mesh);
			EClothWant Want = EClothWant::Fine;
			if (!bBraiesOn && Model->GetName().Contains(TEXT("Braies")))
			{
				Want = EClothWant::Rest;
			}
			else if (!Entry.bPlayer)
			{
				// Still beyond the far end; moving again only nearer than the near end.
				const bool bFar = bCull && Entry.Distance * Entry.Distance > (bCulled ? NearSquared : FarSquared);
				if (Entry.Rank == INDEX_NONE || bFar)
				{
					// Out of sight or far: resting cloth stays resting, the rest is held still.
					Want = bRested ? EClothWant::Rest : (bFar || Entry.bUnseen ? EClothWant::Hold : EClothWant::Fine);
				}
				else if (bCount && (Entry.Rank >= MovingCount || (bRested && Entry.Distance >= MovingEdge)))
				{
					Want = EClothWant::Rest;
				}
				else if ((bCount && (Entry.Rank >= FineCount || (bWasCoarse && Entry.Distance >= FineEdge)))
					|| (CoarseMode != 0 && Entry.Distance * Entry.Distance > (bWasCoarse ? CoarseNearSquared : CoarseFarSquared)))
				{
					Want = EClothWant::Coarse;
				}
			}

			if (Want == EClothWant::Rest)
			{
				if (!bRested)
				{
					Rest(Mesh);
					UE_CLOG(bLog, LogAedir, Display, TEXT("[ClothCull] %s's %s rests in the skinned pose: %.1f m off, place %d"), *Entry.Body->GetName(), *Model->GetName(), Entry.Distance / 100.f, Entry.Rank);
				}
				else if (!Blending.Contains(Mesh) && (!Mesh->IsClothingSimulationSuspended() || Mesh->ClothBlendWeight > 0.f))
				{
					// Woken by someone else (the soil letting go its hold): back to rest.
					Blending.Add(Mesh, 0.f);
				}
				continue;
			}
			if (bRested)
			{
				Unrest(Mesh, false);
				UE_CLOG(bLog, LogAedir, Display, TEXT("[ClothCull] %s's %s moves again from the pose: %.1f m off, place %d"), *Entry.Body->GetName(), *Model->GetName(), Entry.Distance / 100.f, Entry.Rank);
			}

			if (Want == EClothWant::Hold && !bCulled && !Mesh->IsClothingSimulationSuspended())
			{
				Mesh->SuspendClothingSimulation();
				Culled.Add(Mesh);
				UE_CLOG(bLog, LogAedir, Display, TEXT("[ClothCull] %s's %s lies still: %.1f m off%s"), *Entry.Body->GetName(), *Model->GetName(), Entry.Distance / 100.f, Entry.bUnseen ? TEXT(", unseen") : TEXT(""));
			}
			else if (Want != EClothWant::Hold && bCulled)
			{
				Wake(Mesh);
				Culled.Remove(Mesh);
				UE_CLOG(bLog, LogAedir, Display, TEXT("[ClothCull] %s's %s moves again: %.1f m off"), *Entry.Body->GetName(), *Model->GetName(), Entry.Distance / 100.f);
			}

			const bool bCoarse = Want == EClothWant::Coarse || (Want == EClothWant::Hold && bWasCoarse);
			if (bCoarse != bWasCoarse)
			{
				SetCoarse(Mesh, bCoarse);
				if (bCoarse)
				{
					Coarse.Add(Mesh);
				}
				else
				{
					Coarse.Remove(Mesh);
				}
				UE_CLOG(bLog, LogAedir, Display, TEXT("[ClothCull] %s's %s is solved %s: %.1f m off, place %d"), *Entry.Body->GetName(), *Model->GetName(), bCoarse ? TEXT("coarse") : TEXT("finely"), Entry.Distance / 100.f, Entry.Rank);
			}
		}
	}
}
