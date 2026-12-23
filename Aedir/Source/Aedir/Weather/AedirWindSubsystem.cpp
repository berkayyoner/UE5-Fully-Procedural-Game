#include "Weather/AedirWindSubsystem.h"

#include "Aedir.h"
#include "ClothingSystemRuntimeTypes.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/WindDirectionalSourceComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "SceneInterface.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Graphics/AedirFoliageSubsystem.h"
#include "GroomAsset.h"
#include "GroomComponent.h"
#include "UObject/UObjectIterator.h"

namespace
{
	TAutoConsoleVariable<int32> CVarAedirWind(TEXT("aedir.Wind"), 1, TEXT("Hair, worn cloth and the flames of fires feel the wind of the weather (1), or hang in still air (0)."));
	TAutoConsoleVariable<float> CVarAedirWindShare(TEXT("aedir.WindShare"), -1.f, TEXT("Dev: holds the wind on hair, cloth and flames at this strength (0 dead calm to 1 the wildest storm) whatever the weather; below 0 it follows the weather."));
	TAutoConsoleVariable<int32> CVarAedirWindLog(TEXT("aedir.WindLog"), 0, TEXT("Logs the wind on hair, cloth and flames twice a second: its strength, gust and speed, and how far the player's cloth and the near fires are blown."));

	// Twice a second is often enough to follow a gust in the log.
	constexpr float WindLogSeconds = 0.5f;
	// The lowest share of a cloth's points is taken as its hem.
	constexpr float WindHemShare = 0.2f;
}

bool UAedirWindSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld();
}

const UAedirWindSubsystem* UAedirWindSubsystem::Find(const UWorld* World)
{
	return World ? World->GetSubsystem<UAedirWindSubsystem>() : nullptr;
}

TStatId UAedirWindSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UAedirWindSubsystem, STATGROUP_Tickables);
}

void UAedirWindSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	GustPhase = FMath::FRandRange(0.f, 100.f);
	// Cloth is blown by the wind sources of the scene: one that blows everywhere, kept out of the level file.
	FActorSpawnParameters Spawn;
	Spawn.ObjectFlags |= RF_Transient;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ClothWindActor = InWorld.SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Spawn);
	if (ClothWindActor)
	{
		ClothWind = NewObject<UWindDirectionalSourceComponent>(ClothWindActor, TEXT("ClothWind"));
		ClothWind->SetMobility(EComponentMobility::Movable);
		ClothWindActor->SetRootComponent(ClothWind);
		ClothWind->RegisterComponent();
		ClothWind->SetStrength(1.f);
		ClothWind->SetSpeed(0.f);
		ClothWind->SetMinimumGustAmount(0.f);
		ClothWind->SetMaximumGustAmount(0.f);
	}
}

void UAedirWindSubsystem::Deinitialize()
{
	ForgetHair();
	Super::Deinitialize();
}

void UAedirWindSubsystem::Tick(float DeltaTime)
{
	UWorld* World = GetWorld();
	if (!World || !World->HasBegunPlay())
	{
		return;
	}
	const UAedirFoliageSubsystem* Foliage = World->GetSubsystem<UAedirFoliageSubsystem>();
	const bool bOn = CVarAedirWind.GetValueOnGameThread() != 0;
	const float Held = CVarAedirWindShare.GetValueOnGameThread();
	Share = !bOn ? 0.f : Held >= 0.f ? FMath::Min(Held, 1.f) : Foliage ? FMath::Clamp(Foliage->GetWindShare(), 0.f, 1.f) : 0.f;

	// The gusts come quicker the wilder the wind; how far along the gusts are is carried on from frame to frame, so that a
	// quickening wind does not sweep through many gusts at once.
	GustPhase += DeltaTime / FMath::Max(FMath::Lerp(GustSecondsMinMax.X, GustSecondsMinMax.Y, static_cast<double>(Share)), 0.1);
	const float Gust = FMath::Clamp(1.4f * FMath::PerlinNoise1D(GustPhase) + 0.6f * FMath::PerlinNoise1D(GustPhase * 2.7f + 31.7f), -1.f, 1.f);
	const float Turn = FMath::Lerp(GustTurnDegreesMinMax.X, GustTurnDegreesMinMax.Y, static_cast<double>(Share)) * FMath::PerlinNoise1D(GustPhase * 0.6f + 53.1f);
	const float Steady = FMath::Lerp(WindSpeedMinMax.X, WindSpeedMinMax.Y, static_cast<double>(Share));
	SpeedMetres = bOn ? FMath::Max(0.f, Steady * (1.f + FMath::Lerp(GustShareMinMax.X, GustShareMinMax.Y, static_cast<double>(Share)) * Gust)) : 0.f;
	GustyShare = FMath::Clamp((SpeedMetres - WindSpeedMinMax.X) / FMath::Max(WindSpeedMinMax.Y - WindSpeedMinMax.X, 0.01), 0.0, 1.0);
	const FVector Way = UAedirFoliageSubsystem::GetWindDirection().RotateAngleAxis(Turn, FVector::UpVector);
	Velocity = Way * SpeedMetres * 100.f;

	BlowOnCloth();
	HairLookLeft -= DeltaTime;
	if (HairLookLeft <= 0.f)
	{
		HairLookLeft = HairLookSeconds;
		LookForHair();
	}
	BlowOnHair();

	if (CVarAedirWindLog.GetValueOnGameThread() != 0)
	{
		LogLeft -= DeltaTime;
		if (LogLeft <= 0.f)
		{
			LogLeft = WindLogSeconds;
			LogWind();
		}
	}
}

void UAedirWindSubsystem::BlowOnCloth()
{
	if (!ClothWind || !ClothWindActor)
	{
		return;
	}
	// The source blows along its own forward way, in metres a second.
	ClothWindActor->SetActorRotation(Velocity.IsNearlyZero() ? FRotator::ZeroRotator : Velocity.Rotation());
	ClothWind->SetSpeed(SpeedMetres * ClothWindShare);
}

void UAedirWindSubsystem::LookForHair()
{
	const UWorld* World = GetWorld();
	for (TObjectIterator<UGroomComponent> It; It; ++It)
	{
		UGroomAsset* Asset = It->GroomAsset;
		if (!Asset || It->GetWorld() != World || Grooms.ContainsByPredicate([Asset](const FHairGroom& Known) { return Known.Asset.Get() == Asset; }))
		{
			continue;
		}
		FHairGroom& Groom = Grooms.AddDefaulted_GetRef();
		Groom.Asset = Asset;
		for (const FHairGroupsPhysics& Group : Asset->GetHairGroupsPhysics())
		{
			Groom.StillAir.Add(Group.ExternalForces.AirVelocity);
		}
	}
}

void UAedirWindSubsystem::BlowOnHair()
{
	// The strands' simulation takes the air round them from the groom each frame, on top of what the head does; every head of
	// the same hair stands in the same wind.
	const FVector Air = Velocity * HairWindShare;
	for (int32 Index = Grooms.Num() - 1; Index >= 0; --Index)
	{
		UGroomAsset* Asset = Grooms[Index].Asset.Get();
		if (!Asset)
		{
			Grooms.RemoveAtSwap(Index);
			continue;
		}
		TArray<FHairGroupsPhysics>& Groups = Asset->GetHairGroupsPhysics();
		for (int32 Group = 0; Group < Groups.Num() && Group < Grooms[Index].StillAir.Num(); ++Group)
		{
			Groups[Group].ExternalForces.AirVelocity = Grooms[Index].StillAir[Group] + Air;
		}
	}
}

void UAedirWindSubsystem::ForgetHair()
{
	// The groom is shared with the editor and every other world: it is left as it was styled.
	for (const FHairGroom& Groom : Grooms)
	{
		if (UGroomAsset* Asset = Groom.Asset.Get())
		{
			TArray<FHairGroupsPhysics>& Groups = Asset->GetHairGroupsPhysics();
			for (int32 Group = 0; Group < Groups.Num() && Group < Groom.StillAir.Num(); ++Group)
			{
				Groups[Group].ExternalForces.AirVelocity = Groom.StillAir[Group];
			}
		}
	}
	Grooms.Reset();
}

void UAedirWindSubsystem::LogWind() const
{
	const UWorld* World = GetWorld();
	const APlayerController* Viewer = World->GetFirstPlayerController();
	const APawn* Body = Viewer ? Viewer->GetPawn() : nullptr;
	// Measured along the weather's way even in still air, so that still and blowing can be told apart.
	const FVector Way = UAedirFoliageSubsystem::GetWindDirection();
	// How far the player's worn cloth is carried downwind of the body: all its points, and its hem.
	int32 Points = 0;
	double Downwind = 0.0;
	double Hem = 0.0;
	int32 HemPoints = 0;
	if (Body)
	{
		TArray<AActor*> Worn;
		Body->GetAttachedActors(Worn, true, true);
		Worn.Add(const_cast<APawn*>(Body));
		TArray<FVector> Cloth;
		for (const AActor* Thing : Worn)
		{
			TArray<USkeletalMeshComponent*> Parts;
			Thing->GetComponents<USkeletalMeshComponent>(Parts);
			for (const USkeletalMeshComponent* Part : Parts)
			{
				if (!Part->GetSkeletalMeshAsset() || Part->GetSkeletalMeshAsset()->GetMeshClothingAssets().IsEmpty())
				{
					continue;
				}
				for (const TPair<int32, FClothSimulData>& Entry : Part->GetCurrentClothingData_GameThread())
				{
					for (const FVector3f& At : Entry.Value.Positions)
					{
						Cloth.Add(Entry.Value.Transform.TransformPosition(FVector(At)));
					}
				}
			}
		}
		Cloth.Sort([](const FVector& A, const FVector& B) { return A.Z < B.Z; });
		Points = Cloth.Num();
		HemPoints = FMath::Max(1, FMath::RoundToInt(Points * WindHemShare));
		for (int32 Index = 0; Index < Points; ++Index)
		{
			const double Along = FVector::DotProduct(Cloth[Index] - Body->GetActorLocation(), Way);
			Downwind += Along;
			if (Index < HemPoints)
			{
				Hem += Along;
			}
		}
	}
	// What the cloth is given: the scene's wind where the body stands.
	FVector SceneWay = FVector::ZeroVector;
	float SceneSpeed = 0.f;
	float GustLow = 0.f;
	float GustHigh = 0.f;
	if (Body && World->Scene)
	{
		World->Scene->GetWindParameters_GameThread(Body->GetActorLocation(), SceneWay, SceneSpeed, GustLow, GustHigh);
	}
	UE_LOG(LogAedir, Display, TEXT("[Wind] t %.2f share %.3f gusty %.3f speed %.2f m/s yaw %.1f | hair grooms %d air %.0f cm/s | cloth wind %.2f m/s, %d points downwind %.2f cm hem %.2f cm"),
		World->GetTimeSeconds(), Share, GustyShare, SpeedMetres, Velocity.IsNearlyZero() ? 0.f : Velocity.Rotation().Yaw, Grooms.Num(), Velocity.Size() * HairWindShare,
		SceneSpeed, Points, Points ? Downwind / Points : 0.0, Points ? Hem / HemPoints : 0.0);
}
