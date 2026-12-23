#include "Wounds/AedirBloodSubsystem.h"


#include "Aedir.h"
#include "Wounds/AedirHitchLog.h"
#include "Components/DecalComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/AssetManager.h"
#include "Engine/HitResult.h"
#include "Engine/StreamableManager.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Math/RotationMatrix.h"
#include "ProceduralMeshComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "UObject/SoftObjectPath.h"

namespace
{
	// Drops of blood are a few millimetres across: each flying drop is under a centimetre.
	// A drop of the burst is drawn this much longer along its way for each cm/s it goes at.
	constexpr float AedirBurstStretchPerCmPerSecond = 0.012f;
	constexpr float BloodDropScale = 0.0055f;
	constexpr float BloodDropLifeSpan = 4.f;
	constexpr float BloodDropStartOutCm = 6.f;
	constexpr float BloodDropLinearDamping = 0.05f;
	constexpr float BloodCutSpeedMin = 280.f;
	constexpr float BloodCutSpeedMax = 900.f;
	constexpr float BloodPunctureSpeedMin = 60.f;
	constexpr float BloodPunctureSpeedMax = 180.f;
	constexpr float BloodSeverityMinSpeedScale = 0.6f;
	constexpr float BloodSplatDepth = 6.f;
	constexpr float BloodSplatRadiusPerScale = 8.f;
	constexpr float BloodSplatMinScale = 0.05f;
	constexpr float BloodSplatFadeStartFraction = 0.9f;
	constexpr float BloodSplatFadeDurationFraction = 0.1f;
	// A drop that lands leaves a spot a few centimetres across, not a hand-sized splash.
	constexpr float BloodDropHitSplatScale = 0.24f;

	struct FBloodMaterialSlot
	{
		explicit FBloodMaterialSlot(const TCHAR* Path)
			: Soft(FSoftObjectPath(FString(Path)))
		{
		}

		TSoftObjectPtr<UMaterialInterface> Soft;
		TWeakObjectPtr<UMaterialInterface> Material;
		bool bMissing = false;
	};

	// Loads the material once; a missing asset is logged a single time and the blood visual is skipped from then on.
	UMaterialInterface* BloodResolveMaterial(FBloodMaterialSlot& Slot)
	{
		if (UMaterialInterface* Loaded = Slot.Material.Get())
		{
			return Loaded;
		}

		if (Slot.bMissing)
		{
			return nullptr;
		}

		if (UMaterialInterface* Loaded = Slot.Soft.LoadSynchronous())
		{
			Slot.Material = Loaded;
			return Loaded;
		}

		Slot.bMissing = true;
		UE_LOG(LogAedir, Warning, TEXT("Blood material %s is missing, blood splats are skipped"), *Slot.Soft.ToSoftObjectPath().ToString());
		return nullptr;
	}

	FBloodMaterialSlot& BloodSplatSlot()
	{
		static FBloodMaterialSlot Slot(TEXT("/Game/Aedir/Materials/M_Blood_Splat.M_Blood_Splat"));
		return Slot;
	}

	FBloodMaterialSlot& BloodDropSlot()
	{
		static FBloodMaterialSlot Slot(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		return Slot;
	}

	bool BloodCanSpawn(const UWorld* World)
	{
		return World && World->GetNetMode() != NM_DedicatedServer;
	}
}

AAedirBloodDrop::AAedirBloodDrop()
{
	PrimaryActorTick.bCanEverTick = false;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereMesh(TEXT("/Engine/BasicShapes/Sphere.Sphere"));

	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	RootComponent = Mesh;

	if (SphereMesh.Succeeded())
	{
		Mesh->SetStaticMesh(SphereMesh.Object);
	}

	Mesh->SetRelativeScale3D(FVector(BloodDropScale));
	Mesh->SetCastShadow(false);
	Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	// A drop is of a kind nothing else blocks, not even another drop: as world-dynamic they struck each other leaving the
	// wound and all burst in the air within a few hundredths of a second, so no spray was ever seen.
	Mesh->SetCollisionObjectType(ECC_Destructible);
	Mesh->SetCollisionResponseToAllChannels(ECR_Ignore);
	Mesh->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
	Mesh->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
	// So small and so fast, a drop stepped through the ground between two frames and never left a mark: it is swept.
	Mesh->BodyInstance.bUseCCD = true;
	Mesh->SetSimulatePhysics(true);
	Mesh->SetEnableGravity(true);
	Mesh->SetLinearDamping(BloodDropLinearDamping);
	Mesh->SetNotifyRigidBodyCollision(true);
	Mesh->OnComponentHit.AddDynamic(this, &AAedirBloodDrop::OnDropHit);
}

void AAedirBloodDrop::Launch(const FVector& Location, const FVector& Velocity, UMaterialInterface* Material, float Size)
{
	SizeShare = FMath::Clamp(Size, 0.05f, 1.f);
	bSplatted = false;
	bParked = false;
	SetActorLocationAndRotation(Location, FRotator::ZeroRotator, false, nullptr, ETeleportType::ResetPhysics);
	Mesh->SetRelativeScale3D(FVector(BloodDropScale * SizeShare));
	if (Material && Mesh->GetMaterial(0) != Material)
	{
		Mesh->SetMaterial(0, Material);
	}
	SetActorHiddenInGame(false);
	Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Mesh->SetSimulatePhysics(true);
	Mesh->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
	Mesh->SetPhysicsLinearVelocity(Velocity);
	SetLifeSpan(BloodDropLifeSpan);
	LaunchedFrom = GetActorLocation();
}

void AAedirBloodDrop::Park()
{
	bParked = true;
	bSplatted = true;
	Mesh->SetSimulatePhysics(false);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetActorHiddenInGame(true);
	SetLifeSpan(0.f);
}

void AAedirBloodDrop::LifeSpanExpired()
{
	// Its time up before it landed: put away, as one that landed is.
	if (UAedirBloodSubsystem* Blood = GetWorld() ? GetWorld()->GetSubsystem<UAedirBloodSubsystem>() : nullptr)
	{
		Blood->ReturnDrop(this);
		return;
	}
	Super::LifeSpanExpired();
}

void AAedirBloodDrop::OnDropHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComponent, FVector NormalImpulse, const FHitResult& Hit)
{
	AEDIR_HITCH_SCOPE("DropHit");
	if (bSplatted)
	{
		return;
	}

	bSplatted = true;
	UE_LOG(LogAedir, Verbose, TEXT("[Blood] drop hit %s after %.2f s at %s, %.0f cm out along the ground from %s"), *GetNameSafe(OtherActor), GetGameTimeSinceCreation(), *Hit.ImpactPoint.ToCompactString(), FVector::Dist2D(LaunchedFrom, Hit.ImpactPoint), *LaunchedFrom.ToCompactString());

	UAedirBloodSubsystem* Blood = GetWorld() ? GetWorld()->GetSubsystem<UAedirBloodSubsystem>() : nullptr;
	if (!Blood)
	{
		Destroy();
		return;
	}
	Blood->SpawnSplat(Hit.ImpactPoint, Hit.ImpactNormal, BloodDropHitSplatScale * SizeShare);
	Blood->ReturnDrop(this);
}

AAedirBloodBurst::AAedirBloodBurst()
{
	PrimaryActorTick.bCanEverTick = true;
	Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Mesh"));
	RootComponent = Mesh;
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCastShadow(false);
}

void AAedirBloodBurst::Throw(TArray<FAedirBurstDrop>&& Thrown, UMaterialInterface* Material)
{
	AEDIR_HITCH_SCOPE("BurstThrow");
	Drops = MoveTemp(Thrown);
	Build(true);
	if (Material)
	{
		Mesh->SetMaterial(0, Material);
	}
}

void AAedirBloodBurst::Tick(float DeltaSeconds)
{
	AEDIR_HITCH_SCOPE("BurstTick");
	Super::Tick(DeltaSeconds);
	const FVector Gravity(0.f, 0.f, GetWorld() ? GetWorld()->GetGravityZ() : -980.f);
	bool bAny = false;
	for (FAedirBurstDrop& Drop : Drops)
	{
		Drop.Age += DeltaSeconds;
		// One yet to leave.
		if (Drop.Age < 0.f)
		{
			bAny = true;
			continue;
		}
		Drop.Velocity += Gravity * DeltaSeconds;
		Drop.At += Drop.Velocity * DeltaSeconds;
		bAny |= Drop.Age < Drop.Life;
	}
	if (!bAny)
	{
		Destroy();
		return;
	}
	Build(false);
}

void AAedirBloodBurst::Build(bool bFirst)
{
	// Each drop a small eight-sided stone, drawn out the way it goes, shrinking away as its time runs out.
	TArray<FVector> Vertices;
	TArray<FVector> Normals;
	TArray<int32> Triangles;
	Vertices.Reserve(Drops.Num() * 6);
	Normals.Reserve(Drops.Num() * 6);
	for (const FAedirBurstDrop& Drop : Drops)
	{
		const int32 First = Vertices.Num();
		const float Left = Drop.Age < 0.f ? 0.f : FMath::Clamp(1.f - Drop.Age / FMath::Max(Drop.Life, KINDA_SMALL_NUMBER), 0.f, 1.f);
		const float Radius = Drop.Radius * FMath::Sqrt(Left);
		const FMatrix Frame = FRotationMatrix::MakeFromX(Drop.Velocity.IsNearlyZero() ? FVector::UpVector : Drop.Velocity);
		const float Stretch = 1.f + static_cast<float>(Drop.Velocity.Size()) * AedirBurstStretchPerCmPerSecond;
		const FVector X = Frame.GetUnitAxis(EAxis::X);
		const FVector Y = Frame.GetUnitAxis(EAxis::Y);
		const FVector Z = Frame.GetUnitAxis(EAxis::Z);
		for (const FVector& Way : { X, -X, Y, -Y, Z, -Z })
		{
			const bool bAlong = Vertices.Num() - First < 2;
			Vertices.Add(Drop.At + Way * (Radius * (bAlong ? Stretch : 1.f)));
			Normals.Add(Way);
		}
		if (bFirst)
		{
			static const int32 Faces[24] = { 0, 4, 2, 0, 3, 4, 0, 5, 3, 0, 2, 5, 1, 2, 4, 1, 4, 3, 1, 3, 5, 1, 5, 2 };
			for (const int32 Corner : Faces)
			{
				Triangles.Add(First + Corner);
			}
		}
	}
	const TArray<FVector2D> NoUvs;
	const TArray<FLinearColor> NoColors;
	const TArray<FProcMeshTangent> NoTangents;
	if (bFirst)
	{
		Mesh->CreateMeshSection_LinearColor(0, Vertices, Triangles, Normals, NoUvs, NoColors, NoTangents, false);
	}
	else
	{
		Mesh->UpdateMeshSection_LinearColor(0, Vertices, Normals, NoUvs, NoColors, NoTangents);
	}
}

bool UAedirBloodSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld();
}

void UAedirBloodSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (!BloodCanSpawn(&InWorld) || WoundAssets.IsValid() || !UAssetManager::IsInitialized())
	{
		return;
	}
	// The wounds' own materials, and all of the layers under the skin with the open skins that show them.
	TArray<FSoftObjectPath> Paths = {
		FSoftObjectPath(TEXT("/Game/Aedir/Materials/M_AedirBloodSkin.M_AedirBloodSkin")),
		FSoftObjectPath(TEXT("/Game/Aedir/Materials/M_BloodRun.M_BloodRun")),
		FSoftObjectPath(TEXT("/Game/Aedir/Materials/M_Wound_Cut.M_Wound_Cut")),
		FSoftObjectPath(TEXT("/Game/Aedir/Materials/M_Wound_Bruise.M_Wound_Bruise")),
		FSoftObjectPath(TEXT("/Game/Aedir/Materials/M_Blood_Splat.M_Blood_Splat")),
	};
	// The registry may not have gone through that folder yet as the world begins: it is gone through now, it is small.
	TArray<FAssetData> Layers;
	IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	Registry.ScanPathsSynchronous({ TEXT("/Game/Aedir/Characters/Anatomy") });
	Registry.GetAssetsByPath(FName(TEXT("/Game/Aedir/Characters/Anatomy")), Layers, false);
	for (const FAssetData& Layer : Layers)
	{
		Paths.AddUnique(Layer.GetSoftObjectPath());
	}
	const double Began = FPlatformTime::Seconds();
	const int32 Count = Paths.Num();
	WoundAssets = UAssetManager::GetStreamableManager().RequestAsyncLoad(Paths, FStreamableDelegate::CreateWeakLambda(this, [Began, Count]()
	{
		UE_LOG(LogAedir, Log, TEXT("[Blood] %d wound assets loaded in the background in %.1f s"), Count, FPlatformTime::Seconds() - Began);
	}), FStreamableManager::AsyncLoadHighPriority, true);
	UE_LOG(LogAedir, Log, TEXT("[Blood] loading %d wound assets in the background"), Count);
}

TStatId UAedirBloodSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UAedirBloodSubsystem, STATGROUP_Tickables);
}

void UAedirBloodSubsystem::Tick(float DeltaTime)
{
	AEDIR_HITCH_SCOPE("BloodTick");
	Super::Tick(DeltaTime);
	const UWorld* World = GetWorld();
	// Drops made ahead, a few a frame, for the next sprays to take.
	Ready.RemoveAll([](const TWeakObjectPtr<AAedirBloodDrop>& Drop) { return !Drop.IsValid(); });
	for (int32 Made = 0; World && BloodCanSpawn(World) && Made < DropsMadePerFrame && Ready.Num() < DropsKeptReady; ++Made)
	{
		AAedirBloodDrop* Drop = MakeDrop(FVector::ZeroVector);
		if (!Drop)
		{
			break;
		}
		Drop->Park();
		Ready.Add(Drop);
	}
	// After a great deal of blood more are put away than are kept ready: the oldest of those over twice as many go, one a frame.
	if (Ready.Num() > 2 * DropsKeptReady)
	{
		if (AAedirBloodDrop* Spare = Ready[0].Get())
		{
			Spare->Destroy();
		}
		Ready.RemoveAt(0);
	}
	if (Waiting.IsEmpty() || !World)
	{
		return;
	}
	const double Now = World->GetTimeSeconds();
	for (int32 Index = 0; Index < Waiting.Num();)
	{
		if (Waiting[Index].At > Now)
		{
			++Index;
			continue;
		}
		const FAedirSprayDrop Drop = Waiting[Index];
		Waiting.RemoveAtSwap(Index);
		FVector From = Drop.Local;
		if (const USceneComponent* Off = Drop.Off.Get())
		{
			const USkeletalMeshComponent* Skin = Cast<USkeletalMeshComponent>(Off);
			From = (Skin && !Drop.Bone.IsNone() ? Skin->GetBoneTransform(Drop.Bone) : Off->GetComponentTransform()).TransformPosition(Drop.Local);
		}
		// Out of the wound a little first, so a drop does not start inside the body it came from.
		SpawnDrop(From + Drop.Velocity.GetSafeNormal() * BloodDropStartOutCm, Drop.Velocity, Drop.Size);
	}
}

void UAedirBloodSubsystem::SpawnDrop(const FVector& Location, const FVector& Velocity, float Size)
{
	AEDIR_HITCH_SCOPE("SpawnDrop");
	UWorld* World = GetWorld();
	if (!BloodCanSpawn(World))
	{
		return;
	}

	PruneDrops();
	while (Drops.Num() >= MaxDrops)
	{
		if (AAedirBloodDrop* Oldest = Drops[0].Get())
		{
			ReturnDrop(Oldest);
		}

		Drops.RemoveAt(0);
	}

	// One put away if there is one, else a new one.
	AAedirBloodDrop* Drop = nullptr;
	while (!Drop && !Ready.IsEmpty())
	{
		Drop = Ready.Pop(EAllowShrinking::No).Get();
	}
	if (!Drop)
	{
		Drop = MakeDrop(Location);
	}
	if (!Drop)
	{
		return;
	}

	Drop->Launch(Location, Velocity, GetDropMaterial(), Size);
	Drops.Add(Drop);
}

AAedirBloodDrop* UAedirBloodSubsystem::MakeDrop(const FVector& Location)
{
	AEDIR_HITCH_SCOPE("MakeDrop");
	FActorSpawnParameters SpawnParameters;
	SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	return GetWorld()->SpawnActor<AAedirBloodDrop>(AAedirBloodDrop::StaticClass(), Location, FRotator::ZeroRotator, SpawnParameters);
}

void UAedirBloodSubsystem::ReturnDrop(AAedirBloodDrop* Drop)
{
	if (!Drop || Drop->IsParked())
	{
		return;
	}
	Drop->Park();
	Ready.Add(Drop);
}

void UAedirBloodSubsystem::SpawnSpray(const FVector& Location, const FVector& Direction, float Severity, EAedirWoundType Type, const FVector& Outward, float Force,
	USceneComponent* Body, FName BodyBone, USceneComponent* Striker, FName StrikerBone)
{
	if (Type == EAedirWoundType::Bruise || !BloodCanSpawn(GetWorld()))
	{
		return;
	}

	FVector SprayDirection = Direction.GetSafeNormal();
	if (SprayDirection.IsNearlyZero())
	{
		SprayDirection = FVector::UpVector;
	}

	// The burst of the moment, on the skin where it opened and off it.
	FActorSpawnParameters BurstParameters;
	BurstParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (AAedirBloodBurst* Burst = GetWorld()->SpawnActor<AAedirBloodBurst>(AAedirBloodBurst::StaticClass(), Location, FRotator::ZeroRotator, BurstParameters))
	{
		const FVector Off = Outward.GetSafeNormal();
		const float Share = FMath::Clamp(Severity, 0.f, 1.f);
		TArray<FAedirBurstDrop> Thrown;
		const float Thrust = FMath::Clamp(Force, 0.f, 1.f);
		Thrown.SetNum(FMath::Max(FMath::RoundToInt(FMath::Lerp(static_cast<float>(BurstDropsMin), static_cast<float>(BurstDropsMax), Share) * Thrust), 0));
		for (FAedirBurstDrop& Drop : Thrown)
		{
			Drop.Velocity = Random.VRandCone(Off.IsNearlyZero() ? SprayDirection : Off, FMath::DegreesToRadians(BurstConeDegrees)) * (Random.FRandRange(BurstSpeedMin, FMath::Max(BurstSpeedMin, BurstSpeedMax) * FMath::Lerp(BloodSeverityMinSpeedScale, 1.f, Share)) * Thrust);
			Drop.Radius = Random.FRandRange(FMath::Min(BurstDropMinCm, BurstDropMaxCm), BurstDropMaxCm);
			Drop.Age = -Random.FRandRange(0.f, FMath::Max(SprayOverSeconds, 0.f));
			Drop.Life = Random.FRandRange(FMath::Min(BurstMinSeconds, BurstMaxSeconds), BurstMaxSeconds);
		}
		Burst->Throw(MoveTemp(Thrown), GetDropMaterial());
	}

	const bool bCut = Type == EAedirWoundType::Cut;
	// A slow blow lets out fewer drops, and does not throw them far.
	const float Thrust = FMath::Clamp(Force, 0.f, 1.f);
	const int32 DropCount = FMath::RoundToInt(Thrust * (bCut
		? Random.RandRange(FMath::Min(CutDropsMin, CutDropsMax), FMath::Max(CutDropsMin, CutDropsMax))
		: Random.RandRange(FMath::Min(PunctureDropsMin, PunctureDropsMax), FMath::Max(PunctureDropsMin, PunctureDropsMax))));
	const float MinSpeed = bCut ? BloodCutSpeedMin : BloodPunctureSpeedMin;
	const float MaxSpeed = bCut ? BloodCutSpeedMax : BloodPunctureSpeedMax;
	const float SeverityScale = FMath::Lerp(BloodSeverityMinSpeedScale, 1.f, FMath::Clamp(Severity, 0.f, 1.f)) * SpraySpeedShare * Thrust;
	const float ConeHalfAngleRad = FMath::DegreesToRadians(SprayConeDegrees);

	const double Now = GetWorld()->GetTimeSeconds();
	int32 OffStriker = 0;
	for (int32 Index = 0; Index < DropCount; ++Index)
	{
		const FVector DropDirection = Random.VRandCone(SprayDirection, ConeHalfAngleRad);
		const float Speed = static_cast<float>(Random.FRandRange(MinSpeed, MaxSpeed)) * SeverityScale;
		FAedirSprayDrop& Drop = Waiting.AddDefaulted_GetRef();
		Drop.At = Now + Random.FRandRange(0.f, FMath::Max(SprayOverSeconds, 0.f));
		Drop.Velocity = DropDirection * Speed;
		// Many small ones and few large.
		Drop.Size = FMath::Lerp(FMath::Min(SprayDropSizeMin, SprayDropSizeMax), SprayDropSizeMax, FMath::Square(Random.FRand()));
		const bool bOffStriker = Striker && Random.FRand() < SprayFromWeaponShare;
		const FName Bone = bOffStriker ? StrikerBone : BodyBone;
		USceneComponent* Off = bOffStriker ? Striker : Body;
		const USkeletalMeshComponent* Skin = Cast<USkeletalMeshComponent>(Off);
		const FVector From = bOffStriker && !Skin ? Location + Striker->GetForwardVector() * Random.FRandRange(-SprayWeaponSpreadCm, SprayWeaponSpreadCm) : Location;
		Drop.Off = Off;
		Drop.Bone = Bone;
		Drop.Local = !Off ? From : (Skin && !Bone.IsNone() ? Skin->GetBoneTransform(Bone) : Off->GetComponentTransform()).InverseTransformPosition(From);
		OffStriker += bOffStriker ? 1 : 0;
	}
	UE_LOG(LogAedir, Log, TEXT("[Blood] spray of %d drops (%d of them off %s) at %s towards %s, severity %.2f, force %.2f, %d drops flying"), DropCount, OffStriker, *GetNameSafe(Striker ? Striker->GetOwner() : nullptr), *Location.ToCompactString(), *SprayDirection.ToCompactString(), Severity, Thrust, Drops.Num());
}

bool UAedirBloodSubsystem::IsBloodAt(const FVector& Location, float RadiusCm)
{
	for (const TWeakObjectPtr<UDecalComponent>& Splat : Splats)
	{
		if (const UDecalComponent* Decal = Splat.Get(); Decal && FVector::DistSquared(Decal->GetComponentLocation(), Location) < FMath::Square(RadiusCm + Decal->DecalSize.Y))
		{
			return true;
		}
	}
	return false;
}

int32 UAedirBloodSubsystem::CountBloodAt(const FVector& Location, float RadiusCm) const
{
	int32 Count = 0;
	for (const TWeakObjectPtr<UDecalComponent>& Splat : Splats)
	{
		if (const UDecalComponent* Decal = Splat.Get(); Decal && FVector::DistSquared(Decal->GetComponentLocation(), Location) < FMath::Square(RadiusCm + Decal->DecalSize.Y))
		{
			++Count;
		}
	}
	return Count;
}

void UAedirBloodSubsystem::SpawnSplat(const FVector& Location, const FVector& Normal, float Scale)
{
	AEDIR_HITCH_SCOPE("SpawnSplat");
	UWorld* World = GetWorld();
	if (!BloodCanSpawn(World))
	{
		return;
	}

	UMaterialInterface* Base = BloodResolveMaterial(BloodSplatSlot());
	if (!Base)
	{
		return;
	}

	PruneSplats();
	while (Splats.Num() >= MaxSplats)
	{
		// A splat's component hangs on the world's settings, which are never destroyed: the component itself goes.
		if (UDecalComponent* Oldest = Splats[0].Get())
		{
			Oldest->DestroyComponent();
		}

		Splats.RemoveAt(0);
	}

	FVector SurfaceNormal = Normal.GetSafeNormal();
	if (SurfaceNormal.IsNearlyZero())
	{
		SurfaceNormal = FVector::UpVector;
	}

	FRotator Rotation = FRotationMatrix::MakeFromX(-SurfaceNormal).Rotator();
	Rotation.Roll = static_cast<float>(Random.FRandRange(0.0, 360.0));

	const float SplatScale = FMath::Max(Scale, BloodSplatMinScale);
	FVector SplatSize(BloodSplatDepth, BloodSplatRadiusPerScale * SplatScale, BloodSplatRadiusPerScale * SplatScale);

	// Landing on blood already lying on the ground it pools: down a slope it runs on downhill, on the level it spreads.
	FVector Where = Location;
	if (SurfaceNormal.Z > 0.5)
	{
		int32 Under = 0;
		for (const TWeakObjectPtr<UDecalComponent>& Splat : Splats)
		{
			if (const UDecalComponent* Lying = Splat.Get(); Lying && FVector::DistSquared(Lying->GetComponentLocation(), Location) < FMath::Square(PoolRadiusCm + Lying->DecalSize.Y * 0.5))
			{
				++Under;
			}
		}
		if (Under > 0)
		{
			const float Slope = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(SurfaceNormal.Z), -1.f, 1.f)));
			const FVector Downhill = FVector::VectorPlaneProject(FVector::DownVector, SurfaceNormal).GetSafeNormal();
			if (Slope > PoolLevelDegrees && !Downhill.IsNearlyZero())
			{
				const float Steep = FMath::Sin(FMath::DegreesToRadians(Slope)) / FMath::Max(FMath::Sin(FMath::DegreesToRadians(PoolRunSlopeDegrees)), 0.01f);
				const float Run = FMath::Min(PoolRunCmPerDrop * Under * Steep, PoolRunMaxCm) * static_cast<float>(Random.FRandRange(0.6, 1.0));
				Where += Downhill * Run;
				// Drawn out along the way it runs: the decal's Z side lies downhill.
				Rotation = FRotationMatrix::MakeFromXZ(-SurfaceNormal, Downhill).Rotator();
				SplatSize.Z *= 1.f + FMath::Min(Run / FMath::Max(SplatSize.Z * 2.f, 1.f), 2.f);
				SplatSize.Y *= 0.75f;
			}
			else
			{
				SplatSize.Y *= FMath::Min(1.f + PoolSpreadPerDrop * Under, PoolSpreadMax);
				SplatSize.Z *= FMath::Min(1.f + PoolSpreadPerDrop * Under, PoolSpreadMax);
			}
		}
	}

	// Every splat looks the same until it fades, which the decal does itself: they all wear one material.
	if (!SplatMaterial)
	{
		SplatMaterial = UMaterialInstanceDynamic::Create(Base, this);
		SplatMaterial->SetScalarParameterValue(FName(TEXT("Fade")), 1.f);
	}

	UDecalComponent* Decal = UGameplayStatics::SpawnDecalAtLocation(World, SplatMaterial, SplatSize, Where, Rotation, 0.f);
	if (!Decal)
	{
		return;
	}

	Decal->SetFadeScreenSize(0.f);
	Decal->SetFadeOut(SplatLifetime * BloodSplatFadeStartFraction, SplatLifetime * BloodSplatFadeDurationFraction, true);
	Splats.Add(Decal);
}

UMaterialInterface* UAedirBloodSubsystem::GetDropMaterial()
{
	if (!DropMaterial)
	{
		if (UMaterialInterface* Base = BloodResolveMaterial(BloodDropSlot()))
		{
			DropMaterial = UMaterialInstanceDynamic::Create(Base, this);
			DropMaterial->SetVectorParameterValue(FName(TEXT("Color")), FLinearColor(0.55f, 0.01f, 0.02f, 1.f));
		}
	}

	return DropMaterial;
}

void UAedirBloodSubsystem::PruneDrops()
{
	Drops.RemoveAll([](const TWeakObjectPtr<AAedirBloodDrop>& Drop)
	{
		return !Drop.IsValid() || Drop->IsParked();
	});
}

void UAedirBloodSubsystem::PruneSplats()
{
	Splats.RemoveAll([](const TWeakObjectPtr<UDecalComponent>& Splat)
	{
		return !Splat.IsValid();
	});
}
