#include "Game/AedirDoor.h"

#include "Aedir.h"
#include "Game/AedirVillageSettings.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Creature/AedirCreature.h"
#include "Physics/AedirBalanceComponent.h"
#include "Engine/OverlapResult.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Algo/Sort.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/Controller.h"
#include "Graphics/AedirScannedMaterial.h"
#include "Materials/MaterialInterface.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"

static TAutoConsoleVariable<int32> CVarAedirDoorByHand(TEXT("aedir.DoorByHand"), 0,
	TEXT("1: the hand takes a door by its handle, walking and the mouse move it, bodies push it open. 0: one press of the hand's key swings it."));

TArray<TWeakObjectPtr<AAedirDoor>> AAedirDoor::AllDoors;
const TCHAR* const AAedirDoor::TimberFolder = TEXT("VillageTimber");

AAedirDoor::AAedirDoor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;

	Post = CreateDefaultSubobject<USceneComponent>(TEXT("Post"));
	SetRootComponent(Post);

	Leaf = CreateDefaultSubobject<UBoxComponent>(TEXT("Leaf"));
	Leaf->SetupAttachment(Post);
	Leaf->SetCollisionProfileName(TEXT("PhysicsActor"));
	// The people of the village open doors on their way: a shut door never cuts the walkable ground in two.
	Leaf->SetCanEverAffectNavigation(false);
	Leaf->SetHiddenInGame(true);

	Hinge = CreateDefaultSubobject<UPhysicsConstraintComponent>(TEXT("Hinge"));
	Hinge->SetupAttachment(Post);
}

namespace
{
	// A board laid in a place: its longest side along Long, its next across Wide, its thinnest through, filling Size (cm) in
	// that order, its middle at Middle.
	FTransform LayBoard(const UStaticMesh* Mesh, const FVector& Middle, const FVector& Long, const FVector& Wide, const FVector& Size)
	{
		const FBox Box = Mesh->GetBoundingBox();
		const FVector Made = Box.GetSize();
		int32 Order[3] = { 0, 1, 2 };
		Algo::Sort(Order, [&Made](int32 A, int32 B) { return Made[A] > Made[B]; });
		const FVector Through = FVector::CrossProduct(Long, Wide);
		FVector Axes[3];
		FVector Scale;
		const FVector To[3] = { Long, Wide, Through };
		for (int32 Index = 0; Index < 3; ++Index)
		{
			Axes[Order[Index]] = To[Index];
			Scale[Order[Index]] = Size[Index] / FMath::Max(Made[Order[Index]], 0.1);
		}
		// Turned over through its thin side where the three would otherwise make a mirror image.
		if (FVector::DotProduct(FVector::CrossProduct(Axes[0], Axes[1]), Axes[2]) < 0.0)
		{
			Axes[Order[2]] *= -1.0;
		}
		const FQuat Turn(FMatrix(Axes[0], Axes[1], Axes[2], FVector::ZeroVector));
		return FTransform(Turn, Middle - Turn.RotateVector(Box.GetCenter() * Scale), Scale);
	}

	UStaticMesh* DoorBoard(const TCHAR* Name)
	{
		return LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Megascans/3D_Assets/OldWoodenBoards/%s.%s"), Name, Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}
}

UMaterialInterface* AAedirDoor::PlankMaterial(UObject* Outer)
{
	UMaterialInterface* Timber = AedirScannedMaterial::Make(Outer, TimberFolder);
	return Timber ? Timber : AedirScannedMaterial::Make(Outer, TEXT("OldWoodenBoards"));
}

void AAedirDoor::ForEachPlank(float InWidthCm, float InHeightCm, float InThicknessCm, float Inward, int32 Seed, TFunctionRef<void(UStaticMesh*, const FTransform&)> Add)
{
	FRandomStream Random(Seed);
	UStaticMesh* const Kinds[] = { DoorBoard(TEXT("SM_WoodenBoard_05_INSIDE_Plank")), DoorBoard(TEXT("SM_WoodenBoard_05_INSIDE_Plank2")), DoorBoard(TEXT("SM_WoodenBoard_05_Var6")) };
	const int32 Count = FMath::Max(2, FMath::RoundToInt(InWidthCm / FMath::Max(UAedirVillageSettings::Get().DoorPlankCm, 8.f)));
	const float Each = InWidthCm / Count;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		if (UStaticMesh* Board = Kinds[Random.RandHelper(UE_ARRAY_COUNT(Kinds))])
		{
			// No two cut quite to one length; the scans are ragged-edged, so each laps over the next and no daylight shows.
			const float Length = InHeightCm - Random.FRandRange(0.f, 2.5f);
			const FVector Long = Random.FRand() < 0.5f ? FVector::UpVector : -FVector::UpVector;
			Add(Board, LayBoard(Board, FVector(-InWidthCm * 0.5f + (Index + 0.5f) * Each, (Index % 2 ? 0.9f : -0.9f), (Length - InHeightCm) * 0.5f), Long, FVector::ForwardVector, FVector(Length, Each * 1.75f, InThicknessCm * 0.7f)));
		}
	}
	if (UStaticMesh* Ledge = Kinds[2])
	{
		for (const float Up : { -0.36f, -0.12f, 0.38f })
		{
			Add(Ledge, LayBoard(Ledge, FVector(0.f, Inward * InThicknessCm * 0.65f, InHeightCm * Up), FVector::ForwardVector, FVector::UpVector, FVector(InWidthCm - 6.f, 15.f, InThicknessCm * 0.7f)));
		}
	}
}

UMaterialInterface* AAedirDoor::PullMaterial(UObject* Outer)
{
	return AedirScannedMaterial::Make(Outer, TEXT("VillageIron"));
}

void AAedirDoor::ForEachPull(float InWidthCm, float InHeightCm, float InThicknessCm, TFunctionRef<void(UStaticMesh*, const FTransform&)> Add)
{
	UStaticMesh* Pull = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Megascans/3D_Assets/VillageIron/SM_DoorPull.SM_DoorPull"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Pull)
	{
		UE_LOG(LogAedir, Warning, TEXT("[Door] the iron handle's model is missing: the doors have none to see."));
		return;
	}
	const UAedirVillageSettings& S = UAedirVillageSettings::Get();
	for (const float Face : { -1.f, 1.f })
	{
		// Its grip stands out towards the model's own -Y. Let a little into the wood, whose sawn face is not quite even.
		Add(Pull, FTransform(FRotator(0.f, Face < 0.f ? 0.f : 180.f, 0.f), FVector(InWidthCm * 0.5f - S.DoorHandleInCm, Face * (InThicknessCm * 0.5f - 0.2f), S.DoorHandleHeightCm - InHeightCm * 0.5f)));
	}
}

void AAedirDoor::Configure(float InWidthCm, float InHeightCm, float InThicknessCm, float InOpenSign)
{
	WidthCm = FMath::Max(InWidthCm, 20.f);
	HeightCm = FMath::Max(InHeightCm, 50.f);
	ThicknessCm = FMath::Max(InThicknessCm, 2.f);
	OpenSign = InOpenSign < 0.f ? -1.f : 1.f;
	Leaf->SetBoxExtent(FVector(WidthCm * 0.5f, ThicknessCm * 0.5f, HeightCm * 0.5f));
	Leaf->SetRelativeLocation(FVector(WidthCm * 0.5f, 0.f, HeightCm * 0.5f));
	UMaterialInterface* Wood = PlankMaterial(this);
	ForEachPlank(WidthCm, HeightCm, ThicknessCm, OpenSign, static_cast<int32>(GetTypeHash(GetActorLocation().ToCompactString())), [this, Wood](UStaticMesh* Board, const FTransform& Where)
	{
		UStaticMeshComponent* Plank = NewObject<UStaticMeshComponent>(this);
		Plank->SetStaticMesh(Board);
		Plank->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Plank->SetCanEverAffectNavigation(false);
		Plank->SetupAttachment(Leaf);
		Plank->SetRelativeTransform(Where);
		if (Wood)
		{
			Plank->SetMaterial(0, Wood);
		}
		Plank->RegisterComponent();
		Planks.Add(Plank);
	});
	UMaterialInterface* Iron = PullMaterial(this);
	ForEachPull(WidthCm, HeightCm, ThicknessCm, [this, Iron](UStaticMesh* Mesh, const FTransform& Where)
	{
		UStaticMeshComponent* Pull = NewObject<UStaticMeshComponent>(this);
		Pull->SetStaticMesh(Mesh);
		Pull->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Pull->SetCanEverAffectNavigation(false);
		Pull->SetupAttachment(Leaf);
		Pull->SetRelativeTransform(Where);
		if (Iron)
		{
			Pull->SetMaterial(0, Iron);
		}
		Pull->RegisterComponent();
		Pulls[Where.GetLocation().Y * OpenSign < 0.0 ? 0 : 1] = Pull;
	});
}

void AAedirDoor::BeginPlay()
{
	Super::BeginPlay();
	AllDoors.RemoveAll([](const TWeakObjectPtr<AAedirDoor>& Door) { return !Door.IsValid(); });
	AllDoors.AddUnique(this);

	const UAedirVillageSettings& S = UAedirVillageSettings::Get();
	const float Half = S.DoorOpenDegrees * 0.5f;
	// The hinge is made with the leaf half open, so its swing of half the full opening either way runs from shut to open.
	const FTransform PostAt = Post->GetComponentTransform();
	const FQuat HalfOpen(FVector::UpVector, FMath::DegreesToRadians(Half * OpenSign));
	Leaf->SetWorldLocationAndRotation(PostAt.TransformPosition(HalfOpen.RotateVector(FVector(WidthCm * 0.5f, 0.f, HeightCm * 0.5f))), PostAt.GetRotation() * HalfOpen);
	Leaf->SetMassOverrideInKg(NAME_None, S.DoorMassKg, true);
	Leaf->SetAngularDamping(0.2f);
	Leaf->SetLinearDamping(0.5f);
	Leaf->SetNotifyRigidBodyCollision(true);
	Leaf->OnComponentHit.AddDynamic(this, &AAedirDoor::HandleLeafHit);
	Leaf->SetSimulatePhysics(true);

	Hinge->SetWorldLocationAndRotation(PostAt.GetLocation() + PostAt.GetRotation().GetUpVector() * HeightCm * 0.5f, PostAt.GetRotation());
	Hinge->SetLinearXLimit(LCM_Locked, 0.f);
	Hinge->SetLinearYLimit(LCM_Locked, 0.f);
	Hinge->SetLinearZLimit(LCM_Locked, 0.f);
	Hinge->SetAngularTwistLimit(ACM_Locked, 0.f);
	Hinge->SetAngularSwing2Limit(ACM_Locked, 0.f);
	Hinge->SetAngularSwing1Limit(ACM_Limited, Half);
	Hinge->SetDisableCollision(true);
	Hinge->SetConstrainedComponents(nullptr, NAME_None, Leaf, NAME_None);
}

void AAedirDoor::EndPlay(const EEndPlayReason::Type Reason)
{
	AllDoors.RemoveAll([this](const TWeakObjectPtr<AAedirDoor>& Door) { return !Door.IsValid() || Door.Get() == this; });
	Super::EndPlay(Reason);
}

float AAedirDoor::GetOpenDegrees() const
{
	const FQuat Relative = Post->GetComponentQuat().Inverse() * Leaf->GetComponentQuat();
	return FMath::RadiansToDegrees(Relative.GetTwistAngle(FVector::UpVector)) * OpenSign;
}

FVector AAedirDoor::GetHandlePoint() const
{
	return Leaf->GetComponentLocation();
}

bool AAedirDoor::IsByHand()
{
	return CVarAedirDoorByHand.GetValueOnGameThread() != 0;
}

float AAedirDoor::GetInertia() const
{
	const float Kilos = FMath::Max(Leaf->GetMass(), 0.1f);
	const float AcrossItself = Leaf->IsSimulatingPhysics() ? static_cast<float>(Leaf->GetInertiaTensor().Z) : Kilos * FMath::Square(WidthCm) / 12.f;
	return FMath::Max(AcrossItself + Kilos * FMath::Square(WidthCm * 0.5f), 1.f);
}

const AActor* AAedirDoor::FindInWay(float Turn) const
{
	const UAedirVillageSettings& S = UAedirVillageSettings::Get();
	const FTransform PostAt = Post->GetComponentTransform();
	// The leaf as it would be, thicker by the margin on the side it goes to.
	const FQuat Next = PostAt.GetRotation() * FQuat(FVector::UpVector, (FMath::DegreesToRadians(GetOpenDegrees()) + Turn) * OpenSign);
	const float Side = (Turn < 0.f ? -1.f : 1.f) * OpenSign;
	const FVector Middle = PostAt.GetLocation() + Next.RotateVector(FVector(WidthCm * 0.5f, Side * (ThicknessCm + S.DoorTouchCm * 0.5f) * 0.5f, HeightCm * 0.5f));
	TArray<FOverlapResult> Found;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirDoorWay), false, this);
	GetWorld()->OverlapMultiByObjectType(Found, Middle, Next, FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeBox(FVector(WidthCm * 0.5f, S.DoorTouchCm * 0.25f, HeightCm * 0.5f)), Params);
	for (const FOverlapResult& Each : Found)
	{
		const AAedirCreature* Person = Cast<AAedirCreature>(Each.GetActor());
		if (Person && !(Person->Balance && Person->Balance->IsRagdoll()) && GetOutCm(Person->GetActorLocation(), Turn < 0.f ? -1.f : 1.f) > 0.f)
		{
			return Person;
		}
	}
	return nullptr;
}

AAedirDoor::FBodyPush AAedirDoor::FindBodyPush(float DeltaSeconds) const
{
	FBodyPush Push;
	if (!IsByHand())
	{
		return Push;
	}
	const UAedirVillageSettings& S = UAedirVillageSettings::Get();
	// Those near enough to be against it, or to reach it within this frame and the next.
	constexpr float FastestCm = 900.f;
	const float Near = S.DoorTouchCm + FastestCm * DeltaSeconds;
	TArray<FOverlapResult> Found;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirDoorPush), false, this);
	GetWorld()->OverlapMultiByObjectType(Found, Leaf->GetComponentLocation(), Leaf->GetComponentQuat(), FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeBox(FVector(WidthCm * 0.5f, ThicknessCm * 0.5f + Near, HeightCm * 0.5f)), Params);
	for (const FOverlapResult& Each : Found)
	{
		const AAedirCreature* Person = Cast<AAedirCreature>(Each.GetActor());
		const UCharacterMovementComponent* Legs = Person ? Person->GetCharacterMovement() : nullptr;
		if (!Legs || (Person->Balance && Person->Balance->IsRagdoll()))
		{
			continue;
		}
		const FVector Feet = Person->GetActorLocation();
		const FVector Local = Leaf->GetComponentTransform().InverseTransformPositionNoScale(Feet);
		// Pushed where the body stands before it, no nearer the hinge than a hand's breadth and no further than its edge.
		const float Lever = FMath::Clamp(static_cast<float>(Local.X) + WidthCm * 0.5f, 15.f, WidthCm);
		const FVector Way = GetOpeningWay(Leaf->GetComponentTransform().TransformPositionNoScale(FVector(Lever - WidthCm * 0.5f, 0.0, 0.0)));
		const float Face = GetFace(Feet);
		// Away from the body: opening from before the outer face, shutting from before the inner one.
		const FVector Off = Way * -Face;
		const float Gap = GetOutCm(Feet, Face) - ThicknessCm * 0.5f - Person->GetSimpleCollisionRadius();
		const float Coming = static_cast<float>(FVector::DotProduct(Legs->Velocity, Off));
		const float Wished = static_cast<float>(FVector::DotProduct(Legs->GetCurrentAcceleration().GetSafeNormal2D(), Off)) * Legs->GetMaxSpeed();
		const bool bCrash = Coming > S.DoorCrashSpeedCm && Gap < S.DoorTouchCm + Coming * DeltaSeconds;
		const float Speed = bCrash ? Coming * S.DoorCrashShare : FMath::Max(Coming, Wished) * S.DoorWalkPushShare;
		if (Speed <= 1.f || (!bCrash && Gap > S.DoorTouchCm))
		{
			continue;
		}
		const float Fastest = bCrash ? UE_BIG_NUMBER : FMath::DegreesToRadians(S.DoorWalkMostDegreesPerSecond);
		const float Turning = FMath::Min(Speed / Lever, Fastest) * -Face;
		if (bCrash || !Push.bCrash)
		{
			Push.Turning = FMath::Abs(Turning) > FMath::Abs(Push.Turning) || (bCrash && !Push.bCrash) ? Turning : Push.Turning;
			Push.bCrash |= bCrash;
		}
		Push.Nm += S.DoorBodyPushN * Lever * 0.01f;
	}
	return Push;
}

void AAedirDoor::HandleLeafHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComponent, FVector NormalImpulse, const FHitResult& Hit)
{
	// Loose, the leaf is moved by the blow itself; and whoever is on their feet pushes with the whole body (see FindBodyPush).
	const AAedirCreature* Person = Cast<AAedirCreature>(OtherActor);
	if (!IsByHand() || !bLatched || bLocked || !OtherComponent || (Person && !(Person->Balance && Person->Balance->IsRagdoll())) || GetFace(OtherComponent->GetCenterOfMass()) > 0.f)
	{
		return;
	}
	const FVector Place(Hit.ImpactPoint);
	const float Lever = FMath::Clamp(static_cast<float>(FVector::Dist2D(Place, Post->GetComponentLocation())), 10.f, WidthCm);
	const float Blow = static_cast<float>(FMath::Abs(FVector::DotProduct(NormalImpulse, GetOpeningWay(Place))));
	const float Frame = FMath::Max(GetWorld()->GetDeltaSeconds(), 0.001f);
	StruckForceN = FMath::Max(StruckForceN, Blow * 0.01f / Frame);
	StruckTurning = FMath::Max(StruckTurning, Blow * Lever / GetInertia());
}

UPrimitiveComponent* AAedirDoor::GetLeaf() const
{
	return Leaf;
}

float AAedirDoor::GetFace(const FVector& World) const
{
	return Leaf->GetComponentTransform().InverseTransformPositionNoScale(World).Y * OpenSign < 0.0 ? -1.f : 1.f;
}

float AAedirDoor::GetOutCm(const FVector& World, float Face) const
{
	return static_cast<float>(Leaf->GetComponentTransform().InverseTransformPositionNoScale(World).Y) * OpenSign * Face;
}

FVector AAedirDoor::GetGripLocal(float Face) const
{
	const UAedirVillageSettings& S = UAedirVillageSettings::Get();
	return FVector(WidthCm * 0.5f - S.DoorHandleInCm, Face * OpenSign * (ThicknessCm * 0.5f + S.DoorWristOutCm), S.DoorHandleHeightCm - HeightCm * 0.5f);
}

FVector AAedirDoor::GetGripWorld(float Face) const
{
	return Leaf->GetComponentTransform().TransformPositionNoScale(GetGripLocal(Face));
}

FVector AAedirDoor::GetOpeningWay(const FVector& World) const
{
	const FVector Up = Post->GetComponentQuat().GetUpVector();
	return FVector::CrossProduct(Up, FVector::VectorPlaneProject(World - Post->GetComponentLocation(), Up)).GetSafeNormal() * OpenSign;
}

void AAedirDoor::TakeHandle()
{
	++HandsOn;
	bSlidingTo = false;
	bDriven = false;
	if (!bLocked)
	{
		SetLatched(false);
	}
	LogLeft = FMath::Max(LogLeft, 3.f);
}

void AAedirDoor::LetGoOfHandle()
{
	HandsOn = FMath::Max(HandsOn - 1, 0);
	const UAedirVillageSettings& S = UAedirVillageSettings::Get();
	bSlidingTo = HandsOn == 0 && !bLatched && GetOpenDegrees() < S.DoorOpenDegrees * S.DoorSlideShare;
	LogLeft = FMath::Max(LogLeft, 1.f);
}

void AAedirDoor::PullByHand(float SpeedCm, float ForceN, float FollowSeconds)
{
	// Two hands: each has its say by the force it brings.
	const float All = HandForceN + ForceN;
	HandSpeedCm = All > 0.f ? (HandSpeedCm * HandForceN + SpeedCm * ForceN) / All : 0.f;
	HandForceN = All;
	HandFollowSeconds = FollowSeconds;
}

void AAedirDoor::Open()
{
	if (bLocked && bLatched)
	{
		UE_LOG(LogAedir, Log, TEXT("[Door] %s is locked."), *GetName());
		return;
	}
	if (!bOpen || (IsByHand() && !bDriven && GetOpenDegrees() < UAedirVillageSettings::Get().DoorOpenDegrees - 3.f))
	{
		bOpen = true;
		bDriven = true;
		bSlidingTo = false;
		SetLatched(false);
		LogLeft = 3.f;
		UE_LOG(LogAedir, Log, TEXT("[Door] %s told to open, standing at %.0f deg."), *GetName(), GetOpenDegrees());
	}
}

void AAedirDoor::Close()
{
	if (bOpen || (IsByHand() && !bDriven && !bLatched))
	{
		bOpen = false;
		bDriven = true;
		LogLeft = 3.f;
		UE_LOG(LogAedir, Log, TEXT("[Door] %s told to shut, standing at %.0f deg."), *GetName(), GetOpenDegrees());
	}
}

void AAedirDoor::Toggle()
{
	bOpen ? Close() : Open();
}

void AAedirDoor::SetLatched(bool bNowLatched)
{
	if (bLatched == bNowLatched)
	{
		return;
	}
	bLatched = bNowLatched;
	if (bLatched)
	{
		// Held still exactly shut, a wall to anybody who leans on it.
		Leaf->SetSimulatePhysics(false);
		const FTransform PostAt = Post->GetComponentTransform();
		Leaf->SetWorldLocationAndRotation(PostAt.TransformPosition(FVector(WidthCm * 0.5f, 0.f, HeightCm * 0.5f)), PostAt.GetRotation(), false, nullptr, ETeleportType::TeleportPhysics);
	}
	else
	{
		Leaf->SetSimulatePhysics(true);
		Leaf->WakeAllRigidBodies();
	}
}

void AAedirDoor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const UAedirVillageSettings& S = UAedirVillageSettings::Get();
	if (!IsByHand())
	{
		SetMeets(true, true);
		CrashLeft = 0.f;
		if (Leaf->IsSimulatingPhysics())
		{
			SwingBySpring(DeltaSeconds);
		}
		return;
	}
	CrashLeft = FMath::Max(CrashLeft - DeltaSeconds, 0.f);
	if (bLatched && !bLocked)
	{
		// The latch gives to a push from the side the door opens away from.
		const FBodyPush Leaning = FindBodyPush(DeltaSeconds);
		const float Force = FMath::Max(Leaning.Turning > 0.f ? Leaning.Nm * 100.f / FMath::Max(WidthCm, 1.f) : 0.f, StruckForceN);
		if ((Leaning.bCrash && Leaning.Turning > 0.f) || Force >= S.DoorLatchForceN)
		{
			UE_LOG(LogAedir, Log, TEXT("[Door] %s: the latch gives to %.0f N%s."), *GetName(), Force, Leaning.bCrash ? TEXT(", a crash") : StruckForceN > 0.f ? TEXT(", something striking it") : TEXT(""));
			SetLatched(false);
			LogLeft = 3.f;
			const float Struck = FMath::Min(StruckTurning, FMath::DegreesToRadians(S.DoorMostDegreesPerSecond));
			if (Struck > 0.f && Leaf->IsSimulatingPhysics())
			{
				Leaf->AddTorqueInRadians(Post->GetComponentQuat().GetUpVector() * (Struck / FMath::Max(DeltaSeconds, 0.001f) * GetInertia() * OpenSign), NAME_None, false);
			}
		}
	}
	StruckForceN = 0.f;
	StruckTurning = 0.f;
	if (!Leaf->IsSimulatingPhysics())
	{
		SetMeets(true, true);
		HandForceN = 0.f;
		return;
	}
	const float Angle = FMath::DegreesToRadians(GetOpenDegrees());
	const FVector Up = Post->GetComponentQuat().GetUpVector();
	const float Spin = static_cast<float>(FVector::DotProduct(Leaf->GetPhysicsAngularVelocityInRadians(), Up)) * OpenSign;
	if (FMath::Abs(Spin) > FMath::DegreesToRadians(S.DoorMostDegreesPerSecond) * 2.f)
	{
		// Faster than anybody opens or rams a door: only to be seen in the log, below it is brought back to its fastest.
		UE_LOG(LogAedir, Log, TEXT("[Door] %s flung at %.0f deg/s."), *GetName(), FMath::RadiansToDegrees(Spin));
	}
	const FBodyPush Push = FindBodyPush(DeltaSeconds);
	if (Push.bCrash)
	{
		CrashLeft = S.DoorCrashClearSeconds;
	}
	PassLeft = FMath::Max(PassLeft - DeltaSeconds, 0.f);
	SetMeets(PassLeft <= 0.f && FindLimbsMeet(), PassLeft <= 0.f && CrashLeft <= 0.f);
	if (!(bDriven && bOpen) && HandsOn == 0 && Push.Turning <= 0.f && GetOpenDegrees() < S.DoorByHandLatchDegrees && FMath::Abs(FMath::RadiansToDegrees(Spin)) < 40.f)
	{
		bOpen = false;
		bDriven = false;
		SetLatched(true);
		UE_LOG(LogAedir, Log, TEXT("[Door] %s falls on its latch."), *GetName());
		return;
	}
	if (DeltaSeconds > UE_SMALL_NUMBER)
	{
		// The turning it should have at the end of this frame: what it has, brought towards the hand's and the body's by no more
		// than their force, then slowed by the hinge, which stops it and never turns it back. The same at any frame rate.
		const float Inertia = GetInertia();
		const float Lever = FMath::Max(WidthCm - S.DoorHandleInCm, 10.f);
		const bool bPushed = Push.Turning != 0.f;
		bSlidingTo &= !bPushed;
		float Next = Spin;
		if (bDriven && HandsOn == 0 && !bPushed)
		{
			// A spring about the hinge towards shut or open, damped by the door's own turning, so it settles without ringing.
			const float Goal = FMath::DegreesToRadians(bOpen ? S.DoorOpenDegrees : 0.f);
			const float Damping = 2.f * S.DoorDampingShare * FMath::Sqrt(S.DoorByHandStiffness);
			Next = (Spin + S.DoorByHandStiffness * (Goal - Angle) * DeltaSeconds) / (1.f + Damping * DeltaSeconds + S.DoorByHandStiffness * DeltaSeconds * DeltaSeconds);
			// There, it is let go of and stands by itself.
			bDriven = !(bOpen && FMath::Abs(Goal - Angle) < 0.035f && FMath::Abs(Spin) < 0.1f);
		}
		else
		{
			if (HandForceN > 0.f)
			{
				const float Most = HandForceN * 100.f * Lever / Inertia * DeltaSeconds;
				Next += FMath::Clamp((HandSpeedCm / Lever - Next) * (1.f - FMath::Exp(-DeltaSeconds / FMath::Max(HandFollowSeconds, 0.01f))), -Most, Most);
			}
			if (bPushed && Push.Turning * (Push.Turning - Next) > 0.f)
			{
				// A body only pushes: a leaf already going away from it faster is left alone. A crash gives it its speed at once.
				const float Most = Push.bCrash ? UE_BIG_NUMBER : Push.Nm * 10000.f / Inertia * DeltaSeconds;
				Next += FMath::Clamp(Push.Turning - Next, -Most, Most);
			}
			else if (bPushed && !Push.bCrash && CrashLeft <= 0.f && HandsOn == 0 && Push.Turning * Next > 0.f)
			{
				// The shove the walking body gives whatever it touches is taken out again: the leaf keeps to its pace.
				Next = Push.Turning;
			}
			const float Slide = FMath::DegreesToRadians(S.DoorSlideDegreesPerSecond);
			if (HandsOn == 0 && !bPushed && (bSlidingTo || (GetOpenDegrees() < S.DoorOpenDegrees * S.DoorSlideShare && Next < Slide)))
			{
				// Nearly shut and let go of: it slides to, the slower the nearer.
				bOpen = false;
				Next += (-Slide * FMath::Clamp(GetOpenDegrees() * 0.4f, 0.2f, 1.f) - Next) * (1.f - FMath::Exp(-DeltaSeconds / 0.25f));
			}
			else
			{
				const float Slowed = (S.DoorFrictionNm + S.DoorDragNm * FMath::Abs(Next)) * 10000.f / Inertia * DeltaSeconds;
				Next = FMath::Abs(Next) <= Slowed ? 0.f : Next - FMath::Sign(Next) * Slowed;
				bOpen = GetOpenDegrees() > S.DoorOpenDegrees * S.DoorSlideShare;
			}
		}
		const float Fastest = FMath::DegreesToRadians(S.DoorMostDegreesPerSecond);
		Next = FMath::Clamp(Next, -Fastest, Fastest);
		// It stops for whoever is in its way rather than pushing them aside.
		if (FMath::Abs(Next) > 0.01f && FindInWay(Next * DeltaSeconds))
		{
			Next = 0.f;
			CrashLeft = 0.f;
		}
		// Knocked past shut, it does not go on that way.
		if (GetOpenDegrees() < 0.f)
		{
			Next = FMath::Max(Next, 0.f);
		}
		if (FMath::Abs(Next - Spin) > 0.0005f)
		{
			Leaf->AddTorqueInRadians(Up * ((Next - Spin) / DeltaSeconds * Inertia * OpenSign), NAME_None, false);
		}
	}
	HandForceN = 0.f;
	HandSpeedCm = 0.f;
	LogSwing(DeltaSeconds, Spin);
}

void AAedirDoor::LogSwing(float DeltaSeconds, float Spin)
{
	if (LogLeft > 0.f)
	{
		LogLeft -= DeltaSeconds;
		const float Degrees = GetOpenDegrees();
		if (FMath::Abs(Degrees - LastLoggedDegrees) > 8.f || LogLeft <= 0.f)
		{
			LastLoggedDegrees = Degrees;
			UE_LOG(LogAedir, Log, TEXT("[Door] %s at %.0f deg (%s), turning %.0f deg/s."), *GetName(), Degrees, HandsOn > 0 ? TEXT("held") : IsByHand() && !bDriven ? TEXT("free") : bOpen ? TEXT("opening") : TEXT("shutting"), FMath::RadiansToDegrees(Spin));
		}
	}
}

void AAedirDoor::SwingBySpring(float DeltaSeconds)
{
	const UAedirVillageSettings& S = UAedirVillageSettings::Get();
	// A spring about the hinge towards shut or open, as an angular acceleration so the leaf's weight does not change how it
	// swings; damped by its own turning, so it settles at any frame rate without ringing.
	const float Angle = FMath::DegreesToRadians(GetOpenDegrees());
	const float Goal = FMath::DegreesToRadians(bOpen ? S.DoorOpenDegrees : 0.f);
	const FVector Up = Post->GetComponentQuat().GetUpVector();
	const float Spin = static_cast<float>(FVector::DotProduct(Leaf->GetPhysicsAngularVelocityInRadians(), Up)) * OpenSign;
	if (!bOpen && GetOpenDegrees() < S.DoorLatchDegrees && FMath::Abs(FMath::RadiansToDegrees(Spin)) < 40.f)
	{
		SetLatched(true);
		UE_LOG(LogAedir, Verbose, TEXT("[Door] %s on its latch."), *GetName());
		return;
	}
	const float Damping = 2.f * S.DoorDampingShare * FMath::Sqrt(S.DoorStiffness);
	const float Accel = S.DoorStiffness * (Goal - Angle) - Damping * Spin;
	Leaf->AddTorqueInRadians(Up * Accel * OpenSign, NAME_None, true);
	LogSwing(DeltaSeconds, Spin);
}

bool AAedirDoor::FindLimbsMeet() const
{
	// Limbs meet the leaf unless somebody on their feet is at it and nobody lies there.
	TArray<FOverlapResult> Found;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirDoorLimbs), false, this);
	const float Near = 60.f;
	GetWorld()->OverlapMultiByObjectType(Found, Leaf->GetComponentLocation(), Leaf->GetComponentQuat(), FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeBox(FVector(WidthCm * 0.5f + Near, ThicknessCm * 0.5f + Near, HeightCm * 0.5f)), Params);
	bool bStanding = false;
	for (const FOverlapResult& Each : Found)
	{
		if (const AAedirCreature* Person = Cast<AAedirCreature>(Each.GetActor()))
		{
			if (Person->Balance && Person->Balance->IsRagdoll())
			{
				return true;
			}
			bStanding = true;
		}
	}
	return !bStanding;
}

void AAedirDoor::LetBodiesPass(const UWorld* World, float Seconds)
{
	for (const TWeakObjectPtr<AAedirDoor>& Weak : AllDoors)
	{
		if (AAedirDoor* Door = Weak.Get(); Door && Door->GetWorld() == World && IsByHand() && Door->Leaf->IsSimulatingPhysics())
		{
			Door->PassLeft = Seconds;
			Door->SetMeets(false, false);
		}
	}
}

void AAedirDoor::SetMeets(bool bLimbs, bool bPeople)
{
	if (bLimbs != bMeetsLimbs)
	{
		bMeetsLimbs = bLimbs;
		Leaf->SetCollisionResponseToChannel(ECC_PhysicsBody, bLimbs ? ECR_Block : ECR_Ignore);
	}
	if (bPeople != bMeetsPeople)
	{
		bMeetsPeople = bPeople;
		Leaf->SetCollisionResponseToChannel(ECC_Pawn, bPeople ? ECR_Block : ECR_Ignore);
	}
}

AAedirDoor* AAedirDoor::FindUsable(const AActor* User)
{
	if (!User)
	{
		return nullptr;
	}
	const UAedirVillageSettings& S = UAedirVillageSettings::Get();
	FVector Facing = User->GetActorForwardVector();
	if (const APawn* Pawn = Cast<APawn>(User))
	{
		if (const AController* Mind = Pawn->GetController())
		{
			Facing = FRotator(0.f, Mind->GetControlRotation().Yaw, 0.f).Vector();
		}
	}
	const FVector From = User->GetActorLocation();
	AAedirDoor* Best = nullptr;
	double BestDistance = S.DoorUseRangeCm;
	for (const TWeakObjectPtr<AAedirDoor>& Weak : AllDoors)
	{
		AAedirDoor* Door = Weak.Get();
		if (!Door || Door->GetWorld() != User->GetWorld())
		{
			continue;
		}
		// The leaf itself, or the doorway when that is nearer: standing in it with the leaf swung aside, the door is still at hand.
		const FVector ToLeaf = Door->GetHandlePoint() - From;
		const FVector ToWay = Door->GetActorTransform().TransformPosition(FVector(Door->WidthCm * 0.5f, 0.0, Door->HeightCm * 0.5f)) - From;
		const FVector To = ToWay.SizeSquared2D() < ToLeaf.SizeSquared2D() ? ToWay : ToLeaf;
		const double Distance = To.Size2D();
		if (Distance >= BestDistance || FMath::Abs(To.Z) > 200.0)
		{
			continue;
		}
		if (Distance > 75.0 && FVector::DotProduct(To.GetSafeNormal2D(), Facing.GetSafeNormal2D()) < S.DoorUseFacing)
		{
			continue;
		}
		Best = Door;
		BestDistance = Distance;
	}
	return Best;
}
