#include "Graphics/AedirFoliageSubsystem.h"

#include "Aedir.h"
#include "Components/CapsuleComponent.h"
#include "Animation/TransformProviderData.h"
#include "Components/InstancedSkinnedMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Creature/AedirWayFinder.h"
#include "DynamicWindParameters.h"
#include "DynamicWindSubsystem.h"
#include "Engine/SkeletalMesh.h"
#include "Graphics/AedirTrunkFit.h"
#include "Creature/AedirCreature.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "LandscapeProxy.h"
#include "Materials/MaterialParameterCollection.h"
#include "Weather/AedirWeatherManager.h"
#include "Weather/AedirWeatherSubsystem.h"

namespace
{
	const TCHAR* const FoliageCollectionPath = TEXT("/Game/PN_OpenWorldFoliage/Materials/MaterialCollection.MaterialCollection");
	const TCHAR* const FoliageMeshRoot = TEXT("/Game/PN_OpenWorldFoliage/Meshes/");
	constexpr float FoliageCullFromCm = 5000.f;
	constexpr float FoliageCullToCm = 7500.f;
	TAutoConsoleVariable<int32> CVarAedirTrunkFit(TEXT("aedir.TrunkFit"), 1, TEXT("Tree trunks stop things where their bark is drawn (1), or on the plain round trunk planted with them (0); read as the meadow is taken up."));
	TAutoConsoleVariable<int32> CVarAedirGrassWholeRebuild(TEXT("aedir.Grass.WholeRebuild"), 0, TEXT("For measuring: a bent blade sends its whole patch to the renderer again (1), or only itself (0)."));
	TAutoConsoleVariable<int32> CVarAedirGrassKnownBounds(TEXT("aedir.Grass.KnownBounds"), 0, TEXT("A bent blade leaves the bounds of its patch as they are known (1), or has them worked out again from every blade, for the renderer and for the navigation (0)."));
	TAutoConsoleVariable<int32> CVarAedirGrassBladeGrid(TEXT("aedir.Grass.BladeGrid"), 1, TEXT("For measuring: the blades under a foot are looked up among those planted near it (1), among every blade of the patch as the engine does (0), or both, logging any difference (2)."));
	// The side of a square of ground in a patch's blade grid.
	constexpr float FoliageBladeCellCm = 200.f;
	TAutoConsoleVariable<int32> CVarAedirGrassShadows(TEXT("aedir.Grass.Shadows"), 2, TEXT("Grass shadows: 0 off, 1 contact only, 2 cached, 3 swaying with the wind."));
	TAutoConsoleVariable<int32> CVarAedirGrassDistance(TEXT("aedir.Grass.Distance"), 2, TEXT("How far grass is drawn: 0 short, 1 medium, 2 far, 3 the whole meadow."));
	TAutoConsoleVariable<float> CVarAedirGrassThinOut(TEXT("aedir.Grass.ThinOut"), 0.f, TEXT("Each kind of grass ends at its own distance, so that the meadow thins out towards its far edge: 0 all at one line, 0.6 the first kinds at 40 % of the way."));
	constexpr float FoliageSkipAboveCm = 160.f;
	// A blade is on bare ground when, looking down from this far over its root to this far under it, the ground comes first.
	constexpr float FoliageBareCheckAboveCm = 300.f;
	constexpr float FoliageBareCheckBelowCm = 30.f;
	constexpr float FoliageFlowerShare = 0.12f;
	constexpr float FoliageCrushSeconds = 0.1f;
	// The middle of a foot's sole: halfway from the ankle to the ball of the foot, where the weight of a step falls.
	FVector SoleMiddle(const USkeletalMeshComponent& Mesh, const TCHAR* Side)
	{
		const FVector Ankle = Mesh.GetBoneLocation(FName(*FString::Printf(TEXT("foot_%s"), Side)));
		const FName Ball(*FString::Printf(TEXT("ball_%s"), Side));
		return Mesh.GetBoneIndex(Ball) != INDEX_NONE ? (Ankle + Mesh.GetBoneLocation(Ball)) * 0.5 : Ankle;
	}
	// Only what is under a foot that is down on the ground is pressed, a little more for every moment the foot stands on
	// it, and it bends down over a moment rather than at once.
	constexpr float FoliageCrushRadiusCm = 8.f;
	constexpr float FoliageCrushFootHeightCm = 14.f;
	constexpr float FoliagePressPerStep = 0.35f;
	constexpr float FoliageBendPerSecond = 2.5f;
	// Stepped on, a tuft only bends a little and soon stands again: enough to feel it was touched, never gone.
	// The most a stepped-on tuft leans over, away from the foot, in degrees; it keeps its height and shape.
	constexpr float FoliageTipDegrees = 28.f;
	constexpr float FoliageHoldSeconds = 2.f;
	// How far inside the outermost blade the edge check sets the player down.
	constexpr double GrassEdgeInsideCm = 250.0;
	constexpr float FoliageRisePerSecond = 0.4f;
	constexpr int32 FoliageMaxBend = 3;
	constexpr float FoliageBendDistance = 10.f;
	// Share of the foliage pack's own lean away from a leg that is kept: its own pushes the grass down out of sight.
	constexpr float FoliageBendStrengthShare = 0.15f;
	constexpr float FoliageGrassSwaySpeed = 0.55f;
	const TCHAR* const FoliageNaniteGrassRoot = TEXT("/Game/OWD_Nanite_Base_Grass/Meshes/");
	const TCHAR* const FoliageScannedGrassRoot = TEXT("/Game/Aedir/Megascans/Grass/");
	// Each scanned plant and its variations; the tall meadow grass is grown low, as a grazed meadow's is.
	const TCHAR* const FoliageScannedGrass[] = { TEXT("WildGrass/SM_WildGrass_A"), TEXT("WildGrass/SM_WildGrass_B"), TEXT("WildGrass/SM_WildGrass_C"), TEXT("WildGrass/SM_WildGrass_D"),
		TEXT("WildGrass/SM_WildGrass_E"), TEXT("WildGrass/SM_WildGrass_F"), TEXT("WildGrass/SM_WildGrass_G"), TEXT("WildGrass/SM_WildGrass_H"),
		TEXT("MeadowGrass/SM_MeadowGrass_A"), TEXT("MeadowGrass/SM_MeadowGrass_D"), TEXT("MeadowGrass/SM_MeadowGrass_E"),
		TEXT("GrassClumps/SM_GrassClumps_A"), TEXT("GrassClumps/SM_GrassClumps_B"), TEXT("GrassClumps/SM_GrassClumps_C") };
	// A scanned clump is wider than a tuft of the older grass, but thinner: most of the places keep one.
	constexpr float FoliageScannedKeepShare = 0.8f;
	constexpr float FoliageGrassMaxCm = 34.f;
	constexpr float FoliageFlowerMaxCm = 40.f;
	const TCHAR* const FoliageTreeRoot = TEXT("/Game/Megaplant_Library/Tree_Norway_Spruce/Tree_Norway_Spruce_01/");
	const TCHAR* const FoliageTreeName = TEXT("Tree_Norway_Spruce_01");
	const TCHAR* const FoliageWindDataClass = TEXT("/Script/DynamicWind.DynamicWindData");
	constexpr int32 FoliageTreeTries = 6;
	constexpr float FoliageTreeLookCm = 800.f;
	constexpr float FoliageTreeSpacingCm = 450.f;
	constexpr float FoliageTrunkRadiusCm = 22.f;
	// The tree wind is worked out for eight ways a tree can face (every 45 degrees); each tree takes the one it faces, so
	// the wind bends them all the same way in the world. Planted trees face one of the eight, give or take this much.
	constexpr int32 FoliageWindSlices = 8;
	constexpr float FoliageTreeYawJitterDegrees = 6.f;

	int32 FoliageWindSliceForYaw(double YawDegrees)
	{
		return FMath::RoundToInt(FRotator::ClampAxis(YawDegrees) / (360.0 / FoliageWindSlices)) % FoliageWindSlices;
	}

	// Gives every tree of these the wind of the way it faces.
	void FoliageFaceTreesIntoWind(UInstancedSkinnedMeshComponent* Trees)
	{
		for (int32 Index = 0; Index < Trees->GetInstanceCount(); ++Index)
		{
			const FPrimitiveInstanceId Id = Trees->GetInstanceId(Index);
			FTransform Placed;
			if (Trees->GetInstanceTransform(Id, Placed, true))
			{
				Trees->SetInstanceAnimationIndex(Id, FoliageWindSliceForYaw(Placed.Rotator().Yaw));
			}
		}
	}
	constexpr float FoliageTrunkHalfCm = 200.f;
	constexpr float FoliageWindExtentsCm = 100000.f;

	// Grass is too small and too many to light the world around it: kept out of Lumen's scene and the ray-traced one, or every
	// stirred blade has the whole meadow re-captured into the surface cache.
	void KeepOutOfLumen(UInstancedStaticMeshComponent* Patch)
	{
		Patch->SetAffectDynamicIndirectLighting(false);
		Patch->SetAffectDistanceFieldLighting(false);
		Patch->SetVisibleInRayTracing(false);
	}
}

TStatId UAedirFoliageSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UAedirFoliageSubsystem, STATGROUP_Tickables);
}

int32 UAedirFoliageSubsystem::GetInstanceCount() const
{
	int32 Count = 0;
	for (const UInstancedStaticMeshComponent* Patch : Patches)
	{
		Count += Patch ? Patch->GetInstanceCount() : 0;
	}
	return Count;
}

const FName UAedirFoliageSubsystem::MeadowTag(TEXT("AedirMeadow"));
const FName UAedirFoliageSubsystem::TrunkTag(TEXT("AedirTrunk"));

bool UAedirFoliageSubsystem::FitTrunk(const UInstancedSkinnedMeshComponent* Trees, const FTransform& Placed)
{
	const USkeletalMesh* Model = Trees ? Cast<USkeletalMesh>(Trees->GetSkinnedAsset()) : nullptr;
	const TArray<FAedirTrunkRing>* Rings = CVarAedirTrunkFit.GetValueOnGameThread() != 0 ? FAedirTrunkFit::FindRings(Model) : nullptr;
	if (!Rings || Rings->Num() < 2 || !MeadowActor)
	{
		return false;
	}
	const float Scale = static_cast<float>(Placed.GetScale3D().Z);
	for (int32 Index = 0; Index + 1 < Rings->Num(); ++Index)
	{
		const FAedirTrunkRing& Low = (*Rings)[Index];
		const FAedirTrunkRing& High = (*Rings)[Index + 1];
		const FVector From = Placed.TransformPosition(FVector(Low.Middle.X, Low.Middle.Y, Low.Height));
		const FVector To = Placed.TransformPosition(FVector(High.Middle.X, High.Middle.Y, High.Height));
		const float Radius = (Low.Radius + High.Radius) * 0.5f * Scale;
		if (Radius <= 0.5f)
		{
			break;
		}
		// From one ring's middle to the next's, its round ends reaching into the pieces either side.
		UCapsuleComponent* Piece = NewObject<UCapsuleComponent>(MeadowActor);
		Piece->InitCapsuleSize(Radius, static_cast<float>(FVector::Dist(From, To)) * 0.5f + Radius);
		Piece->SetCollisionProfileName(TEXT("BlockAll"));
		Piece->ComponentTags.Add(TrunkTag);
		Piece->SetWorldLocationAndRotation((From + To) * 0.5, FRotationMatrix::MakeFromZ((To - From).GetSafeNormal()).Rotator());
		AddToMeadow(Piece);
	}
	return true;
}

void UAedirFoliageSubsystem::EnsureMeadowActor()
{
	if (MeadowActor)
	{
		return;
	}
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		if (It->ActorHasTag(MeadowTag))
		{
			MeadowActor = *It;
			return;
		}
	}
	FActorSpawnParameters Params;
	Params.Name = TEXT("AedirMeadow");
	MeadowActor = GetWorld()->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
	MeadowActor->Tags.Add(MeadowTag);
	USceneComponent* Root = NewObject<USceneComponent>(MeadowActor, TEXT("Root"));
	MeadowActor->SetRootComponent(Root);
	Root->RegisterComponent();
	if (!GetWorld()->IsGameWorld())
	{
		MeadowActor->AddInstanceComponent(Root);
#if WITH_EDITOR
		MeadowActor->SetActorLabel(TEXT("AedirMeadow"));
#endif
	}
}

void UAedirFoliageSubsystem::AddToMeadow(USceneComponent* Component)
{
	Component->SetupAttachment(MeadowActor->GetRootComponent());
	Component->RegisterComponent();
	if (!GetWorld()->IsGameWorld())
	{
		MeadowActor->AddInstanceComponent(Component);
	}
}

void UAedirFoliageSubsystem::EnsureTreeWindData()
{
	// The wind reaches the branches through this data, which the plugin keeps to itself.
	if (!TreeWindData)
	{
		if (UClass* WindClass = LoadClass<UObject>(nullptr, FoliageWindDataClass))
		{
			TreeWindData = NewObject<UObject>(this, WindClass);
		}
	}
}

bool UAedirFoliageSubsystem::IsBareGround(const UWorld& InWorld, const FVector& Point)
{
	// Looking down on the spot from a little above, the first solid thing met is the ground itself.
	FHitResult Hit;
	FCollisionObjectQueryParams Objects;
	Objects.AddObjectTypesToQuery(ECC_WorldStatic);
	Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
	const FCollisionQueryParams Query(SCENE_QUERY_STAT(AedirBareGround), false);
	if (!InWorld.LineTraceSingleByObjectType(Hit, Point + FVector(0.f, 0.f, FoliageBareCheckAboveCm), Point - FVector(0.f, 0.f, FoliageBareCheckBelowCm), Objects, Query))
	{
		return true;
	}
	return Hit.GetActor() && Hit.GetActor()->IsA<ALandscapeProxy>();
}

void UAedirFoliageSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	for (TActorIterator<AActor> It(&InWorld); It; ++It)
	{
		if (!It->ActorHasTag(MeadowTag))
		{
			continue;
		}
		MeadowActor = *It;
		EnsureTreeWindData();
		TArray<UInstancedStaticMeshComponent*> Grass;
		It->GetComponents(Grass);
		int32 Cleared = 0;
		for (UInstancedStaticMeshComponent* Patch : Grass)
		{
			Patches.AddUnique(Patch);
			Patch->SetReceivesDecals(false);
			// Grass planted before the rule that it only grows on bare ground is pulled out of anything standing over it.
			TArray<int32> Covered;
			for (int32 Index = 0; Index < Patch->GetInstanceCount(); ++Index)
			{
				FTransform Where;
				if (Patch->GetInstanceTransform(Index, Where, true) && !IsBareGround(InWorld, Where.GetLocation()))
				{
					Covered.Add(Index);
				}
			}
			if (!Covered.IsEmpty())
			{
				Patch->RemoveInstances(Covered);
				Cleared += Covered.Num();
			}
		}
		UE_CLOG(Cleared > 0, LogAedir, Log, TEXT("Cleared %d grass blades growing on props."), Cleared);
		ReplantWithScannedGrass(*It);
		TArray<UInstancedSkinnedMeshComponent*> Trees;
		It->GetComponents(Trees);
		TArray<UCapsuleComponent*> Trunks;
		It->GetComponents(Trunks);
		const double Start = FPlatformTime::Seconds();
		int32 Fitted = 0;
		for (UInstancedSkinnedMeshComponent* Tree : Trees)
		{
			Tree->SetTransformProvider(Cast<UTransformProviderData>(TreeWindData));
			FoliageFaceTreesIntoWind(Tree);
			TreeMeshes.AddUnique(Tree);
			TreeCount += Tree->GetInstanceCount();
			// The trunks saved with the level give way to ones fitted to the bark now, each where its tree stands.
			for (int32 Index = 0; Index < Tree->GetInstanceCount(); ++Index)
			{
				FTransform Placed;
				if (!Tree->GetInstanceTransform(Tree->GetInstanceId(Index), Placed, true) || !FitTrunk(Tree, Placed))
				{
					continue;
				}
				++Fitted;
				for (UCapsuleComponent*& Old : Trunks)
				{
					if (Old && FVector::DistSquared2D(Old->GetComponentLocation(), Placed.GetLocation()) < FMath::Square(FoliageTrunkRadiusCm * 2.f))
					{
						Old->DestroyComponent();
						Old = nullptr;
					}
				}
			}
		}
		UE_CLOG(Fitted > 0, LogAedir, Log, TEXT("[Trunk] fitted the trunks of %d trees to their bark in %.1f ms"), Fitted, (FPlatformTime::Seconds() - Start) * 1000.0);
		UE_LOG(LogAedir, Log, TEXT("Took up the saved meadow: %d grass patches, %d trees."), Patches.Num(), TreeCount);
	}
}

void UAedirFoliageSubsystem::PlantTrees(const FVector& Around, float InnerCm, float OuterCm, int32 Count, int32 RandomSeed)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	TArray<USkeletalMesh*> Models;
	for (const TCHAR* Variant : { TEXT("A"), TEXT("B"), TEXT("C"), TEXT("D") })
	{
		const FString Name = FString::Printf(TEXT("%s_%s"), FoliageTreeName, Variant);
		if (USkeletalMesh* Model = LoadObject<USkeletalMesh>(nullptr, *FString::Printf(TEXT("%s%s.%s"), FoliageTreeRoot, *Name, *Name), nullptr, LOAD_NoWarn | LOAD_Quiet))
		{
			Models.Add(Model);
		}
	}
	if (Models.IsEmpty())
	{
		UE_LOG(LogAedir, Warning, TEXT("No tree models found under %s"), FoliageTreeRoot);
		return;
	}
	EnsureMeadowActor();

	EnsureTreeWindData();

	FRandomStream Random(RandomSeed);
	TMap<USkeletalMesh*, UInstancedSkinnedMeshComponent*> ByModel;
	TArray<FVector> Taken;
	for (int32 Try = 0; Try < Count * FoliageTreeTries && TreeCount < Count; ++Try)
	{
		const float Angle = Random.FRandRange(0.f, UE_TWO_PI);
		const float Radius = Random.FRandRange(InnerCm, OuterCm);
		const FVector Spot = Around + FVector(FMath::Cos(Angle) * Radius, FMath::Sin(Angle) * Radius, 0.f);
		FVector Ground;
		if (!FAedirWayFinder::FindGround(World, Spot, FoliageTreeLookCm, FoliageTreeLookCm, nullptr, Ground) || Taken.ContainsByPredicate([&Ground](const FVector& Other) { return FVector::DistSquared2D(Ground, Other) < FMath::Square(FoliageTreeSpacingCm); }))
		{
			continue;
		}
		Taken.Add(Ground);

		USkeletalMesh* Model = Models[Random.RandHelper(Models.Num())];
		UInstancedSkinnedMeshComponent*& Trees = ByModel.FindOrAdd(Model);
		if (!Trees)
		{
			Trees = NewObject<UInstancedSkinnedMeshComponent>(MeadowActor);
			Trees->SetSkinnedAsset(Model);
			Trees->SetMobility(EComponentMobility::Movable);
			Trees->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			// The wind data lives with the game; a tree saved in the level gets it when the game begins.
			if (World->IsGameWorld())
			{
				Trees->SetTransformProvider(Cast<UTransformProviderData>(TreeWindData));
			}
			AddToMeadow(Trees);
			TreeMeshes.Add(Trees);
		}
		const float Scale = Random.FRandRange(0.85f, 1.15f);
		const int32 Facing = Random.RandHelper(FoliageWindSlices);
		const float Yaw = Facing * (360.f / FoliageWindSlices) + Random.FRandRange(-FoliageTreeYawJitterDegrees, FoliageTreeYawJitterDegrees);
		Trees->AddInstance(FTransform(FRotator(0.f, Yaw, 0.f), Ground, FVector(Scale)), FoliageWindSliceForYaw(Yaw), true);

		// The trunk stops whoever walks into it, where its bark is; a plain round one where that cannot be read. The branches give way.
		if (!FitTrunk(Trees, FTransform(FRotator(0.f, Yaw, 0.f), Ground, FVector(Scale))))
		{
			UCapsuleComponent* Trunk = NewObject<UCapsuleComponent>(MeadowActor);
			Trunk->InitCapsuleSize(FoliageTrunkRadiusCm * Scale, FoliageTrunkHalfCm);
			Trunk->SetCollisionProfileName(TEXT("BlockAll"));
			Trunk->SetWorldLocation(Ground + FVector(0.f, 0.f, FoliageTrunkHalfCm));
			AddToMeadow(Trunk);
		}
		++TreeCount;
	}
	UE_LOG(LogAedir, Log, TEXT("Planted %d trees around %s, wind data %s"), TreeCount, *Around.ToCompactString(), *GetNameSafe(TreeWindData));
}

int32 UAedirFoliageSubsystem::PlantTreesAt(const TArray<FTransform>& Places)
{
	UWorld* World = GetWorld();
	if (!World || Places.IsEmpty())
	{
		return 0;
	}
	TArray<USkeletalMesh*> Models;
	for (const TCHAR* Variant : { TEXT("A"), TEXT("B"), TEXT("C"), TEXT("D") })
	{
		const FString Name = FString::Printf(TEXT("%s_%s"), FoliageTreeName, Variant);
		if (USkeletalMesh* Model = LoadObject<USkeletalMesh>(nullptr, *FString::Printf(TEXT("%s%s.%s"), FoliageTreeRoot, *Name, *Name), nullptr, LOAD_NoWarn | LOAD_Quiet))
		{
			Models.Add(Model);
		}
	}
	UStaticMesh* Post = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (Models.IsEmpty())
	{
		UE_LOG(LogAedir, Warning, TEXT("No tree models found under %s"), FoliageTreeRoot);
		return 0;
	}
	EnsureMeadowActor();
	EnsureTreeWindData();

	// One drawn mesh per model, and one unseen mesh of round posts that stops whoever walks into a trunk.
	TArray<UInstancedSkinnedMeshComponent*> ByModel;
	for (USkeletalMesh* Model : Models)
	{
		UInstancedSkinnedMeshComponent* Trees = NewObject<UInstancedSkinnedMeshComponent>(MeadowActor);
		Trees->SetSkinnedAsset(Model);
		Trees->SetMobility(EComponentMobility::Movable);
		Trees->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		if (World->IsGameWorld())
		{
			Trees->SetTransformProvider(Cast<UTransformProviderData>(TreeWindData));
		}
		AddToMeadow(Trees);
		TreeMeshes.Add(Trees);
		ByModel.Add(Trees);
	}
	UInstancedStaticMeshComponent* Posts = nullptr;
	if (Post)
	{
		Posts = NewObject<UInstancedStaticMeshComponent>(MeadowActor);
		Posts->SetStaticMesh(Post);
		Posts->SetMobility(EComponentMobility::Movable);
		Posts->SetCollisionProfileName(TEXT("BlockAll"));
		Posts->SetHiddenInGame(true);
		Posts->SetVisibility(false);
		Posts->SetCastShadow(false);
		Posts->ComponentTags.Add(TrunkTag);
		AddToMeadow(Posts);
	}
	// The engine's cylinder is a metre across and a metre tall, standing on its middle.
	const FVector PostScale(FoliageTrunkRadiusCm * 2.f / 100.f, FoliageTrunkRadiusCm * 2.f / 100.f, FoliageTrunkHalfCm * 2.f / 100.f);
	FRandomStream Random(Places.Num() * 7919);
	// Gathered per model and handed over at once: adding thousands one by one rebuilds the meshes' data each time.
	TArray<TArray<FTransform>> Placed;
	TArray<TArray<int32>> Facings;
	Placed.SetNum(ByModel.Num());
	Facings.SetNum(ByModel.Num());
	TArray<FTransform> PostPlaces;
	PostPlaces.Reserve(Places.Num());
	for (const FTransform& Place : Places)
	{
		const float Scale = static_cast<float>(Place.GetScale3D().Z);
		// Each tree faces one of the eight ways the wind is worked out for, so every tree bends the same way in the world.
		const float Yaw = FoliageWindSliceForYaw(Place.Rotator().Yaw) * (360.f / FoliageWindSlices) + Random.FRandRange(-FoliageTreeYawJitterDegrees, FoliageTreeYawJitterDegrees);
		const int32 Model = Random.RandHelper(ByModel.Num());
		Placed[Model].Add(FTransform(FRotator(0.f, Yaw, 0.f), Place.GetLocation(), FVector(Scale)));
		Facings[Model].Add(FoliageWindSliceForYaw(Yaw));
		PostPlaces.Add(FTransform(FRotator::ZeroRotator, Place.GetLocation() + FVector(0.f, 0.f, FoliageTrunkHalfCm), PostScale * FVector(Scale, Scale, 1.f)));
	}
	for (int32 Model = 0; Model < ByModel.Num(); ++Model)
	{
		ByModel[Model]->AddInstances(Placed[Model], Facings[Model], false, true);
	}
	if (Posts)
	{
		Posts->AddInstances(PostPlaces, false, true, false);
	}
	const int32 Planted = Places.Num();
	TreeCount += Planted;
	UE_LOG(LogAedir, Log, TEXT("Planted %d trees at given places, wind data %s"), Planted, *GetNameSafe(TreeWindData));
	return Planted;
}

void UAedirFoliageSubsystem::PlantMeadow(const FVector& Around, float HalfSizeCm, float DensityPerSquareMeter, int32 RandomSeed, float FlowerShare)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// The scanned Nanite grass when it is there: single tufts of three kinds and denser clusters, every size and variation.
	TArray<UStaticMesh*> Grasses = LoadScannedGrass();
	TArray<UStaticMesh*> Flowers;
	for (int32 Kind = 1; Kind <= 3 && Grasses.IsEmpty(); ++Kind)
	{
		for (int32 Size = 1; Size <= 5; ++Size)
		{
			for (const TCHAR* Variant : { TEXT("a"), TEXT("b"), TEXT("c") })
			{
				const FString Name = FString::Printf(TEXT("SM_Grass_%02d_%d%s"), Kind, Size, Variant);
				if (UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("%sGrass_%02d/%s.%s"), FoliageNaniteGrassRoot, Kind, *Name, *Name), nullptr, LOAD_NoWarn | LOAD_Quiet))
				{
					Grasses.Add(Mesh);
				}
			}
		}
		for (const TCHAR* Variant : { TEXT("a"), TEXT("b"), TEXT("c") })
		{
			const FString Name = FString::Printf(TEXT("SM_GrassCL_%02d%s"), Kind, Variant);
			if (UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("%sGrass_Cluster/%s.%s"), FoliageNaniteGrassRoot, *Name, *Name), nullptr, LOAD_NoWarn | LOAD_Quiet))
			{
				Grasses.Add(Mesh);
			}
		}
	}

	// Otherwise the stylised pack, whose meshes are numbered by kind, then by size and variation.
	const bool bStylised = Grasses.IsEmpty();
	for (int32 Kind = 1; Kind <= 2 && bStylised; ++Kind)
	{
		for (int32 Size = 1; Size <= 3; ++Size)
		{
			for (int32 Variant = 1; Variant <= 4; ++Variant)
			{
				const FString Name = FString::Printf(TEXT("openWorld_grass_%02d_%02d_%02d"), Kind, Size, Variant);
				if (UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("%s%s.%s"), FoliageMeshRoot, *Name, *Name), nullptr, LOAD_NoWarn | LOAD_Quiet))
				{
					Grasses.Add(Mesh);
				}
			}
		}
	}
	for (int32 Kind = 1; Kind <= 6; ++Kind)
	{
		for (int32 Variant = 1; Variant <= 2; ++Variant)
		{
			const FString Name = FString::Printf(TEXT("openWorld_flower_%02d_%02d"), Kind, Variant);
			if (UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("%s%s.%s"), FoliageMeshRoot, *Name, *Name), nullptr, LOAD_NoWarn | LOAD_Quiet))
			{
				Flowers.Add(Mesh);
			}
		}
	}
	if (Grasses.IsEmpty())
	{
		UE_LOG(LogAedir, Warning, TEXT("No foliage meshes found under %s"), FoliageMeshRoot);
		return;
	}

	EnsureMeadowActor();

	TMap<UStaticMesh*, UInstancedStaticMeshComponent*> ByMesh;
	const auto PatchOf = [&](UStaticMesh* Mesh)
	{
		UInstancedStaticMeshComponent*& Patch = ByMesh.FindOrAdd(Mesh);
		if (!Patch)
		{
			Patch = NewObject<UInstancedStaticMeshComponent>(MeadowActor);
			Patch->SetStaticMesh(Mesh);
			Patch->SetMobility(EComponentMobility::Movable);
			Patch->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Patch->SetCastShadow(false);
			// Prints, blood and wounds lie on the ground under the blades, not wrapped over them.
			Patch->SetReceivesDecals(false);
			Patch->SetCullDistances(FoliageCullFromCm, FoliageCullToCm);
			KeepOutOfLumen(Patch);
			AddToMeadow(Patch);
			Patches.Add(Patch);
		}
		return Patch;
	};

	FRandomStream Random(RandomSeed);
	const int32 Count = FMath::RoundToInt(FMath::Square(HalfSizeCm * 2.f / 100.f) * DensityPerSquareMeter);
	FCollisionQueryParams Query(SCENE_QUERY_STAT(AedirMeadow), false);
	FCollisionObjectQueryParams Objects;
	Objects.AddObjectTypesToQuery(ECC_WorldStatic);
	Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
	int32 Planted = 0;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const FVector Spot = Around + FVector(Random.FRandRange(-HalfSizeCm, HalfSizeCm), Random.FRandRange(-HalfSizeCm, HalfSizeCm), 0.f);
		FHitResult Hit;
		// Grass grows on the bare ground only, never on a rock, a table or a roof.
		if (!World->LineTraceSingleByObjectType(Hit, Spot + FVector(0.f, 0.f, 1500.f), Spot - FVector(0.f, 0.f, 1500.f), Objects, Query) || Hit.ImpactNormal.Z < 0.8f || FMath::Abs(Hit.ImpactPoint.Z - Around.Z) > FoliageSkipAboveCm
			|| !Hit.GetActor() || !Hit.GetActor()->IsA<ALandscapeProxy>())
		{
			continue;
		}

		const bool bFlower = !Flowers.IsEmpty() && Random.FRand() < (FlowerShare < 0.f ? FoliageFlowerShare : FlowerShare);
		const TArray<UStaticMesh*>& Pool = bFlower ? Flowers : Grasses;
		UStaticMesh* Mesh = Pool[Random.RandHelper(Pool.Num())];
		const FRotator Turn(0.f, Random.FRandRange(0.f, 360.f), 0.f);
		// Every plant at the one size it was made at, as wide as it is tall: only one made taller than a grazed meadow's
		// grows (FoliageGrassMaxCm, a flower FoliageFlowerMaxCm) is made smaller, all of it alike, so no flower head or leaf
		// is left at its full size on a shortened stem.
		const float MadeHeight = FMath::Max(static_cast<float>(Mesh->GetBoundingBox().GetSize().Z), 1.f);
		const FVector Scale(FMath::Min(1.f, (bFlower ? FoliageFlowerMaxCm : FoliageGrassMaxCm) / MadeHeight));
		const FQuat ToSlope = FQuat::FindBetweenNormals(FVector::UpVector, Hit.ImpactNormal);
		PatchOf(Mesh)->AddInstance(FTransform(ToSlope * Turn.Quaternion(), Hit.ImpactPoint, Scale), true);
		++Planted;
	}
	UE_LOG(LogAedir, Log, TEXT("Planted %d grass and flowers around %s"), Planted, *Around.ToCompactString());
}

bool UAedirFoliageSubsystem::IsGrassAt(const FVector& Point, float RadiusCm) const
{
	for (const TObjectPtr<UInstancedStaticMeshComponent>& Patch : Patches)
	{
		if (Patch && Patch->Bounds.GetSphere().IsInside(Point, RadiusCm))
		{
			TArray<int32> Blades;
			FindBladesInSphere(Patch, Point, RadiusCm, false, Blades);
			if (!Blades.IsEmpty())
			{
				return true;
			}
		}
	}
	return false;
}

void UAedirFoliageSubsystem::Tick(float DeltaTime)
{
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld() || (Patches.IsEmpty() && TreeMeshes.IsEmpty()))
	{
		return;
	}
	if (!Collection)
	{
		Collection = LoadObject<UMaterialParameterCollection>(nullptr, FoliageCollectionPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
	}

	if (Collection && !bBendSet)
	{
		// Grass leans out of the way close to the legs, not in a wide ring around the body.
		bBendSet = true;
		UKismetMaterialLibrary::SetScalarParameterValue(World, Collection, TEXT("Bending_Distance"), FoliageBendDistance);
		for (const TCHAR* Strength : { TEXT("BendingStrengthAway"), TEXT("BendingStrengthForward") })
		{
			if (const FCollectionScalarParameter* Parameter = Collection->GetScalarParameterByName(FName(Strength)))
			{
				UKismetMaterialLibrary::SetScalarParameterValue(World, Collection, FName(Strength), Parameter->DefaultValue * FoliageBendStrengthShare);
			}
		}
	}
	ApplyGrassSettings();
	UpdateBending();
	UpdateWind(DeltaTime);
	CrushTimer -= DeltaTime;
	if (CrushTimer <= 0.f)
	{
		CrushTimer = FoliageCrushSeconds;
		CrushUnderFeet();
	}
	Recover(DeltaTime);
}

void UAedirFoliageSubsystem::ApplyGrassSettings()
{
	// The player's choice of grass shadows and draw distance, put on every patch whenever it changes or a patch is added.
	const int32 Shadows = CVarAedirGrassShadows.GetValueOnGameThread();
	const int32 Distance = CVarAedirGrassDistance.GetValueOnGameThread();
	const int32 KnownBounds = CVarAedirGrassKnownBounds.GetValueOnGameThread() != 0 ? 1 : 0;
	const float ThinOut = FMath::Clamp(CVarAedirGrassThinOut.GetValueOnGameThread(), 0.f, 0.9f);
	if (ThinOut == AppliedGrassThinOut && KnownBounds == AppliedGrassKnownBounds && Shadows == AppliedGrassShadows && Distance == AppliedGrassDistance && Patches.Num() == AppliedGrassPatches)
	{
		return;
	}
	AppliedGrassShadows = Shadows;
	AppliedGrassThinOut = ThinOut;
	int32 Kind = 0;
	AppliedGrassKnownBounds = KnownBounds;
	AppliedGrassDistance = Distance;
	AppliedGrassPatches = Patches.Num();
	static const float CullFrom[] = { 2000.f, 3000.f, 4500.f, FoliageCullFromCm };
	static const float CullTo[] = { 3000.f, 4500.f, 6000.f, FoliageCullToCm };
	const int32 DistanceIndex = FMath::Clamp(Distance, 0, 3);
	for (UInstancedStaticMeshComponent* Patch : Patches)
	{
		if (!Patch)
		{
			continue;
		}
		// Off: none. Low: only the short contact shadow at the foot of each blade, which costs no shadow map. Medium: real
		// shadows, cached as if the grass stood still. High: real shadows that sway with the wind.
		Patch->SetCastShadow(Shadows > 0);
		Patch->bCastDynamicShadow = Shadows >= 2;
		Patch->bCastContactShadow = Shadows >= 1;
		Patch->ShadowCacheInvalidationBehavior = Shadows >= 3 ? EShadowCacheInvalidationBehavior::Auto : EShadowCacheInvalidationBehavior::Rigid;
		Patch->SetWorldPositionOffsetDisableDistance(Shadows >= 3 ? 3000 : 2000);
		// The golden ratio spreads the kinds evenly over the way out, however many there are.
		const float Reach = 1.f - ThinOut * FMath::Frac(Kind++ * 0.618034f);
		Patch->SetCullDistances(CullFrom[DistanceIndex] * Reach, CullTo[DistanceIndex] * Reach);
		Patch->SetUseConservativeBounds(bGrassGrowingBounds);
		// Each bent blade had the bounds of its whole patch (thousands of blades) worked out twice more: for the renderer, which
		// can take them from the bounds already known, and for the navigation, which has no use for a thing without collision.
		Patch->bComputeFastLocalBounds = KnownBounds != 0;
		if (Patch->GetCollisionEnabled() == ECollisionEnabled::NoCollision)
		{
			Patch->SetCanEverAffectNavigation(KnownBounds == 0);
		}
		Patch->MarkRenderStateDirty();
	}
	UE_LOG(LogAedir, Log, TEXT("[Grass] %d patches: shadows %d, distance %d"), Patches.Num(), Shadows, Distance);
}

void UAedirFoliageSubsystem::LogGrassState(bool bGoToEdge) const
{
	const UInstancedStaticMeshComponent* Largest = nullptr;
	int32 Outside = 0;
	double MostOut = 0.0;
	double MostSlack = 0.0;
	for (const UInstancedStaticMeshComponent* Patch : Patches)
	{
		if (!Patch || Patch->GetInstanceCount() == 0)
		{
			continue;
		}
		if (!Largest || Patch->GetInstanceCount() > Largest->GetInstanceCount())
		{
			Largest = Patch;
		}
		const FBox Drawn = Patch->Bounds.GetBox();
		const FBox Blades = Patch->CalcBounds(Patch->GetComponentTransform()).GetBox();
		const FVector Low = Drawn.Min - Blades.Min;
		const FVector High = Blades.Max - Drawn.Max;
		const double Out = FMath::Max(Low.GetMax(), High.GetMax());
		Outside += Out > 0.1 ? 1 : 0;
		MostOut = FMath::Max(MostOut, Out);
		MostSlack = FMath::Max(MostSlack, -FMath::Min(Low.GetMin(), High.GetMin()));
	}
	UE_LOG(LogAedir, Display, TEXT("[GrassState] known bounds %d: %d blades bent, %d of %d patches have a blade outside their bounds (at most %.2f cm out), bounds at most %.1f cm wider than the blades"),
		AppliedGrassKnownBounds, Crushed.Num(), Outside, Patches.Num(), MostOut, MostSlack);
	const APlayerController* Viewer = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	ACharacter* Player = Viewer ? Cast<ACharacter>(Viewer->GetPawn()) : nullptr;
	if (!bGoToEdge || !Largest || !Player)
	{
		return;
	}
	FVector Edge(-UE_BIG_NUMBER);
	for (int32 Index = 0; Index < Largest->GetInstanceCount(); ++Index)
	{
		FTransform Where;
		if (Largest->GetInstanceTransform(Index, Where, true) && Where.GetLocation().X > Edge.X)
		{
			Edge = Where.GetLocation();
		}
	}
	const FVector Spot = Edge + FVector(-GrassEdgeInsideCm, 0.0, 0.0);
	FHitResult Ground;
	const FCollisionQueryParams Query(SCENE_QUERY_STAT(AedirGrassEdge), false, Player);
	if (!GetWorld()->LineTraceSingleByObjectType(Ground, Spot + FVector(0.0, 0.0, 500.0), Spot - FVector(0.0, 0.0, 1000.0), FCollisionObjectQueryParams(ECC_WorldStatic), Query))
	{
		return;
	}
	Player->SetActorLocationAndRotation(Ground.ImpactPoint + FVector(0.0, 0.0, Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 5.0), FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
	if (AController* Mind = Player->GetController())
	{
		Mind->SetControlRotation(FRotator::ZeroRotator);
	}
	UE_LOG(LogAedir, Display, TEXT("[GrassState] at the edge of %s, its outermost blade at %s"), *GetNameSafe(Largest->GetStaticMesh()), *Edge.ToCompactString());
}

namespace
{
	FAutoConsoleCommandWithWorldAndArgs CmdAedirGrassState(TEXT("aedir.Grass.State"), TEXT("Logs how many blades lie bent and whether every patch's bounds hold its blades; 'edge' first sets the player down at the edge of the largest patch."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (const UAedirFoliageSubsystem* Foliage = World ? World->GetSubsystem<UAedirFoliageSubsystem>() : nullptr)
			{
				Foliage->LogGrassState(Args.IsValidIndex(0) && Args[0] == TEXT("edge"));
			}
		}));
}

void UAedirFoliageSubsystem::UpdateBending()
{
	UWorld* World = GetWorld();
	const APlayerController* Viewer = World->GetFirstPlayerController();
	const FVector Center = Viewer && Viewer->GetPawn() ? Viewer->GetPawn()->GetActorLocation() : FVector::ZeroVector;
	if (!Collection)
	{
		return;
	}

	// The material knows three places to lean away from: the bodies closest to whoever is looking.
	TArray<const AAedirCreature*, TInlineAllocator<16>> Bodies;
	for (TActorIterator<AAedirCreature> It(World); It; ++It)
	{
		Bodies.Add(*It);
	}
	Bodies.Sort([&Center](const AAedirCreature& A, const AAedirCreature& B) { return FVector::DistSquared(A.GetActorLocation(), Center) < FVector::DistSquared(B.GetActorLocation(), Center); });
	// The grass leans away from each foot of the nearest body, not from the middle under it: leaning round the middle left a
	// bare ring in thin grass. The third place is the next body.
	TArray<FVector, TInlineAllocator<FoliageMaxBend>> Places;
	for (int32 Index = 0; Index < Bodies.Num() && Places.Num() < FoliageMaxBend; ++Index)
	{
		const AAedirCreature* Body = Bodies[Index];
		const FVector Feet = Body->GetActorLocation() - FVector(0.f, 0.f, Body->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
		const USkeletalMeshComponent* Mesh = Body->GetMesh();
		if (Index == 0 && Mesh && Mesh->GetBoneIndex(TEXT("foot_l")) != INDEX_NONE && Mesh->GetBoneIndex(TEXT("foot_r")) != INDEX_NONE)
		{
			for (const TCHAR* Side : { TEXT("l"), TEXT("r") })
			{
				const FVector Foot = SoleMiddle(*Mesh, Side);
				Places.Add(FVector(Foot.X, Foot.Y, Feet.Z));
			}
			continue;
		}
		Places.Add(Feet);
	}
	for (int32 Index = 0; Index < FoliageMaxBend; ++Index)
	{
		const FName Name(*FString::Printf(TEXT("PlayerPos%d"), Index));
		UKismetMaterialLibrary::SetVectorParameterValue(World, Collection, Name, FLinearColor(Places.IsValidIndex(Index) ? Places[Index] : FVector(0.f, 0.f, -100000.f)));
	}
	if (Bodies.IsValidIndex(0))
	{
		UKismetMaterialLibrary::SetVectorParameterValue(World, Collection, TEXT("PlayerDir0"), FLinearColor(Bodies[0]->GetActorForwardVector()));
	}
}

FVector UAedirFoliageSubsystem::GetWindDirection()
{
	return FRotator(0.f, AAedirWeatherManager::WeatherWindYawDegrees, 0.f).Vector();
}

void UAedirFoliageSubsystem::UpdateWind(float DeltaTime)
{
	UWorld* World = GetWorld();
	const UAedirWeatherSubsystem* Weather = World->GetSubsystem<UAedirWeatherSubsystem>();
	const AAedirWeatherManager* Manager = Weather ? Weather->GetManager() : nullptr;
	const float Wanted = Manager ? Manager->GetWindShare() : 0.35f;
	// The weather's wind steps at once when it turns; the foliage follows it at an even pace.
	WindNow = WindNow < 0.f ? Wanted : FMath::FInterpConstantTo(WindNow, Wanted, DeltaTime, 1.f / FMath::Max(WindChangeSeconds, 0.1f));

	if (UDynamicWindSubsystem* TreeWind = World->GetSubsystem<UDynamicWindSubsystem>())
	{
		const APlayerController* Viewer = World->GetFirstPlayerController();
		FDynamicWindParameters Parameters;
		Parameters.SimulationCenter = Viewer && Viewer->GetPawn() ? Viewer->GetPawn()->GetActorLocation() : FVector::ZeroVector;
		Parameters.SimulationExtents = FoliageWindExtentsCm;
		Parameters.WindDirection = GetWindDirection();
		// The engine sways the branches by the time since the game began times this speed, so it never changes with the
		// weather (that would sweep the sway through many swings at once): the weather moves only how far they bend. Even a
		// storm only sways a spruce and bends its crown a little; a gale that lays trees over is beyond any weather here.
		Parameters.WindSpeed = TreeWindSpeed;
		Parameters.WindAmplitude = FMath::Lerp(TreeWindAmplitudeMin, TreeWindAmplitudeMax, WindNow);
		TreeWind->UpdateWindParameters(Parameters);
	}

	if (!Collection)
	{
		return;
	}
	UKismetMaterialLibrary::SetScalarParameterValue(World, Collection, TEXT("Wind_Intensity"), FMath::Lerp(0.12f, 0.7f, WindNow));
	// The grass sways by the time since the game began times this speed, so changing it while the weather turns would sweep
	// the sway through a great many swings at once and set every blade shaking: it stays put, and the strength alone
	// follows the weather.
	UKismetMaterialLibrary::SetScalarParameterValue(World, Collection, TEXT("Wind_Speed"), FoliageGrassSwaySpeed);
}

void UAedirFoliageSubsystem::CrushUnderFeet()
{
	UWorld* World = GetWorld();
	for (TActorIterator<AAedirCreature> It(World); It; ++It)
	{
		const USkeletalMeshComponent* Body = It->GetMesh();
		if (!Body || It->GetVelocity().SizeSquared2D() < 1.f)
		{
			continue;
		}
		for (const TCHAR* Side : { TEXT("l"), TEXT("r") })
		{
			const FVector Foot = SoleMiddle(*Body, Side);
			const FVector Feet = It->GetActorLocation() - FVector(0.f, 0.f, It->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
			if (Foot.Z > Feet.Z + FoliageCrushFootHeightCm)
			{
				continue;
			}
			for (UInstancedStaticMeshComponent* Patch : Patches)
			{
				TArray<int32> Blades;
				FindBladesInSphere(Patch, FVector(Foot.X, Foot.Y, Feet.Z), FoliageCrushRadiusCm, true, Blades);
				for (const int32 Instance : Blades)
				{
					const TPair<UInstancedStaticMeshComponent*, int32> Key(Patch, Instance);
					if (!CrushedKeys.Contains(Key))
					{
						FTransform Now;
						Patch->GetInstanceTransform(Instance, Now, true);
						FCrushed& Entry = Crushed.AddDefaulted_GetRef();
						Entry.Mesh = Patch;
						Entry.Instance = Instance;
						Entry.StandingRotation = Now.GetRotation();
						FVector Away = Now.GetLocation() - FVector(Foot.X, Foot.Y, Now.GetLocation().Z);
						Away = Away.IsNearlyZero(0.5) ? It->GetActorForwardVector() : Away.GetSafeNormal2D();
						Entry.TipAxis = FVector::CrossProduct(FVector::UpVector, Away).GetSafeNormal();
						Entry.Pressed = FoliagePressPerStep;
						Entry.HoldSeconds = FoliageHoldSeconds;
						CrushedKeys.Add(Key);
					}
					else if (FCrushed* Entry = Crushed.FindByPredicate([Patch, Instance](const FCrushed& Each) { return Each.Mesh.Get() == Patch && Each.Instance == Instance; }))
					{
						Entry->Pressed = FMath::Min(Entry->Pressed + FoliagePressPerStep * FoliageCrushSeconds, 1.f);
						Entry->HoldSeconds = FoliageHoldSeconds;
					}
				}
			}
		}
	}
}

void UAedirFoliageSubsystem::FindBladesInSphere(UInstancedStaticMeshComponent* Patch, const FVector& Center, float Radius, bool bWorldSpace, TArray<int32>& OutBlades) const
{
	OutBlades.Reset();
	const UStaticMesh* Mesh = Patch ? Patch->GetStaticMesh() : nullptr;
	if (!Mesh)
	{
		return;
	}
	const int32 Mode = CVarAedirGrassBladeGrid.GetValueOnGameThread();
	if (Mode == 0)
	{
		OutBlades = Patch->GetInstancesOverlappingSphere(Center, Radius, bWorldSpace);
		return;
	}
	// The same test as UInstancedStaticMeshComponent::GetInstancesOverlappingSphere, which goes through every blade of the
	// patch: some thousands, for each foot of each body ten times a second.
	FSphere Sphere(Center, Radius);
	if (bWorldSpace)
	{
		Sphere = Sphere.TransformBy(Patch->GetComponentTransform().Inverse());
	}
	const FSphere MeshSphere = Mesh->GetBounds().GetSphere();
	const TArray<FInstancedStaticMeshInstanceData>& Data = Patch->PerInstanceSMData;
	FBladeGrid& Grid = BladeGrids.FindOrAdd(TObjectKey<UInstancedStaticMeshComponent>(Patch));
	if (Grid.Blades != Data.Num())
	{
		Grid.Blades = Data.Num();
		Grid.Reach = 0.f;
		Grid.Cells.Reset();
		for (int32 Index = 0; Index < Data.Num(); ++Index)
		{
			// The model's sphere on a blade lies within its largest scale times (the sphere's radius and its middle's way
			// from the root), however the blade is turned.
			const FMatrix& Placed = Data[Index].Transform;
			const double Scale = Placed.GetMaximumAxisScale();
			Grid.Reach = FMath::Max(Grid.Reach, static_cast<float>((MeshSphere.W + MeshSphere.Center.Size()) * Scale));
			const FVector Root = Placed.GetOrigin();
			Grid.Cells.FindOrAdd(FIntPoint(FMath::FloorToInt32(Root.X / FoliageBladeCellCm), FMath::FloorToInt32(Root.Y / FoliageBladeCellCm))).Add(Index);
		}
	}
	const double Range = Sphere.W + Grid.Reach;
	const int32 MinX = FMath::FloorToInt32((Sphere.Center.X - Range) / FoliageBladeCellCm);
	const int32 MaxX = FMath::FloorToInt32((Sphere.Center.X + Range) / FoliageBladeCellCm);
	const int32 MinY = FMath::FloorToInt32((Sphere.Center.Y - Range) / FoliageBladeCellCm);
	const int32 MaxY = FMath::FloorToInt32((Sphere.Center.Y + Range) / FoliageBladeCellCm);
	for (int32 X = MinX; X <= MaxX; ++X)
	{
		for (int32 Y = MinY; Y <= MaxY; ++Y)
		{
			if (const TArray<int32>* Cell = Grid.Cells.Find(FIntPoint(X, Y)))
			{
				for (const int32 Index : *Cell)
				{
					if (Data.IsValidIndex(Index) && Sphere.Intersects(MeshSphere.TransformBy(Data[Index].Transform)))
					{
						OutBlades.Add(Index);
					}
				}
			}
		}
	}
	// In the patch's order, as the engine gives them.
	OutBlades.Sort();
	if (Mode == 2)
	{
		const TArray<int32> Engine = Patch->GetInstancesOverlappingSphere(Center, Radius, bWorldSpace);
		UE_CLOG(Engine != OutBlades, LogAedir, Warning, TEXT("[Grass] %s: the blade grid found %d blades, the engine %d"), *Patch->GetName(), OutBlades.Num(), Engine.Num());
		static int32 Compared = 0;
		UE_CLOG(++Compared % 500 == 0, LogAedir, Display, TEXT("[Grass] blade grid compared with the engine %d times"), Compared);
	}
}

void UAedirFoliageSubsystem::SetInstanceFlatness(FCrushed& Entry)
{
	if (UInstancedStaticMeshComponent* Patch = Entry.Mesh.Get())
	{
		FTransform Now;
		Patch->GetInstanceTransform(Entry.Instance, Now, true);
		Now.SetRotation(FQuat(Entry.TipAxis, FMath::DegreesToRadians(FoliageTipDegrees * Entry.Share)) * Entry.StandingRotation);
		// The bent blade alone goes to the renderer; marking the render state dirty would build the whole patch (thousands of
		// blades) again in every frame a blade bends or rises.
		Patch->UpdateInstanceTransform(Entry.Instance, Now, true, CVarAedirGrassWholeRebuild.GetValueOnGameThread() != 0, true);
	}
}

void UAedirFoliageSubsystem::Recover(float DeltaTime)
{
	for (int32 Index = Crushed.Num() - 1; Index >= 0; --Index)
	{
		FCrushed& Entry = Crushed[Index];
		Entry.HoldSeconds -= DeltaTime;
		if (Entry.HoldSeconds > 0.f)
		{
			if (Entry.Share < Entry.Pressed)
			{
				Entry.Share = FMath::Min(Entry.Share + FoliageBendPerSecond * DeltaTime, Entry.Pressed);
				SetInstanceFlatness(Entry);
			}
			continue;
		}
		Entry.Pressed = 0.f;
		Entry.Share = FMath::Max(Entry.Share - FoliageRisePerSecond * DeltaTime, 0.f);
		SetInstanceFlatness(Entry);
		if (Entry.Share <= 0.f)
		{
			CrushedKeys.Remove(TPair<UInstancedStaticMeshComponent*, int32>(Entry.Mesh.Get(), Entry.Instance));
			Crushed.RemoveAtSwap(Index);
		}
	}
}

TArray<UStaticMesh*> UAedirFoliageSubsystem::LoadScannedGrass()
{
	TArray<UStaticMesh*> Meshes;
	for (const TCHAR* Name : FoliageScannedGrass)
	{
		const FString Path = FString(FoliageScannedGrassRoot) + Name;
		if (UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *(Path + TEXT(".") + FPaths::GetBaseFilename(Path)), nullptr, LOAD_NoWarn | LOAD_Quiet))
		{
			Meshes.Add(Mesh);
		}
	}
	return Meshes;
}

void UAedirFoliageSubsystem::ReplantWithScannedGrass(AActor* Meadow)
{
	const TArray<UStaticMesh*> Scanned = LoadScannedGrass();
	if (Scanned.IsEmpty() || !Meadow)
	{
		return;
	}
	TArray<UInstancedStaticMeshComponent*> Old;
	Meadow->GetComponents(Old);
	TMap<UStaticMesh*, UInstancedStaticMeshComponent*> ByMesh;
	FRandomStream Random(Old.Num());
	int32 Replanted = 0;
	for (UInstancedStaticMeshComponent* Patch : Old)
	{
		const UStaticMesh* OldMesh = Patch ? Patch->GetStaticMesh().Get() : nullptr;
		const FString OldPath = OldMesh ? OldMesh->GetPathName() : FString();
		const bool bOldGrass = OldPath.StartsWith(FoliageNaniteGrassRoot) || OldPath.Contains(TEXT("openWorld_grass"));
		if (!bOldGrass)
		{
			continue;
		}
		for (int32 Index = 0; Index < Patch->GetInstanceCount(); ++Index)
		{
			FTransform Where;
			if (Random.FRand() > FoliageScannedKeepShare || !Patch->GetInstanceTransform(Index, Where, true))
			{
				continue;
			}
			UStaticMesh* Mesh = Scanned[Random.RandHelper(Scanned.Num())];
			UInstancedStaticMeshComponent*& NewPatch = ByMesh.FindOrAdd(Mesh);
			if (!NewPatch)
			{
				NewPatch = NewObject<UInstancedStaticMeshComponent>(Meadow);
				NewPatch->SetStaticMesh(Mesh);
				NewPatch->SetMobility(EComponentMobility::Movable);
				NewPatch->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				NewPatch->SetCastShadow(false);
				NewPatch->SetReceivesDecals(false);
				NewPatch->SetCullDistances(FoliageCullFromCm, FoliageCullToCm);
				KeepOutOfLumen(NewPatch);
				NewPatch->SetupAttachment(Meadow->GetRootComponent());
				NewPatch->RegisterComponent();
				Meadow->AddInstanceComponent(NewPatch);
				Patches.Add(NewPatch);
			}
			// At the one size it was made at, all of it alike, never taller than shin-high.
			const float MadeHeight = FMath::Max(static_cast<float>(Mesh->GetBoundingBox().GetSize().Z), 1.f);
			Where.SetScale3D(FVector(FMath::Min(1.f, FoliageGrassMaxCm / MadeHeight)));
			Where.SetRotation(Where.GetRotation() * FQuat(FVector::UpVector, Random.FRandRange(0.f, UE_TWO_PI)));
			NewPatch->AddInstance(Where, true);
			++Replanted;
		}
		Patches.Remove(Patch);
		Patch->DestroyComponent();
	}
	UE_CLOG(Replanted > 0, LogAedir, Log, TEXT("Replanted the meadow with %d clumps of scanned grass."), Replanted);
}

int32 UAedirFoliageSubsystem::ClearGrassWhere(TFunctionRef<float(const FVector2D&)> Share, int32 RandomSeed)
{
	FRandomStream Random(RandomSeed);
	int32 Cleared = 0;
	for (UInstancedStaticMeshComponent* Patch : Patches)
	{
		if (!Patch)
		{
			continue;
		}
		TArray<int32> Worn;
		for (int32 Index = 0; Index < Patch->GetInstanceCount(); ++Index)
		{
			FTransform Where;
			if (Patch->GetInstanceTransform(Index, Where, true) && Random.FRand() < Share(FVector2D(Where.GetLocation())))
			{
				Worn.Add(Index);
			}
		}
		if (Worn.IsEmpty())
		{
			continue;
		}
		// The blades lying crushed keep their places by index: those of this patch are let go before the indices move.
		for (int32 Entry = Crushed.Num() - 1; Entry >= 0; --Entry)
		{
			if (Crushed[Entry].Mesh.Get() == Patch)
			{
				CrushedKeys.Remove(TPair<UInstancedStaticMeshComponent*, int32>(Patch, Crushed[Entry].Instance));
				Crushed.RemoveAtSwap(Entry);
			}
		}
		Patch->RemoveInstances(Worn);
		Cleared += Worn.Num();
	}
	return Cleared;
}
