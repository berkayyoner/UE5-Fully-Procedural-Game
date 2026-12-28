#include "Items/AedirClothSoilComponent.h"

#include "Aedir.h"
#include "ChaosCloth/ChaosClothConfig.h"
#include "ChaosCloth/ChaosClothingSimulationInteractor.h"
#include "ClothingAsset.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Surface/AedirSurfaceSubsystem.h"
#include "Weather/AedirWeatherManager.h"
#include "Weather/AedirWeatherSubsystem.h"

static TAutoConsoleVariable<int32> CVarAedirClothSoilDebug(TEXT("aedir.ClothSoilDebug"), 0, TEXT("The clothes show their soil instead of their cloth: red where dirt covers it, green how much dirt reaches there, blue how wet."));
static TAutoConsoleVariable<int32> CVarAedirClothMotionLog(TEXT("aedir.ClothMotionLog"), 0, TEXT("Logs every frame how fast the cloth of each creature's clothes moves, in cm per second of real time (not of game time), with the frame's real and game time."));
static TAutoConsoleVariable<int32> CVarAedirClothSoilLog(TEXT("aedir.ClothSoilLog"), 0, TEXT("Logs the player's cloth soil twice a second: wetness, shelter, the dirt of each region, mud share, and how far the cloth's hem hangs from the body's middle."));

// For tests and shots: aedir.ClothSoilSet <wet 0-1> <dirt 0-1 on every region> <mud share 0-1> sets the player's at once.
static FAutoConsoleCommandWithWorldAndArgs CAedirClothSoilSet(TEXT("aedir.ClothSoilSet"), TEXT("Sets the player's cloth soil: <wet 0-1> <dirt 0-1 on every region> <mud share 0-1>."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		const APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
		UAedirClothSoilComponent* Soil = Controller && Controller->GetPawn() ? Controller->GetPawn()->FindComponentByClass<UAedirClothSoilComponent>() : nullptr;
		if (Soil)
		{
			Soil->SetSoil(Args.IsValidIndex(0) ? FCString::Atof(*Args[0]) : 0.f, Args.IsValidIndex(1) ? FCString::Atof(*Args[1]) : 0.f, Args.IsValidIndex(2) ? FCString::Atof(*Args[2]) : 0.f);
			UE_LOG(LogAedir, Display, TEXT("[ClothSoil] set wet %s dirt %s mud %s"), Args.IsValidIndex(0) ? *Args[0] : TEXT("0"), Args.IsValidIndex(1) ? *Args[1] : TEXT("0"), Args.IsValidIndex(2) ? *Args[2] : TEXT("0"));
		}
	}));

namespace
{
	// The clothing materials that draw the soil.
	bool ClothSoilDraws(UMaterialInterface* Material)
	{
		const UMaterial* Base = Material ? Material->GetBaseMaterial() : nullptr;
		return Base && ((Base->GetName() == TEXT("M_AedirLinen") || Base->GetName() == TEXT("M_AedirLinenAged")) || Base->GetName() == TEXT("M_AedirClothWorn"));
	}

	const TCHAR* const ClothSoilRegionNames[] = { TEXT("DirtKneeL"), TEXT("DirtKneeR"), TEXT("DirtSeat"), TEXT("DirtHem"), TEXT("DirtFront"), TEXT("DirtBack"), TEXT("DirtLeft"), TEXT("DirtRight") };

	// The body's pelvis stands this high on the reference body the clothing materials measure by.
	constexpr float ClothSoilReferencePelvisCm = 93.68f;

	// A place on the body that touches the ground: a bone, set off from it along the body's own front, up and left (the
	// pelvis' frame), and the region its touch dirties.
	struct FSoilContact
	{
		FName Bone;
		FName SecondBone;
		FVector Offset;
		EAedirSoilRegion Region;
	};

	const FSoilContact ClothSoilContacts[] = {
		{ TEXT("calf_l"), NAME_None, FVector(6.f, 0.f, 0.f), EAedirSoilRegion::KneeL },
		{ TEXT("calf_r"), NAME_None, FVector(6.f, 0.f, 0.f), EAedirSoilRegion::KneeR },
		{ TEXT("pelvis"), NAME_None, FVector(-12.f, -6.f, 0.f), EAedirSoilRegion::Seat },
		{ TEXT("spine_03"), NAME_None, FVector(13.f, 0.f, 0.f), EAedirSoilRegion::Front },
		{ TEXT("spine_03"), NAME_None, FVector(-12.f, 0.f, 0.f), EAedirSoilRegion::Back },
		{ TEXT("spine_03"), NAME_None, FVector(0.f, 0.f, 16.f), EAedirSoilRegion::Left },
		{ TEXT("spine_03"), NAME_None, FVector(0.f, 0.f, -16.f), EAedirSoilRegion::Right },
		{ TEXT("thigh_l"), TEXT("calf_l"), FVector(8.f, 0.f, 0.f), EAedirSoilRegion::Front },
		{ TEXT("thigh_r"), TEXT("calf_r"), FVector(8.f, 0.f, 0.f), EAedirSoilRegion::Front },
		{ TEXT("thigh_l"), TEXT("calf_l"), FVector(-8.f, 0.f, 0.f), EAedirSoilRegion::Back },
		{ TEXT("thigh_r"), TEXT("calf_r"), FVector(-8.f, 0.f, 0.f), EAedirSoilRegion::Back },
		{ TEXT("thigh_l"), TEXT("calf_l"), FVector(0.f, 0.f, 9.f), EAedirSoilRegion::Left },
		{ TEXT("thigh_r"), TEXT("calf_r"), FVector(0.f, 0.f, -9.f), EAedirSoilRegion::Right },
	};
}

UAedirClothSoilComponent::UAedirClothSoilComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = 0.f;
	Dirt.Init(0.f, static_cast<int32>(EAedirSoilRegion::Count));
}

void UAedirClothSoilComponent::BeginPlay()
{
	Super::BeginPlay();
	LastContactPoints.Init(FVector::ZeroVector, UE_ARRAY_COUNT(ClothSoilContacts));
	WasTouching.Init(false, UE_ARRAY_COUNT(ClothSoilContacts));
}

void UAedirClothSoilComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (CVarAedirClothMotionLog.GetValueOnGameThread() != 0)
	{
		LogClothMotion(DeltaTime);
	}
	const FVector Place = GetOwner()->GetActorLocation();
	if ((bPlaced && FVector::DistSquared(Place, LastPlace) > FMath::Square(SettleMoveCm)) || (LastDelta > 0.f && DeltaTime > SettleHitchSeconds && DeltaTime > LastDelta * SettleHitchRatio))
	{
		UE_CLOG(CVarAedirClothSoilLog.GetValueOnGameThread() != 0, LogAedir, Display, TEXT("[ClothSoil] %s moved %.0f cm in a frame of %.3f s"), *GetOwner()->GetName(), FVector::Dist(Place, LastPlace), DeltaTime);
		SettleCloth();
	}
	LastPlace = Place;
	bPlaced = true;
	LastDelta = DeltaTime;
	if (SettleIn >= 0.f)
	{
		SettleIn -= DeltaTime;
		if (SettleIn < 0.f)
		{
			TArray<AActor*> Actors = { GetOwner() };
			GetOwner()->GetAttachedActors(Actors, false, true);
			int32 Settled = 0;
			for (AActor* Actor : Actors)
			{
				TInlineComponentArray<USkeletalMeshComponent*> Meshes(Actor);
				for (USkeletalMeshComponent* Mesh : Meshes)
				{
					if (Mesh && Mesh->GetSkeletalMeshAsset() && !Mesh->GetSkeletalMeshAsset()->GetMeshClothingAssets().IsEmpty())
					{
						Mesh->ForceClothNextUpdateTeleportAndReset();
						++Settled;
					}
				}
			}
			UE_CLOG(CVarAedirClothSoilLog.GetValueOnGameThread() != 0, LogAedir, Display, TEXT("[ClothSoil] cloth of %d garments on %s settled on the body"), Settled, *GetOwner()->GetName());
		}
	}
	Accumulated += DeltaTime;
	const float Every = 1.f / FMath::Max(UpdatesPerSecond, 1.f);
	if (Accumulated < Every)
	{
		return;
	}
	const float Seconds = FMath::Min(Accumulated, 1.f);
	Accumulated = 0.f;
	Step(Seconds);
}

void UAedirClothSoilComponent::SettleCloth()
{
	SettleIn = SettleDelaySeconds;
}

void UAedirClothSoilComponent::Step(float Seconds)
{
	const ACharacter* Body = Cast<ACharacter>(GetOwner());
	UWorld* World = GetWorld();
	if (!Body || !World)
	{
		return;
	}
	// What it wears changes now and then: looked for again every second.
	GarmentTimer -= Seconds;
	if (GarmentTimer <= 0.f)
	{
		GarmentTimer = 1.f;
		FindGarments();
	}
	ShelterTimer -= Seconds;
	if (ShelterTimer <= 0.f)
	{
		ShelterTimer = 0.5f;
		bSheltered = IsSheltered();
	}

	// The wet: rain and melting snow in the open, water all over; drying the rest of the time, faster in wind.
	const UAedirWeatherSubsystem* Weather = World->GetSubsystem<UAedirWeatherSubsystem>();
	const AAedirWeatherManager* Manager = Weather ? Weather->GetManager() : nullptr;
	const float Rain = Manager ? Manager->GetRainIntensity() : 0.f;
	const float Snow = Manager ? Manager->GetSnowIntensity() : 0.f;
	const float Wind = Manager ? Manager->GetWindVector().Size() : 0.f;
	const UCharacterMovementComponent* Move = Body->GetCharacterMovement();
	const bool bInWater = Move && Move->IsInWater();
	const float Falling = bSheltered ? 0.f : FMath::Max(Rain, Snow * SnowWetShare);
	const float Before = Wetness;
	if (bInWater)
	{
		Wetness = FMath::Min(1.f, Wetness + Seconds / SoakSecondsInWater);
	}
	else if (Falling > 0.02f)
	{
		Wetness = FMath::Min(1.f, Wetness + Falling * Seconds / SoakSecondsInRain);
	}
	else
	{
		const float DrySeconds = FMath::Lerp(DrySecondsMax, DrySecondsMin, FMath::Clamp(Wind / DryWindForMs, 0.f, 1.f));
		Wetness = FMath::Max(0.f, Wetness - Seconds / DrySeconds);
	}
	bDirty |= !FMath::IsNearlyEqual(Before, Wetness, 0.001f);

	// Water takes the dirt off; rain rinses soaked cloth a little.
	const float Rinse = bInWater ? WaterWashPerSecond : (Falling > 0.02f ? RainRinsePerSecond * Falling * Wetness : 0.f);
	if (Rinse > 0.f)
	{
		for (float& Region : Dirt)
		{
			Region *= FMath::Max(0.f, 1.f - Rinse * Seconds);
		}
		bDirty = true;
	}

	TouchGround(Seconds);
	WalkHems(Seconds);
	const int32 Debug = CVarAedirClothSoilDebug.GetValueOnGameThread();
	bDirty |= Debug != DrawnDebug;
	DrawnDebug = Debug;
	if (bDirty)
	{
		Draw();
		bDirty = false;
	}
	for (FGarment& Garment : Garments)
	{
		ApplyClothWeight(Garment);
	}
	LogSoil();
}

void UAedirClothSoilComponent::FindGarments()
{
	// Every skeletal mesh on the creature and on what hangs from it that wears a clothing material.
	TArray<AActor*> Actors = { GetOwner() };
	GetOwner()->GetAttachedActors(Actors, false, true);
	TArray<FGarment> Found;
	for (AActor* Actor : Actors)
	{
		TInlineComponentArray<USkeletalMeshComponent*> Meshes(Actor);
		for (USkeletalMeshComponent* Mesh : Meshes)
		{
			if (!Mesh || !Mesh->GetSkeletalMeshAsset() || !Mesh->IsVisible())
			{
				continue;
			}
			FGarment Garment;
			Garment.Mesh = Mesh;
			for (int32 Slot = 0; Slot < Mesh->GetNumMaterials(); ++Slot)
			{
				UMaterialInstanceDynamic* Look = Cast<UMaterialInstanceDynamic>(Mesh->GetMaterial(Slot));
				if (Look && ClothSoilDraws(Look))
				{
					Garment.Looks.AddUnique(Look);
				}
			}
			if (Garment.Looks.IsEmpty())
			{
				continue;
			}
			const FGarment* Known = Garments.FindByPredicate([Mesh](const FGarment& Other) { return Other.Mesh.Get() == Mesh; });
			if (Known && Known->Looks.Num() == Garment.Looks.Num())
			{
				Found.Add(*Known);
				continue;
			}
			// Its lowest edge and the size of the body it was made for, from the model as made.
			USkeletalMesh* Model = Mesh->GetSkeletalMeshAsset();
			const FBoxSphereBounds Bounds = Model->GetImportedBounds();
			Garment.HemZ = Bounds.Origin.Z - Bounds.BoxExtent.Z;
			const int32 Pelvis = Model->GetRefSkeleton().FindBoneIndex(TEXT("pelvis"));
			if (Pelvis != INDEX_NONE)
			{
				FTransform Made = FTransform::Identity;
				for (int32 Bone = Pelvis; Bone != INDEX_NONE; Bone = Model->GetRefSkeleton().GetParentIndex(Bone))
				{
					Made = Made * Model->GetRefSkeleton().GetRefBonePose()[Bone];
				}
				Garment.BodyScale = FMath::Max(Made.GetLocation().Z / ClothSoilReferencePelvisCm, 0.1f);
			}
			const UClothingAssetCommon* Cloth = Model->GetMeshClothingAssets().IsEmpty() ? nullptr : Cast<UClothingAssetCommon>(Model->GetMeshClothingAssets()[0]);
			if (Cloth)
			{
				for (const TPair<FName, TObjectPtr<UClothConfigBase>>& Config : Cloth->ClothConfigs)
				{
					if (const UChaosClothConfig* Chaos = Cast<UChaosClothConfig>(Config.Value))
					{
						Garment.bHasCloth = true;
						Garment.Damping = Chaos->DampingCoefficient;
						Garment.GravityScale = Chaos->GravityScale;
						Garment.AnimDrive = FVector2D(Chaos->AnimDriveStiffness.Low, Chaos->AnimDriveStiffness.High);
						Garment.AnimDriveDamping = FVector2D(Chaos->AnimDriveDamping.Low, Chaos->AnimDriveDamping.High);
					}
				}
			}
			Found.Add(Garment);
			bDirty = true;
			// Put on, or shown again after a fall: its cloth starts from the body as it stands.
			if (Garment.bHasCloth)
			{
				UE_CLOG(CVarAedirClothSoilLog.GetValueOnGameThread() != 0, LogAedir, Display, TEXT("[ClothSoil] %s wears %s anew"), *GetOwner()->GetName(), *Mesh->GetSkeletalMeshAsset()->GetName());
				SettleCloth();
			}
		}
	}
	Garments = MoveTemp(Found);
}

void UAedirClothSoilComponent::TouchGround(float Seconds)
{
	const ACharacter* Body = Cast<ACharacter>(GetOwner());
	const USkeletalMeshComponent* Skin = Body ? Body->GetMesh() : nullptr;
	UWorld* World = GetWorld();
	if (!Skin || !World || Skin->GetBoneIndex(TEXT("pelvis")) == INDEX_NONE)
	{
		return;
	}
	const FTransform Pelvis = Skin->GetSocketTransform(TEXT("pelvis"));
	// The pelvis bone runs up the spine (x), to the front (y) and to the right (z).
	const FVector Up = Pelvis.GetUnitAxis(EAxis::X);
	const FVector Front = Pelvis.GetUnitAxis(EAxis::Y);
	const FVector Left = -Pelvis.GetUnitAxis(EAxis::Z);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirClothSoil), false, GetOwner());
	TArray<AActor*> Attached;
	GetOwner()->GetAttachedActors(Attached, false, true);
	Params.AddIgnoredActors(Attached);

	// Standing, nothing but the feet is near the ground: looked at only when the pelvis is low.
	FHitResult Below;
	const bool bLow = World->LineTraceSingleByChannel(Below, Pelvis.GetLocation(), Pelvis.GetLocation() - FVector(0.f, 0.f, 75.f), ECC_Visibility, Params);
	const UAedirSurfaceSubsystem* Surface = World->GetSubsystem<UAedirSurfaceSubsystem>();
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(ClothSoilContacts); ++Index)
	{
		const FSoilContact& Contact = ClothSoilContacts[Index];
		if (Skin->GetBoneIndex(Contact.Bone) == INDEX_NONE)
		{
			continue;
		}
		FVector Point = Skin->GetBoneLocation(Contact.Bone);
		if (!Contact.SecondBone.IsNone() && Skin->GetBoneIndex(Contact.SecondBone) != INDEX_NONE)
		{
			Point = (Point + Skin->GetBoneLocation(Contact.SecondBone)) * 0.5f;
		}
		Point += Front * Contact.Offset.X + Up * Contact.Offset.Y + Left * Contact.Offset.Z;
		const FVector Velocity = WasTouching.IsValidIndex(Index) && !LastContactPoints[Index].IsZero() ? (Point - LastContactPoints[Index]) / FMath::Max(Seconds, 0.01f) : FVector::ZeroVector;
		LastContactPoints[Index] = Point;
		bool bTouching = false;
		FHitResult Hit;
		if (bLow && World->LineTraceSingleByChannel(Hit, Point + FVector(0.f, 0.f, 20.f), Point - FVector(0.f, 0.f, 40.f), ECC_Visibility, Params))
		{
			bTouching = Point.Z - Hit.ImpactPoint.Z < GroundContactCm;
		}
		if (bTouching)
		{
			const float GroundWet = Surface ? Surface->GetWetness(Hit.ImpactPoint) : 0.f;
			// Landing hard lays a patch at once; lying, kneeling or sliding there keeps adding.
			// Faster than any fall is a teleport, not a landing.
			const float Speed = Velocity.Size();
			if (!WasTouching[Index] && Speed > FallSpeedMin && Speed < FallSpeedMax * 4.f)
			{
				AddDirt(Contact.Region, FMath::GetMappedRangeValueClamped(FVector2D(FallSpeedMin, FallSpeedMax), FVector2D(FallDirtMin, FallDirtMax), Speed), GroundWet);
			}
			const float Slide = FMath::Clamp(Velocity.Size2D() / 100.f, 0.f, 1.f);
			AddDirt(Contact.Region, ContactDirtPerSecond * (1.f + Slide) * Seconds, GroundWet);
		}
		WasTouching[Index] = bTouching;
	}
}

void UAedirClothSoilComponent::WalkHems(float Seconds)
{
	const ACharacter* Body = Cast<ACharacter>(GetOwner());
	const UCharacterMovementComponent* Move = Body ? Body->GetCharacterMovement() : nullptr;
	const FVector Feet = Body ? Body->GetActorLocation() : FVector::ZeroVector;
	const float Metres = bHasLastFeet ? FVector::Dist2D(Feet, LastFeet) / 100.f : 0.f;
	LastFeet = Feet;
	bHasLastFeet = true;
	// A teleport is no walk.
	if (!Move || !Move->IsMovingOnGround() || Metres <= 0.f || Metres > 10.f * Seconds)
	{
		return;
	}
	const UAedirSurfaceSubsystem* Surface = GetWorld()->GetSubsystem<UAedirSurfaceSubsystem>();
	const float GroundWet = Surface ? Surface->GetWetness(Feet) : 0.f;
	const float Mud = FMath::GetMappedRangeValueClamped(FVector2D(MudWetnessMin, MudWetnessMax), FVector2D(0.f, 1.f), GroundWet);
	AddDirt(EAedirSoilRegion::Hem, Metres * FMath::Lerp(HemDustPerMetre, HemMudPerMetre, Mud), GroundWet);
}

void UAedirClothSoilComponent::AddDirt(EAedirSoilRegion Region, float Amount, float GroundWet)
{
	if (Amount <= 0.f)
	{
		return;
	}
	float& Lying = Dirt[static_cast<int32>(Region)];
	const float Added = FMath::Min(Amount, 1.f - Lying);
	if (Added <= 0.f)
	{
		return;
	}
	// What is laid now mixes with what lies: mud from wet ground, dust from dry.
	const float Mud = FMath::GetMappedRangeValueClamped(FVector2D(MudWetnessMin, MudWetnessMax), FVector2D(0.f, 1.f), GroundWet);
	float Total = 0.f;
	for (const float Region2 : Dirt)
	{
		Total += Region2;
	}
	MudShare = FMath::Lerp(MudShare, Mud, Added / FMath::Max(Total + Added, 0.001f));
	Lying += Added;
	bDirty = true;
}

void UAedirClothSoilComponent::Draw()
{
	for (const FGarment& Garment : Garments)
	{
		for (const TWeakObjectPtr<UMaterialInstanceDynamic>& Weak : Garment.Looks)
		{
			UMaterialInstanceDynamic* Look = Weak.Get();
			if (!Look)
			{
				continue;
			}
			Look->SetScalarParameterValue(TEXT("Wet"), Wetness);
			Look->SetScalarParameterValue(TEXT("DebugSoil"), static_cast<float>(DrawnDebug));
			Look->SetScalarParameterValue(TEXT("MudShare"), MudShare);
			Look->SetScalarParameterValue(TEXT("HemZ"), Garment.HemZ);
			Look->SetScalarParameterValue(TEXT("BodyScale"), Garment.BodyScale);
			for (int32 Region = 0; Region < Dirt.Num(); ++Region)
			{
				Look->SetScalarParameterValue(ClothSoilRegionNames[Region], Dirt[Region]);
			}
		}
	}
}

namespace
{
	// The running simulation of a garment's cloth, to change its settings.
	UChaosClothingInteractor* ClothSoilSimulation(USkeletalMeshComponent* Mesh)
	{
		UClothingSimulationInteractor* Simulation = Mesh ? Mesh->GetClothingSimulationInteractor() : nullptr;
		if (!Simulation || !Mesh->GetSkeletalMeshAsset() || Mesh->GetSkeletalMeshAsset()->GetMeshClothingAssets().IsEmpty())
		{
			return nullptr;
		}
		return Cast<UChaosClothingInteractor>(Simulation->GetClothingInteractor(Mesh->GetSkeletalMeshAsset()->GetMeshClothingAssets()[0]->GetName()));
	}
}

void UAedirClothSoilComponent::ApplyClothWeight(FGarment& Garment)
{
	USkeletalMeshComponent* Mesh = Garment.Mesh.Get();
	// Dry cloth that was never wet is left with its own settings.
	if (!Garment.bHasCloth || !Mesh || FMath::Abs(Garment.AppliedWet - Wetness) < 0.02f || (Garment.AppliedWet < 0.f && Wetness < 0.02f))
	{
		return;
	}
	UChaosClothingInteractor* Cloth = ClothSoilSimulation(Mesh);
	if (!Cloth)
	{
		return;
	}
	// Soaked cloth is heavy, moves sluggishly and lies against the body.
	Cloth->SetGravity(Garment.GravityScale * FMath::Lerp(1.f, WetGravityScale, Wetness));
	Cloth->SetDamping(FMath::Min(Garment.Damping * FMath::Lerp(1.f, WetDampingScale, Wetness), 0.99f));
	Cloth->SetAnimDrive(Garment.AnimDrive + FVector2D(WetAnimDriveAdd, WetAnimDriveAdd) * Wetness, Garment.AnimDriveDamping + FVector2D(WetAnimDriveAdd, WetAnimDriveAdd) * Wetness);
	Garment.AppliedWet = Wetness;
}

bool UAedirClothSoilComponent::IsSheltered() const
{
	const ACharacter* Body = Cast<ACharacter>(GetOwner());
	if (!Body || !GetWorld())
	{
		return false;
	}
	// Anything over the head keeps the rain off: a roof, a tree's thick crown, a rock overhang.
	const FVector Head = Body->GetActorLocation() + FVector(0.f, 0.f, 80.f);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirClothSoilShelter), false, GetOwner());
	TArray<AActor*> Attached;
	GetOwner()->GetAttachedActors(Attached, false, true);
	Params.AddIgnoredActors(Attached);
	FHitResult Hit;
	return GetWorld()->LineTraceSingleByChannel(Hit, Head, Head + FVector(0.f, 0.f, ShelterTraceCm), ECC_Visibility, Params);
}

void UAedirClothSoilComponent::Wash(float Share)
{
	for (float& Region : Dirt)
	{
		Region *= FMath::Clamp(1.f - Share, 0.f, 1.f);
	}
	Wetness = FMath::Max(Wetness, FMath::Clamp(Share, 0.f, 1.f));
	bDirty = true;
}

void UAedirClothSoilComponent::SetSoil(float NewWetness, float NewDirt, float NewMudShare)
{
	Wetness = FMath::Clamp(NewWetness, 0.f, 1.f);
	for (float& Region : Dirt)
	{
		Region = FMath::Clamp(NewDirt, 0.f, 1.f);
	}
	MudShare = FMath::Clamp(NewMudShare, 0.f, 1.f);
	bDirty = true;
}

void UAedirClothSoilComponent::GetSoilState(float& OutWetness, TArray<float>& OutDirt, float& OutMudShare) const
{
	OutWetness = Wetness;
	OutDirt = Dirt;
	OutMudShare = MudShare;
}

void UAedirClothSoilComponent::SetSoilState(float NewWetness, const TArray<float>& NewDirt, float NewMudShare)
{
	Wetness = FMath::Clamp(NewWetness, 0.f, 1.f);
	Dirt.SetNumZeroed(static_cast<int32>(EAedirSoilRegion::Count));
	for (int32 Region = 0; Region < Dirt.Num(); ++Region)
	{
		Dirt[Region] = NewDirt.IsValidIndex(Region) ? FMath::Clamp(NewDirt[Region], 0.f, 1.f) : 0.f;
	}
	MudShare = FMath::Clamp(NewMudShare, 0.f, 1.f);
	bDirty = true;
}

void UAedirClothSoilComponent::HoldCloth(bool bHold)
{
	TArray<AActor*> Actors = { GetOwner() };
	GetOwner()->GetAttachedActors(Actors, false, true);
	for (AActor* Actor : Actors)
	{
		TInlineComponentArray<USkeletalMeshComponent*> Meshes(Actor);
		for (USkeletalMeshComponent* Mesh : Meshes)
		{
			if (!Mesh || !Mesh->GetSkeletalMeshAsset() || Mesh->GetSkeletalMeshAsset()->GetMeshClothingAssets().IsEmpty())
			{
				continue;
			}
			if (bHold)
			{
				Mesh->SuspendClothingSimulation();
			}
			else
			{
				// It goes on from where it was held, its speed then dropped rather than taken up as one great step.
				Mesh->ResumeClothingSimulation();
				Mesh->ForceClothNextUpdateTeleport();
			}
		}
	}
}

void UAedirClothSoilComponent::LogClothMotion(float DeltaTime)
{
	// The fastest and the average cloth particle of each simulated piece, over the real time since the last frame.
	const float RealSeconds = FMath::Max(static_cast<float>(FApp::GetDeltaTime()), 1e-4f);
	TArray<AActor*> Actors = { GetOwner() };
	GetOwner()->GetAttachedActors(Actors, false, true);
	for (AActor* Actor : Actors)
	{
		TInlineComponentArray<USkeletalMeshComponent*> Meshes(Actor);
		for (USkeletalMeshComponent* Mesh : Meshes)
		{
			if (!Mesh || !Mesh->GetSkeletalMeshAsset() || Mesh->GetSkeletalMeshAsset()->GetMeshClothingAssets().IsEmpty())
			{
				continue;
			}
			TArray<FVector3f>& Last = LastClothPoints.FindOrAdd(Mesh);
			TArray<FVector3f> Now;
			int32 Lod = INDEX_NONE;
			for (const TPair<int32, FClothSimulData>& Data : Mesh->GetCurrentClothingData_GameThread())
			{
				Lod = Data.Value.LODIndex;
				for (const FVector3f& Point : Data.Value.Positions)
				{
					Now.Add(FVector3f(Data.Value.Transform.TransformPosition(FVector(Point))));
				}
			}
			float Most = 0.f;
			float Sum = 0.f;
			if (Last.Num() == Now.Num())
			{
				for (int32 Index = 0; Index < Now.Num(); ++Index)
				{
					const float Speed = FVector3f::Dist(Now[Index], Last[Index]) / RealSeconds;
					Most = FMath::Max(Most, Speed);
					Sum += Speed;
				}
			}
			UE_LOG(LogAedir, Display, TEXT("[ClothMotion] %s %s: %d points, lod %d, fastest %.1f cm/s, average %.1f cm/s, real %.4f s, game %.6f s (world %.6f s, time %.5f), suspended %d"),
				*GetOwner()->GetName(), *Mesh->GetName(), Now.Num(), Lod, Most, Now.Num() > 0 ? Sum / Now.Num() : 0.f, RealSeconds, DeltaTime, GetWorld()->GetDeltaSeconds(),
				GetWorld()->GetWorldSettings() ? GetWorld()->GetWorldSettings()->GetEffectiveTimeDilation() : 1.f, Mesh->IsClothingSimulationSuspended() ? 1 : 0);
			Last = MoveTemp(Now);
		}
	}
}

void UAedirClothSoilComponent::LogSoil() const
{
	static double LastLog = 0.0;
	const APawn* Pawn = Cast<APawn>(GetOwner());
	if (CVarAedirClothSoilLog.GetValueOnGameThread() == 0 || !Pawn || !Pawn->IsPlayerControlled() || GetWorld()->GetTimeSeconds() - LastLog < 0.5)
	{
		return;
	}
	LastLog = GetWorld()->GetTimeSeconds();
	// How far the cloth's lowest points hang from the body's middle (the pelvis' up line), and how low below the pelvis.
	const ACharacter* Body = Cast<ACharacter>(GetOwner());
	const FTransform Pelvis = Body && Body->GetMesh() ? Body->GetMesh()->GetSocketTransform(TEXT("pelvis")) : FTransform::Identity;
	FString Hems;
	for (const FGarment& Garment : Garments)
	{
		const USkeletalMeshComponent* Mesh = Garment.Mesh.Get();
		if (!Mesh || !Garment.bHasCloth)
		{
			continue;
		}
		TArray<FVector> Points;
		for (const TPair<int32, FClothSimulData>& Entry : Mesh->GetCurrentClothingData_GameThread())
		{
			for (const FVector3f& At : Entry.Value.Positions)
			{
				Points.Add(Pelvis.InverseTransformPosition(Entry.Value.Transform.TransformPosition(FVector(At))));
			}
		}
		if (Points.IsEmpty())
		{
			continue;
		}
		// The pelvis bone's x runs up the spine: the lowest fifth of the points by it, the sleeves (out at the arms) left out.
		Points.RemoveAll([](const FVector& At) { return FVector2D(At.Y, At.Z).Size() > 22.f; });
		if (Points.IsEmpty())
		{
			continue;
		}
		Points.Sort([](const FVector& A, const FVector& B) { return A.X < B.X; });
		const int32 Low = FMath::Max(Points.Num() / 5, 1);
		float Out = 0.f;
		float Down = 0.f;
		for (int32 Index = 0; Index < Low; ++Index)
		{
			Out += FVector2D(Points[Index].Y, Points[Index].Z).Size();
			Down += Points[Index].X;
		}
		Hems += FString::Printf(TEXT(" %s hem out %.2f at %.1f cm (weighed as wet %.2f)"), *Mesh->GetSkeletalMeshAsset()->GetName(), Out / Low, Down / Low, Garment.AppliedWet);
	}
	UE_LOG(LogAedir, Display, TEXT("[ClothSoil] t %.1f wet %.3f sheltered %d dirt kneeL %.2f kneeR %.2f seat %.2f hem %.2f front %.2f back %.2f left %.2f right %.2f mud %.2f garments %d%s"),
		GetWorld()->GetTimeSeconds(), Wetness, bSheltered ? 1 : 0, Dirt[0], Dirt[1], Dirt[2], Dirt[3], Dirt[4], Dirt[5], Dirt[6], Dirt[7], MudShare, Garments.Num(), *Hems);
}
