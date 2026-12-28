#include "Items/AedirHairPhysicsCulling.h"

#include "Aedir.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/SkeletalMeshComponent.h"
#include "Creature/AedirCreature.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GroomAsset.h"
#include "GroomComponent.h"
#include "GroomInstance.h"
#include "GroomResources.h"
#include "Player/AedirPlayerCharacter.h"
#include "HAL/IConsoleManager.h"
#include "RenderingThread.h"
#include "TimerManager.h"

namespace
{
	TAutoConsoleVariable<int32> CVarAedirHairPhysicsCull(TEXT("aedir.HairPhysicsCull"), 1, TEXT("NPC hair far off or out of sight hangs still (1), or every hair swings always (0)."));
	TAutoConsoleVariable<int32> CVarAedirHairNpcCount(TEXT("aedir.HairNpcCount"), 1, TEXT("With many NPCs about, only the nearest few keep their hair swinging (1), or all near and seen do (0)."));
	TAutoConsoleVariable<int32> CVarAedirHairPhysicsCullLog(TEXT("aedir.HairPhysicsCullLog"), 0, TEXT("Logs each NPC hair stilled and started again (1)."));

	TAutoConsoleVariable<int32> CVarAedirHairNpcThin(TEXT("aedir.HairNpcThin"), 0, TEXT("NPC hair is drawn with fewer strands the smaller it is on screen (1), or always whole (0)."));

	// For measuring: the nearest NPCs are given the player's swinging hair (same groom, binding and physics), on their face.
	FAutoConsoleCommandWithWorldAndArgs CAedirHairTestNpcs(TEXT("aedir.HairTestNpcs"), TEXT("<count>: the nearest NPCs without hair grow the player's (to measure hair on many bodies)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const AAedirPlayerCharacter* Player = World ? Cast<AAedirPlayerCharacter>(World->GetFirstPlayerController() ? World->GetFirstPlayerController()->GetPawn() : nullptr) : nullptr;
			const UGroomComponent* Own = Player ? Player->Hair.Get() : nullptr;
			if (!Own || !Own->GroomAsset)
			{
				UE_LOG(LogAedir, Warning, TEXT("[HairTest] the player has no hair to copy"));
				return;
			}
			TArray<TPair<double, AAedirCreature*>> Bodies;
			for (TActorIterator<AAedirCreature> It(World); It; ++It)
			{
				TInlineComponentArray<UGroomComponent*> Grooms(*It);
				if (!It->IsPlayerControlled() && It->Face && Grooms.IsEmpty())
				{
					Bodies.Emplace(FVector::DistSquared(It->GetActorLocation(), Player->GetActorLocation()), *It);
				}
			}
			Bodies.Sort([](const TPair<double, AAedirCreature*>& A, const TPair<double, AAedirCreature*>& B) { return A.Key < B.Key; });
			const int32 Count = FMath::Min(Args.IsEmpty() ? 1 : FCString::Atoi(*Args[0]), Bodies.Num());
			for (int32 Index = 0; Index < Count; ++Index)
			{
				AAedirCreature* Body = Bodies[Index].Value;
				UGroomComponent* Hair = NewObject<UGroomComponent>(Body, NAME_None, RF_Transient);
				Hair->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Hair->SimulationSettings = Own->SimulationSettings;
				Hair->SetupAttachment(Body->Face);
				Hair->RegisterComponent();
				Hair->SetGroomAsset(Own->GroomAsset, Own->BindingAsset);
				UE_LOG(LogAedir, Display, TEXT("[HairTest] %s grows %s"), *Body->GetName(), *GetNameSafe(Own->GroomAsset));
			}
		}));

	void HairPhysicsWake(UGroomComponent* Hair)
	{
		Hair->SetEnableSimulation(true);
		Hair->ResetSimulation();
	}
}

void UAedirHairPhysicsCulling::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (InWorld.IsGameWorld() && InWorld.GetNetMode() != NM_DedicatedServer)
	{
		InWorld.GetTimerManager().SetTimer(SortTimer, this, &UAedirHairPhysicsCulling::Sort, HairPhysicsCheckSeconds, true);
	}
}

void UAedirHairPhysicsCulling::Deinitialize()
{
	RestoreAll();
	Super::Deinitialize();
}

void UAedirHairPhysicsCulling::RestoreAll()
{
	for (const TWeakObjectPtr<UGroomComponent>& Entry : Stilled)
	{
		if (UGroomComponent* Hair = Entry.Get())
		{
			HairPhysicsWake(Hair);
		}
	}
	Stilled.Reset();
}

void UAedirHairPhysicsCulling::ThinOne(UGroomComponent* Hair) const
{
	const float ShareLeast = FMath::Clamp(static_cast<float>(HairNpcStrandShareMinMax.X), 0.f, 1.f);
	const float ShareMost = FMath::Clamp(static_cast<float>(HairNpcStrandShareMinMax.Y), ShareLeast, 1.f);
	const float SizeSmall = static_cast<float>(HairNpcScreenSizeMinMax.X);
	const float SizeLarge = FMath::Max(static_cast<float>(HairNpcScreenSizeMinMax.Y), SizeSmall + UE_KINDA_SMALL_NUMBER);
	const float Falloff = FMath::Max(HairNpcShareFalloff, 0.1f);
	// The engine adds this of its own to every groom thinned by size (0.1 unless changed): taken off again.
	static const IConsoleVariable* EngineBiasVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.HairStrands.AutoLOD.Bias"));
	const float EngineBias = EngineBiasVar ? EngineBiasVar->GetFloat() : 0.f;
	for (int32 Group = 0; Group < static_cast<int32>(Hair->GetGroupCount()); ++Group)
	{
		FHairGroupInstance* Instance = Hair->GetGroupInstance(Group);
		if (!Instance || !Instance->HairGroupPublicData)
		{
			continue;
		}
		TRefCountPtr<FHairGroupInstance> Held(Instance);
		ENQUEUE_RENDER_COMMAND(AedirHairNpcThin)([Held, ShareLeast, ShareMost, SizeSmall, SizeLarge, Falloff, EngineBias](FRHICommandListImmediate&)
		{
			// The engine draws its own size for the strands plus what is added here, so the difference gives the share wanted.
			FHairGroupPublicData& Data = *Held->HairGroupPublicData;
			const float Alpha = FMath::Clamp((Data.DebugScreenSize - SizeSmall) / (SizeLarge - SizeSmall), 0.f, 1.f);
			const float Share = FMath::Lerp(ShareLeast, ShareMost, FMath::Pow(Alpha, Falloff));
			Data.bAutoLOD = true;
			Data.AutoLODBias = FMath::Clamp(Share - Data.ContinuousLODScreenSize - EngineBias, -1.f, 1.f);
		});
	}
}

void UAedirHairPhysicsCulling::ThinOff(UGroomComponent* Hair)
{
	if (!Hair->GroomAsset)
	{
		return;
	}
	const bool bAuto = Hair->GroomAsset->GetLODMode() == EGroomLODMode::Auto;
	for (int32 Group = 0; Group < static_cast<int32>(Hair->GetGroupCount()); ++Group)
	{
		FHairGroupInstance* Instance = Hair->GetGroupInstance(Group);
		if (!Instance || !Instance->HairGroupPublicData)
		{
			continue;
		}
		const float Added = Hair->GroomAsset->GetAutoLODBias(Group);
		TRefCountPtr<FHairGroupInstance> Held(Instance);
		ENQUEUE_RENDER_COMMAND(AedirHairNpcThinOff)([Held, bAuto, Added](FRHICommandListImmediate&)
		{
			Held->HairGroupPublicData->bAutoLOD = bAuto;
			Held->HairGroupPublicData->AutoLODBias = Added;
		});
	}
}

void UAedirHairPhysicsCulling::ThinNpcHair()
{
	TSet<TWeakObjectPtr<UGroomComponent>> Now;
	if (CVarAedirHairNpcThin.GetValueOnGameThread() != 0)
	{
		TArray<AActor*> Actors;
		for (TActorIterator<AAedirCreature> It(GetWorld()); It; ++It)
		{
			if (It->IsPlayerControlled())
			{
				continue;
			}
			Actors.Reset();
			Actors.Add(*It);
			It->GetAttachedActors(Actors, false, true);
			for (AActor* Actor : Actors)
			{
				TInlineComponentArray<UGroomComponent*> Grooms(Actor);
				for (UGroomComponent* Hair : Grooms)
				{
					if (Hair && Hair->IsRegistered())
					{
						ThinOne(Hair);
						Now.Add(Hair);
					}
				}
			}
		}
	}
	// No longer an NPC's (cut off with the head, taken over by the player), or switched off: whole again.
	for (const TWeakObjectPtr<UGroomComponent>& Entry : Thinned)
	{
		UGroomComponent* Hair = Entry.Get();
		if (Hair && !Now.Contains(Entry))
		{
			ThinOff(Hair);
		}
	}
	Thinned = MoveTemp(Now);
}

void UAedirHairPhysicsCulling::Sort()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	ThinNpcHair();
	if (CVarAedirHairPhysicsCull.GetValueOnGameThread() == 0)
	{
		RestoreAll();
		return;
	}
	const APlayerController* Controller = World->GetFirstPlayerController();
	if (!Controller || !Controller->PlayerCameraManager)
	{
		return;
	}
	const FVector Eye = Controller->PlayerCameraManager->GetCameraLocation();
	const float NearSquared = FMath::Square(HairPhysicsOffDistanceMinMax.X);
	const float FarSquared = FMath::Square(FMath::Max(HairPhysicsOffDistanceMinMax.X, HairPhysicsOffDistanceMinMax.Y));
	const bool bLog = CVarAedirHairPhysicsCullLog.GetValueOnGameThread() != 0;

	for (auto It = Stilled.CreateIterator(); It; ++It)
	{
		// Gone, or started again by someone else: no longer this one's to start.
		if (!It->IsValid() || (*It)->SimulationSettings.SolverSettings.bEnableSimulation)
		{
			It.RemoveCurrent();
		}
	}

	// The place of each NPC near and in sight, nearest first.
	TMap<const AAedirCreature*, int32> Places;
	if (CVarAedirHairNpcCount.GetValueOnGameThread() != 0)
	{
		TArray<TPair<float, const AAedirCreature*>> Near;
		for (TActorIterator<AAedirCreature> It(World); It; ++It)
		{
			const USkeletalMeshComponent* BodyMesh = It->GetMesh();
			if (!It->IsPlayerControlled() && BodyMesh && BodyMesh->WasRecentlyRendered(HairPhysicsUnseenSeconds))
			{
				const float Squared = FVector::DistSquared(BodyMesh->GetComponentLocation(), Eye);
				if (Squared <= FarSquared)
				{
					Near.Emplace(Squared, *It);
				}
			}
		}
		Near.Sort([](const TPair<float, const AAedirCreature*>& A, const TPair<float, const AAedirCreature*>& B) { return A.Key < B.Key; });
		for (int32 Index = 0; Index < Near.Num(); ++Index)
		{
			Places.Add(Near[Index].Value, Index);
		}
	}
	const int32 KeepCount = FMath::Max(HairSimNpcCountMinMax.X, 0);
	const int32 StopCount = FMath::Max(HairSimNpcCountMinMax.Y, KeepCount);

	TArray<AActor*> Actors;
	for (TActorIterator<AAedirCreature> It(World); It; ++It)
	{
		AAedirCreature* Body = *It;
		if (Body->IsPlayerControlled())
		{
			continue;
		}
		const int32* Place = Places.Find(Body);
		const USceneComponent* Root = Body->GetMesh() ? static_cast<const USceneComponent*>(Body->GetMesh()) : Body->GetRootComponent();
		const float DistanceSquared = Root ? FVector::DistSquared(Root->GetComponentLocation(), Eye) : 0.f;
		Actors.Reset();
		Actors.Add(Body);
		Body->GetAttachedActors(Actors, false, true);
		for (AActor* Actor : Actors)
		{
			TInlineComponentArray<UGroomComponent*> Grooms(Actor);
			for (UGroomComponent* Hair : Grooms)
			{
				if (!Hair || !Hair->SimulationSettings.bOverrideSettings)
				{
					continue;
				}
				const bool bStilled = Stilled.Contains(Hair);
				const bool bUnseen = !Hair->WasRecentlyRendered(HairPhysicsUnseenSeconds);
				// Still beyond the far end; swinging again only nearer than the near end, so the edge does not flicker.
				// Too far back among many: stops past StopCount, swings again only within KeepCount.
				const bool bCrowded = Place && *Place >= (bStilled ? KeepCount : StopCount);
				const bool bStill = bUnseen || bCrowded || DistanceSquared > (bStilled ? NearSquared : FarSquared);
				if (bStill && !bStilled && Hair->SimulationSettings.SolverSettings.bEnableSimulation)
				{
					Hair->SetEnableSimulation(false);
					Stilled.Add(Hair);
					UE_CLOG(bLog, LogAedir, Display, TEXT("[HairPhysicsCull] %s's %s hangs still: %.1f m off%s"), *Body->GetName(), *GetNameSafe(Hair->GroomAsset), FMath::Sqrt(DistanceSquared) / 100.f, bUnseen ? TEXT(", unseen") : bCrowded ? TEXT(", too many nearer") : TEXT(""));
				}
				else if (!bStill && bStilled)
				{
					HairPhysicsWake(Hair);
					Stilled.Remove(Hair);
					UE_CLOG(bLog, LogAedir, Display, TEXT("[HairPhysicsCull] %s's %s swings again: %.1f m off"), *Body->GetName(), *GetNameSafe(Hair->GroomAsset), FMath::Sqrt(DistanceSquared) / 100.f);
				}
			}
		}
	}
}
