#include "Combat/AedirDustPuff.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"

#include "Aedir.h"
#include "Weather/AedirWeatherManager.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Engine/HitResult.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "Components/CapsuleComponent.h"

namespace
{
	TAutoConsoleVariable<int32> CVarAedirDustLog(TEXT("aedir.DustLog"), 0, TEXT("Logs every puff of dust thrown or held back, how strong, and how many hang in the air (1)."));
	// Cooldown entries older than this are let go, so the list of sources stays short.
	constexpr double DustSourceForgetSeconds = 5.0;

	const TCHAR* const DustPuffPlanePath = TEXT("/Engine/BasicShapes/Plane.Plane");
	const TCHAR* const DustPuffMaterialPath = TEXT("/Game/Aedir/Materials/M_AedirPrecip.M_AedirPrecip");
	constexpr float DustPuffPlaneCm = 100.f;
}

AAedirDustPuff::AAedirDustPuff()
{
	PrimaryActorTick.bCanEverTick = true;
	SetActorEnableCollision(false);
	Puffs = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Puffs"));
	Puffs->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Puffs->SetCastShadow(false);
	Puffs->SetMobility(EComponentMobility::Movable);
	SetRootComponent(Puffs);
}

void AAedirDustPuff::Spawn(UWorld* World, const FVector& Point, const FVector& Normal, float Strength)
{
	Spawn(World, Point, Normal, Strength, GetDefault<AAedirDustPuff>()->Look);
}

void AAedirDustPuff::Spawn(UWorld* World, const FVector& Point, const FVector& Normal, float Strength, const FAedirDustLook& InLook)
{
	if (!World || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	// So many hanging in the air already, one more is not seen among them: it is not thrown.
	UAedirDustSubsystem* Dust = World->GetSubsystem<UAedirDustSubsystem>();
	if (Dust && Dust->LivePuffs >= GetDefault<AAedirDustPuff>()->MaxLivePuffs)
	{
		++Dust->PuffsHeldBack;
		UE_CLOG(IsLogging(), LogAedir, Log, TEXT("[Dust] puff held back: %d already in the air"), Dust->LivePuffs);
		return;
	}
	AAedirDustPuff* Puff = nullptr;
	while (Dust && !Puff && !Dust->SparePuffs.IsEmpty())
	{
		Puff = Dust->SparePuffs.Pop(EAllowShrinking::No);
		Puff = IsValid(Puff) ? Puff : nullptr;
	}
	if (Puff)
	{
		Puff->SetActorLocation(Point, false, nullptr, ETeleportType::TeleportPhysics);
		Puff->SetActorHiddenInGame(false);
		Puff->SetActorTickEnabled(true);
	}
	else
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Puff = World->SpawnActor<AAedirDustPuff>(AAedirDustPuff::StaticClass(), FTransform(Point), Params);
	}
	if (Puff)
	{
		if (Dust)
		{
			++Dust->LivePuffs;
			++Dust->PuffsThrown;
			Puff->bCounted = true;
		}
		Puff->Look = InLook;
		Puff->Begin(Normal.GetSafeNormal(), FMath::Clamp(Strength, 0.f, 1.f));
		UE_CLOG(IsLogging() && Dust, LogAedir, Log, TEXT("[Dust] puff %d of %d specks, strength %.2f, at %s; %d in the air"), Dust->PuffsThrown, Puff->Places.Num(), Strength, *Point.ToCompactString(), Dust->LivePuffs);
	}
}

bool AAedirDustPuff::Knock(UWorld* World, const UObject* Source, const FVector& Point, const FVector& Normal, float EnergyJoules, const FVector2D& JoulesMinMax, const TCHAR* What)
{
	float Strength = 0.f;
	if (!World || !StrengthFromJoules(EnergyJoules, JoulesMinMax, Strength) || !ClaimSource(World, Source))
	{
		return false;
	}
	UE_CLOG(IsLogging(), LogAedir, Log, TEXT("[Dust] %s's %s at %.0f J, strength %.2f"), *GetNameSafe(Source), What, EnergyJoules, Strength);
	Spawn(World, Point, Normal, Strength);
	return true;
}

bool AAedirDustPuff::StrengthFromJoules(float EnergyJoules, const FVector2D& JoulesMinMax, float& OutStrength)
{
	const float From = static_cast<float>(JoulesMinMax.X);
	if (EnergyJoules < From)
	{
		return false;
	}
	OutStrength = FMath::Clamp((EnergyJoules - From) / FMath::Max(static_cast<float>(JoulesMinMax.Y) - From, 1.f), 0.f, 1.f);
	return true;
}

bool AAedirDustPuff::ClaimSource(UWorld* World, const UObject* Source)
{
	UAedirDustSubsystem* Dust = World ? World->GetSubsystem<UAedirDustSubsystem>() : nullptr;
	if (!Dust || !Source)
	{
		return Dust != nullptr;
	}
	const double Now = World->GetTimeSeconds();
	const FObjectKey Key(Source);
	if (const double* Last = Dust->LastPuffTime.Find(Key); Last && Now - *Last < GetDefault<AAedirDustPuff>()->SourceCooldownSeconds)
	{
		UE_CLOG(IsLogging(), LogAedir, Log, TEXT("[Dust] %s puffed %.2f s ago: held back"), *GetNameSafe(Source), Now - *Last);
		return false;
	}
	if (Dust->LastPuffTime.Num() > 64)
	{
		for (auto It = Dust->LastPuffTime.CreateIterator(); It; ++It)
		{
			if (Now - It.Value() > DustSourceForgetSeconds)
			{
				It.RemoveCurrent();
			}
		}
	}
	Dust->LastPuffTime.Add(Key, Now);
	return true;
}

EAedirDustGround AAedirDustPuff::GroundOf(const FHitResult& Hit)
{
	const AActor* Actor = Hit.GetActor();
	if (Cast<APawn>(Actor) || (Actor && Cast<APawn>(Actor->GetAttachParentActor())))
	{
		return EAedirDustGround::Body;
	}
	// The ground's own kind of surface, as the footsteps read it: stone or concrete, and wood.
	if (const UPhysicalMaterial* Physical = Hit.PhysMaterial.Get())
	{
		const EPhysicalSurface Surface = Physical->SurfaceType.GetValue();
		if (Surface == SurfaceType2)
		{
			return EAedirDustGround::Stone;
		}
		if (Surface == SurfaceType3)
		{
			return EAedirDustGround::Wood;
		}
	}
	// A thing without a kind of its own is told by its name and its material's; a tree's trunk is the meadow's standing capsule.
	const UPrimitiveComponent* Component = Hit.GetComponent();
	if (Actor && Actor->ActorHasTag(TEXT("AedirMeadow")) && Cast<UCapsuleComponent>(Component))
	{
		return EAedirDustGround::Wood;
	}
	const UMaterialInterface* Material = Component ? Component->GetMaterial(0) : nullptr;
	const UStaticMeshComponent* Shape = Cast<UStaticMeshComponent>(Component);
	const FString Name = GetNameSafe(Actor) + TEXT(" ") + GetNameSafe(Component) + TEXT(" ") + GetNameSafe(Material) + TEXT(" ") + GetNameSafe(Shape ? Shape->GetStaticMesh() : nullptr);
	static const TCHAR* const StoneWords[] = { TEXT("Stone"), TEXT("Rock"), TEXT("Cobble"), TEXT("Concrete"), TEXT("Brick"), TEXT("Tile"), TEXT("Wall"), TEXT("Marble") };
	static const TCHAR* const MetalWords[] = { TEXT("Metal"), TEXT("Iron"), TEXT("Steel"), TEXT("Anvil"), TEXT("Bronze") };
	static const TCHAR* const WoodWords[] = { TEXT("Wood"), TEXT("Log"), TEXT("Tree"), TEXT("Plank"), TEXT("Table"), TEXT("Crate"), TEXT("Barrel"), TEXT("Fence") };
	for (const TCHAR* Word : WoodWords)
	{
		if (Name.Contains(Word))
		{
			return EAedirDustGround::Wood;
		}
	}
	for (const TCHAR* Word : MetalWords)
	{
		if (Name.Contains(Word))
		{
			return EAedirDustGround::Metal;
		}
	}
	for (const TCHAR* Word : StoneWords)
	{
		if (Name.Contains(Word))
		{
			return EAedirDustGround::Stone;
		}
	}
	return EAedirDustGround::Dry;
}

float AAedirDustPuff::GroundShare(EAedirDustGround Ground)
{
	const AAedirDustPuff* Defaults = GetDefault<AAedirDustPuff>();
	switch (Ground)
	{
	case EAedirDustGround::Body: return Defaults->BodyDustShare;
	case EAedirDustGround::Wood: return Defaults->WoodDustShare;
	case EAedirDustGround::Stone: return Defaults->StoneDustShare;
	case EAedirDustGround::Metal: return Defaults->MetalDustShare;
	default: return 1.f;
	}
}

const FAedirDustLook& AAedirDustPuff::LookOf(EAedirDustGround Ground)
{
	const AAedirDustPuff* Defaults = GetDefault<AAedirDustPuff>();
	switch (Ground)
	{
	case EAedirDustGround::Dry: return Defaults->EarthLook;
	case EAedirDustGround::Wood: return Defaults->WoodLook;
	case EAedirDustGround::Stone: return Defaults->StoneLook;
	default: return Defaults->Look;
	}
}

bool AAedirDustPuff::IsLogging()
{
	return CVarAedirDustLog.GetValueOnGameThread() != 0;
}

void AAedirDustPuff::EndPlay(const EEndPlayReason::Type Reason)
{
	if (bCounted)
	{
		if (UAedirDustSubsystem* Dust = GetWorld() ? GetWorld()->GetSubsystem<UAedirDustSubsystem>() : nullptr)
		{
			Dust->LivePuffs = FMath::Max(Dust->LivePuffs - 1, 0);
		}
		bCounted = false;
	}
	Super::EndPlay(Reason);
}

void AAedirDustPuff::Finish()
{
	UAedirDustSubsystem* Dust = GetWorld() ? GetWorld()->GetSubsystem<UAedirDustSubsystem>() : nullptr;
	if (!Dust || !Material)
	{
		Destroy();
		return;
	}
	if (bCounted)
	{
		Dust->LivePuffs = FMath::Max(Dust->LivePuffs - 1, 0);
		bCounted = false;
	}
	Puffs->ClearInstances();
	SetActorHiddenInGame(true);
	SetActorTickEnabled(false);
	Dust->SparePuffs.Add(this);
}

void AAedirDustPuff::Begin(const FVector& Normal, float Strength)
{
	UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, DustPuffPlanePath, nullptr, LOAD_NoWarn | LOAD_Quiet);
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, DustPuffMaterialPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Plane || !Base)
	{
		Destroy();
		return;
	}
	Amount = FMath::Lerp(0.5f, 1.f, Strength);
	Age = 0.f;
	Places.Reset();
	Speeds.Reset();
	Sizes.Reset();
	Material = Material ? Material.Get() : UMaterialInstanceDynamic::Create(Base, this);
	const float Daylight = AAedirWeatherManager::GetDaylight(GetWorld());
	DaylightOpacity = FMath::Lerp(NightOpacityShare, 1.f, Daylight);
	Material->SetVectorParameterValue(TEXT("Color"), Look.Color * FMath::Lerp(NightColorShare, 1.f, Daylight));
	Material->SetScalarParameterValue(TEXT("Strength"), Look.Opacity * DaylightOpacity * Amount);
	Puffs->SetStaticMesh(Plane);
	Puffs->SetMaterial(0, Material);
	// Thrown back off the skin the way the blow came, spread wide, a little rising.
	const int32 Count = FMath::Max(1, FMath::RoundToInt(Look.Specks * Amount));
	TArray<FTransform> Start;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const FVector Spread = FMath::VRandCone(Normal, FMath::DegreesToRadians(70.f));
		Speeds.Add((Spread + FVector(0.f, 0.f, 0.25f)) * Look.ThrowSpeed * Amount * FMath::FRandRange(0.4f, 1.f));
		Places.Add(Normal * 3.f + FMath::VRand() * 2.f);
		Sizes.Add(FMath::FRandRange(0.7f, 1.3f));
		Start.Add(FTransform(FQuat::Identity, Places.Last(), FVector(0.f)));
	}
	Puffs->AddInstances(Start, false, false);
}

void AAedirDustPuff::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Age += DeltaSeconds;
	const float Life = FMath::Max(Look.LifeSeconds * FMath::Lerp(0.7f, 1.f, Amount), 0.05f);
	if (Age >= Life || !Material)
	{
		Finish();
		return;
	}
	const float T = Age / Life;
	// Thick at once, thinning to nothing.
	Material->SetScalarParameterValue(TEXT("Strength"), Look.Opacity * DaylightOpacity * Amount * FMath::Square(1.f - T));
	FVector Eye = GetActorLocation() + FVector(100.f, 0.f, 0.f);
	if (const APlayerController* Viewer = GetWorld()->GetFirstPlayerController(); Viewer && Viewer->PlayerCameraManager)
	{
		Eye = Viewer->PlayerCameraManager->GetCameraLocation();
	}
	const FVector Middle = GetActorLocation();
	const FQuat Facing = FRotationMatrix::MakeFromZ((Eye - Middle).GetSafeNormal()).ToQuat();
	const float Grow = FMath::Lerp(Look.StartSizeCm, Look.EndSizeCm * FMath::Lerp(0.6f, 1.f, Amount), 1.f - FMath::Square(1.f - T));
	TArray<FTransform> Now;
	for (int32 Index = 0; Index < Places.Num(); ++Index)
	{
		// Slowed by a share a second and carried as far as that slowing gives over the step, the same at any frame rate.
		const float Kept = FMath::Exp(-Look.Drag * DeltaSeconds);
		Places[Index] += Speeds[Index] * (Look.Drag > KINDA_SMALL_NUMBER ? (1.f - Kept) / Look.Drag : DeltaSeconds);
		Speeds[Index] *= Kept;
		const float Size = Grow * Sizes[Index] / DustPuffPlaneCm;
		Now.Add(FTransform(Facing, Places[Index], FVector(Size, Size, 1.f)));
	}
	// The moved instances alone go to the renderer; marking the render state dirty would build the whole mesh again each frame.
	Puffs->BatchUpdateInstancesTransforms(0, Now, false, false, true);
}
