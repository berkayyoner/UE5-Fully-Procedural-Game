#include "Aedir.h"

#include "ChaosCloth/ChaosClothConfig.h"
#include "Creature/AedirCreature.h"
#include "Items/AedirItemActor.h"
#include "Items/AedirCatalogItem.h"
#include "Items/AedirItemCatalog.h"
#include "ClothingAsset.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/LocalLightComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "MaterialShared.h"
#include "Containers/Ticker.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "HAL/IConsoleManager.h"
#include "Algo/Count.h"
#include "Misc/Crc.h"
#if WITH_EDITORONLY_DATA
#include "Rendering/SkeletalMeshLODModel.h"
#include "Rendering/SkeletalMeshModel.h"
#endif
#include "UObject/UObjectIterator.h"

// Counts of what costs a frame, for measuring where the time goes: the cloth simulated in the world, and the instanced
// meshes whose instances change from frame to frame (each change sends the whole component to the renderer again).
namespace
{
	FVector CensusEye(UWorld* World)
	{
		const APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
		return Controller && Controller->PlayerCameraManager ? Controller->PlayerCameraManager->GetCameraLocation() : FVector::ZeroVector;
	}

	// aedir.ClothCensus: every skeletal mesh in the world that carries cloth, with how far it is from the camera,
	// whether it was drawn lately, whether its cloth is switched off or held, and how many points its cloth has and how
	// often the solver goes over them; then the totals of the cloth that is simulated.
	FAutoConsoleCommandWithWorldAndArgs CmdAedirClothCensus(TEXT("aedir.ClothCensus"), TEXT("Lists every cloth in the world: owner, distance, drawn lately, points, iterations and substeps; then the totals."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (!World)
			{
				return;
			}
			const FVector Eye = CensusEye(World);
			int32 Simulated = 0, Drawn = 0, Points = 0, DrawnPoints = 0;
			double Work = 0.0, DrawnWork = 0.0;
			for (TObjectIterator<USkeletalMeshComponent> It; It; ++It)
			{
				USkeletalMeshComponent* Mesh = *It;
				const USkeletalMesh* Model = Mesh && Mesh->GetWorld() == World ? Mesh->GetSkeletalMeshAsset() : nullptr;
				if (!Model || Model->GetMeshClothingAssets().IsEmpty() || !Mesh->IsRegistered())
				{
					continue;
				}
				int32 MeshPoints = 0, Iterations = 1, Substeps = 1;
				for (const UClothingAssetBase* Base : Model->GetMeshClothingAssets())
				{
					const UClothingAssetCommon* Cloth = Cast<UClothingAssetCommon>(Base);
					if (!Cloth || Cloth->LodData.IsEmpty())
					{
						continue;
					}
					MeshPoints += Cloth->LodData[0].PhysicalMeshData.Vertices.Num();
					for (const TPair<FName, TObjectPtr<UClothConfigBase>>& Config : Cloth->ClothConfigs)
					{
						if (const UChaosClothSharedSimConfig* Shared = Cast<UChaosClothSharedSimConfig>(Config.Value))
						{
							Iterations = FMath::Max(Iterations, Shared->IterationCount);
							Substeps = FMath::Max(Substeps, Shared->SubdivisionCount);
						}
					}
				}
				const bool bLive = Mesh->GetClothingSimulation() && !Mesh->bDisableClothSimulation && !Mesh->IsClothingSimulationSuspended();
				const bool bDrawn = Mesh->WasRecentlyRendered(0.2f);
				const double MeshWork = double(MeshPoints) * Iterations * Substeps;
				UE_LOG(LogAedir, Display, TEXT("[ClothCensus] %s %s (%s): %.0f m away, drawn %d, visible %d, live %d (disabled %d, suspended %d), tick option %d, %d points x %d iterations x %d substeps"),
					*GetNameSafe(Mesh->GetOwner()), *Mesh->GetName(), *Model->GetName(), FVector::Dist(Mesh->GetComponentLocation(), Eye) / 100.0, bDrawn ? 1 : 0, Mesh->IsVisible() ? 1 : 0,
					bLive ? 1 : 0, Mesh->bDisableClothSimulation ? 1 : 0, Mesh->IsClothingSimulationSuspended() ? 1 : 0, (int32)Mesh->VisibilityBasedAnimTickOption, MeshPoints, Iterations, Substeps);
				if (bLive)
				{
					++Simulated;
					Points += MeshPoints;
					Work += MeshWork;
					if (bDrawn)
					{
						++Drawn;
						DrawnPoints += MeshPoints;
						DrawnWork += MeshWork;
					}
				}
			}
			UE_LOG(LogAedir, Display, TEXT("[ClothCensus] %d cloths simulated, %d points, %.0fk point-passes a step; of them drawn lately %d, %d points, %.0fk point-passes"),
				Simulated, Points, Work / 1000.0, Drawn, DrawnPoints, DrawnWork / 1000.0);
		}));

	// aedir.ChangeCensus [frames]: watches every instanced mesh in the world for this many frames (60 by default) and
	// lists those whose instances changed, how many of the frames they changed in, and how many instances they hold.
	FAutoConsoleCommandWithWorldAndArgs CmdAedirChangeCensus(TEXT("aedir.ChangeCensus"), TEXT("Lists the instanced meshes whose instances change from frame to frame: [frames, 60 by default]."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (!World)
			{
				return;
			}
			struct FWatch
			{
				TWeakObjectPtr<UInstancedStaticMeshComponent> Mesh;
				uint32 Last = 0;
				int32 Changed = 0;
			};
			struct FCensus
			{
				TWeakObjectPtr<UWorld> World;
				TArray<FWatch> Watched;
				int32 FramesLeft = 0;
				int32 Frames = 0;
			};
			const TSharedRef<FCensus> Census = MakeShared<FCensus>();
			Census->World = World;
			Census->Frames = Args.Num() > 0 ? FMath::Max(FCString::Atoi(*Args[0]), 2) : 60;
			Census->FramesLeft = Census->Frames;
			const auto Sum = [](const UInstancedStaticMeshComponent* Mesh)
			{
				const uint32 Count = (uint32)Mesh->PerInstanceSMData.Num();
				return Mesh->PerInstanceSMData.IsEmpty() ? Count : FCrc::MemCrc32(Mesh->PerInstanceSMData.GetData(), Mesh->PerInstanceSMData.Num() * Mesh->PerInstanceSMData.GetTypeSize(), Count);
			};
			for (TObjectIterator<UInstancedStaticMeshComponent> It; It; ++It)
			{
				if (It->GetWorld() == World && It->IsRegistered())
				{
					Census->Watched.Add({ *It, Sum(*It), 0 });
				}
			}
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Census, Sum](float)
			{
				for (FWatch& Watch : Census->Watched)
				{
					if (const UInstancedStaticMeshComponent* Mesh = Watch.Mesh.Get())
					{
						const uint32 Now = Sum(Mesh);
						Watch.Changed += Now != Watch.Last ? 1 : 0;
						Watch.Last = Now;
					}
				}
				if (--Census->FramesLeft > 0 && Census->World.IsValid())
				{
					return true;
				}
				int32 Moving = 0;
				Census->Watched.Sort([](const FWatch& A, const FWatch& B) { return A.Changed > B.Changed; });
				for (const FWatch& Watch : Census->Watched)
				{
					const UInstancedStaticMeshComponent* Mesh = Watch.Mesh.Get();
					if (Mesh && Watch.Changed > 0)
					{
						++Moving;
						UE_LOG(LogAedir, Display, TEXT("[ChangeCensus] %s %s (%s): changed in %d of %d frames, %d instances, visible %d"), *GetNameSafe(Mesh->GetOwner()), *Mesh->GetName(),
							*GetNameSafe(Mesh->GetStaticMesh()), Watch.Changed, Census->Frames, Mesh->GetInstanceCount(), Mesh->IsVisible() ? 1 : 0);
					}
				}
				UE_LOG(LogAedir, Display, TEXT("[ChangeCensus] %d of %d instanced meshes changed in %d frames"), Moving, Census->Watched.Num(), Census->Frames);
				return false;
			}));
		}));
	// aedir.ClothHold <model name part> <1|0>: holds (1) or lets go (0) the cloth of every skeletal mesh whose model's name
	// has the part in it, to measure what that cloth costs; held cloth keeps its last shape and is not simulated.
	FAutoConsoleCommandWithWorldAndArgs CmdAedirClothHold(TEXT("aedir.ClothHold"), TEXT("Holds (1) or lets go (0) the cloth of the models whose name has the given part: <part> <1|0>."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (!World || Args.Num() < 2)
			{
				return;
			}
			const bool bHold = FCString::Atoi(*Args[1]) != 0;
			int32 Count = 0;
			for (TObjectIterator<USkeletalMeshComponent> It; It; ++It)
			{
				USkeletalMeshComponent* Mesh = *It;
				if (Mesh->GetWorld() != World || !Mesh->GetSkeletalMeshAsset() || Mesh->GetSkeletalMeshAsset()->GetMeshClothingAssets().IsEmpty()
					|| !Mesh->GetSkeletalMeshAsset()->GetName().Contains(Args[0]))
				{
					continue;
				}
				if (bHold)
				{
					Mesh->SuspendClothingSimulation();
				}
				else
				{
					Mesh->ResumeClothingSimulation();
				}
				++Count;
			}
			UE_LOG(LogAedir, Display, TEXT("[ClothHold] %s the cloth of %d meshes of %s"), bHold ? TEXT("held") : TEXT("let go"), Count, *Args[0]);
		}));
	// aedir.MeshOverlaps [1|0]: without a value, counts the bodies and things whose meshes look for overlaps and lists every
	// overlap event anything in the world listens for; with one, sets whether those meshes look for overlaps, to measure it.
	FAutoConsoleCommandWithWorldAndArgs CmdAedirMeshOverlaps(TEXT("aedir.MeshOverlaps"), TEXT("Counts the body and thing meshes that look for overlaps and lists every bound overlap event; [1|0] sets it on those meshes."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (!World)
			{
				return;
			}
			int32 Meshes = 0;
			int32 Looking = 0;
			int32 Listened = 0;
			for (TActorIterator<AActor> It(World); It; ++It)
			{
				AActor* Actor = *It;
				if (Actor->OnActorBeginOverlap.IsBound() || Actor->OnActorEndOverlap.IsBound())
				{
					++Listened;
					UE_LOG(LogAedir, Display, TEXT("[MeshOverlaps] %s listens for its own overlaps"), *Actor->GetName());
				}
				TInlineComponentArray<UPrimitiveComponent*> Parts(Actor);
				for (UPrimitiveComponent* Part : Parts)
				{
					if (Part->OnComponentBeginOverlap.IsBound() || Part->OnComponentEndOverlap.IsBound())
					{
						++Listened;
						// What it overlaps now, and how many of those simulate physics (the only ones the character
						// movement's touch push acts on).
						TArray<UPrimitiveComponent*> Touching;
						Part->GetOverlappingComponents(Touching);
						FString Names;
						int32 Simulating = 0;
						for (const UPrimitiveComponent* Other : Touching)
						{
							Simulating += Other->IsAnySimulatingPhysics() ? 1 : 0;
							Names += FString::Printf(TEXT(" %s.%s%s"), *GetNameSafe(Other->GetOwner()), *Other->GetName(), Other->IsAnySimulatingPhysics() ? TEXT("(simulating)") : TEXT(""));
						}
						UE_LOG(LogAedir, Display, TEXT("[MeshOverlaps] %s %s (%s) has overlap events bound; it overlaps %d, %d simulating:%s"), *Actor->GetName(), *Part->GetName(),
							Part->GetGenerateOverlapEvents() ? TEXT("looking") : TEXT("not looking"), Touching.Num(), Simulating, *Names);
					}
				}
				UPrimitiveComponent* Mesh = nullptr;
				if (AAedirCreature* Body = Cast<AAedirCreature>(Actor))
				{
					Mesh = Body->GetMesh();
				}
				else if (AAedirItemActor* Item = Cast<AAedirItemActor>(Actor))
				{
					Mesh = Item->Mesh;
				}
				if (!Mesh)
				{
					continue;
				}
				if (Args.Num() > 0)
				{
					Mesh->SetGenerateOverlapEvents(FCString::Atoi(*Args[0]) != 0);
				}
				++Meshes;
				Looking += Mesh->GetGenerateOverlapEvents() ? 1 : 0;
			}
			UE_LOG(LogAedir, Display, TEXT("[MeshOverlaps] %d of %d body and thing meshes look for overlaps; %d overlap events are listened for"), Looking, Meshes, Listened);
		}));
	// aedir.BiteCensus: makes every weapon of the catalog for a moment, out of the way, and tells which of them would bite into
	// wood and be caught there (an axe's bit on a haft) and which stop on it or spring back.
	FAutoConsoleCommandWithWorldAndArgs CmdAedirBiteCensus(TEXT("aedir.BiteCensus"), TEXT("Lists every catalog weapon with whether its edge bites into wood and is caught there."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (!World)
			{
				return;
			}
			int32 Biting = 0;
			int32 Weapons = 0;
			for (const FAedirItemDef& Def : UAedirItemCatalog::GetAll())
			{
				if (Def.ItemClass != EAedirItemClass::Weapon)
				{
					continue;
				}
				AAedirCatalogItem* Item = AAedirCatalogItem::SpawnCatalogItem(World, Def.Id, FTransform(FVector(0.f, 0.f, 200000.f + 500.f * Weapons)));
				if (!Item)
				{
					continue;
				}
				++Weapons;
				const bool bBites = Item->GetDamageType() == EAedirDamageType::Slash && Item->IsHafted();
				Biting += bBites ? 1 : 0;
				UE_LOG(LogAedir, Display, TEXT("[BiteCensus] %s: %s, %s, %s"), *Def.Id.ToString(), *UEnum::GetValueAsString(Item->GetDamageType()),
					Item->IsHafted() ? TEXT("hafted") : TEXT("not hafted"), bBites ? TEXT("BITES into wood") : TEXT("stops or springs back"));
				Item->Destroy();
			}
			UE_LOG(LogAedir, Display, TEXT("[BiteCensus] %d of %d weapons bite into wood"), Biting, Weapons);
		}));

	// aedir.ClothWatch <1|2|0>: every frame, the cloth of the nearest other body (its braies' cord, its shirt and the rest):
	// where its points lie on average in that body's pelvis frame, and how far that moved since the frame before. Logged
	// when it is stilled or woken, when it moves more than a centimetre in one frame, and twice a second; so a jump as the
	// cloth wakes (a pop) shows against how it moves otherwise. With 2 every frame is logged, with where the pelvis is in the
	// world and where the simulation's own space is, to tell the cloth's own shaking from the body's.
	FTSTicker::FDelegateHandle ClothWatchHandle;
	FAutoConsoleCommandWithWorldAndArgs CmdAedirClothWatch(TEXT("aedir.ClothWatch"), TEXT("Logs how the nearest other body's cloth moves each frame, and any jump as it wakes: <1|0>."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			FTSTicker::GetCoreTicker().RemoveTicker(ClothWatchHandle);
			ClothWatchHandle.Reset();
			if (!World || (Args.IsValidIndex(0) && Args[0] == TEXT("0")))
			{
				return;
			}
			struct FWatched
			{
				FVector Last = FVector::ZeroVector;
				bool bHad = false;
				bool bStill = false;
			};
			TSharedRef<TMap<FString, FWatched>> Watched = MakeShared<TMap<FString, FWatched>>();
			TSharedRef<double> LastSummary = MakeShared<double>(0.0);
			TWeakObjectPtr<UWorld> WeakWorld = World;
			const bool bEveryFrame = Args.IsValidIndex(0) && Args[0] == TEXT("2");
			ClothWatchHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakWorld, Watched, LastSummary, bEveryFrame](float)
			{
				UWorld* In = WeakWorld.Get();
				const APlayerController* Controller = In ? In->GetFirstPlayerController() : nullptr;
				const APawn* Player = Controller ? Controller->GetPawn() : nullptr;
				if (!Player)
				{
					return In != nullptr;
				}
				const AAedirCreature* Nearest = nullptr;
				for (TActorIterator<AAedirCreature> It(In); It; ++It)
				{
					if (*It != Player && (!Nearest || FVector::DistSquared(It->GetActorLocation(), Player->GetActorLocation()) < FVector::DistSquared(Nearest->GetActorLocation(), Player->GetActorLocation())))
					{
						Nearest = *It;
					}
				}
				if (!Nearest || !Nearest->GetMesh())
				{
					return true;
				}
				const double Now = In->GetTimeSeconds();
				const bool bSummary = Now - *LastSummary > 0.5;
				*LastSummary = bSummary ? Now : *LastSummary;
				const FTransform Pelvis = Nearest->GetMesh()->GetSocketTransform(TEXT("pelvis"));
				const float Distance = FVector::Dist(Nearest->GetActorLocation(), Controller->PlayerCameraManager ? Controller->PlayerCameraManager->GetCameraLocation() : Player->GetActorLocation()) / 100.f;
				TArray<AActor*> Actors = { const_cast<AAedirCreature*>(Nearest) };
				Nearest->GetAttachedActors(Actors, false, true);
				for (AActor* Actor : Actors)
				{
					TInlineComponentArray<USkeletalMeshComponent*> Meshes(Actor);
					for (USkeletalMeshComponent* Mesh : Meshes)
					{
						if (!Mesh || !Mesh->GetSkeletalMeshAsset() || Mesh->GetSkeletalMeshAsset()->GetMeshClothingAssets().IsEmpty())
						{
							continue;
						}
						FVector Mean = FVector::ZeroVector;
						int32 Points = 0;
						FVector SimSpace = FVector::ZeroVector;
						for (const TPair<int32, FClothSimulData>& Entry : Mesh->GetCurrentClothingData_GameThread())
						{
							SimSpace = Entry.Value.Transform.GetLocation();
							for (const FVector3f& At : Entry.Value.Positions)
							{
								Mean += Pelvis.InverseTransformPosition(Entry.Value.Transform.TransformPosition(FVector(At)));
								++Points;
							}
						}
						if (Points == 0)
						{
							continue;
						}
						Mean /= Points;
						const FString Key = FString::Printf(TEXT("%s %s"), *Nearest->GetName(), *Mesh->GetSkeletalMeshAsset()->GetName());
						FWatched& Of = Watched->FindOrAdd(Key);
						const float Step = Of.bHad ? FVector::Dist(Mean, Of.Last) : 0.f;
						const bool bStill = Mesh->IsClothingSimulationSuspended();
						if (bEveryFrame)
						{
							UE_LOG(LogAedir, Display, TEXT("[ClothWatch] frame %llu t %.3f %s: middle %s moved %.2f cm, pelvis %s, simulation space %s"), GFrameCounter, Now, *Key,
								*Mean.ToCompactString(), Step, *Pelvis.GetLocation().ToCompactString(), *SimSpace.ToCompactString());
						}
						else if (bSummary || Step > 1.f || bStill != Of.bStill)
						{
							UE_LOG(LogAedir, Display, TEXT("[ClothWatch] t %.2f %s %.1f m: %s, %d points, middle %s, moved %.2f cm since the last frame%s"), Now, *Key, Distance,
								bStill ? TEXT("still") : TEXT("moving"), Points, *Mean.ToCompactString(), Step, bStill != Of.bStill ? (bStill ? TEXT(" (stilled)") : TEXT(" (woken)")) : TEXT(""));
						}
						Of.Last = Mean;
						Of.bHad = true;
						Of.bStill = bStill;
					}
				}
				return true;
			}));
		}));

	// aedir.ShadowCensus [small cm] [far m]: every mesh in the world that casts a moving-light shadow, grouped by its model:
	// how many components and instances, Nanite or not, whether its material sways (world position offset), how its
	// shadow cache is invalidated and how far the sway stays on, its size and nearest distance; and how many of them are
	// smaller than [small, 30 cm] across and farther than [far, 30 m], too small to be seen in shadow there.
	FAutoConsoleCommandWithWorldAndArgs CmdAedirShadowCensus(TEXT("aedir.ShadowCensus"), TEXT("Lists what casts shadows, grouped by model: count, instances, Nanite, sway, cache invalidation, size, distance: [small cm] [far m]."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (!World)
			{
				return;
			}
			const float SmallCm = Args.Num() > 0 ? FCString::Atof(*Args[0]) : 30.f;
			const float FarCm = (Args.Num() > 1 ? FCString::Atof(*Args[1]) : 30.f) * 100.f;
			const FVector Eye = CensusEye(World);
			struct FGroup { int32 Components = 0; int64 Instances = 0; int64 SmallFar = 0; bool bNanite = false; bool bSway = false; bool bMovable = false; int32 Behaviour = 0; float SwayOffCm = 0.f; float MinRadius = BIG_NUMBER; float MaxRadius = 0.f; float Nearest = BIG_NUMBER; FString Kind; };
			TMap<FString, FGroup> Groups;
			for (TObjectIterator<UPrimitiveComponent> It; It; ++It)
			{
				UPrimitiveComponent* Prim = *It;
				if (!Prim || Prim->GetWorld() != World || !Prim->IsRegistered() || !Prim->IsVisible() || !Prim->CastShadow || !Prim->bCastDynamicShadow || (Prim->GetOwner() && Prim->GetOwner()->IsHidden()))
				{
					continue;
				}
				FString Key = Prim->GetClass()->GetName();
				bool bNanite = false;
				if (const UStaticMeshComponent* Static = Cast<UStaticMeshComponent>(Prim))
				{
					if (const UStaticMesh* Model = Static->GetStaticMesh())
					{
						Key = Model->GetName();
						bNanite = Model->HasValidNaniteData();
					}
				}
				else if (const USkeletalMeshComponent* Skinned = Cast<USkeletalMeshComponent>(Prim))
				{
					Key = GetNameSafe(Skinned->GetSkeletalMeshAsset());
				}
				bool bSway = false;
				for (int32 Slot = 0; Slot < Prim->GetNumMaterials(); ++Slot)
				{
					if (const UMaterialInterface* Material = Prim->GetMaterial(Slot))
					{
						bSway |= Material->GetRelevance_Concurrent(GMaxRHIShaderPlatform).bUsesWorldPositionOffset;
					}
				}
				FGroup& Group = Groups.FindOrAdd(Key);
				Group.Kind = Prim->GetClass()->GetName();
				Group.bNanite |= bNanite;
				const UStaticMeshComponent* AsStatic = Cast<UStaticMeshComponent>(Prim);
				Group.bSway |= bSway && (!AsStatic || AsStatic->bEvaluateWorldPositionOffset);
				Group.bMovable |= Prim->Mobility == EComponentMobility::Movable;
				Group.Behaviour = (int32)Prim->ShadowCacheInvalidationBehavior;
				Group.SwayOffCm = AsStatic ? AsStatic->GetWorldPositionOffsetDisableDistance() : 0.f;
				++Group.Components;
				const UInstancedStaticMeshComponent* Instanced = Cast<UInstancedStaticMeshComponent>(Prim);
				const int32 Count = Instanced ? Instanced->GetInstanceCount() : 1;
				Group.Instances += Count;
				for (int32 Index = 0; Index < Count; ++Index)
				{
					FVector Where = Prim->Bounds.Origin;
					float Radius = Prim->Bounds.SphereRadius;
					if (Instanced)
					{
						FTransform Transform;
						Instanced->GetInstanceTransform(Index, Transform, true);
						Where = Transform.GetLocation();
						Radius = Instanced->GetStaticMesh() ? Instanced->GetStaticMesh()->GetBounds().SphereRadius * Transform.GetMaximumAxisScale() : Radius;
					}
					const float Distance = FVector::Dist(Where, Eye);
					Group.MinRadius = FMath::Min(Group.MinRadius, Radius);
					Group.MaxRadius = FMath::Max(Group.MaxRadius, Radius);
					Group.Nearest = FMath::Min(Group.Nearest, Distance);
					Group.SmallFar += (Radius * 2.f < SmallCm && Distance > FarCm) ? 1 : 0;
				}
			}
			TArray<TPair<FString, FGroup>> Sorted;
			for (const TPair<FString, FGroup>& Each : Groups)
			{
				Sorted.Add(Each);
			}
			Sorted.Sort([](const TPair<FString, FGroup>& A, const TPair<FString, FGroup>& B) { return A.Value.Instances > B.Value.Instances; });
			int64 Total = 0, TotalSmallFar = 0, SwayInstances = 0;
			for (const TPair<FString, FGroup>& Each : Sorted)
			{
				const FGroup& G = Each.Value;
				Total += G.Instances;
				TotalSmallFar += G.SmallFar;
				SwayInstances += G.bSway ? G.Instances : 0;
				UE_LOG(LogAedir, Display, TEXT("[ShadowCensus] %-36s %-28s comps %4d inst %7lld nanite %d sway %d movable %d cache %d sway-off %.0f m size %.0f-%.0f cm nearest %.0f m small-far %lld"),
					*Each.Key.Left(36), *G.Kind.Left(28), G.Components, G.Instances, G.bNanite ? 1 : 0, G.bSway ? 1 : 0, G.bMovable ? 1 : 0, G.Behaviour, G.SwayOffCm / 100.f,
					G.MinRadius * 2.f, G.MaxRadius * 2.f, G.Nearest / 100.f, G.SmallFar);
			}
			// The lights other than the sun that cast shadows: each is a shadow map of its own, six faces for a point light.
			for (TObjectIterator<ULocalLightComponent> It; It; ++It)
			{
				const ULocalLightComponent* Light = *It;
				if (Light && Light->GetWorld() == World && Light->IsRegistered() && Light->IsVisible() && Light->CastShadows && Light->Intensity > 0.f)
				{
					UE_LOG(LogAedir, Display, TEXT("[ShadowCensus] light %s %s (%s): radius %.0f m, %.0f m away, intensity %.1f, movable %d"), *GetNameSafe(Light->GetOwner()), *Light->GetName(),
						*Light->GetClass()->GetName(), Light->AttenuationRadius / 100.f, FVector::Dist(Light->GetComponentLocation(), Eye) / 100.f, Light->Intensity, Light->Mobility == EComponentMobility::Movable ? 1 : 0);
				}
			}
			UE_LOG(LogAedir, Display, TEXT("[ShadowCensus] %d models, %lld casting instances, %lld of them swaying, %lld smaller than %.0f cm and farther than %.0f m"),
				Sorted.Num(), Total, SwayInstances, TotalSmallFar, SmallCm, FarCm / 100.f);
		}));

#if WITH_EDITORONLY_DATA
	// Where each point of a skinned model is in the pose its leader holds now, in the component's frame: its rest point
	// moved by its bones (found by name in the leader) as the skin is.
	void CensusSkinned(const USkeletalMesh* Model, const USkeletalMeshComponent* Leader, TArray<FVector>& OutPoints, TArray<FVector>& OutNormals, TArray<FVector>& OutRest, TArray<int32>& OutBone, const TFunctionRef<bool(const FSkelMeshSection&)>& Keep)
	{
		const FReferenceSkeleton& Bones = Model->GetRefSkeleton();
		TArray<FMatrix> Moves;
		Moves.SetNum(Bones.GetNum());
		TArray<FTransform> Rest;
		Rest.SetNum(Bones.GetNum());
		const TArray<FTransform>& Pose = Leader->GetComponentSpaceTransforms();
		for (int32 Bone = 0; Bone < Bones.GetNum(); ++Bone)
		{
			const int32 Parent = Bones.GetParentIndex(Bone);
			Rest[Bone] = Parent == INDEX_NONE ? Bones.GetRefBonePose()[Bone] : Bones.GetRefBonePose()[Bone] * Rest[Parent];
			const int32 InLeader = Leader->GetBoneIndex(Bones.GetBoneName(Bone));
			const FTransform Now = Pose.IsValidIndex(InLeader) ? Pose[InLeader] : Rest[Bone];
			Moves[Bone] = (Rest[Bone].Inverse() * Now).ToMatrixWithScale();
		}
		for (const FSkelMeshSection& Section : Model->GetImportedModel()->LODModels[0].Sections)
		{
			if (!Keep(Section))
			{
				continue;
			}
			for (const FSoftSkinVertex& Vertex : Section.SoftVertices)
			{
				FMatrix Blend(ForceInitToZero);
				float Total = 0.f;
				int32 Heaviest = INDEX_NONE;
				float HeaviestWeight = 0.f;
				for (int32 Influence = 0; Influence < MAX_TOTAL_INFLUENCES; ++Influence)
				{
					const float Weight = Vertex.InfluenceWeights[Influence];
					if (Weight <= 0.f)
					{
						continue;
					}
					const int32 Bone = Section.BoneMap[Vertex.InfluenceBones[Influence]];
					Blend += Moves[Bone] * Weight;
					Total += Weight;
					if (Weight > HeaviestWeight)
					{
						HeaviestWeight = Weight;
						Heaviest = Bone;
					}
				}
				if (Total <= 0.f)
				{
					continue;
				}
				Blend *= 1.f / Total;
				const FVector RestPoint(Vertex.Position);
				OutRest.Add(RestPoint);
				OutPoints.Add(Blend.TransformPosition(RestPoint));
				OutNormals.Add(Blend.TransformVector(FVector(Vertex.TangentZ)).GetSafeNormal());
				OutBone.Add(Heaviest);
			}
		}
	}

	// aedir.BraiesGap: how far the player's braies stand off the skin in the pose the body holds now, at the seat (behind
	// and in front) and down the legs to the hem: each of the cloth's points against the nearest point of the skin, along
	// that skin's way out. The band at the top and the bow are left out.
	FAutoConsoleCommandWithWorldAndArgs CmdAedirBraiesGap(TEXT("aedir.BraiesGap"), TEXT("Logs how far the player's braies stand off the skin now: the seat behind and in front, the legs and the hems [label]."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
			const AAedirCreature* Body = Controller ? Cast<AAedirCreature>(Controller->GetPawn()) : nullptr;
			if (!Body || !Body->Braies || !Body->Braies->GetSkeletalMeshAsset() || !Body->GetMesh() || !Body->GetMesh()->GetSkeletalMeshAsset())
			{
				UE_LOG(LogAedir, Display, TEXT("[BraiesGap] no player wearing braies"));
				return;
			}
			const USkeletalMesh* Cloth = Body->Braies->GetSkeletalMeshAsset();
			const USkeletalMesh* Skin = Body->GetMesh()->GetSkeletalMeshAsset();
			TArray<FVector> ClothPoints, ClothNormals, ClothRest, SkinPoints, SkinNormals, SkinRest;
			TArray<int32> ClothBone, SkinBone;
			const TArray<FSkeletalMaterial>& Slots = Cloth->GetMaterials();
			CensusSkinned(Cloth, Body->GetMesh(), ClothPoints, ClothNormals, ClothRest, ClothBone, [&Slots](const FSkelMeshSection& Section)
			{
				return Slots.IsValidIndex(Section.MaterialIndex) && !Slots[Section.MaterialIndex].MaterialSlotName.ToString().Contains(TEXT("Cord"));
			});
			CensusSkinned(Skin, Body->GetMesh(), SkinPoints, SkinNormals, SkinRest, SkinBone, [](const FSkelMeshSection&) { return true; });
			const FReferenceSkeleton& SkinBones = Skin->GetRefSkeleton();
			const int32 Pelvis = SkinBones.FindBoneIndex(TEXT("pelvis"));
			if (Pelvis == INDEX_NONE || ClothRest.IsEmpty())
			{
				return;
			}
			// The rest pelvis: the band is above it, the seat round it and the legs below the crotch.
			FTransform PelvisRest = FTransform::Identity;
			for (int32 Bone = Pelvis; Bone != INDEX_NONE; Bone = SkinBones.GetParentIndex(Bone))
			{
				PelvisRest = PelvisRest * SkinBones.GetRefBonePose()[Bone];
			}
			const FVector PelvisAt = PelvisRest.GetLocation();
			float ClothTop = -UE_BIG_NUMBER;
			float ClothBottom = UE_BIG_NUMBER;
			for (const FVector& Point : ClothRest)
			{
				ClothTop = FMath::Max(ClothTop, static_cast<float>(Point.Z));
				ClothBottom = FMath::Min(ClothBottom, static_cast<float>(Point.Z));
			}
			// The skin in cells of 3 cm, near the cloth only.
			constexpr float Cell = 3.f;
			TMap<FIntVector, TArray<int32>> Cells;
			FBox Near(ForceInit);
			for (const FVector& Point : ClothPoints)
			{
				Near += Point;
			}
			Near = Near.ExpandBy(8.f);
			for (int32 Index = 0; Index < SkinPoints.Num(); ++Index)
			{
				if (Near.IsInside(SkinPoints[Index]))
				{
					Cells.FindOrAdd(FIntVector(FMath::FloorToInt(SkinPoints[Index].X / Cell), FMath::FloorToInt(SkinPoints[Index].Y / Cell), FMath::FloorToInt(SkinPoints[Index].Z / Cell))).Add(Index);
				}
			}
			// Front is the way the rest body faces: the toes are ahead of the heels.
			const int32 Ball = SkinBones.FindBoneIndex(TEXT("ball_l"));
			FTransform BallRest = FTransform::Identity;
			for (int32 Bone = Ball; Bone != INDEX_NONE; Bone = SkinBones.GetParentIndex(Bone))
			{
				BallRest = BallRest * SkinBones.GetRefBonePose()[Bone];
			}
			const float FrontSign = Ball != INDEX_NONE && BallRest.GetLocation().Y < PelvisAt.Y ? -1.f : 1.f;
			TArray<float> Gaps[4];
			const TCHAR* const Names[4] = { TEXT("seat behind"), TEXT("seat in front"), TEXT("legs"), TEXT("hems") };
			int32 Inside = 0;
			for (int32 Index = 0; Index < ClothPoints.Num(); ++Index)
			{
				const FVector& Rest = ClothRest[Index];
				// The band is not the cloth lying on the body.
				if (Rest.Z > ClothTop - 5.f)
				{
					continue;
				}
				const FIntVector At(FMath::FloorToInt(ClothPoints[Index].X / Cell), FMath::FloorToInt(ClothPoints[Index].Y / Cell), FMath::FloorToInt(ClothPoints[Index].Z / Cell));
				int32 Best = INDEX_NONE;
				double BestDistance = UE_BIG_NUMBER;
				for (int32 X = -2; X <= 2; ++X)
				{
					for (int32 Y = -2; Y <= 2; ++Y)
					{
						for (int32 Z = -2; Z <= 2; ++Z)
						{
							if (const TArray<int32>* InCell = Cells.Find(At + FIntVector(X, Y, Z)))
							{
								for (const int32 SkinIndex : *InCell)
								{
									const double Distance = FVector::DistSquared(SkinPoints[SkinIndex], ClothPoints[Index]);
									if (Distance < BestDistance)
									{
										BestDistance = Distance;
										Best = SkinIndex;
									}
								}
							}
						}
					}
				}
				// The cloth's own inside, facing the skin, is the lining under the cloth seen.
				if (Best == INDEX_NONE || FVector::DotProduct(ClothNormals[Index], SkinNormals[Best]) < 0.f)
				{
					continue;
				}
				const float Gap = FVector::DotProduct(ClothPoints[Index] - SkinPoints[Best], SkinNormals[Best]);
				Inside += Gap < 0.f ? 1 : 0;
				const bool bLeg = Rest.Z < PelvisAt.Z - 13.f;
				const int32 Part = bLeg ? (Rest.Z < ClothBottom + 3.f ? 3 : 2) : ((Rest.Y - PelvisAt.Y) * FrontSign < 0.f ? 0 : 1);
				Gaps[Part].Add(Gap);
			}
			const FString Label = Args.IsValidIndex(0) ? Args[0] : TEXT("now");
			for (int32 Part = 0; Part < 4; ++Part)
			{
				TArray<float>& Of = Gaps[Part];
				if (Of.IsEmpty())
				{
					continue;
				}
				Of.Sort();
				const auto At = [&Of](float Share) { return Of[FMath::Clamp(FMath::FloorToInt(Share * Of.Num()), 0, Of.Num() - 1)]; };
				const int32 Under = Algo::CountIf(Of, [](float Gap) { return Gap < 0.f; });
				UE_LOG(LogAedir, Display, TEXT("[BraiesGap] %s %s: %d points off the skin, middle %.1f, three in four under %.1f, nine in ten under %.1f, most %.1f cm; %d under the skin, deepest %.2f cm"),
					*Label, Names[Part], Of.Num(), At(0.5f), At(0.75f), At(0.9f), Of.Last(), Under, -Of[0]);
			}
			UE_LOG(LogAedir, Display, TEXT("[BraiesGap] %s: %d points under the skin"), *Label, Inside);
		}));

	// aedir.GarmentGap: how far each garment the player wears stands off the skin round the hips and the tops of the legs,
	// in bands of height from the pelvis: as cut and skinned (the model) and where its cloth simulation has it now, so a
	// skirt standing out is told apart as the model's or the simulation's. The braies are in it too, as cut.
	FAutoConsoleCommandWithWorldAndArgs CmdAedirGarmentGap(TEXT("aedir.GarmentGap"), TEXT("Logs how far each worn garment stands off the skin round the hips and thighs, as cut and as simulated now, in bands of height [label]."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
			const AAedirCreature* Body = Controller ? Cast<AAedirCreature>(Controller->GetPawn()) : nullptr;
			USkeletalMeshComponent* Leader = Body ? Body->GetMesh() : nullptr;
			if (!Leader || !Leader->GetSkeletalMeshAsset())
			{
				UE_LOG(LogAedir, Display, TEXT("[GarmentGap] no player"));
				return;
			}
			const FString Label = Args.IsValidIndex(0) ? Args[0] : TEXT("now");
			const FTransform ToWorld = Leader->GetComponentTransform();
			TArray<FVector> SkinPoints, SkinNormals, SkinRest;
			TArray<int32> SkinBone;
			CensusSkinned(Leader->GetSkeletalMeshAsset(), Leader, SkinPoints, SkinNormals, SkinRest, SkinBone, [](const FSkelMeshSection&) { return true; });
			const float PelvisZ = Leader->GetBoneLocation(TEXT("pelvis")).Z;
			constexpr float Cell = 4.f;
			TMap<FIntVector, TArray<FVector>> Cells;
			for (const FVector& Point : SkinPoints)
			{
				const FVector At = ToWorld.TransformPosition(Point);
				if (FMath::Abs(At.Z - PelvisZ) < 45.f)
				{
					Cells.FindOrAdd(FIntVector(FMath::FloorToInt(At.X / Cell), FMath::FloorToInt(At.Y / Cell), FMath::FloorToInt(At.Z / Cell))).Add(At);
				}
			}
			// The nearest skin within 12 cm; further off counts as 12.
			const auto Off = [&Cells](const FVector& At)
			{
				const FIntVector C(FMath::FloorToInt(At.X / Cell), FMath::FloorToInt(At.Y / Cell), FMath::FloorToInt(At.Z / Cell));
				double Best = 144.0;
				for (int32 X = -3; X <= 3; ++X)
				{
					for (int32 Y = -3; Y <= 3; ++Y)
					{
						for (int32 Z = -3; Z <= 3; ++Z)
						{
							if (const TArray<FVector>* In = Cells.Find(C + FIntVector(X, Y, Z)))
							{
								for (const FVector& Skin : *In)
								{
									Best = FMath::Min(Best, FVector::DistSquared(Skin, At));
								}
							}
						}
					}
				}
				return static_cast<float>(FMath::Sqrt(Best));
			};
			// Bands from the pelvis down, by where each point lies on the garment as made (so a bent or crouched body keeps its
			// bands): the waist, the hips, the seat and the crotch, the tops of the thighs.
			const float Tops[5] = { 10.f, 0.f, -8.f, -16.f, -26.f };
			const FReferenceSkeleton& RefBones = Leader->GetSkeletalMeshAsset()->GetRefSkeleton();
			float RestPelvisZ = 0.f;
			{
				FTransform At = FTransform::Identity;
				for (int32 Bone = RefBones.FindBoneIndex(TEXT("pelvis")); Bone != INDEX_NONE; Bone = RefBones.GetParentIndex(Bone))
				{
					At = At * RefBones.GetRefBonePose()[Bone];
				}
				RestPelvisZ = At.GetLocation().Z;
			}
			const auto Report = [&Label, &Tops, RestPelvisZ, &Off](const FString& Name, const TCHAR* How, const TArray<FVector>& Points, const TArray<float>& RestZ)
			{
				TArray<float> Bands[4];
				for (int32 Index = 0; Index < Points.Num(); ++Index)
				{
					const FVector& At = Points[Index];
					const float Up = RestZ[Index] - RestPelvisZ;
					for (int32 Band = 0; Band < 4; ++Band)
					{
						if (Up <= Tops[Band] && Up > Tops[Band + 1])
						{
							Bands[Band].Add(Off(At));
						}
					}
				}
				FString Line;
				for (int32 Band = 0; Band < 4; ++Band)
				{
					TArray<float>& Of = Bands[Band];
					if (Of.IsEmpty())
					{
						continue;
					}
					Of.Sort();
					Line += FString::Printf(TEXT("  [%+.0f..%+.0f] %d: middle %.1f, nine in ten %.1f, most %.1f"), Tops[Band], Tops[Band + 1], Of.Num(), Of[Of.Num() / 2], Of[FMath::Min(Of.Num() * 9 / 10, Of.Num() - 1)], Of.Last());
				}
				UE_LOG(LogAedir, Display, TEXT("[GarmentGap] %s %s %s:%s"), *Label, *Name, How, *Line);
			};
			TArray<USceneComponent*> Children;
			Leader->GetChildrenComponents(true, Children);
			for (USceneComponent* Child : Children)
			{
				USkeletalMeshComponent* Worn = Cast<USkeletalMeshComponent>(Child);
				if (!Worn || !Worn->IsVisible() || !Worn->GetSkeletalMeshAsset() || !Worn->GetSkeletalMeshAsset()->GetImportedModel())
				{
					continue;
				}
				const USkeletalMesh* Model = Worn->GetSkeletalMeshAsset();
				const TArray<FSkeletalMaterial>& Slots = Model->GetMaterials();
				TArray<FVector> Points, Normals, Rest;
				TArray<int32> Bones;
				CensusSkinned(Model, Leader, Points, Normals, Rest, Bones, [&Slots](const FSkelMeshSection& Section)
				{
					const FString Slot = Slots.IsValidIndex(Section.MaterialIndex) ? Slots[Section.MaterialIndex].MaterialSlotName.ToString() : FString();
					return !Slot.Contains(TEXT("ClothProxy")) && !Slot.Contains(TEXT("Cord"));
				});
				for (FVector& Point : Points)
				{
					Point = ToWorld.TransformPosition(Point);
				}
				TArray<float> RestZ;
				for (const FVector& Point : Rest)
				{
					RestZ.Add(static_cast<float>(Point.Z));
				}
				Report(Model->GetName(), TEXT("as cut"), Points, RestZ);
				TArray<FVector> Simulated;
				if (!Worn->bDisableClothSimulation)
				{
					for (const TPair<int32, FClothSimulData>& Entry : Worn->GetCurrentClothingData_GameThread())
					{
						for (const FVector3f& At : Entry.Value.Positions)
						{
							Simulated.Add(Entry.Value.Transform.TransformPosition(FVector(At)));
						}
					}
				}
				if (!Simulated.IsEmpty() && Model->GetName() != TEXT("SK_MedievalBraies"))
				{
					// Each simulated point at the height on the garment of the drawn point nearest it.
					TArray<float> SimRestZ;
					for (const FVector& At : Simulated)
					{
						int32 Best = 0;
						double BestDistance = UE_BIG_NUMBER;
						for (int32 Index = 0; Index < Points.Num(); ++Index)
						{
							const double Distance = FVector::DistSquared(Points[Index], At);
							if (Distance < BestDistance)
							{
								BestDistance = Distance;
								Best = Index;
							}
						}
						SimRestZ.Add(RestZ.IsValidIndex(Best) ? RestZ[Best] : 0.f);
					}
					Report(Model->GetName(), TEXT("simulated"), Simulated, SimRestZ);
				}
			}
		}));
#endif
}
