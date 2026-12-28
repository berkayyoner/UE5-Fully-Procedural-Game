#include "Game/AedirWorldDresser.h"
#include "Game/AedirWorldPlanSettings.h"
#include "Game/AedirVillageSettings.h"

#include "Aedir.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Player/AedirPlayerCharacter.h"
#include "Graphics/AedirFoliageSubsystem.h"
#include "Graphics/AedirScannedMaterial.h"
#include "LandscapeProxy.h"

namespace
{
	const TCHAR* const DresserScanned = TEXT("/Game/Megascans/3D_Assets/");
	const FName DresserTag(TEXT("AedirDressing"));

	// The broken stones of a scree, the moss and low clumps at a rock's foot, and the dead wood of the woods' floor.
	const TCHAR* const DresserScree[] = { TEXT("MossyStonesPack/SM_MossyStonesPack_00"), TEXT("MossyStonesPack/SM_MossyStonesPack_01"),
		TEXT("MossyStonesPack/SM_MossyStonesPack_02"), TEXT("MossyStonesPack/SM_MossyStonesPack_03") };
	const TCHAR* const DresserMoss[] = { TEXT("IcelandicMossClusters/SM_IcelandicMossClusters_00"), TEXT("IcelandicMossClusters/SM_IcelandicMossClusters_02"),
		TEXT("IcelandicMossClusters/SM_IcelandicMossClusters_05"), TEXT("IcelandicMossClusters/SM_IcelandicMossClusters_07") };
	const TCHAR* const DresserDeadWood[] = { TEXT("FallenPineTree/SM_FallenPineTree"), TEXT("FallenFirTree/SM_FallenFirTree"), TEXT("MossyLog/SM_MossyLog"),
		TEXT("BrokenPineStump/SM_BrokenPineStump"), TEXT("FirTreeStump/SM_FirTreeStump"), TEXT("LichenStump/SM_LichenStump"), TEXT("OldStump/SM_OldStump"),
		TEXT("ForestRootsA/SM_ForestRootsA"), TEXT("ForestRootsB/SM_ForestRootsB") };

	// The way a model's up leans to follow the ground by a share of its slope.
	FQuat DresserLean(const FVector& GroundNormal, float Share)
	{
		const FVector Up = FMath::Lerp(FVector::UpVector, GroundNormal, FMath::Clamp(Share, 0.f, 1.f)).GetSafeNormal();
		return FQuat::FindBetweenNormals(FVector::UpVector, Up);
	}
}

UInstancedStaticMeshComponent* UAedirWorldDresser::MeshesOf(const FString& Model, bool bCollide)
{
	const FString Key = Model + (bCollide ? TEXT("|c") : TEXT("|n"));
	if (TObjectPtr<UInstancedStaticMeshComponent>* Found = Meshes.Find(Key))
	{
		return *Found;
	}
	FString Folder;
	FString Name;
	Model.Split(TEXT("/"), &Folder, &Name);
	UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("%s%s.%s"), DresserScanned, *Model, *Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UInstancedStaticMeshComponent* Instances = nullptr;
	if (Mesh && Dressing)
	{
		Instances = NewObject<UInstancedStaticMeshComponent>(Dressing);
		Instances->SetStaticMesh(Mesh);
		Instances->SetMobility(EComponentMobility::Static);
		if (bCollide)
		{
			Instances->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
		}
		else
		{
			Instances->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
		Instances->SetupAttachment(Dressing->GetRootComponent());
		Instances->RegisterComponent();
		// The copy of the scanned material made for pieces drawn many at once.
		if (UMaterialInterface* Scanned = AedirScannedMaterial::Make(Instances, Folder, false, TEXT("/Game/Aedir/Materials/M_AedirScannedMany.M_AedirScannedMany")))
		{
			for (int32 Slot = 0; Slot < FMath::Max(Instances->GetNumMaterials(), 1); ++Slot)
			{
				Instances->SetMaterial(Slot, Scanned);
			}
		}
	}
	else
	{
		UE_LOG(LogAedir, Warning, TEXT("[Dresser] model %s is missing."), *Model);
	}
	Meshes.Add(Key, Instances);
	return Instances;
}

void UAedirWorldDresser::Queue(UInstancedStaticMeshComponent* Instances, const FTransform& Where)
{
	Pending.FindOrAdd(Instances).Add(Where);
}

bool UAedirWorldDresser::GetOutcropView(int32 Index, FVector2D& OutStandCm, float& OutYaw) const
{
	if (!Outcrops.IsValidIndex(Index))
	{
		return false;
	}
	// Down the hill from it, looking up at its band.
	const FAedirPlanOutcrop& Outcrop = Outcrops[Index];
	OutStandCm = Outcrop.CenterCm + Outcrop.DownhillDir * (Outcrop.BandLengthCm * 0.9f + 600.f);
	OutYaw = FMath::RadiansToDegrees(FMath::Atan2(-Outcrop.DownhillDir.Y, -Outcrop.DownhillDir.X));
	return true;
}

float UAedirWorldDresser::GroundZ(const FVector2D& Cm) const
{
	for (TActorIterator<ALandscapeProxy> It(GetWorld()); It; ++It)
	{
		if (const TOptional<float> Height = It->GetHeightAtLocation(FVector(Cm, 0.0)))
		{
			return Height.GetValue();
		}
	}
	return Land.HeightAt(Cm);
}

const FName UAedirWorldDresser::ScatterTag(TEXT("AedirScatter"));

namespace
{
	// aedir.DressWorld: takes up the old scatter and dresses the land now, around the player start.
	FAutoConsoleCommandWithWorld GAedirDressWorld(TEXT("aedir.DressWorld"), TEXT("Takes up the rocks and dead wood scattered over the open land and dresses the land from its own shape."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			UAedirWorldDresser* Dresser = World ? World->GetSubsystem<UAedirWorldDresser>() : nullptr;
			if (!Dresser)
			{
				return;
			}
			TArray<AActor*> Scattered;
			for (TActorIterator<AActor> It(World); It; ++It)
			{
				if (It->ActorHasTag(UAedirWorldDresser::ScatterTag))
				{
					Scattered.Add(*It);
				}
			}
			for (AActor* Actor : Scattered)
			{
				Actor->Destroy();
			}
			FVector Start = FVector::ZeroVector;
			for (TActorIterator<APlayerStart> It(World); It; ++It)
			{
				Start = It->GetActorLocation();
				break;
			}
			UE_LOG(LogAedir, Log, TEXT("[Dresser] took up %d scattered props."), Scattered.Num());
			Dresser->DressWorld(Start, true);
		}));
}

namespace
{
	// aedir.GoOutcrop <index>: stands the player down the hill from an outcrop, looking up at it.
	FAutoConsoleCommandWithWorldAndArgs GAedirGoOutcrop(TEXT("aedir.GoOutcrop"), TEXT("Stands the player below the outcrop of the given index, facing it."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const UAedirWorldDresser* Dresser = World ? World->GetSubsystem<UAedirWorldDresser>() : nullptr;
			AAedirPlayerCharacter* Player = World ? Cast<AAedirPlayerCharacter>(UGameplayStatics::GetPlayerPawn(World, 0)) : nullptr;
			FVector2D Stand;
			float Yaw = 0.f;
			if (Dresser && Player && Dresser->GetOutcropView(Args.Num() ? FCString::Atoi(*Args[0]) : 0, Stand, Yaw))
			{
				Player->WarpTo(static_cast<float>(Stand.X) / 100.f, static_cast<float>(Stand.Y) / 100.f, Yaw);
			}
		}));
}

void UAedirWorldDresser::DressWorld(const FVector& Start, bool bForce)
{
	const UAedirWorldPlanSettings& S = UAedirWorldPlanSettings::Get();
	if (!S.bDressWorld && !bForce)
	{
		return;
	}
	Dress(FVector2D(Start.X, Start.Y), S.Seed + 303, nullptr);
}

void UAedirWorldDresser::DressVillage(const FVector2D& FocusCm, const FVector2D& CampCm, TFunction<bool(const FVector2D&)> KeepClear)
{
	const UAedirVillageSettings& V = UAedirVillageSettings::Get();
	FAedirPlanAsk Ask;
	Ask.FocusCm = FocusCm;
	Ask.ReachCm = FMath::Max(V.OutcropReachM, V.WoodReachM) * 100.f;
	Ask.OutcropCount = V.OutcropCount;
	Ask.OutcropSpacingCm = V.OutcropSpacingM * 100.f;
	Ask.Ease = V.OutcropEase;
	Ask.MaxTrees = V.WoodMaxTrees;
	Ask.KeepClear = KeepClear;
	// Not only the middle of an outcrop: every rock, stone and tree stood keeps off the village.
	KeepOut = MoveTemp(KeepClear);
	Dress(CampCm, V.Seed + 303, &Ask);
	KeepOut = nullptr;
}

bool UAedirWorldDresser::GetNearestOutcropView(const FVector2D& Cm, FVector2D& OutStandCm, float& OutYaw) const
{
	int32 Best = INDEX_NONE;
	double BestDistance = UE_BIG_NUMBER;
	for (int32 Index = 0; Index < Outcrops.Num(); ++Index)
	{
		const double Distance = FVector2D::DistSquared(Outcrops[Index].CenterCm, Cm);
		if (Distance < BestDistance)
		{
			BestDistance = Distance;
			Best = Index;
		}
	}
	return GetOutcropView(Best, OutStandCm, OutYaw);
}

bool UAedirWorldDresser::Dress(const FVector2D& StartCm, int32 Seed, const FAedirPlanAsk* Ask)
{
	UWorld* World = GetWorld();
	const UAedirWorldPlanSettings& S = UAedirWorldPlanSettings::Get();
	if (!World || Dressing)
	{
		return false;
	}
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (It->ActorHasTag(DresserTag))
		{
			return false;
		}
	}
	const double Began = FPlatformTime::Seconds();
	if (!AedirWorldPlan::SampleLand(World, S.GridStepM * 100.f, Land))
	{
		UE_LOG(LogAedir, Warning, TEXT("[Dresser] no landscape to dress."));
		return false;
	}
	const double Sampled = FPlatformTime::Seconds();

	FActorSpawnParameters Params;
	Params.Name = TEXT("AedirDressing");
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Dressing = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
	Dressing->Tags.Add(DresserTag);
	USceneComponent* Root = NewObject<USceneComponent>(Dressing, TEXT("Root"));
	Root->SetMobility(EComponentMobility::Static);
	Dressing->SetRootComponent(Root);
	Root->RegisterComponent();

	// Grey granite with its lichen, and the mossy hill rock: one family to a stretch of hills.
	Families = {
		{ { TEXT("GraniteRockAssembly/SM_GraniteRockAssembly"), TEXT("MossyRocksA/SM_MossyRocksA"), TEXT("MossyRocksB/SM_MossyRocksB"), TEXT("MossyRock/SM_MossyRock") } },
		{ { TEXT("IcelandicMossyRock/SM_IcelandicMossyRock"), TEXT("IcelandicMossyRocks/SM_IcelandicMossyRocks"), TEXT("MossyRock/SM_MossyRock"), TEXT("GraniteRockAssembly/SM_GraniteRockAssembly") } },
	};
	FRandomStream Random(Seed);
	FAedirPlanAsk RockAsk;
	if (Ask)
	{
		// Rock only as far out as the village settings' outcrop reach; trees to the full reach.
		RockAsk = *Ask;
		RockAsk.ReachCm = FMath::Min(Ask->ReachCm, UAedirVillageSettings::Get().OutcropReachM * 100.f);
	}
	AedirWorldPlan::PlanOutcrops(Land, StartCm, Families.Num(), Outcrops, Ask ? &RockAsk : nullptr);
	for (const FAedirPlanOutcrop& Outcrop : Outcrops)
	{
		StandOutcrop(Outcrop, Random);
	}
	const double Rocked = FPlatformTime::Seconds();
	FAedirPlanAsk WoodAsk;
	if (Ask)
	{
		WoodAsk = *Ask;
		WoodAsk.ReachCm = FMath::Min(Ask->ReachCm, UAedirVillageSettings::Get().WoodReachM * 100.f);
	}
	AedirWorldPlan::PlanTrees(Land, StartCm, Outcrops, Trees, Ask ? &WoodAsk : nullptr);
	const double Planned = FPlatformTime::Seconds();
	StandWoods(Random);
	const double Wooded = FPlatformTime::Seconds();
	// Every piece is handed to its mesh at once.
	for (TPair<UInstancedStaticMeshComponent*, TArray<FTransform>>& Pair : Pending)
	{
		Pair.Key->AddInstances(Pair.Value, false, true, false);
	}
	Pending.Reset();
	int32 Instances = 0;
	for (const TPair<FString, TObjectPtr<UInstancedStaticMeshComponent>>& Pair : Meshes)
	{
		Instances += Pair.Value ? Pair.Value->GetInstanceCount() : 0;
	}
	UE_LOG(LogAedir, Log, TEXT("[Dresser] %s: land %dx%d read in %.0f ms; %d outcrops, %d trees, %d rock and floor pieces in %d meshes; %.0f ms in all."),
		Ask ? TEXT("round the village") : TEXT("the whole land"), Land.SizeX, Land.SizeY, (Sampled - Began) * 1000.0, Outcrops.Num(), Trees.Num(), Instances, Meshes.Num(), (FPlatformTime::Seconds() - Began) * 1000.0);
	UE_LOG(LogAedir, Log, TEXT("[Dresser] rocks planned and laid %.0f ms, trees planned %.0f ms, planted %.0f ms, pieces handed over %.0f ms."),
		(Rocked - Sampled) * 1000.0, (Planned - Rocked) * 1000.0, (Wooded - Planned) * 1000.0, (FPlatformTime::Seconds() - Wooded) * 1000.0);
	for (int32 Index = 0; Index < FMath::Min(Outcrops.Num(), 6); ++Index)
	{
		UE_LOG(LogAedir, Log, TEXT("[Dresser] outcrop %d at %s, family %d, band %.0f m."), Index, *Outcrops[Index].CenterCm.ToString(), Outcrops[Index].Family, Outcrops[Index].BandLengthCm / 100.f);
	}
	return true;
}

void UAedirWorldDresser::StandOutcrop(const FAedirPlanOutcrop& Outcrop, FRandomStream& Random)
{
	const UAedirWorldPlanSettings& S = UAedirWorldPlanSettings::Get();
	if (!Families.IsValidIndex(Outcrop.Family))
	{
		return;
	}
	const FRockFamily& Family = Families[Outcrop.Family];
	const FVector2D Down = Outcrop.DownhillDir;
	const FVector2D Along(-Down.Y, Down.X);
	const float Half = Outcrop.BandLengthCm * 0.5f;
	const int32 Count = Random.RandRange(S.OutcropRocksMinMax.X, S.OutcropRocksMinMax.Y);
	const float MainScale = Random.FRandRange(S.OutcropMainScaleMinMax.X, S.OutcropMainScaleMinMax.Y);
	TArray<FVector> Feet;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		// Spread along the band, biggest in the middle; each a little up or down the slope, as bedrock steps.
		const float T = Count > 1 ? FMath::Lerp(-1.f, 1.f, (Index + Random.FRandRange(-0.3f, 0.3f)) / (Count - 1)) : 0.f;
		const float Across = Random.FRandRange(-0.18f, 0.18f) * Half + (Index % 2 ? 0.08f : -0.08f) * Half;
		const FVector2D P = Outcrop.CenterCm + Along * (T * Half) + Down * Across;
		if (KeepOut && KeepOut(P))
		{
			continue;
		}
		const float Share = FMath::Lerp(S.OutcropSideShareMinMax.Y, S.OutcropSideShareMinMax.X, FMath::Abs(T));
		const float Scale = MainScale * (Index == Count / 2 ? 1.f : Share * Random.FRandRange(0.85f, 1.15f));
		const FString& Model = Family.Rocks[Index == Count / 2 ? 0 : Random.RandHelper(Family.Rocks.Num())];
		UInstancedStaticMeshComponent* Rocks = MeshesOf(Model, true);
		if (!Rocks || !Rocks->GetStaticMesh())
		{
			continue;
		}
		const FBox Box = Rocks->GetStaticMesh()->GetBoundingBox();
		const float Height = static_cast<float>(Box.GetSize().Z) * Scale;
		const float Reach = static_cast<float>(FMath::Max(Box.GetExtent().X, Box.GetExtent().Y)) * Scale;
		// Laid with its length along the band, either way round, leaning with the hill.
		const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(Along.Y, Along.X)) + Random.FRandRange(-25.f, 25.f) + (Random.FRand() < 0.5f ? 180.f : 0.f);
		const FQuat Turn = DresserLean(Land.NormalAt(P), S.OutcropLeanWithSlope) * FQuat(FVector::UpVector, FMath::DegreesToRadians(Yaw));
		// Sunk by a share of its height under the ground at its middle, and never standing proud of the ground downhill of it.
		const float Middle = GroundZ(P);
		const float Lowest = FMath::Min(Middle, GroundZ(P + Down * Reach * 0.8f));
		const float Buried = Random.FRandRange(S.OutcropBuriedShareMinMax.X, S.OutcropBuriedShareMinMax.Y);
		const float Bottom = FMath::Min(Middle - Buried * Height, Lowest - 0.05f * Height);
		const FVector At(P.X, P.Y, Bottom - static_cast<float>(Box.Min.Z) * Scale);
		Queue(Rocks, FTransform(Turn, At, FVector(Scale)));
		Feet.Add(FVector(P.X, P.Y, Reach));
	}
	if (Feet.IsEmpty())
	{
		return;
	}
	// Scree: broken stones spilled downhill of the band, thicker and bigger close under it, a few rolled further.
	const int32 Stones = Random.RandRange(S.OutcropScreeMinMax.X, S.OutcropScreeMinMax.Y);
	for (int32 Index = 0; Index < Stones; ++Index)
	{
		const FVector& From = Feet[Random.RandHelper(Feet.Num())];
		const float Far = FMath::Square(Random.FRand());
		const FVector2D P = FVector2D(From.X, From.Y) + Down * (From.Z * 0.6f + FMath::Lerp(S.OutcropScreeReachMinMax.X, S.OutcropScreeReachMinMax.Y, Far) * 100.f)
			+ Along * Random.FRandRange(-0.6f, 0.6f) * (From.Z + 150.f);
		if (KeepOut && KeepOut(P))
		{
			continue;
		}
		UInstancedStaticMeshComponent* Scree = MeshesOf(DresserScree[Random.RandHelper(UE_ARRAY_COUNT(DresserScree))], false);
		if (!Scree || !Scree->GetStaticMesh())
		{
			continue;
		}
		const float Scale = Random.FRandRange(0.7f, 1.6f) * FMath::Lerp(1.f, 0.6f, Far);
		const FBox Box = Scree->GetStaticMesh()->GetBoundingBox();
		const FQuat Turn = DresserLean(Land.NormalAt(P), 0.9f) * FQuat(FVector::UpVector, Random.FRandRange(0.f, UE_TWO_PI));
		const FVector At(P.X, P.Y, GroundZ(P) - static_cast<float>(Box.Min.Z + Box.GetSize().Z * 0.2f) * Scale);
		Queue(Scree, FTransform(Turn, At, FVector(Scale)));
	}
	// Moss and low clumps at the feet of the rocks.
	for (const FVector& Foot : Feet)
	{
		const int32 Clumps = Random.RandRange(S.OutcropMossMinMax.X, S.OutcropMossMinMax.Y);
		for (int32 Index = 0; Index < Clumps; ++Index)
		{
			const float Angle = Random.FRandRange(0.f, UE_TWO_PI);
			const FVector2D P = FVector2D(Foot.X, Foot.Y) + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Foot.Z * Random.FRandRange(0.7f, 1.1f);
			if (KeepOut && KeepOut(P))
			{
				continue;
			}
			UInstancedStaticMeshComponent* Moss = MeshesOf(DresserMoss[Random.RandHelper(UE_ARRAY_COUNT(DresserMoss))], false);
			if (!Moss || !Moss->GetStaticMesh())
			{
				continue;
			}
			const FBox Box = Moss->GetStaticMesh()->GetBoundingBox();
			const float Scale = Random.FRandRange(0.6f, 1.2f);
			const FQuat Turn = DresserLean(Land.NormalAt(P), 1.f) * FQuat(FVector::UpVector, Random.FRandRange(0.f, UE_TWO_PI));
			Queue(Moss, FTransform(Turn, FVector(P.X, P.Y, GroundZ(P) - static_cast<float>(Box.Min.Z) * Scale - 3.f), FVector(Scale)));
		}
	}
}

void UAedirWorldDresser::StandWoods(FRandomStream& Random)
{
	const UAedirWorldPlanSettings& S = UAedirWorldPlanSettings::Get();
	UAedirFoliageSubsystem* Foliage = GetWorld()->GetSubsystem<UAedirFoliageSubsystem>();
	if (!Foliage || Trees.IsEmpty())
	{
		return;
	}
	TArray<FTransform> Places;
	Places.Reserve(Trees.Num());
	int32 Deep = 0;
	for (const FAedirPlanTree& Tree : Trees)
	{
		// Sunk a hand into the ground, so a root flare on a slope never floats.
		const FVector At(Tree.Cm.X, Tree.Cm.Y, GroundZ(Tree.Cm) - 8.f);
		Places.Add(FTransform(FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f), At, FVector(Tree.Scale)));
		Deep += Tree.Cover > 0.5f ? 1 : 0;
	}
	Foliage->PlantTreesAt(Places);

	// The wood floor's dead wood: fallen trunks, stumps, roots and branches among the trees.
	const int32 Dead = FMath::RoundToInt(Deep * S.WoodDeadPerHundred / 100.f);
	for (int32 Index = 0, Tries = 0; Index < Dead && Tries < Dead * 6; ++Tries)
	{
		const FAedirPlanTree& Near = Trees[Random.RandHelper(Trees.Num())];
		if (Near.Cover < 0.5f)
		{
			continue;
		}
		const float Angle = Random.FRandRange(0.f, UE_TWO_PI);
		const FVector2D P = Near.Cm + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Random.FRandRange(150.f, 350.f);
		if (KeepOut && KeepOut(P))
		{
			continue;
		}
		UInstancedStaticMeshComponent* Wood = MeshesOf(DresserDeadWood[Random.RandHelper(UE_ARRAY_COUNT(DresserDeadWood))], true);
		if (!Wood || !Wood->GetStaticMesh())
		{
			continue;
		}
		const FBox Box = Wood->GetStaticMesh()->GetBoundingBox();
		const float Scale = Random.FRandRange(0.85f, 1.2f);
		const FQuat Turn = DresserLean(Land.NormalAt(P), 0.8f) * FQuat(FVector::UpVector, Random.FRandRange(0.f, UE_TWO_PI));
		Queue(Wood, FTransform(Turn, FVector(P.X, P.Y, GroundZ(P) - static_cast<float>(Box.Min.Z) * Scale - 6.f), FVector(Scale)));
		++Index;
	}
}
