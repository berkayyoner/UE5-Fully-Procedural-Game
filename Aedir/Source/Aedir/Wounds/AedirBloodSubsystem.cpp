#include "Wounds/AedirBloodSubsystem.h"


#include "Aedir.h"
#include "Wounds/AedirHitchLog.h"
#include "Components/DecalComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/AssetManager.h"
#include "Engine/HitResult.h"
#include "Engine/StreamableManager.h"
#include "Async/ParallelFor.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Math/RotationMatrix.h"
#include "ProceduralMeshComponent.h"
#include "UObject/SoftObjectPath.h"
#include "Creature/AedirCreature.h"
#include "RenderUtils.h"
#include "Weather/AedirWeatherManager.h"
#include "Wounds/AedirWoundComponent.h"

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
	// How far a stain reaches either way off a wall or anything not level (cm), so it does not paint a hand or a cut-off piece
	// near it in flat red; on the ground GroundStainDepthCm.
	constexpr float BloodSplatDepth = 1.5f;
	constexpr float BloodSplatMinRadiusCm = 0.4f;
	constexpr float BloodSplatFadeStartFraction = 0.9f;
	constexpr float BloodSplatFadeDurationFraction = 0.1f;
	// A drop's eight-sided shape: its front, its tail and four round its middle, and the faces between them.
	constexpr int32 BloodDropCorners = 6;
	constexpr int32 BloodDropFaces[24] = { 0, 4, 2, 0, 3, 4, 0, 5, 3, 0, 2, 5, 1, 2, 4, 1, 4, 3, 1, 3, 5, 1, 5, 2 };
	// The least drops the mesh is made with room for.
	constexpr int32 BloodLeastRoom = 1024;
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

	FBloodMaterialSlot& BloodPoolSlot()
	{
		static FBloodMaterialSlot Slot(TEXT("/Game/Aedir/Materials/M_Blood_Pool.M_Blood_Pool"));
		return Slot;
	}

	FBloodMaterialSlot& BloodSpatterSlot()
	{
		static FBloodMaterialSlot Slot(TEXT("/Game/Aedir/Materials/M_Blood_Spatter.M_Blood_Spatter"));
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

	TAutoConsoleVariable<int32> CVarAedirBloodReuseStains(TEXT("aedir.BloodReuseStains"), 1, TEXT("Past the most stains, lay the oldest down again where a new one lands (1), or destroy it and make a new one (0), to time the two."));
	// Lays three test decals on the ground in front of the first player, 40 cm apart across: a drop's stain, a pool with one
	// lobe in its own material instance, and the pool material itself, for seeing which of them draws.
	FAutoConsoleCommandWithWorld CmdAedirPoolTest(TEXT("aedir.PoolTest"), TEXT("Lay a test stain, a test pool and the bare pool material in front of the player."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			const APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
			const APawn* Pawn = Player ? Player->GetPawn() : nullptr;
			if (!Pawn)
			{
				return;
			}
			const FVector Forward = FVector(Pawn->GetActorForwardVector().X, Pawn->GetActorForwardVector().Y, 0.0).GetSafeNormal();
			const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
			const FRotator Down = FRotationMatrix::MakeFromXY(FVector::DownVector, FVector::YAxisVector).Rotator();
			const TCHAR* Paths[3] = { TEXT("/Game/Aedir/Materials/M_Blood_Splat.M_Blood_Splat"), TEXT("/Game/Aedir/Materials/M_Blood_Pool.M_Blood_Pool"), TEXT("/Game/Aedir/Materials/M_Blood_Pool.M_Blood_Pool") };
			for (int32 Index = 0; Index < 3; ++Index)
			{
				UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, Paths[Index]);
				const FVector Above = Pawn->GetActorLocation() + Forward * 80.0 + Right * (Index - 1) * 40.0;
				FHitResult Ground;
				if (!Base || !World->LineTraceSingleByChannel(Ground, Above, Above - FVector(0.0, 0.0, 300.0), ECC_Visibility))
				{
					continue;
				}
				UMaterialInterface* Worn = Base;
				if (Index < 2)
				{
					UMaterialInstanceDynamic* Own = UMaterialInstanceDynamic::Create(Base, World);
					Own->SetScalarParameterValue(TEXT("Fade"), 1.f);
					Own->SetScalarParameterValue(TEXT("DrySeconds"), 1000.f);
					Own->SetVectorParameterValue(TEXT("Lobe0"), FLinearColor(0.5f, 0.5f, 0.3f, 0.f));
					Own->SetVectorParameterValue(TEXT("Lobe1"), FLinearColor(0.75f, 0.6f, 0.15f, 0.f));
					Own->SetScalarParameterValue(TEXT("PoolHalfCm"), 10.f);
					Worn = Own;
				}
				UDecalComponent* Decal = UGameplayStatics::SpawnDecalAtLocation(World, Worn, FVector(10.0, 10.0, 10.0), Ground.ImpactPoint, Down, 0.f);
				if (Decal)
				{
					Decal->SetFadeScreenSize(0.f);
					Decal->SetDecalColor(FLinearColor(static_cast<float>(World->GetTimeSeconds()), 0.3f, Index == 0 ? 1.f : static_cast<float>(World->GetTimeSeconds()), Index == 0 ? 1.f : -1.f));
				}
				UE_LOG(LogAedir, Log, TEXT("[Blood] test decal %d at %s wearing %s"), Index, *Ground.ImpactPoint.ToCompactString(), *GetNameSafe(Worn));
			}
		}));

	TAutoConsoleVariable<int32> CVarAedirBloodLog(TEXT("aedir.BloodLog"), 0, TEXT("Log each blood stain as it lands: how big, how it came in and how far it is drawn out (1); and the drops in the air as they are drawn (2)."));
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

void AAedirBloodFlight::Draw(const TArray<FAedirFlyingDrop>& Drops, UMaterialInterface* DropLook, UMaterialInterface* MistLook, float StretchSeconds, float TailShare, const FVector2D& MostStretch,
	const FVector2D& JetMostStretch, const FVector2D& FarCm, const FVector& Eye, float PixelCm, float LeastPixels)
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
			// Making it anew takes long, so there is room for a fight's blood from the first drop.
			Room[Section] = FMath::Max(BloodLeastRoom, static_cast<int32>(FMath::RoundUpToPowerOfTwo(static_cast<uint32>(Count))));
		}
		TArray<FVector> Vertices;
		TArray<FVector> Normals;
		Vertices.Reserve(Room[Section] * BloodDropCorners);
		Normals.Reserve(Room[Section] * BloodDropCorners);
		// How the drops are drawn against how large they are, for the log: the largest share, and the widest and longest drawn.
		float MostShare = 0.f;
		float Widest = 0.f;
		float WidestPixels = 0.f;
		float Longest = 0.f;
		float AllAway = 0.f;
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
			// As large as it is in the world; a mist speck fades away by shrinking as its moment runs out.
			const float Away = static_cast<float>(FVector::Dist(Eye, Drop.At));
			const float Radius = bMist ? Drop.Radius * FMath::Sqrt(FMath::Clamp(1.f - Drop.Age / FMath::Max(Drop.Life, KINDA_SMALL_NUMBER), 0.f, 1.f))
				: FMath::Max(Drop.Radius, 0.5f * LeastPixels * PixelCm * Away);
			const float Far = FMath::SmoothStep(static_cast<float>(FarCm.X), FMath::Max(static_cast<float>(FarCm.Y), static_cast<float>(FarCm.X) + 1.f), Away);
			const FVector2D& Longs = Drop.bJet ? JetMostStretch : MostStretch;
			const float Back = FMath::Min(Radius * TailShare + Speed * StretchSeconds, Radius * FMath::Lerp(static_cast<float>(Longs.X), static_cast<float>(Longs.Y), Far));
			MostShare = FMath::Max(MostShare, Radius / FMath::Max(Drop.Radius, KINDA_SMALL_NUMBER));
			Widest = FMath::Max(Widest, Radius * 2.f);
			WidestPixels = FMath::Max(WidestPixels, Radius * 2.f / FMath::Max(PixelCm * Away, KINDA_SMALL_NUMBER));
			Longest = FMath::Max(Longest, Back + Radius);
			AllAway += Away;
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
		UE_CLOG(CVarAedirBloodLog.GetValueOnGameThread() >= 2, LogAedir, Log, TEXT("[Blood] drawing %d %s (room %d): the first at %s, %.2f cm across, %.2f pixels across from %.0f cm off the eye; all of them %.0f cm off on average, drawn at most %.3f times their true size, the widest %.2f cm and %.2f pixels, the longest %.1f cm; the mesh bounds %s %.0f cm, shown %d, material %s"),
			Count, bMist ? TEXT("specks") : TEXT("drops"), Room[Section], *First->At.ToCompactString(), 2.f * First->Radius,
			2.f * First->Radius / FMath::Max(PixelCm * static_cast<float>(FVector::Dist(Eye, First->At)), KINDA_SMALL_NUMBER), FVector::Dist(Eye, First->At),
			AllAway / Count, MostShare, Widest, WidestPixels, Longest, *Mesh->Bounds.Origin.ToCompactString(), Mesh->Bounds.SphereRadius, Mesh->IsVisible() && !IsHidden() ? 1 : 0, *GetNameSafe(Mesh->GetMaterial(Section)));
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
		FSoftObjectPath(TEXT("/Game/Aedir/Materials/M_Blood_Pool.M_Blood_Pool")),
		FSoftObjectPath(TEXT("/Game/Aedir/Materials/M_Blood_Spatter.M_Blood_Spatter")),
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
#if WITH_EDITOR
		// Run off the editor's own files a material is only made ready when it is first drawn, and a pale stand-in is seen till
		// then: what blood is drawn with is asked for now.
		for (FBloodMaterialSlot* Slot : { &BloodSplatSlot(), &BloodPoolSlot(), &BloodSpatterSlot(), &BloodDropSlot(), &BloodMistSlot() })
		{
			if (UMaterialInterface* Look = BloodResolveMaterial(*Slot); Look && !Look->IsComplete())
			{
				UE_LOG(LogAedir, Log, TEXT("[Blood] %s is being made ready"), *Look->GetName());
				Look->CacheShaders(EMaterialShaderPrecompileMode::Background);
			}
		}
#endif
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
	DrawWeapons();
	const UWorld* World = GetWorld();
	if (!World || !BloodCanSpawn(World))
	{
		return;
	}
	const double Now = World->GetTimeSeconds();
	// Hundreds of drops leave the same bone in a frame: where it is is asked for once.
	struct FHeldFrame
	{
		const USceneComponent* Off;
		FName Bone;
		FTransform At;
	};
	TArray<FHeldFrame, TInlineAllocator<16>> Frames;
	const auto FrameOf = [&Frames](const USceneComponent* Off, FName Bone) -> FTransform
	{
		for (const FHeldFrame& Each : Frames)
		{
			if (Each.Off == Off && Each.Bone == Bone)
			{
				return Each.At;
			}
		}
		const USkeletalMeshComponent* Skin = Cast<USkeletalMeshComponent>(Off);
		return Frames.Add_GetRef({ Off, Bone, Skin && !Bone.IsNone() ? Skin->GetBoneTransform(Bone) : Off->GetComponentTransform() }).At;
	};
	const auto WhereNow = [&FrameOf](const FAedirSprayDrop& Drop)
	{
		const USceneComponent* Off = Drop.Off.Get();
		if (!Off)
		{
			// Never held by anything, its place is in the world; held by something now gone, it leaves from where it was last.
			return Drop.Off.IsExplicitlyNull() ? Drop.Local : Drop.LastWorld;
		}
		return FrameOf(Off, Drop.Bone).TransformPosition(Drop.Local);
	};
	for (int32 Index = 0; Index < Waiting.Num();)
	{
		if (Waiting[Index].At > Now)
		{
			// Blood held on the blade is followed frame by frame: for how fast it goes when it lets go, and for where it was should
			// what held it be gone.
			FAedirSprayDrop& Held = Waiting[Index];
			if (Held.bCastOff && Held.Off.IsValid() && Now > Held.LastTime)
			{
				Held.LastWorld = WhereNow(Held);
				Held.LastTime = Now;
			}
			++Index;
			continue;
		}
		FAedirSprayDrop Drop = Waiting[Index];
		Waiting.RemoveAtSwap(Index, EAllowShrinking::No);
		if (Drop.bJet && !Drop.Off.IsValid())
		{
			// The body it would have left is gone.
			continue;
		}
		const FVector From = WhereNow(Drop);
		if (Drop.bCastOff && Drop.Off.IsValid() && Now > Drop.LastTime)
		{
			const FVector Going = (From - Drop.LastWorld) / (Now - Drop.LastTime);
			const float Share = static_cast<float>(Random.FRandRange(FMath::Min(CastOffSpeedShareMinMax.X, CastOffSpeedShareMinMax.Y), CastOffSpeedShareMinMax.Y));
			Drop.Velocity = Going.GetClampedToMaxSize(SprayMostSpeedCm) * Share + Random.VRand() * Random.FRandRange(0.f, CastOffScatterCmPerSec);
		}
		if (Drop.bJet)
		{
			const USkeletalMeshComponent* Skin = Cast<USkeletalMeshComponent>(Drop.Off.Get());
			const FVector Leaves = Skin && !Drop.Bone.IsNone() ? FrameOf(Skin, Drop.Bone).TransformVectorNoScale(Drop.Velocity) : Drop.Velocity;
			const double Since = FMath::Clamp(Now - Drop.At, 0.0, static_cast<double>(DeltaTime));
			const FVector Pull(0.0, 0.0, World->GetGravityZ());
			Throw(From + Leaves * Since + Pull * (0.5 * Since * Since), Leaves + Pull * Since, Drop.Size, false, true, -1.f, 1.f, Drop.Off.IsValid() ? Drop.Off->GetOwner() : nullptr, true);
			continue;
		}
		// Thrown so fast it would land past SprayMostReachCm, it is slowed to land there.
		if (!Drop.bMist)
		{
			const float G = FMath::Max(-World->GetGravityZ(), 1.f);
			const float Up = static_cast<float>(Drop.Velocity.Z);
			const float Across = static_cast<float>(Drop.Velocity.Size2D());
			const float Fall = (Up + FMath::Sqrt(FMath::Square(Up) + 2.f * G * FMath::Max(Drop.FallCm, 1.f))) / G;
			const float Most = Drop.bCastOff ? CastOffMostReachCm : SprayMostReachCm;
			if (Across * Fall > Most)
			{
				Drop.Velocity *= Most / (Across * Fall);
			}
		}
		// Out of the wound a little first, so a drop does not start inside the body it came from.
		// A speck of mist hangs only its own moment; a drop flies until it lands.
		const float Life = Drop.bMist ? static_cast<float>(Random.FRandRange(FMath::Min(MistLifeMinMaxSeconds.X, MistLifeMinMaxSeconds.Y), MistLifeMinMaxSeconds.Y)) : -1.f;
		Throw(From + Drop.Velocity.GetSafeNormal() * (Drop.bMist ? 1.f : BloodDropStartOutCm), Drop.Velocity, Drop.Size, Drop.bMist, Drop.bMarks, Life, Drop.StainScale, Drop.Source.Get());
	}
	Fly(DeltaTime);
	if (!Spatters.IsEmpty() && Now - SpattersTold >= SpatterTellSeconds)
	{
		SpattersTold = Now;
		TellSpatters();
	}
}

void UAedirBloodSubsystem::Throw(const FVector& Location, const FVector& Velocity, float Radius, bool bMist, bool bMarks, float Life, float StainScale, AActor* Source, bool bJet)
{
	// With no room left it takes the place of one in the air, another each time.
	const bool bFull = Flying.Num() >= FMath::Max(MaxDrops, 1);
	NextGone = bFull ? (NextGone + 1) % Flying.Num() : 0;
	if (bFull)
	{
		Flying[NextGone] = FAedirFlyingDrop();
	}
	FAedirFlyingDrop& Drop = bFull ? Flying[NextGone] : Flying.AddDefaulted_GetRef();
	Drop.At = Location;
	Drop.Velocity = Velocity;
	Drop.Radius = Radius;
	Drop.bMist = bMist;
	Drop.bMarks = bMarks && !bMist;
	Drop.Life = Life > 0.f ? Life : DropLifeSeconds;
	Drop.StainScale = FMath::Max(StainScale, 0.01f);
	Drop.From = Location;
	Drop.LookedTo = Location;
	Drop.bJet = bJet;
	// A jet's drops too, however thick: it leaves a spread spatter, not a stain for each.
	Drop.bFine = Drop.bMarks && (bJet || Radius <= SpatterDropMostCm);
	Drop.Source = Source;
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
	for (int32 Index = Flying.Num() - 1; Index >= 0; --Index)
	{
		FAedirFlyingDrop& Drop = Flying[Index];
		Drop.Age += DeltaTime;
		if (Drop.Age >= Drop.Life)
		{
			Flying.RemoveAtSwap(Index, EAllowShrinking::No);
			continue;
		}
		if (Drop.bLands && Drop.Age >= Drop.LandsAge)
		{
			// A body or a cut-off piece carries its own blood on its skin: a drop ends on it without a stain.
			if (Drop.bStains)
			{
				// The jet is drawn thicker than what it carries, so its pool grows as slowly as from fine drops.
				const float Ml = 4.f / 3.f * UE_PI * FMath::Cube(Drop.bJet ? FMath::Min(Drop.Radius, SpatterDropMostCm) : Drop.Radius);
				if (!Drop.bFine || !AddSpatter(Drop.LandsAt, Drop.LandsNormal, Drop.Velocity, Ml))
				{
					const float Spread = FMath::Lerp(static_cast<float>(StainSpreadMinMax.X), static_cast<float>(StainSpreadMinMax.Y), FMath::Clamp(static_cast<float>(Drop.Velocity.Size()) / StainFastCmPerSec, 0.f, 1.f));
					SpawnSplat(Drop.LandsAt, Drop.LandsNormal, Drop.Radius * Spread * Drop.StainScale, Drop.Velocity, Ml);
				}
			}
			Flying.RemoveAtSwap(Index, EAllowShrinking::No);
			continue;
		}
		// Mist hangs in the air, slowed fast; a drop falls with little to slow it.
		// Slowed by a share a second whatever the frame, and moved by its speed at the start and the end of the step alike, so it
		// flies the same arc and lands in the same place at any frame rate.
		const FVector Was = Drop.Velocity;
		Drop.Velocity = (Drop.Velocity + Gravity * DeltaTime * (Drop.bMist ? 0.3f : 1.f)) * FMath::Exp(-(Drop.bMist ? MistDragPerSecond : DropDragPerSecond) * DeltaTime);
		Drop.At += (Was + Drop.Velocity) * (0.5f * DeltaTime);
	}
	LookAhead(DeltaTime);
	if (!Flight)
	{
		FActorSpawnParameters Parameters;
		Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Parameters.ObjectFlags |= RF_Transient;
		Flight = World->SpawnActor<AAedirBloodFlight>(AAedirBloodFlight::StaticClass(), FTransform::Identity, Parameters);
	}
	if (Flight)
	{
		// Where the eye is and how big a pixel is a centimetre from it, for the log of how large the drops are seen.
		FVector Eye = FVector::ZeroVector;
		float PixelCm = 0.f;
		if (const APlayerCameraManager* Camera = UGameplayStatics::GetPlayerCameraManager(World, 0))
		{
			FVector2D Screen(1920.f, 1080.f);
			if (GEngine && GEngine->GameViewport)
			{
				GEngine->GameViewport->GetViewportSize(Screen);
			}
			Eye = Camera->GetCameraLocation();
			PixelCm = 2.f * FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(Camera->GetFOVAngle(), 5.f, 170.f) * 0.5f)) / FMath::Max(static_cast<float>(Screen.X), 1.f);
		}
		Flight->Draw(Flying, GetDropMaterial(), GetMistMaterial(), DropStretchSeconds, DropTailShare, FVector2D(DropMostStretch, FMath::Max(DropFarMostStretch, DropMostStretch)), JetMostStretchNearFar, DropFarStreakCmMinMax, Eye, PixelCm, DropLeastPixels);
	}
}

void UAedirBloodSubsystem::LookAhead(float DeltaTime)
{
	AEDIR_HITCH_SCOPE("DropLook");
	const UWorld* World = GetWorld();
	struct FLook
	{
		int32 Index;
		FVector To;
		float Until;
		FHitResult Hit;
		bool bHit;
	};
	TArray<FLook> Looks;
	const FVector Gravity(0.f, 0.f, World->GetGravityZ());
	const float Ahead = FMath::Max(DropTraceSeconds, DeltaTime * 1.5f);
	const float Slowed = FMath::Exp(-DropDragPerSecond * Ahead);
	bool bBodies = false;
	for (int32 Index = 0; Index < Flying.Num(); ++Index)
	{
		const FAedirFlyingDrop& Drop = Flying[Index];
		if (!Drop.bMarks || Drop.bLands || Drop.Age + DeltaTime < Drop.Looked)
		{
			continue;
		}
		FLook& Look = Looks.AddDefaulted_GetRef();
		Look.Index = Index;
		Look.To = Drop.At + (Drop.Velocity + (Drop.Velocity + Gravity * Ahead) * Slowed) * (0.5f * Ahead);
		Look.Until = Drop.Age + Ahead;
		Look.bHit = false;
		bBodies |= Drop.Source.IsValid();
	}
	if (Looks.IsEmpty())
	{
		return;
	}
	const FCollisionQueryParams Query(SCENE_QUERY_STAT(AedirBloodDrop), false);
	const auto Lands = [this](const FLook& Look, const FHitResult& Hit, bool bStains)
	{
		FAedirFlyingDrop& Drop = Flying[Look.Index];
		Drop.bLands = true;
		Drop.bStains = bStains;
		Drop.LandsAge = FMath::Lerp(Drop.Looked, Look.Until, Hit.Time);
		Drop.LandsAt = Hit.ImpactPoint;
		Drop.LandsNormal = Hit.ImpactNormal;
	};
	// The bodies a drop could land on: gone through only while drops that may are in the air.
	if (bBodies)
	{
		struct FBody
		{
			UAedirWoundComponent* Wounds;
			USkeletalMeshComponent* Skin;
			const AActor* Owner;
			FBox Box;
		};
		TArray<FBody, TInlineAllocator<32>> Bodies;
		for (TActorIterator<AAedirCreature> It(World); It; ++It)
		{
			UAedirWoundComponent* Wounds = It->FindComponentByClass<UAedirWoundComponent>();
			if (Wounds && It->GetMesh() && !It->IsHidden())
			{
				Bodies.Add({ Wounds, It->GetMesh(), *It, It->GetMesh()->Bounds.GetBox() });
			}
		}
		int32 Traces = 0;
		for (int32 Each = 0; Each < Looks.Num() && Traces < BodyTracesMost; ++Each)
		{
			FLook& Look = Looks[Each];
			const FAedirFlyingDrop& Drop = Flying[Look.Index];
			const AActor* Source = Drop.Source.Get();
			if (!Source)
			{
				continue;
			}
			FBox Way(ForceInit);
			Way += Drop.LookedTo;
			Way += Look.To;
			for (const FBody& Body : Bodies)
			{
				if (Body.Owner == Source || !Body.Box.Intersect(Way))
				{
					continue;
				}
				++Traces;
				if (Body.Skin->LineTraceComponent(Look.Hit, Drop.LookedTo, Look.To, Query))
				{
					Body.Wounds->AddBloodMark(Look.Hit.BoneName, Look.Hit.ImpactPoint, Drop.Radius * BodyMarkSpread, Body.Wounds->BloodMarkMostCm);
					Lands(Look, Look.Hit, false);
					break;
				}
			}
		}
	}
	FCollisionObjectQueryParams Solid;
	Solid.AddObjectTypesToQuery(ECC_WorldStatic);
	Solid.AddObjectTypesToQuery(ECC_WorldDynamic);
	// Only looked for here, nothing is changed: many at a time.
	ParallelFor(TEXT("AedirBloodLook"), Looks.Num(), 24, [this, World, &Looks, &Solid, &Query](int32 Each)
	{
		FLook& Look = Looks[Each];
		const FAedirFlyingDrop& Drop = Flying[Look.Index];
		if (!Drop.bLands)
		{
			Look.bHit = World->LineTraceSingleByObjectType(Look.Hit, Drop.LookedTo, Look.To, Solid, Query);
		}
	});
	for (const FLook& Look : Looks)
	{
		if (Look.bHit)
		{
			const UPrimitiveComponent* Struck = Look.Hit.GetComponent();
			Lands(Look, Look.Hit, !Cast<USkeletalMeshComponent>(Struck) && !Cast<UProceduralMeshComponent>(Struck));
			const FAedirFlyingDrop& Drop = Flying[Look.Index];
			UE_CLOG(CVarAedirBloodLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[Blood] a drop of %.2f cm lands on %s after %.2f s, %.0f cm from where it left"), Drop.Radius, *GetNameSafe(Struck), Drop.LandsAge,
				FVector::Dist2D(Drop.From, FVector(Look.Hit.ImpactPoint)));
		}
		FAedirFlyingDrop& Drop = Flying[Look.Index];
		Drop.Looked = Look.Until;
		Drop.LookedTo = Look.To;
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

void UAedirBloodSubsystem::SpawnJetDrop(USceneComponent* Body, FName Bone, const FVector& Local, const FVector& LocalVelocity, double At, float Size)
{
	if (!Body || !BloodCanSpawn(GetWorld()))
	{
		return;
	}
	FAedirSprayDrop& Drop = Waiting.AddDefaulted_GetRef();
	Drop.At = At;
	Drop.Off = Body;
	Drop.Bone = Bone;
	Drop.Local = Local;
	Drop.Velocity = LocalVelocity;
	Drop.bJet = true;
	Drop.Size = FMath::Lerp(static_cast<float>(SizedDropRadiusMinMaxCm.X), static_cast<float>(SizedDropRadiusMinMaxCm.Y), FMath::Clamp(Size, 0.f, 1.f));
	Drop.LastWorld = Body->GetComponentLocation();
}

void UAedirBloodSubsystem::SpawnSpray(const FVector& Location, const FVector& Direction, float Severity, EAedirWoundType Type, const FVector& Outward, float Force,
	USceneComponent* Body, FName BodyBone, USceneComponent* Striker, FName StrikerBone, float BladeSpeed)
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
	const FVector SkinWay = Outward.GetSafeNormal().IsNearlyZero() ? SprayDirection : Outward.GetSafeNormal();
	const FVector Mixed = SkinWay * BurstSkinShare + SprayDirection * (1.f - BurstSkinShare);
	const FVector Off = Mixed.IsNearlyZero() ? SprayDirection : Mixed.GetSafeNormal();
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
	const FIntPoint& Counts = bCut ? CutDropsMinMax : Type == EAedirWoundType::Split ? SplitDropsMinMax : PunctureDropsMinMax;
	const int32 DropCount = FMath::RoundToInt(Thrust * Random.RandRange(FMath::Min(Counts.X, Counts.Y), FMath::Max(Counts.X, Counts.Y)));
	const int32 MistCount = FMath::RoundToInt(Thrust * Share * Random.RandRange(FMath::Min(MistSpecksMinMax.X, MistSpecksMinMax.Y), FMath::Max(MistSpecksMinMax.X, MistSpecksMinMax.Y)));
	const float MinSpeed = bCut ? BloodCutSpeedMin : BloodPunctureSpeedMin;
	const float MaxSpeed = bCut ? BloodCutSpeedMax : BloodPunctureSpeedMax;
	const float SeverityScale = FMath::Lerp(BloodSeverityMinSpeedScale, 1.f, Share) * SpraySpeedShare * Thrust;
	const float ConeHalfAngleRad = FMath::DegreesToRadians(SprayConeDegrees);
	// The fan turns about the line across both the way the blow went and the way the skin faced; with the two the same, about
	// the level line across the way.
	FVector FanAxis = FVector::CrossProduct(SprayDirection, SkinWay);
	if (FanAxis.SizeSquared() < 0.01)
	{
		FanAxis = FVector::CrossProduct(SprayDirection, FVector::UpVector);
	}
	FanAxis = FanAxis.SizeSquared() < 0.01 ? FVector::ForwardVector : FanAxis.GetSafeNormal();

	// How high over the ground under it the spray leaves, for how far its drops may fly.
	float FallCm = 150.f;
	{
		FCollisionObjectQueryParams Ground;
		Ground.AddObjectTypesToQuery(ECC_WorldStatic);
		FHitResult Below;
		if (GetWorld()->LineTraceSingleByObjectType(Below, Location, Location - FVector(0.f, 0.f, 400.f), Ground, FCollisionQueryParams(SCENE_QUERY_STAT(AedirSprayGround), false)))
		{
			FallCm = static_cast<float>(Location.Z - Below.ImpactPoint.Z);
		}
	}
	int32 OffStriker = 0;
	int32 Large = 0;
	for (int32 Index = 0; Index < DropCount + MistCount; ++Index)
	{
		const bool bMist = Index >= DropCount;
		const bool bLarge = !bMist && Random.FRand() < LargeDropShare;
		const bool bBack = !bMist && Striker && Random.FRand() < BackSpatterShare;
		// The mist goes wider and slower than the drops, a fine cloud round them.
		const FVector Fanned = SprayDirection.RotateAngleAxis(Random.FRandRange(-SprayFanDegrees, SprayFanDegrees), FanAxis);
		const FVector DropDirection = bBack ? Random.VRandCone(SkinWay, FMath::DegreesToRadians(BackSpatterDegrees)) : Random.VRandCone(Fanned, ConeHalfAngleRad * (bMist ? 2.f : 1.f));
		// With the blade's speed known a drop leaves at a share of it; else at a cut's or a stab's own speed.
		const float Leaves = bBack ? static_cast<float>(Random.FRandRange(FMath::Min(BackSpatterSpeedMinMax.X, BackSpatterSpeedMinMax.Y), BackSpatterSpeedMinMax.Y)) * Thrust
			: BladeSpeed > 0.f && !bMist
			? FMath::Min(BladeSpeed * static_cast<float>(Random.FRandRange(FMath::Min(SprayBladeSpeedShareMinMax.X, SprayBladeSpeedShareMinMax.Y), SprayBladeSpeedShareMinMax.Y)), SprayMostSpeedCm)
			: static_cast<float>(Random.FRandRange(MinSpeed, MaxSpeed)) * SeverityScale;
		const float Speed = Leaves * (bLarge ? BloodLargeDropSpeedShare : 1.f);
		FAedirSprayDrop& Drop = Waiting.AddDefaulted_GetRef();
		Drop.FallCm = FallCm;
		Drop.At = Now + Random.FRandRange(0.f, FMath::Max(SprayOverSeconds, 0.f));
		Drop.Velocity = DropDirection * Speed;
		Drop.bMist = bMist;
		Drop.Source = Body ? Body->GetOwner() : nullptr;
		// Many small ones and few large.
		const FVector2D& Sizes = bMist ? MistRadiusMinMaxCm : bLarge ? LargeDropRadiusMinMaxCm : DropRadiusMinMaxCm;
		Drop.Size = FMath::Lerp(static_cast<float>(FMath::Min(Sizes.X, Sizes.Y)), static_cast<float>(Sizes.Y), FMath::Pow(Random.FRand(), bMist ? 1.f : FMath::Max(DropSizeSkew, 1.f)));
		Drop.StainScale = bCut && !bMist ? FMath::Lerp(static_cast<float>(FMath::Min(CutStainScaleMinMax.X, CutStainScaleMinMax.Y)), static_cast<float>(CutStainScaleMinMax.Y), FMath::Square(Random.FRand())) : 1.f;
		Large += bLarge ? 1 : 0;
		const bool bOffStriker = Striker && Random.FRand() < SprayFromWeaponShare;
		const FName Bone = bOffStriker ? StrikerBone : BodyBone;
		USceneComponent* From = bOffStriker ? Striker : Body;
		const USkeletalMeshComponent* Skin = Cast<USkeletalMeshComponent>(From);
		const FVector Start = bOffStriker && !Skin ? Location + Striker->GetForwardVector() * Random.FRandRange(-SprayWeaponSpreadCm, SprayWeaponSpreadCm)
			: bCut && !bOffStriker ? Location + FanAxis * Random.FRandRange(-SprayStartSpreadCm, SprayStartSpreadCm) : Location;
		Drop.Off = From;
		Drop.Bone = Bone;
		Drop.Local = !From ? Start : (Skin && !Bone.IsNone() ? Skin->GetBoneTransform(Bone) : From->GetComponentTransform()).InverseTransformPosition(Start);
		Drop.LastWorld = Start;
		OffStriker += bOffStriker ? 1 : 0;
	}

	// Flung off what struck as it goes on with its swing or is pulled back: each drop sits on the blade, the mace's head or
	// the knuckles near where it struck until it lets go; a blade's cut leaves the most on it.
	const bool bBladeCut = bCut && Striker && StrikerBone.IsNone();
	const FIntPoint& CastOffs = bBladeCut ? CastOffDropsMinMax : CastOffBluntDropsMinMax;
	const int32 Flung = Striker ? FMath::RoundToInt(Thrust * Random.RandRange(FMath::Min(CastOffs.X, CastOffs.Y), FMath::Max(CastOffs.X, CastOffs.Y))) : 0;
	// And what goes on dripping off the weapon after the swing.
	const int32 Drips = Striker && StrikerBone.IsNone() ? FMath::RoundToInt(Share * Random.RandRange(FMath::Min(WeaponDripsMinMax.X, WeaponDripsMinMax.Y), FMath::Max(WeaponDripsMinMax.X, WeaponDripsMinMax.Y))) : 0;
	const int32 CastOffCount = Flung + Drips;
	const USkeletalMeshComponent* StrikerSkin = Cast<USkeletalMeshComponent>(Striker);
	const FTransform StrikerFrame = !Striker ? FTransform::Identity : StrikerSkin && !StrikerBone.IsNone() ? StrikerSkin->GetBoneTransform(StrikerBone) : Striker->GetComponentTransform();
	const float CastOffSpread = StrikerBone.IsNone() ? CastOffAlongCm : CastOffKnuckleCm;
	for (int32 Index = 0; Index < CastOffCount; ++Index)
	{
		const FVector Start = Location + StrikerFrame.GetUnitAxis(EAxis::X) * Random.FRandRange(-CastOffSpread, CastOffSpread);
		FAedirSprayDrop& Drop = Waiting.AddDefaulted_GetRef();
		Drop.FallCm = FallCm;
		Drop.At = Now + (Index < Flung ? FMath::Square(Random.FRand()) * FMath::Max(CastOffSeconds, 0.f) : CastOffSeconds + Random.FRand() * FMath::Max(WeaponDripSeconds, 0.f));
		Drop.Source = Index < Flung && Body ? Body->GetOwner() : nullptr;
		// Should the blade's own way not be found, it goes the way the blow went.
		Drop.Velocity = SprayDirection * (BladeSpeed > 0.f ? FMath::Min(BladeSpeed, SprayMostSpeedCm) : MinSpeed);
		Drop.bCastOff = true;
		Drop.Size = FMath::Lerp(static_cast<float>(FMath::Min(DropRadiusMinMaxCm.X, DropRadiusMinMaxCm.Y)), static_cast<float>(DropRadiusMinMaxCm.Y), FMath::Pow(Random.FRand(), FMath::Max(DropSizeSkew, 1.f)));
		Drop.Off = Striker;
		Drop.Bone = StrikerBone;
		Drop.Local = StrikerFrame.InverseTransformPosition(Start);
		Drop.LastWorld = Start;
		Drop.LastTime = Now;
	}
	UE_LOG(LogAedir, Log, TEXT("[Blood] spray of %d drops (%d large, %d of them off %s) and %d specks of mist, %d burst drops, %d cast off what struck, at %s towards %s, severity %.2f, force %.2f, what struck going %.0f cm/s, %d drops flying"),
		DropCount, Large, OffStriker, *GetNameSafe(Striker ? Striker->GetOwner() : nullptr), MistCount, BurstCount, CastOffCount, *Location.ToCompactString(), *SprayDirection.ToCompactString(), Severity, Thrust, BladeSpeed, Flying.Num());
}

void UAedirBloodSubsystem::BloodyWeapon(UMeshComponent* Weapon, const FVector& Location, float Severity)
{
	if (!Weapon || Weapon->IsA<UProceduralMeshComponent>() || !BloodCanSpawn(GetWorld()))
	{
		return;
	}
	FAedirWeaponBlood* On = WeaponBlood.FindByPredicate([Weapon](const FAedirWeaponBlood& Each) { return Each.Weapon == Weapon; });
	if (!On)
	{
		UMaterialInterface* Parent = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Aedir/Materials/M_AedirBloodSkin.M_AedirBloodSkin"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Parent)
		{
			return;
		}
		On = &WeaponBlood.AddDefaulted_GetRef();
		On->Weapon = Weapon;
		On->Look = UMaterialInstanceDynamic::Create(Parent, this);
	}
	// Where it struck, brought onto the weapon itself: the place told lies on the skin.
	const FBox Box = Weapon->CalcBounds(FTransform::Identity).GetBox();
	const FVector Local = Weapon->GetComponentTransform().InverseTransformPosition(Location);
	const double Scale = FMath::Max(Weapon->GetComponentScale().GetAbsMax(), 0.01);
	// Along its longest side; across it, its middle.
	const FVector Size = Box.GetSize();
	const int32 Long = Size.X >= Size.Y && Size.X >= Size.Z ? 0 : Size.Y >= Size.Z ? 1 : 2;
	FVector At = Box.GetCenter();
	At[Long] = FMath::Clamp(Local[Long], Box.Min[Long], Box.Max[Long]);
	while (On->Smears.Num() >= FMath::Clamp(WeaponSmearsMost, 1, 16))
	{
		On->Smears.RemoveAt(0);
	}
	FAedirWeaponBlood::FSmear& New = On->Smears.AddDefaulted_GetRef();
	New.At = At;
	New.HalfCm = FMath::Lerp(static_cast<float>(WeaponSmearHalfCmMinMax.X), static_cast<float>(WeaponSmearHalfCmMinMax.Y), FMath::Clamp(Severity, 0.f, 1.f)) / static_cast<float>(Scale);
	New.Time = GetWorld()->GetTimeSeconds();
	New.Seed = static_cast<float>(Random.RandRange(0, 16));
	On->Drawn = -1.0;
	UE_LOG(LogAedir, Log, TEXT("[Blood] on %s of %s: %d smears, the new one %.1f cm to either side at %s of its box %s"), *Weapon->GetName(), *GetNameSafe(Weapon->GetOwner()), On->Smears.Num(), New.HalfCm, *At.ToCompactString(), *Size.ToCompactString());
}

void UAedirBloodSubsystem::DrawWeapons()
{
	// The rows the skin's blood is told in (UAedirWoundComponent::UpdateSkinBlood), for as many smears as a weapon has.
	constexpr int32 Slots = 16;
	constexpr int32 Rows = 10;
	constexpr double EverySeconds = 1.0;
	const double Now = GetWorld()->GetTimeSeconds();
	for (int32 Index = WeaponBlood.Num() - 1; Index >= 0; --Index)
	{
		FAedirWeaponBlood& On = WeaponBlood[Index];
		UMeshComponent* Weapon = On.Weapon.Get();
		On.Smears.RemoveAll([this, Now](const FAedirWeaponBlood::FSmear& Smear) { return Now - Smear.Time > WeaponBloodWearSeconds; });
		if (!Weapon || On.Smears.IsEmpty())
		{
			if (Weapon && Weapon->GetOverlayMaterial() == On.Look)
			{
				Weapon->SetOverlayMaterial(nullptr);
			}
			WeaponBlood.RemoveAtSwap(Index);
			continue;
		}
		// Something else laid over it for a while (picked out by the eye) goes first.
		if (!Weapon->GetOverlayMaterial())
		{
			Weapon->SetOverlayMaterial(On.Look);
		}
		if (On.Drawn >= 0.0 && Now - On.Drawn < EverySeconds)
		{
			continue;
		}
		On.Drawn = Now;
		if (!On.Data)
		{
			On.Data = UTexture2D::CreateTransient(Slots, Rows, PF_A32B32G32R32F);
			if (!On.Data)
			{
				continue;
			}
			On.Data->SRGB = false;
			On.Data->Filter = TF_Nearest;
			On.Data->CompressionSettings = TC_HDR;
			On.Data->NeverStream = true;
			On.Data->UpdateResource();
			On.Look->SetTextureParameterValue(TEXT("Data"), On.Data);
		}
		const FVector Size = Weapon->CalcBounds(FTransform::Identity).GetBox().GetSize();
		const FVector Along = Size.X >= Size.Y && Size.X >= Size.Z ? FVector::XAxisVector : Size.Y >= Size.Z ? FVector::YAxisVector : FVector::ZAxisVector;
		const float Scale = FMath::Max(static_cast<float>(Weapon->GetComponentScale().GetAbsMax()), 0.01f);
		FLinearColor* Texels = new FLinearColor[Slots * Rows];
		FMemory::Memzero(Texels, sizeof(FLinearColor) * Slots * Rows);
		const int32 Count = FMath::Min(On.Smears.Num(), Slots);
		for (int32 Slot = 0; Slot < Count; ++Slot)
		{
			const FAedirWeaponBlood::FSmear& Smear = On.Smears[Slot];
			const float Age = static_cast<float>(Now - Smear.Time);
			const float Worn = FMath::Clamp(Age / FMath::Max(WeaponBloodWearSeconds, 1.f), 0.f, 1.f);
			Texels[Slot] = FLinearColor(Smear.At.X, Smear.At.Y, Smear.At.Z, WeaponSmearWideCm / Scale * (1.f - 0.7f * Worn));
			Texels[Slots + Slot] = FLinearColor(FMath::Min(1.f, (1.f - Worn) * 0.4f), FMath::Clamp(Age / FMath::Max(WeaponBloodDrySeconds, 1.f), 0.f, 1.f), 0.f, Smear.Seed);
			Texels[7 * Slots + Slot] = FLinearColor(Along.X, Along.Y, Along.Z, Smear.HalfCm * (1.f - 0.5f * Worn));
			Texels[9 * Slots + Slot] = FLinearColor(0.f, 0.f, 0.f, 1.f);
		}
		FUpdateTextureRegion2D* Region = new FUpdateTextureRegion2D(0, 0, 0, 0, Slots, Rows);
		On.Data->UpdateTextureRegions(0, 1, Region, Slots * sizeof(FLinearColor), sizeof(FLinearColor), reinterpret_cast<uint8*>(Texels),
			[](uint8* Data, const FUpdateTextureRegion2D* Regions)
			{
				delete[] reinterpret_cast<FLinearColor*>(Data);
				delete Regions;
			});
		On.Look->SetScalarParameterValue(TEXT("Count"), static_cast<float>(Count));
	}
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
			const FAedirPool* Pool = Pools.Find(Splat);
			Count += Pool ? FMath::Max(Pool->Drops, 1) : 1;
		}
	}
	return Count;
}

bool UAedirBloodSubsystem::AddSpatter(const FVector& Location, const FVector& Normal, const FVector& Velocity, float DropMl)
{
	AEDIR_HITCH_SCOPE("AddSpatter");
	UWorld* World = GetWorld();
	UMaterialInterface* Look = BloodCanSpawn(World) ? BloodResolveMaterial(BloodSpatterSlot()) : nullptr;
	if (!Look)
	{
		return false;
	}
	const FVector Up = Normal.GetSafeNormal().IsNearlyZero() ? FVector::UpVector : Normal.GetSafeNormal();
	const int32 Most = FMath::Max(SpatterMostDrops, 1);
	FAedirSpatter* Patch = nullptr;
	double Closest = FMath::Square(static_cast<double>(SpatterPatchCm) * 0.75);
	for (int32 Index = Spatters.Num() - 1; Index >= 0; --Index)
	{
		FAedirSpatter& Each = Spatters[Index];
		const UDecalComponent* Lying = Each.Decal.Get();
		if (!Lying)
		{
			Spatters.RemoveAt(Index);
			// Those after it moved up by one, the one found among them too.
			Patch = nullptr;
			Closest = FMath::Square(static_cast<double>(SpatterPatchCm) * 0.75);
			Index = Spatters.Num();
			continue;
		}
		const double Away = FVector::DistSquared(Lying->GetComponentLocation(), Location);
		if (Away < Closest && FVector::DotProduct(Each.Normal, Up) > 0.9)
		{
			Closest = Away;
			Patch = &Each;
		}
	}
	if (Patch && Patch->Drops >= Most)
	{
		// As full as it gets: on level ground what comes on top runs together and grows slowly, elsewhere it is one with it.
		if (Up.Z > FMath::Cos(FMath::DegreesToRadians(PoolLevelDegrees)))
		{
			Patch->OverMl += DropMl * SpatterPoolShare;
			Patch->OverAt = Location;
		}
		return true;
	}
	if (!Patch)
	{
		UDecalComponent* Decal = nullptr;
		while (Spatters.Num() >= FMath::Max(SpatterMostPatches, 1))
		{
			if (Decal)
			{
				Decal->DestroyComponent();
			}
			Decal = Spatters[0].Decal.Get();
			Spatters.RemoveAt(0);
		}
		// Its spots are drawn out along the way the first drop came, by how flat it came in.
		const float Speed = static_cast<float>(Velocity.Size());
		const float Sine = Speed > KINDA_SMALL_NUMBER ? FMath::Abs(static_cast<float>(FVector::DotProduct(Velocity, Up))) / Speed : 1.f;
		const FVector Along = FVector::VectorPlaneProject(Velocity, Up).GetSafeNormal();
		const float Round = Along.IsNearlyZero() ? 1.f : FMath::Clamp(Sine, 0.4f, 1.f);
		FRotator Turn = Along.IsNearlyZero() ? FRotationMatrix::MakeFromX(-Up).Rotator() : FRotationMatrix::MakeFromXZ(-Up, Along).Rotator();
		if (Along.IsNearlyZero())
		{
			Turn.Roll = static_cast<float>(Random.FRandRange(0.0, 360.0));
		}
		const FVector Size(Up.Z > 0.5 ? FMath::Max(GroundStainDepthCm, BloodSplatDepth) : BloodSplatDepth, SpatterPatchCm, SpatterPatchCm);
		if (Decal)
		{
			Decal->DecalSize = Size;
			Decal->SetWorldLocationAndRotation(Location, Turn);
			Decal->UpdateBounds();
			Decal->MarkRenderStateDirty();
		}
		else
		{
			Decal = UGameplayStatics::SpawnDecalAtLocation(World, Look, Size, Location, Turn, 0.f);
			if (!Decal)
			{
				return false;
			}
			Decal->SetFadeScreenSize(0.f);
			Decal->SetVisibility(bSpatterReady);
		}
		// Told when it began, its own number, the share of its spots that show, and how round they are.
		Decal->SetDecalColor(FLinearColor(static_cast<float>(World->GetTimeSeconds()), Random.FRand(), 0.f, Round));
		Decal->SetFadeOut(SplatLifetime * BloodSplatFadeStartFraction, SplatLifetime * BloodSplatFadeDurationFraction, true);
		Patch = &Spatters.AddDefaulted_GetRef();
		Patch->Decal = Decal;
		Patch->Normal = Up;
	}
	// Shown with what else lands on it in the next moment (TellSpatters).
	++Patch->Drops;
	return true;
}

void UAedirBloodSubsystem::TellSpatters()
{
	AEDIR_HITCH_SCOPE("TellSpatters");
	const UMaterialInterface* Look = BloodResolveMaterial(BloodSpatterSlot());
	const bool bNowReady = !bSpatterReady && Look && Look->IsComplete();
	bSpatterReady |= bNowReady;
	const float Most = static_cast<float>(FMath::Max(SpatterMostDrops, 1));
	// What lies over the full ones is counted first: pools are made and moved with it.
	TArray<TPair<FVector, float>, TInlineAllocator<16>> Over;
	for (FAedirSpatter& Each : Spatters)
	{
		UDecalComponent* Lying = Each.Decal.Get();
		if (!Lying)
		{
			continue;
		}
		if (bNowReady)
		{
			Lying->SetVisibility(true);
		}
		if (Each.Drops != Each.Shown)
		{
			Each.Shown = Each.Drops;
			FLinearColor Told = Lying->DecalColor;
			// The first drops tell the most: later ones fall on spots already there.
			Told.B = FMath::Pow(static_cast<float>(Each.Drops) / Most, 0.7f);
			Lying->SetDecalColor(Told);
		}
		if (Each.OverMl > 0.f)
		{
			Over.Emplace(Each.OverAt, Each.OverMl);
			Each.OverMl = 0.f;
		}
	}
	for (const TPair<FVector, float>& Each : Over)
	{
		if (!JoinPool(Each.Key, Each.Value))
		{
			SpawnSplat(Each.Key, FVector::UpVector, BloodSplatMinRadiusCm, FVector::ZeroVector, Each.Value);
		}
	}
}

void UAedirBloodSubsystem::SpawnSplat(const FVector& Location, const FVector& Normal, float Radius, const FVector& Velocity, float DropMl)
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
	FVector SurfaceNormal = Normal.GetSafeNormal();
	if (SurfaceNormal.IsNearlyZero())
	{
		SurfaceNormal = FVector::UpVector;
	}
	const float Slope = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(SurfaceNormal.Z), -1.f, 1.f)));
	// On level ground onto blood lying there it joins it as one pool, and no new stain is made; on a slope it runs down it
	// as a trail and gathers where the ground levels out.
	const float Ml = DropMl >= 0.f ? DropMl : 4.f / 3.f * UE_PI * FMath::Cube(FMath::Max(Radius, 0.f) / 3.f);
	if (!bThrowingSatellite)
	{
		if (Slope <= PoolLevelDegrees)
		{
			if (JoinPool(Location, Ml))
			{
				return;
			}
		}
		else if (SurfaceNormal.Z > 0.5 && !bGathering && RunDownhill(Location, SurfaceNormal, Ml))
		{
			return;
		}
	}
	// At the most stains there may be, the oldest gives its place up: its decal is moved here and drawn anew, rather than a
	// new one made and the old destroyed, which took a tenth of a millisecond for every drop that landed.
	UDecalComponent* Reused = nullptr;
	while (Splats.Num() >= FMath::Max(MaxSplats, 1))
	{
		UDecalComponent* Oldest = Splats[0].Get();
		Splats.RemoveAt(0);
		const bool bWasPool = Pools.Remove(Oldest) > 0;
		Trails.Remove(Oldest);
		if (Oldest && !Reused && CVarAedirBloodReuseStains.GetValueOnGameThread() != 0)
		{
			Reused = Oldest;
			// A pool's place taken by a stain wears the stain's material again.
			if (bWasPool && SplatMaterial)
			{
				Reused->SetDecalMaterial(SplatMaterial);
				Reused->SetSortOrder(0);
			}
		}
		else if (Oldest)
		{
			// A splat's component hangs on the world's settings, which are never destroyed: the component itself goes.
			Oldest->DestroyComponent();
		}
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
	const float Depth = SurfaceNormal.Z > 0.5 ? FMath::Max(GroundStainDepthCm, BloodSplatDepth) : BloodSplatDepth;
	FVector SplatSize(Depth, Width, HalfLength);
	// The body of the stain round where it struck, the tail on past it.
	FVector Where = Location + (bDrawnOut ? Along.GetSafeNormal() * (Tail * 0.5f) : FVector::ZeroVector);
	float BodyShare = BodyHalf / FMath::Max(HalfLength, KINDA_SMALL_NUMBER);

	// Every splat wears one material; each tells it when it landed (to dry from), its own number for its ragged edge, how
	// much of its length is its body rather than its tail and how wide it is against its length, in its decal colour.
	if (!SplatMaterial)
	{
		SplatMaterial = UMaterialInstanceDynamic::Create(Base, this);
		SplatMaterial->SetScalarParameterValue(FName(TEXT("Fade")), 1.f);
	}
	SplatMaterial->SetScalarParameterValue(FName(TEXT("DrySeconds")), FMath::Max(StainDryGameHours, 0.01f) * AAedirWeatherManager::GetDayRealSeconds() / 24.f);

	UDecalComponent* Decal = Reused;
	if (Decal)
	{
		Decal->DecalSize = SplatSize;
		Decal->SetWorldLocationAndRotation(Where, Rotation);
		// Its new size is drawn only once the decal is made again for the renderer.
		Decal->UpdateBounds();
		Decal->MarkRenderStateDirty();
	}
	else
	{
		Decal = UGameplayStatics::SpawnDecalAtLocation(World, SplatMaterial, SplatSize, Where, Rotation, 0.f);
		if (!Decal)
		{
			return;
		}
		Decal->SetFadeScreenSize(0.f);
	}
	Decal->SetDecalColor(FLinearColor(static_cast<float>(World->GetTimeSeconds()), Random.FRand(), FMath::Clamp(BodyShare, 0.05f, 1.f), FMath::Clamp(static_cast<float>(SplatSize.Y / FMath::Max(SplatSize.Z, 0.01)), 0.05f, 1.f)));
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

bool UAedirBloodSubsystem::JoinPool(const FVector& Location, float DropMl)
{
	UWorld* World = GetWorld();
	if (!World || bThrowingSatellite)
	{
		return false;
	}
	// The nearest blood lying within reach: a pool reaches as far as its decal, a stain its own size.
	int32 Nearest = INDEX_NONE;
	double NearestDist = TNumericLimits<double>::Max();
	int32 Under = 0;
	for (int32 Index = 0; Index < Splats.Num(); ++Index)
	{
		const UDecalComponent* Lying = Splats[Index].Get();
		if (!Lying || Trails.Contains(Splats[Index]))
		{
			continue;
		}
		const double Dist = FVector::DistSquared2D(Lying->GetComponentLocation(), Location);
		const double Reach = Pools.Contains(Splats[Index]) ? Lying->DecalSize.Y + PoolLobeJoinCm : PoolRadiusCm + Lying->DecalSize.Y * 0.5;
		if (Dist < FMath::Square(Reach) && FMath::Abs(Lying->GetComponentLocation().Z - Location.Z) < Lying->DecalSize.X)
		{
			++Under;
			if (Dist < NearestDist)
			{
				Nearest = Index;
				NearestDist = Dist;
			}
		}
	}
	UDecalComponent* Decal = Nearest != INDEX_NONE ? Splats[Nearest].Get() : nullptr;
	if (!Decal)
	{
		return false;
	}
	const float Ml = FMath::Max(DropMl, 0.f);
	const float Thick = FMath::Max(PoolThicknessCm, 0.01f);
	// A stain first joined gathers the drops lying there as its first lobe; it is drawn as a pool once its blood covers as
	// much ground as the stain did. A wide splash stain of a few fine drops stays a stain.
	FAedirPool* Pool = Pools.Find(Decal);
	if (!Pool)
	{
		Pool = &Pools.Add(Decal);
		Pool->Ml = Ml * Under;
		Pool->Drops = Under;
		Pool->First = Decal->DecalColor.R;
		Pool->StainHalf = static_cast<float>(FMath::Max(Decal->DecalSize.Y, Decal->DecalSize.Z));
		Pool->Lobes.Add(FVector3f(0.f, 0.f, Pool->Ml));
		// Its middle stays where the stain lay; its lobes are kept round it.
		Decal->SetWorldRotation(FRotationMatrix::MakeFromXY(FVector::DownVector, FVector::YAxisVector).Rotator());
	}
	Pool->Ml += Ml;
	Pool->Drops += 1;
	// The lobe the drop fell well within feeds on it; nearer its edge or further out, a new lobe, or the nearest once there
	// are enough.
	const FVector Offset = Location - Decal->GetComponentLocation();
	const FVector2f At(static_cast<float>(Offset.X), static_cast<float>(Offset.Y));
	int32 Fed = INDEX_NONE;
	float Closest = TNumericLimits<float>::Max();
	for (int32 Index = 0; Index < Pool->Lobes.Num(); ++Index)
	{
		const FVector3f& Lobe = Pool->Lobes[Index];
		const float Edge = FVector2f::Distance(At, FVector2f(Lobe.X, Lobe.Y)) - FMath::Sqrt(Lobe.Z / (UE_PI * Thick)) * PoolLobeInsideShare;
		if (Edge < Closest)
		{
			Closest = Edge;
			Fed = Index;
		}
	}
	if ((Closest > 0.f && Pool->Lobes.Num() < FMath::Clamp(PoolMostLobes, 1, 12)) || Fed == INDEX_NONE)
	{
		Pool->Lobes.Add(FVector3f(At.X, At.Y, Ml));
	}
	else
	{
		Pool->Lobes[Fed].Z += Ml;
	}
	float Widest = 0.f;
	for (const FVector3f& Lobe : Pool->Lobes)
	{
		Widest = FMath::Max(Widest, FMath::Sqrt(Lobe.Z / (UE_PI * Thick)));
	}
	if (!Pool->bShown && Widest < Pool->StainHalf * 0.6f)
	{
		return true;
	}
	Pool->bShown = true;
	DrawPool(Decal, *Pool);
	// Told it is a pool (a below 0), when its first drop landed (r, its rim drying from then) and when it was last fed (b, its
	// middle wet till then), its own number kept (g).
	const FLinearColor Was = Decal->DecalColor;
	Decal->SetDecalColor(FLinearColor(Pool->First, Was.G, static_cast<float>(World->GetTimeSeconds()), -1.f));
	Decal->SetFadeOut(SplatLifetime * BloodSplatFadeStartFraction, SplatLifetime * BloodSplatFadeDurationFraction, true);
	// Fed, it is the newest blood: the last to give its place up.
	Splats.Remove(Decal);
	Splats.Add(Decal);
	UE_CLOG(CVarAedirBloodLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[Blood] pool at %s: %d drops, %.2f mL, %d lobes, %.1f cm across"),
		*Decal->GetComponentLocation().ToCompactString(), Pool->Drops, Pool->Ml, Pool->Lobes.Num(), Decal->DecalSize.Y * 2.f);
	// Now and then the drop splashes a small satellite stain out past the pool's edge.
	if (Random.FRand() < PoolSatelliteChance)
	{
		const float Angle = static_cast<float>(Random.FRandRange(0.0, 2.0 * UE_PI));
		const FVector Out(FMath::Cos(Angle), FMath::Sin(Angle), 0.f);
		const float Far = FMath::Sqrt(Pool->Lobes[Fed != INDEX_NONE ? Fed : 0].Z / (UE_PI * Thick)) + static_cast<float>(Random.FRandRange(PoolSatelliteCmMinMax.X, PoolSatelliteCmMinMax.Y));
		const FVector From = Decal->GetComponentLocation() + FVector(Pool->Lobes[Fed != INDEX_NONE ? Fed : 0].X, Pool->Lobes[Fed != INDEX_NONE ? Fed : 0].Y, 0.f);
		bThrowingSatellite = true;
		SpawnSplat(FVector(From.X, From.Y, Location.Z) + Out * Far, FVector::UpVector, static_cast<float>(Random.FRandRange(0.15, 0.45)), Out * 150.f + FVector::DownVector * 150.f, 0.f);
		bThrowingSatellite = false;
	}
	return true;
}

void UAedirBloodSubsystem::DrawPool(UDecalComponent* Decal, FAedirPool& Pool)
{
	const float Thick = FMath::Max(PoolThicknessCm, 0.01f);
	// The decal as wide as the farthest lobe's edge from its middle, a little more for the edge's wobble.
	float Half = 1.f;
	for (const FVector3f& Lobe : Pool.Lobes)
	{
		Half = FMath::Max(Half, FVector2f(Lobe.X, Lobe.Y).Size() + FMath::Sqrt(Lobe.Z / (UE_PI * Thick)) * 1.15f + 0.5f);
	}
	UMaterialInstanceDynamic* Own = Cast<UMaterialInstanceDynamic>(Decal->GetDecalMaterial());
	if (!Own || Own == SplatMaterial)
	{
		UMaterialInterface* PoolBase = BloodResolveMaterial(BloodPoolSlot());
		if (!PoolBase)
		{
			return;
		}
		Own = UMaterialInstanceDynamic::Create(PoolBase, this);
		Own->SetScalarParameterValue(FName(TEXT("Fade")), 1.f);
		Own->SetScalarParameterValue(FName(TEXT("DrySeconds")), FMath::Max(StainDryGameHours, 0.01f) * AAedirWeatherManager::GetDayRealSeconds() / 24.f);
		Decal->SetDecalMaterial(Own);
	}
	// Each lobe told to the material where it lies on the decal (0 to 1 across it) and how wide it is (of the decal's width).
	static const FName LobeNames[12] = { TEXT("Lobe0"), TEXT("Lobe1"), TEXT("Lobe2"), TEXT("Lobe3"), TEXT("Lobe4"), TEXT("Lobe5"),
		TEXT("Lobe6"), TEXT("Lobe7"), TEXT("Lobe8"), TEXT("Lobe9"), TEXT("Lobe10"), TEXT("Lobe11") };
	for (int32 Index = 0; Index < 12; ++Index)
	{
		FLinearColor Told(0.5f, 0.5f, 0.f, 0.f);
		if (Pool.Lobes.IsValidIndex(Index))
		{
			const FVector3f& Lobe = Pool.Lobes[Index];
			// The decal's X lies down, its Y along the world's Y and its Z along the world's X: across it U runs with the
			// world's X and V with its Y.
			Told = FLinearColor(0.5f + Lobe.X / (2.f * Half), 0.5f + Lobe.Y / (2.f * Half), FMath::Sqrt(Lobe.Z / (UE_PI * Thick)) / (2.f * Half), 0.f);
		}
		Own->SetVectorParameterValue(LobeNames[Index], Told);
	}
	// Drawn over the stains round it; the stains lying wholly inside it are taken up into it and go.
	Decal->SetSortOrder(1);
	for (int32 Index = Splats.Num() - 1; Index >= 0; --Index)
	{
		UDecalComponent* Lying = Splats[Index].Get();
		if (!Lying || Lying == Decal || Pools.Contains(Splats[Index]) || Trails.Contains(Splats[Index]))
		{
			continue;
		}
		const FVector Offset = Lying->GetComponentLocation() - Decal->GetComponentLocation();
		if (FMath::Abs(Offset.Z) > Decal->DecalSize.X || Offset.SizeSquared2D() > FMath::Square(Half))
		{
			continue;
		}
		const float Reach = static_cast<float>(FMath::Max(Lying->DecalSize.Y, Lying->DecalSize.Z));
		for (const FVector3f& Lobe : Pool.Lobes)
		{
			if (FVector2D::Distance(FVector2D(Offset.X, Offset.Y), FVector2D(Lobe.X, Lobe.Y)) + Reach < FMath::Sqrt(Lobe.Z / (UE_PI * Thick)))
			{
				Splats.RemoveAt(Index);
				Lying->DestroyComponent();
				break;
			}
		}
	}
	Own->SetScalarParameterValue(FName(TEXT("LobeMerge")), PoolLobeMergeShare);
	if (CVarAedirBloodLog.GetValueOnGameThread() >= 2)
	{
		FLinearColor First;
		Own->GetVectorParameterValue(FHashedMaterialParameterInfo(LobeNames[0]), First);
		UE_LOG(LogAedir, Log, TEXT("[Blood] pool drawn with %s (of %s), its first lobe told %s, %.1f cm to its side, the decal wearing %s"), *GetNameSafe(Own), *GetNameSafe(Own->Parent),
			*First.ToString(), Half, *GetNameSafe(Decal->GetDecalMaterial()));
	}
	Own->SetScalarParameterValue(FName(TEXT("PoolHalfCm")), Half);
	Decal->DecalSize = FVector(FMath::Max(PoolDepthCm, GroundStainDepthCm), Half, Half);
	// Its new size is drawn only once the decal is made again for the renderer.
	Decal->UpdateBounds();
	Decal->MarkRenderStateDirty();
}

bool UAedirBloodSubsystem::RunDownhill(const FVector& Location, const FVector& Normal, float Ml)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}
	// Too little to run: it soaks in where it lands.
	if (Ml < PoolRunLeastMl)
	{
		return false;
	}
	// Blood landing anywhere on a trail already running runs on in it.
	for (const TPair<TWeakObjectPtr<UDecalComponent>, FVector>& Trail : Trails)
	{
		const UDecalComponent* Lying = Trail.Key.Get();
		if (!Lying)
		{
			continue;
		}
		const FVector End = Lying->GetComponentLocation() + Lying->GetComponentRotation().RotateVector(FVector(0.0, 0.0, Lying->DecalSize.Z));
		if (FMath::PointDistToSegmentSquared(Location, Trail.Value, End) < FMath::Square(PoolLobeJoinCm + PoolTrailWideCm))
		{
			if (!JoinPool(End, Ml))
			{
				bGathering = true;
				SpawnSplat(End, FVector::UpVector, PoolTrailWideCm * 1.5f, FVector::ZeroVector, Ml);
				bGathering = false;
			}
			return true;
		}
	}
	// Down the ground a step at a time, the ground found again under each, until it lies level or the run is spent.
	FCollisionObjectQueryParams Solid;
	Solid.AddObjectTypesToQuery(ECC_WorldStatic);
	FVector At = Location;
	FVector Up = Normal.GetSafeNormal();
	float Ran = 0.f;
	const float Reach = FMath::Min(PoolRunMaxCm, Ml * PoolRunCmPerMl);
	while (Ran < Reach && FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(Up.Z), -1.f, 1.f))) > PoolLevelDegrees)
	{
		const FVector Downhill = FVector::VectorPlaneProject(FVector::DownVector, Up).GetSafeNormal();
		if (Downhill.IsNearlyZero())
		{
			break;
		}
		const FVector Next = At + Downhill * PoolTrailStepCm;
		FHitResult Hit;
		if (!World->LineTraceSingleByObjectType(Hit, Next + FVector(0.0, 0.0, PoolTrailStepCm), Next - FVector(0.0, 0.0, PoolTrailStepCm * 3.0), Solid))
		{
			break;
		}
		At = Hit.ImpactPoint;
		Up = Hit.ImpactNormal;
		Ran += PoolTrailStepCm;
	}
	if (Ran <= 0.f)
	{
		return false;
	}
	// The trail: one long thin stain from where it landed to where it gathers, round at both ends, deep enough to lie on
	// the ground's rise and fall between.
	const FVector Way = At - Location;
	const FVector Along = FVector::VectorPlaneProject(Way, Normal).GetSafeNormal();
	const float HalfLength = static_cast<float>(Way.Size()) * 0.5f + PoolTrailWideCm;
	bThrowingSatellite = true;
	SpawnSplat(Location + Way * 0.5, Normal, PoolTrailWideCm, FVector::ZeroVector, 0.f);
	bThrowingSatellite = false;
	if (UDecalComponent* Trail = Splats.Num() > 0 ? Splats.Last().Get() : nullptr)
	{
		Trail->DecalSize = FVector(FMath::Max(GroundStainDepthCm, HalfLength * 0.35f), PoolTrailWideCm, HalfLength);
		Trail->SetWorldRotation(FRotationMatrix::MakeFromXZ(-Normal.GetSafeNormal(), Along).Rotator());
		const FLinearColor Was = Trail->DecalColor;
		Trail->SetDecalColor(FLinearColor(Was.R, Was.G, 1.f, FMath::Clamp(PoolTrailWideCm / FMath::Max(HalfLength, 0.01f), 0.05f, 1.f)));
		Trail->UpdateBounds();
		Trail->MarkRenderStateDirty();
		Trails.Add(Trail, Location);
	}
	// It gathers at the bottom.
	if (!JoinPool(At, Ml))
	{
		bGathering = true;
		SpawnSplat(At, Up, PoolTrailWideCm * 1.5f, FVector::ZeroVector, Ml);
		bGathering = false;
	}
	UE_CLOG(CVarAedirBloodLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[Blood] ran %.0f cm downhill from %s to %s"), Ran, *Location.ToCompactString(), *At.ToCompactString());
	return true;
}

void UAedirBloodSubsystem::SeepOnGround(const FVector& Location, const FVector& Normal, float Ml)
{
	if (Ml > 0.f)
	{
		SpawnSplat(Location, Normal, 1.f, FVector::ZeroVector, Ml);
	}
}

void UAedirBloodSubsystem::PassTime(float Seconds)
{
	const UWorld* World = GetWorld();
	if (Seconds <= 0.f || !World)
	{
		return;
	}
	const double Now = World->GetTimeSeconds();
	int32 Gone = 0;
	for (const TWeakObjectPtr<UDecalComponent>& Weak : Splats)
	{
		UDecalComponent* Decal = Weak.Get();
		if (!Decal)
		{
			continue;
		}
		// Its colour's red is when it landed (the drying counts from it); a pool's blue, below its alpha of -1, when it was
		// last fed.
		FLinearColor Told = Decal->DecalColor;
		Told.R -= Seconds;
		if (Told.A < 0.f)
		{
			Told.B -= Seconds;
		}
		if (FAedirPool* Pool = Pools.Find(Weak))
		{
			Pool->First -= Seconds;
		}
		const float Age = static_cast<float>(Now - Told.R);
		if (Age >= SplatLifetime * (BloodSplatFadeStartFraction + BloodSplatFadeDurationFraction))
		{
			Decal->DestroyComponent();
			++Gone;
			continue;
		}
		Decal->SetDecalColor(Told);
		Decal->SetFadeOut(FMath::Max(SplatLifetime * BloodSplatFadeStartFraction - Age, 0.f), SplatLifetime * BloodSplatFadeDurationFraction, true);
	}
	for (const FAedirSpatter& Each : Spatters)
	{
		if (UDecalComponent* Decal = Each.Decal.Get())
		{
			FLinearColor Told = Decal->DecalColor;
			Told.R -= Seconds;
			const float Age = static_cast<float>(Now - Told.R);
			if (Age >= SplatLifetime * (BloodSplatFadeStartFraction + BloodSplatFadeDurationFraction))
			{
				Decal->DestroyComponent();
				continue;
			}
			Decal->SetDecalColor(Told);
			Decal->SetFadeOut(FMath::Max(SplatLifetime * BloodSplatFadeStartFraction - Age, 0.f), SplatLifetime * BloodSplatFadeDurationFraction, true);
		}
	}
	PruneSplats();
	UE_LOG(LogAedir, Log, TEXT("[Blood] %.0f s passed on %d stains on the ground, %d of them gone"), Seconds, Splats.Num(), Gone);
}

void UAedirBloodSubsystem::PruneSplats()
{
	Splats.RemoveAll([](const TWeakObjectPtr<UDecalComponent>& Splat)
	{
		return !Splat.IsValid();
	});
	for (auto It = Pools.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid())
		{
			It.RemoveCurrent();
		}
	}
	for (auto It = Trails.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid())
		{
			It.RemoveCurrent();
		}
	}
}
