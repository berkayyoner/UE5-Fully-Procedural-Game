#include "Wounds/AedirBloodSubsystem.h"


#include "Aedir.h"
#include "Wounds/AedirHitchLog.h"
#include "Components/DecalComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/AssetManager.h"
#include "Engine/HitResult.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Math/RotationMatrix.h"
#include "ProceduralMeshComponent.h"
#include "UObject/SoftObjectPath.h"
#include "Weather/AedirWeatherManager.h"

namespace
{
	constexpr float BloodDropStartOutCm = 6.f;
	constexpr float BloodCutSpeedMin = 280.f;
	constexpr float BloodCutSpeedMax = 900.f;
	constexpr float BloodPunctureSpeedMin = 60.f;
	constexpr float BloodPunctureSpeedMax = 180.f;
	constexpr float BloodSeverityMinSpeedScale = 0.6f;
	// Large drops leave a little slower than the rest of a spray.
	constexpr float BloodLargeDropSpeedShare = 0.8f;
	// How far a stain reaches either way off the ground (cm): no further than the ground's own unevenness, so it does not
	// paint a hand or a cut-off piece lying near it in flat red.
	constexpr float BloodSplatDepth = 1.5f;
	constexpr float BloodSplatMinRadiusCm = 0.4f;
	constexpr float BloodSplatFadeStartFraction = 0.9f;
	constexpr float BloodSplatFadeDurationFraction = 0.1f;
	// A drop's eight-sided shape: its front, its tail and four round its middle, and the faces between them.
	constexpr int32 BloodDropCorners = 6;
	constexpr int32 BloodDropFaces[24] = { 0, 4, 2, 0, 3, 4, 0, 5, 3, 0, 2, 5, 1, 2, 4, 1, 4, 3, 1, 3, 5, 1, 5, 2 };
	// The round middle of a drop lies this share of its radius ahead of its centre: round in front, drawn out behind.
	constexpr float BloodDropMiddleAhead = 0.2f;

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
		UE_LOG(LogAedir, Warning, TEXT("Blood material %s is missing, that blood is not drawn"), *Slot.Soft.ToSoftObjectPath().ToString());
		return nullptr;
	}

	FBloodMaterialSlot& BloodSplatSlot()
	{
		static FBloodMaterialSlot Slot(TEXT("/Game/Aedir/Materials/M_Blood_Splat.M_Blood_Splat"));
		return Slot;
	}

	FBloodMaterialSlot& BloodDropSlot()
	{
		static FBloodMaterialSlot Slot(TEXT("/Game/Aedir/Materials/M_BloodDrop.M_BloodDrop"));
		return Slot;
	}

	FBloodMaterialSlot& BloodMistSlot()
	{
		static FBloodMaterialSlot Slot(TEXT("/Game/Aedir/Materials/M_BloodMist.M_BloodMist"));
		return Slot;
	}

	bool BloodCanSpawn(const UWorld* World)
	{
		return World && World->GetNetMode() != NM_DedicatedServer;
	}

	TAutoConsoleVariable<int32> CVarAedirBloodLog(TEXT("aedir.BloodLog"), 0, TEXT("Log each blood stain as it lands: how big, how it came in and how far it is drawn out (1)."));
}

AAedirBloodFlight::AAedirBloodFlight()
{
	PrimaryActorTick.bCanEverTick = false;
	Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Mesh"));
	RootComponent = Mesh;
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCastShadow(false);
	Mesh->bUseAsyncCooking = false;
}

void AAedirBloodFlight::Draw(const TArray<FAedirFlyingDrop>& Drops, UMaterialInterface* DropLook, UMaterialInterface* MistLook, float StretchSeconds, float TailShare, float MostStretch)
{
	AEDIR_HITCH_SCOPE("DropDraw");
	for (int32 Section = 0; Section < 2; ++Section)
	{
		const bool bMist = Section == 1;
		int32 Count = 0;
		const FAedirFlyingDrop* First = nullptr;
		for (const FAedirFlyingDrop& Drop : Drops)
		{
			if (Drop.bMist == bMist)
			{
				First = First ? First : &Drop;
				++Count;
			}
		}
		if (Count == 0)
		{
			if (Room[Section] > 0)
			{
				Mesh->SetMeshSectionVisible(Section, false);
			}
			continue;
		}
		const bool bGrow = Count > Room[Section];
		if (bGrow)
		{
			Room[Section] = FMath::Max(64, static_cast<int32>(FMath::RoundUpToPowerOfTwo(static_cast<uint32>(Count))));
		}
		TArray<FVector> Vertices;
		TArray<FVector> Normals;
		Vertices.Reserve(Room[Section] * BloodDropCorners);
		Normals.Reserve(Room[Section] * BloodDropCorners);
		for (const FAedirFlyingDrop& Drop : Drops)
		{
			if (Drop.bMist != bMist)
			{
				continue;
			}
			const float Speed = static_cast<float>(Drop.Velocity.Size());
			const FMatrix Frame = FRotationMatrix::MakeFromX(Speed > KINDA_SMALL_NUMBER ? Drop.Velocity : FVector::DownVector);
			const FVector X = Frame.GetUnitAxis(EAxis::X);
			const FVector Y = Frame.GetUnitAxis(EAxis::Y);
			const FVector Z = Frame.GetUnitAxis(EAxis::Z);
			// A mist speck fades away by shrinking as its moment runs out.
			const float Radius = bMist ? Drop.Radius * FMath::Sqrt(FMath::Clamp(1.f - Drop.Age / FMath::Max(Drop.Life, KINDA_SMALL_NUMBER), 0.f, 1.f)) : Drop.Radius;
			const float Back = FMath::Min(Radius * TailShare + Speed * StretchSeconds, Radius * MostStretch);
			const FVector Middle = Drop.At + X * (Radius * BloodDropMiddleAhead);
			Vertices.Append({ Middle + X * Radius, Drop.At - X * Back, Middle + Y * Radius, Middle - Y * Radius, Middle + Z * Radius, Middle - Z * Radius });
			Normals.Append({ X, -X, Y, -Y, Z, -Z });
		}
		// The room not used now is drawn as nothing, every corner at one point.
		while (Vertices.Num() < Room[Section] * BloodDropCorners)
		{
			Vertices.Add(First->At);
			Normals.Add(FVector::UpVector);
		}
		const TArray<FVector2D> NoUvs;
		const TArray<FLinearColor> NoColors;
		const TArray<FProcMeshTangent> NoTangents;
		if (bGrow)
		{
			TArray<int32> Triangles;
			Triangles.Reserve(Room[Section] * 24);
			for (int32 Index = 0; Index < Room[Section]; ++Index)
			{
				for (const int32 Corner : BloodDropFaces)
				{
					Triangles.Add(Index * BloodDropCorners + Corner);
				}
			}
			Mesh->CreateMeshSection_LinearColor(Section, Vertices, Triangles, Normals, NoUvs, NoColors, NoTangents, false);
			Mesh->SetMaterial(Section, bMist ? MistLook : DropLook);
		}
		else
		{
			Mesh->UpdateMeshSection_LinearColor(Section, Vertices, Normals, NoUvs, NoColors, NoTangents);
			Mesh->SetMeshSectionVisible(Section, true);
		}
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
		FSoftObjectPath(TEXT("/Game/Aedir/Materials/M_BloodDrop.M_BloodDrop")),
		FSoftObjectPath(TEXT("/Game/Aedir/Materials/M_BloodMist.M_BloodMist")),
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
	if (!World || !BloodCanSpawn(World))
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
		Throw(From + Drop.Velocity.GetSafeNormal() * (Drop.bMist ? 1.f : BloodDropStartOutCm), Drop.Velocity, Drop.Size, Drop.bMist, Drop.bMarks);
	}
	Fly(DeltaTime);
}

void UAedirBloodSubsystem::Throw(const FVector& Location, const FVector& Velocity, float Radius, bool bMist, bool bMarks, float Life)
{
	while (Flying.Num() >= FMath::Max(MaxDrops, 1))
	{
		Flying.RemoveAt(0, EAllowShrinking::No);
	}
	FAedirFlyingDrop& Drop = Flying.AddDefaulted_GetRef();
	Drop.At = Location;
	Drop.Velocity = Velocity;
	Drop.Radius = Radius;
	Drop.bMist = bMist;
	Drop.bMarks = bMarks && !bMist;
	Drop.Life = Life > 0.f ? Life : DropLifeSeconds;
}

void UAedirBloodSubsystem::Fly(float DeltaTime)
{
	AEDIR_HITCH_SCOPE("DropFly");
	UWorld* World = GetWorld();
	if (Flying.IsEmpty() && !Flight)
	{
		return;
	}
	const FVector Gravity(0.f, 0.f, World->GetGravityZ());
	FCollisionObjectQueryParams Solid;
	Solid.AddObjectTypesToQuery(ECC_WorldStatic);
	Solid.AddObjectTypesToQuery(ECC_WorldDynamic);
	const FCollisionQueryParams Query(SCENE_QUERY_STAT(AedirBloodDrop), false);
	for (int32 Index = Flying.Num() - 1; Index >= 0; --Index)
	{
		FAedirFlyingDrop& Drop = Flying[Index];
		Drop.Age += DeltaTime;
		if (Drop.Age >= Drop.Life)
		{
			Flying.RemoveAtSwap(Index, EAllowShrinking::No);
			continue;
		}
		// Mist hangs in the air, slowed fast; a drop falls with little to slow it.
		Drop.Velocity = (Drop.Velocity + Gravity * DeltaTime * (Drop.bMist ? 0.3f : 1.f)) * FMath::Max(1.f - (Drop.bMist ? MistDragPerSecond : DropDragPerSecond) * DeltaTime, 0.f);
		const FVector To = Drop.At + Drop.Velocity * DeltaTime;
		FHitResult Hit;
		if (Drop.bMarks && World->LineTraceSingleByObjectType(Hit, Drop.At, To, Solid, Query))
		{
			const float Spread = FMath::Lerp(static_cast<float>(StainSpreadMinMax.X), static_cast<float>(StainSpreadMinMax.Y), FMath::Clamp(static_cast<float>(Drop.Velocity.Size()) / StainFastCmPerSec, 0.f, 1.f));
			UE_CLOG(CVarAedirBloodLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[Blood] a drop of %.2f cm lands on %s after %.2f s"), Drop.Radius, *GetNameSafe(Hit.GetComponent()), Drop.Age);
			// A body or a cut-off piece carries its own blood on its skin: a drop ends on it without a stain.
			const UPrimitiveComponent* Struck = Hit.GetComponent();
			if (!Cast<USkeletalMeshComponent>(Struck) && !Cast<UProceduralMeshComponent>(Struck))
			{
				SpawnSplat(Hit.ImpactPoint, Hit.ImpactNormal, Drop.Radius * Spread, Drop.Velocity);
			}
			Flying.RemoveAtSwap(Index, EAllowShrinking::No);
			continue;
		}
		Drop.At = To;
	}
	if (!Flight)
	{
		FActorSpawnParameters Parameters;
		Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Parameters.ObjectFlags |= RF_Transient;
		Flight = World->SpawnActor<AAedirBloodFlight>(AAedirBloodFlight::StaticClass(), FTransform::Identity, Parameters);
	}
	if (Flight)
	{
		Flight->Draw(Flying, GetDropMaterial(), GetMistMaterial(), DropStretchSeconds, DropTailShare, DropMostStretch);
	}
}

void UAedirBloodSubsystem::SpawnDrop(const FVector& Location, const FVector& Velocity, float Size)
{
	if (!BloodCanSpawn(GetWorld()))
	{
		return;
	}
	const float Share = FMath::Clamp(Size, 0.f, 1.f);
	Throw(Location, Velocity, FMath::Lerp(static_cast<float>(SizedDropRadiusMinMaxCm.X), static_cast<float>(SizedDropRadiusMinMaxCm.Y), Share), false, true);
}

void UAedirBloodSubsystem::SpawnSpray(const FVector& Location, const FVector& Direction, float Severity, EAedirWoundType Type, const FVector& Outward, float Force,
	USceneComponent* Body, FName BodyBone, USceneComponent* Striker, FName StrikerBone)
{
	AEDIR_HITCH_SCOPE("SpraySpawn");
	if (Type == EAedirWoundType::Bruise || !BloodCanSpawn(GetWorld()))
	{
		return;
	}

	FVector SprayDirection = Direction.GetSafeNormal();
	if (SprayDirection.IsNearlyZero())
	{
		SprayDirection = FVector::UpVector;
	}
	const float Share = FMath::Clamp(Severity, 0.f, 1.f);
	const float Thrust = FMath::Clamp(Force, 0.f, 1.f);

	// The burst of the moment, on the skin where it opened and off it: small drops seen a fraction of a second.
	const FVector Off = Outward.GetSafeNormal().IsNearlyZero() ? SprayDirection : Outward.GetSafeNormal();
	const int32 BurstCount = FMath::Max(FMath::RoundToInt(FMath::Lerp(static_cast<float>(BurstDropsMinMax.X), static_cast<float>(BurstDropsMinMax.Y), Share) * Thrust), 0);
	const double Now = GetWorld()->GetTimeSeconds();
	for (int32 Index = 0; Index < BurstCount; ++Index)
	{
		const float Speed = Random.FRandRange(BurstSpeedMinMax.X, FMath::Max(BurstSpeedMinMax.X, BurstSpeedMinMax.Y) * FMath::Lerp(BloodSeverityMinSpeedScale, 1.f, Share)) * Thrust;
		const float Life = Random.FRandRange(FMath::Min(BurstLifeMinMaxSeconds.X, BurstLifeMinMaxSeconds.Y), BurstLifeMinMaxSeconds.Y);
		const float Radius = Random.FRandRange(FMath::Min(BurstDropRadiusMinMaxCm.X, BurstDropRadiusMinMaxCm.Y), BurstDropRadiusMinMaxCm.Y);
		Throw(Location, Random.VRandCone(Off, FMath::DegreesToRadians(BurstConeDegrees)) * Speed, Radius, false, false, Life);
	}

	const bool bCut = Type == EAedirWoundType::Cut;
	// A slow blow lets out fewer drops, and does not throw them far.
	const FIntPoint& Counts = bCut ? CutDropsMinMax : PunctureDropsMinMax;
	const int32 DropCount = FMath::RoundToInt(Thrust * Random.RandRange(FMath::Min(Counts.X, Counts.Y), FMath::Max(Counts.X, Counts.Y)));
	const int32 MistCount = FMath::RoundToInt(Thrust * Share * Random.RandRange(FMath::Min(MistSpecksMinMax.X, MistSpecksMinMax.Y), FMath::Max(MistSpecksMinMax.X, MistSpecksMinMax.Y)));
	const float MinSpeed = bCut ? BloodCutSpeedMin : BloodPunctureSpeedMin;
	const float MaxSpeed = bCut ? BloodCutSpeedMax : BloodPunctureSpeedMax;
	const float SeverityScale = FMath::Lerp(BloodSeverityMinSpeedScale, 1.f, Share) * SpraySpeedShare * Thrust;
	const float ConeHalfAngleRad = FMath::DegreesToRadians(SprayConeDegrees);
	// The fan turns about the line across both the way the blow went and the way the skin faced; with the two the same, about
	// the level line across the way.
	FVector FanAxis = FVector::CrossProduct(SprayDirection, Off);
	if (FanAxis.SizeSquared() < 0.01)
	{
		FanAxis = FVector::CrossProduct(SprayDirection, FVector::UpVector);
	}
	FanAxis = FanAxis.SizeSquared() < 0.01 ? FVector::ForwardVector : FanAxis.GetSafeNormal();

	int32 OffStriker = 0;
	int32 Large = 0;
	for (int32 Index = 0; Index < DropCount + MistCount; ++Index)
	{
		const bool bMist = Index >= DropCount;
		const bool bLarge = !bMist && Random.FRand() < LargeDropShare;
		// The mist goes wider and slower than the drops, a fine cloud round them.
		const FVector Fanned = SprayDirection.RotateAngleAxis(Random.FRandRange(-SprayFanDegrees, SprayFanDegrees), FanAxis);
		const FVector DropDirection = Random.VRandCone(Fanned, ConeHalfAngleRad * (bMist ? 2.f : 1.f));
		const float Speed = static_cast<float>(Random.FRandRange(MinSpeed, MaxSpeed)) * SeverityScale * (bLarge ? BloodLargeDropSpeedShare : 1.f);
		FAedirSprayDrop& Drop = Waiting.AddDefaulted_GetRef();
		Drop.At = Now + Random.FRandRange(0.f, FMath::Max(SprayOverSeconds, 0.f));
		Drop.Velocity = DropDirection * Speed;
		Drop.bMist = bMist;
		// Many small ones and few large.
		const FVector2D& Sizes = bMist ? MistRadiusMinMaxCm : bLarge ? LargeDropRadiusMinMaxCm : DropRadiusMinMaxCm;
		Drop.Size = FMath::Lerp(static_cast<float>(FMath::Min(Sizes.X, Sizes.Y)), static_cast<float>(Sizes.Y), FMath::Pow(Random.FRand(), bMist ? 1.f : FMath::Max(DropSizeSkew, 1.f)));
		Large += bLarge ? 1 : 0;
		const bool bOffStriker = Striker && Random.FRand() < SprayFromWeaponShare;
		const FName Bone = bOffStriker ? StrikerBone : BodyBone;
		USceneComponent* From = bOffStriker ? Striker : Body;
		const USkeletalMeshComponent* Skin = Cast<USkeletalMeshComponent>(From);
		const FVector Start = bOffStriker && !Skin ? Location + Striker->GetForwardVector() * Random.FRandRange(-SprayWeaponSpreadCm, SprayWeaponSpreadCm) : Location;
		Drop.Off = From;
		Drop.Bone = Bone;
		Drop.Local = !From ? Start : (Skin && !Bone.IsNone() ? Skin->GetBoneTransform(Bone) : From->GetComponentTransform()).InverseTransformPosition(Start);
		OffStriker += bOffStriker ? 1 : 0;
	}
	UE_LOG(LogAedir, Log, TEXT("[Blood] spray of %d drops (%d large, %d of them off %s) and %d specks of mist, %d burst drops at %s towards %s, severity %.2f, force %.2f, %d drops flying"),
		DropCount, Large, OffStriker, *GetNameSafe(Striker ? Striker->GetOwner() : nullptr), MistCount, BurstCount, *Location.ToCompactString(), *SprayDirection.ToCompactString(), Severity, Thrust, Flying.Num());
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

void UAedirBloodSubsystem::SpawnSplat(const FVector& Location, const FVector& Normal, float Radius, const FVector& Velocity)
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

	// Drawn out along the way it came by how flat it came in: the width is the spread drop's, the length that over the sine
	// of the angle it struck at, with a tail on the far end the flatter it came. The decal's Z side lies the way it went.
	const float Width = FMath::Max(Radius, BloodSplatMinRadiusCm);
	const FVector Along = FVector::VectorPlaneProject(Velocity, SurfaceNormal);
	const float Speed = static_cast<float>(Velocity.Size());
	const float Sine = Speed > KINDA_SMALL_NUMBER ? FMath::Abs(static_cast<float>(FVector::DotProduct(Velocity, SurfaceNormal))) / Speed : 1.f;
	const float Stretch = FMath::Clamp(1.f / FMath::Max(Sine, 0.01f), 1.f, FMath::Max(StainMostStretch, 1.f));
	const bool bDrawnOut = Stretch > 1.05f && !Along.IsNearlyZero();
	const float BodyHalf = Width * Stretch;
	const float Tail = bDrawnOut ? Width * StainTailShare * FMath::Sqrt(FMath::Clamp((Stretch - 1.f) / FMath::Max(StainMostStretch - 1.f, 0.01f), 0.f, 1.f)) : 0.f;
	const float HalfLength = BodyHalf + Tail * 0.5f;
	FRotator Rotation = bDrawnOut ? FRotationMatrix::MakeFromXZ(-SurfaceNormal, Along.GetSafeNormal()).Rotator() : FRotationMatrix::MakeFromX(-SurfaceNormal).Rotator();
	if (!bDrawnOut)
	{
		Rotation.Roll = static_cast<float>(Random.FRandRange(0.0, 360.0));
	}
	FVector SplatSize(BloodSplatDepth, Width, HalfLength);
	// The body of the stain round where it struck, the tail on past it.
	FVector Where = Location + (bDrawnOut ? Along.GetSafeNormal() * (Tail * 0.5f) : FVector::ZeroVector);
	float BodyShare = BodyHalf / FMath::Max(HalfLength, KINDA_SMALL_NUMBER);

	// Landing on blood already lying on the ground it pools: down a slope it runs on downhill, on the level it spreads.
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
				Where = Location + Downhill * Run;
				// Drawn out along the way it runs: the decal's Z side lies downhill, a long round run with no tail.
				Rotation = FRotationMatrix::MakeFromXZ(-SurfaceNormal, Downhill).Rotator();
				SplatSize = FVector(BloodSplatDepth, Width * 0.75f, Width * (1.f + FMath::Min(Run / FMath::Max(Width * 2.f, 1.f), 2.f)));
				BodyShare = 1.f;
			}
			else
			{
				const float Grown = FMath::Min(1.f + PoolSpreadPerDrop * Under, PoolSpreadMax);
				SplatSize = FVector(BloodSplatDepth, Width * Grown, Width * Grown);
				Where = Location;
				BodyShare = 1.f;
			}
		}
	}

	// Every splat wears one material; each tells it when it landed (to dry from), its own number for its ragged edge, how
	// much of its length is its body rather than its tail and how wide it is against its length, in its decal colour.
	if (!SplatMaterial)
	{
		SplatMaterial = UMaterialInstanceDynamic::Create(Base, this);
		SplatMaterial->SetScalarParameterValue(FName(TEXT("Fade")), 1.f);
	}
	SplatMaterial->SetScalarParameterValue(FName(TEXT("DrySeconds")), FMath::Max(StainDryGameHours, 0.01f) * AAedirWeatherManager::GetDayRealSeconds() / 24.f);

	UDecalComponent* Decal = UGameplayStatics::SpawnDecalAtLocation(World, SplatMaterial, SplatSize, Where, Rotation, 0.f);
	if (!Decal)
	{
		return;
	}
	Decal->SetDecalColor(FLinearColor(static_cast<float>(World->GetTimeSeconds()), Random.FRand(), FMath::Clamp(BodyShare, 0.05f, 1.f), FMath::Clamp(static_cast<float>(SplatSize.Y / FMath::Max(SplatSize.Z, 0.01)), 0.05f, 1.f)));
	Decal->SetFadeScreenSize(0.f);
	Decal->SetFadeOut(SplatLifetime * BloodSplatFadeStartFraction, SplatLifetime * BloodSplatFadeDurationFraction, true);
	Splats.Add(Decal);
	UE_CLOG(CVarAedirBloodLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[Blood] stain at %s: %.2f cm wide, came in at %.0f degrees and %.0f cm/s, drawn out %.2f times, tail %.2f cm, half length %.2f"),
		*Location.ToCompactString(), Width * 2.f, FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(Sine, 0.f, 1.f))), Speed, Stretch, Tail, SplatSize.Z);
}

UMaterialInterface* UAedirBloodSubsystem::GetDropMaterial()
{
	return BloodResolveMaterial(BloodDropSlot());
}

UMaterialInterface* UAedirBloodSubsystem::GetMistMaterial()
{
	return BloodResolveMaterial(BloodMistSlot());
}

void UAedirBloodSubsystem::PruneSplats()
{
	Splats.RemoveAll([](const TWeakObjectPtr<UDecalComponent>& Splat)
	{
		return !Splat.IsValid();
	});
}
