#include "AedirItemActor.h"
#include "UObject/UObjectIterator.h"
#include "Items/AedirItemBodyComponent.h"

#include "Aedir.h"
#include "Audio/AedirSfxSubsystem.h"
#include "Combat/AedirDustPuff.h"

#include "Components/BoxComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Creature/AedirCreature.h"
#include "Items/AedirInteractionComponent.h"
#include "Creature/AedirStatsComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"
#include "Net/UnrealNetwork.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "Physics/PhysicsInterfaceCore.h"
#include "TimerManager.h"

namespace
{
	// A weapon whose body is a box this thin across is a haft. Held by the blade, the hand is this share of the blade's length
	// from its middle towards the point, and the pommel lies this share of the grip beyond the hand's place on it.
	constexpr double ItemHaftedBoxY = 0.035;
	constexpr float ItemMurderHoldShare = 0.12f;
	TAutoConsoleVariable<int32> CVarAedirEdgeOn(TEXT("aedir.EdgeOn"), 1, TEXT("A blade is held with its edge to the enemy (1) or as its model lies (0)."));
	TAutoConsoleVariable<float> CVarAedirPalmHoldCurl(TEXT("aedir.PalmHoldCurl"), -1.f, TEXT("How far the fingers close on a thing held in the palm, 0 to 1, in place of what its thickness sets (below 0)."));
	// Across a blade, thinner one way than this share of the other: it has a flat that can strike.
	constexpr double AedirItemFlatRatio = 0.5;
	TAutoConsoleVariable<int32> CVarAedirHeldPassesOwnBody(TEXT("aedir.HeldPassesOwnBody"), 0, TEXT("A held weapon passes through its holder's own body (1) or stops against it (0): stopping, a blade caught on the own head or hip turned over the wrong way round and stuck there."));
	// A piece worn on the arm that is this thin for its width is a shield.
	constexpr float ItemShieldThinShare = 0.3f;
	// A held item is welded into the hand's body only while that body's physics and the hand's bone lie this near each other.
	constexpr float ItemWeldAgreeCm = 4.f;
	constexpr float ItemPommelBeyondGripShare = 0.6f;
	// Where armour leaves a body bare, in cm from the bone the blow landed on: the face in front of the head below the brow,
	// under the arm where it meets the trunk, and high on the sides under the arms.
	constexpr float ArmorFaceForwardCm = 4.f;
	constexpr float ArmorBrowHeightCm = 14.f;
	constexpr float ArmorArmpitDropCm = 3.f;
	constexpr float ArmorArmpitInsideCm = 2.f;
	constexpr float ArmorSideGapCm = 13.f;
	constexpr float ArmorMaxTake = 0.97f;
	// Metal shrugs off blows below this; past it, this many joules all told bend a piece through, and bent through it takes
	// this much less of a blow.
	constexpr float ArmorDentFromJoules = 60.f;
	constexpr float ArmorWearJoules = 2500.f;
	constexpr float ArmorWearLoss = 0.4f;
	// Welding a held item onto the hand's body leaves its size in the welded shape's transform, which breaks the physics'
	// queries and contacts on it; the hand carries its weight by force and its blade stops by the held sweep instead.
	TAutoConsoleVariable<int32> CVarAedirWeldHeld(TEXT("aedir.WeldHeld"), 1, TEXT("Make a held item part of the hand's physical body."));
	constexpr int32 AedirHighlightStencilValue = 250;
}

namespace
{
	constexpr float ItemSettleSeconds = 0.25f;
	constexpr float HangSwingStiffness = 45.f;
	constexpr float HangSwingDamping = 5.f;
	constexpr float HangSwingGain = 0.05f;
	constexpr float HangSwingMaxRadians = 1.1f;
	// What hangs on the belt runs into things: it swings away from what stands firm and shoves what is loose.
	constexpr float HangSweepRadiusCm = 3.f;
	constexpr float HangBlockRadiansPerSecond = 5.f;
	constexpr float HangContactHoldSeconds = 0.3f;
	constexpr float HangBlockMassKg = 40.f;
	constexpr float HangEndOnShare = 0.2f;
	constexpr float HangShoveShare = 0.3f;
	constexpr float HangShoveMinSpeed = 30.f;
	constexpr float HangShoveMaxSpeed = 400.f;
	constexpr float HangMaxAcceleration = 1800.f;
	constexpr double ReleaseGraceSeconds = 1.5;
	// An item let go inside the capsule is pushed out of it gently, not shot away.
	constexpr float ItemMaxDepenetrationSpeed = 80.f;
	constexpr float ItemAngularDamping = 2.f;
}

AAedirItemActor::AAedirItemActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	bReplicates = true;
	bAlwaysRelevant = false;
	SetReplicateMovement(true);

	Mesh = CreateDefaultSubobject<UAedirItemBodyComponent>(TEXT("Mesh"));
	SetRootComponent(Mesh);
	Mesh->SetMobility(EComponentMobility::Movable);
	Mesh->SetCollisionProfileName(TEXT("PhysicsActor"));
	// Loose things are walked round or pushed, never stood on: the body could not follow the capsule up onto them.
	Mesh->CanCharacterStepUpOn = ECB_No;
	// Nothing listens for a thing's overlaps; finding them each time a held one moves with the hand cost time every frame.
	Mesh->SetGenerateOverlapEvents(false);
	Mesh->SetSimulatePhysics(true);
	Mesh->SetUseCCD(true);
	Mesh->BodyInstance.SetUseMACD(true);
	// Told as it comes to rest and as it is stirred again, so the walkable ground is cut round it only where it lies.
	Mesh->BodyInstance.bGenerateWakeEvents = true;
	Mesh->SetLinearDamping(AirLinearDamping);
	Mesh->SetAngularDamping(ItemAngularDamping);
}

void AAedirItemActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	ApplyItemMass();
}

namespace
{
	TAutoConsoleVariable<int32> CVarAedirItemSoundLog(TEXT("aedir.ItemSoundLog"), 0, TEXT("Logs how hard loose items come down on the ground and what they ring with."));
}

namespace
{
	TAutoConsoleVariable<int32> CVarAedirItemNavAtRest(TEXT("aedir.ItemNavAtRest"), 0, TEXT("People walk round a loose thing and the walkable ground is cut round it only while it lies at rest and is too large and heavy to step over or push aside (1), or people look past every loose thing and the ground is cut round each wherever it goes, held ones too (0)."),
		FConsoleVariableDelegate::CreateLambda([](IConsoleVariable*)
		{
			for (TObjectIterator<AAedirItemActor> It; It; ++It)
			{
				if (It->GetWorld() && It->GetWorld()->IsGameWorld())
				{
					It->UpdateNavObstacle(It->Mesh && !It->Mesh->IsAnyRigidBodyAwake());
				}
			}
		}));
}

namespace
{
	TArray<TWeakObjectPtr<AAedirItemActor>> AedirInTheWay;
	// A walking body is felt for at the shins and at the waist.
	constexpr double WalkShinCm = 30.0;
	constexpr double WalkWaistCm = 75.0;
}

const TArray<TWeakObjectPtr<AAedirItemActor>>& AAedirItemActor::GetInTheWay()
{
	return AedirInTheWay;
}

bool AAedirItemActor::BlocksWalk(const FVector& FeetFrom, const FVector& FeetTo, float BodyRadiusCm) const
{
	const UAedirItemBodyComponent* Body = Cast<UAedirItemBodyComponent>(Mesh);
	const FBox Box = (Body ? Body->GetLocalBox() : FBox(ForceInit)).ExpandBy(BodyRadiusCm);
	if (!Body)
	{
		return false;
	}
	const FTransform Place(Mesh->GetComponentQuat(), Mesh->GetComponentLocation());
	const FVector Middle = Mesh->Bounds.Origin;
	for (const double Height : { WalkShinCm, WalkWaistCm })
	{
		const FVector From = Place.InverseTransformPosition(FeetFrom + FVector(0.0, 0.0, Height));
		const FVector To = Place.InverseTransformPosition(FeetTo + FVector(0.0, 0.0, Height));
		if (Box.IsInsideOrOn(From) ? FVector::DistSquared2D(FeetTo, Middle) < FVector::DistSquared2D(FeetFrom, Middle) : FMath::LineBoxIntersection(Box, From, To, To - From))
		{
			return true;
		}
	}
	return false;
}

bool AAedirItemActor::StandsInTheWay() const
{
	if (!Mesh || NavObstacle != EAedirNavObstacle::Auto)
	{
		return NavObstacle == EAedirNavObstacle::Always;
	}
	const FVector Size = Mesh->Bounds.BoxExtent * 2.0;
	return Size.Z >= NavLeastHeightCm && FMath::Max(Size.X, Size.Y) >= NavLeastWidthCm && Weight >= NavLeastWeightKg;
}

void AAedirItemActor::UpdateNavObstacle(bool bAtRest)
{
	if (!Mesh)
	{
		return;
	}
	bool bInTheWay = true;
	AedirInTheWay.RemoveAllSwap([this](const TWeakObjectPtr<AAedirItemActor>& Thing) { return !Thing.IsValid() || Thing.Get() == this; });
	if (CVarAedirItemNavAtRest.GetValueOnGameThread() != 0)
	{
		bInTheWay = bAtRest && Mesh->IsSimulatingPhysics() && !IsHeld() && !bWorn && !bHolstered && !bStowed && StandsInTheWay();
		if (bInTheWay)
		{
			AedirInTheWay.Add(this);
		}
	}
	Mesh->SetCanEverAffectNavigation(bInTheWay);
}

void AAedirItemActor::HandleMeshSleep(UPrimitiveComponent* SleepingComponent, FName BoneName)
{
	UpdateNavObstacle(true);
}

void AAedirItemActor::HandleMeshWake(UPrimitiveComponent* WakingComponent, FName BoneName)
{
	UpdateNavObstacle(false);
}

void AAedirItemActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (FPhysScene* Scene = GetWorld() ? GetWorld()->GetPhysicsScene() : nullptr)
	{
		Scene->OnPhysScenePreTick.Remove(MendWeldsHandle);
	}
	Super::EndPlay(EndPlayReason);
}

void AAedirItemActor::BeginPlay()
{
	Super::BeginPlay();
	if (FPhysScene* Scene = GetWorld() ? GetWorld()->GetPhysicsScene() : nullptr)
	{
		MendWeldsHandle = Scene->OnPhysScenePreTick.AddWeakLambda(this, [this](FPhysScene_Chaos*, float)
		{
			MendWelds();
			// How fast it went before the last two steps, so a touch told of after them is weighed by how fast it came into it.
			if (Mesh && !IsHeld() && Mesh->IsSimulatingPhysics())
			{
				EarlierStepVelocity = StepStartVelocity;
				StepStartVelocity = Mesh->GetPhysicsLinearVelocity();
			}
		});
	}

	ApplyItemMass();
	if (Mesh)
	{
		Mesh->SetNotifyRigidBodyCollision(true);
		Mesh->SetLinearDamping(AirLinearDamping);
		Mesh->OnComponentHit.AddDynamic(this, &AAedirItemActor::HandleMeshHit);
		Mesh->OnComponentSleep.AddDynamic(this, &AAedirItemActor::HandleMeshSleep);
		Mesh->OnComponentWake.AddDynamic(this, &AAedirItemActor::HandleMeshWake);
		UpdateNavObstacle(!Mesh->IsAnyRigidBodyAwake());
	}
}

void AAedirItemActor::HandleMeshHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit)
{
	// Steel that came to be loose some other way than let go of from a hand (laid in the world, spawned, knocked out of a
	// rack) rings too as it comes down: the speed the blow took from it is its push over its weight.
	UWorld* World = GetWorld();
	// Lying against a body or slid along one it makes no ring: flesh and cloth do not ring steel.
	if (World && Cast<AAedirCreature>(OtherActor))
	{
		LastBodyTouchTime = World->GetTimeSeconds();
	}
	if (World && Mesh && Mesh->IsSimulatingPhysics() && !IsHeld() && IsSteelWeapon() && !World->GetTimerManager().IsTimerActive(DropWatchTimer) && !Cast<AAedirCreature>(OtherActor))
	{
		const float Lost = static_cast<float>(NormalImpulse.Size()) / FMath::Max(Mesh->GetMass(), 0.01f);
		const double Time = World->GetTimeSeconds();
		if (Lost > DropSoundLeastSpeedCm && Time - LastDropSoundTime > DropSoundEverySeconds)
		{
			LastDropSoundTime = Time;
			UAedirSfxSubsystem::Play(this, EAedirSfx::MetalDrop, Hit.ImpactPoint, FMath::Clamp(FMath::GetRangePct(DropSoundLeastSpeedCm, DropSoundFullSpeedCm, Lost), 0.15f, 1.f));
			UE_CLOG(CVarAedirItemSoundLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[ItemSound] %s lands on %s, losing %.0f cm/s"), *GetName(), *GetNameSafe(OtherActor), Lost);
		}
	}
	// Any loose thing coming down or thrown against something knocks dust off it.
	if (World && Mesh && Mesh->IsSimulatingPhysics() && !IsHeld() && !WasJustReleasedBy(OtherActor))
	{
		// Lying still on something it is pressed against it all the time: only what it came into it at counts, and no more
		// than the push it got back.
		const FVector Way = Hit.ImpactNormal.GetSafeNormal();
		const float Into = FMath::Max(FMath::Abs(static_cast<float>(FVector::DotProduct(StepStartVelocity, Way))), FMath::Abs(static_cast<float>(FVector::DotProduct(EarlierStepVelocity, Way))));
		KnockLandingDust(Hit, FMath::Min(Into, static_cast<float>(NormalImpulse.Size()) / FMath::Max(Mesh->GetMass(), 0.01f)), TEXT("lands"));
	}
	// Loose on the ground and struck by a creature's swinging limb: thrown as the limb's weight against its own would throw it.
	if (!Mesh || !Mesh->IsSimulatingPhysics() || IsHeld() || !Cast<AAedirCreature>(OtherActor) || !Cast<USkeletalMeshComponent>(OtherComp) || !OtherComp->IsSimulatingPhysics(Hit.BoneName))
	{
		return;
	}
	// Its own thrower's hand and arm going on through the throw, and a thing already flying faster than the limb that meets it,
	// are not a kick: it keeps the speed it was thrown with.
	if (WasJustReleasedBy(OtherActor))
	{
		return;
	}
	const float LimbSpeed = static_cast<float>(OtherComp->GetPhysicsLinearVelocityAtPoint(Hit.ImpactPoint, Hit.BoneName).Size());
	if (LimbSpeed < BodyPushLimbLeastSpeedCm || Mesh->GetPhysicsLinearVelocity().Size() <= LimbSpeed * BodyPushFlyingShare && WasThrownFlying())
	{
		return;
	}
	const float Most = FMath::Min(LimbSpeed, BodyPushMaxSpeedCm) * BodyPushLimbMassKg / (BodyPushLimbMassKg + FMath::Max(Weight, 0.01f));
	const FVector Velocity = Mesh->GetPhysicsLinearVelocity();
	if (Velocity.Size() > Most)
	{
		UE_LOG(LogAedir, Verbose, TEXT("[Item] %s struck by %s's %s at %.0f cm/s: thrown at %.0f cm/s, not %.0f"), *GetName(), *OtherActor->GetName(), *Hit.BoneName.ToString(), LimbSpeed, Most, Velocity.Size());
		Mesh->SetPhysicsLinearVelocity(Velocity.GetClampedToMaxSize(Most));
		Mesh->SetPhysicsAngularVelocityInDegrees(Mesh->GetPhysicsAngularVelocityInDegrees().GetClampedToMaxSize(720.f));
	}
}

bool AAedirItemActor::IsSteelWeapon() const
{
	// A weapon of steel, not a club, staff, cudgel or stick of wood.
	const FString Name = ItemName.ToString();
	return ItemClass == EAedirItemClass::Weapon && !Name.Contains(TEXT("Club")) && !Name.Contains(TEXT("Staff")) && !Name.Contains(TEXT("Cudgel")) && !Name.Contains(TEXT("Stick"));
}

void AAedirItemActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AAedirItemActor, Holder);
	DOREPLIFETIME(AAedirItemActor, HeldHand);
	DOREPLIFETIME(AAedirItemActor, HeldGripShiftCm);
	DOREPLIFETIME(AAedirItemActor, bHolstered);
	DOREPLIFETIME(AAedirItemActor, bWorn);
	DOREPLIFETIME(AAedirItemActor, bStowed);
	DOREPLIFETIME(AAedirItemActor, Stains);
	DOREPLIFETIME(AAedirItemActor, ClothCuts);
}

namespace
{
	// A stain is no more once washed down to this much; blood from another wound this near soaks into the same stain.
	constexpr float ItemStainGoneAmount = 0.03f;
	constexpr float ItemStainMergeShare = 0.6f;
	constexpr int32 ItemStainMax = 64;
	constexpr int32 ItemSplashMax = 40;
	// As many cuts as the clothing materials draw; the oldest goes first.
	constexpr int32 ItemCutMax = 32;
}

bool AAedirItemActor::TakesBlood() const
{
	return ItemClass == EAedirItemClass::Armor && ArmorMaterial == EAedirArmorMaterial::Soft;
}

void AAedirItemActor::SoakBlood(const FVector& Where, float Radius, float Amount, uint8 WoundId, float Now, float RunCm)
{
	if (!HasAuthority() || !TakesBlood())
	{
		return;
	}
	FAedirBloodStain* Stain = Stains.FindByPredicate([WoundId](const FAedirBloodStain& S) { return S.WoundId == WoundId && S.WoundId != 0; });
	if (!Stain)
	{
		Stain = Stains.FindByPredicate([&Where, Radius](const FAedirBloodStain& S) { return FVector::Dist(S.Where, Where) < (S.Radius + Radius) * ItemStainMergeShare; });
	}
	if (!Stain)
	{
		if (Stains.Num() >= (WoundId == 0 ? ItemSplashMax : ItemStainMax))
		{
			// A splash goes in an older splash's place, or not at all; a wound's stain in the oldest splash's, else the oldest's.
			const int32 Splash = Stains.IndexOfByPredicate([](const FAedirBloodStain& S) { return S.WoundId == 0; });
			if (Splash == INDEX_NONE && WoundId == 0)
			{
				return;
			}
			Stains.RemoveAt(FMath::Max(Splash, 0));
		}
		Stain = &Stains.AddDefaulted_GetRef();
		Stain->Where = Where;
		Stain->Seed = static_cast<uint8>(FMath::RandRange(0, 16));
	}
	Stain->WoundId = WoundId != 0 ? WoundId : Stain->WoundId;
	Stain->RunCm = FMath::Max(Stain->RunCm, RunCm);
	Stain->Radius = FMath::Max(Stain->Radius, Radius);
	Stain->Amount = FMath::Clamp(FMath::Max(Stain->Amount, Amount), 0.f, 1.f);
	Stain->ShedTime = Now;
	RefreshStains();
}

void AAedirItemActor::CutCloth(const FAedirClothCut& Cut)
{
	if (!HasAuthority() || !TakesBlood() || Cut.HalfLengthCm <= 0.f)
	{
		return;
	}
	FAedirClothCut* Same = ClothCuts.FindByPredicate([&Cut](const FAedirClothCut& C) { return C.WoundId == Cut.WoundId && C.WoundId != 0 && C.bStab == Cut.bStab; });
	if (Same)
	{
		Same->HalfLengthCm = FMath::Max(Same->HalfLengthCm, Cut.HalfLengthCm);
		Same->HalfWidthCm = FMath::Max(Same->HalfWidthCm, Cut.HalfWidthCm);
	}
	else
	{
		if (ClothCuts.Num() >= ItemCutMax)
		{
			ClothCuts.RemoveAt(0);
		}
		ClothCuts.Add(Cut);
	}
	RefreshStains();
}

void AAedirItemActor::WashBlood(float Share)
{
	if (!HasAuthority() || Stains.IsEmpty() || Share <= 0.f)
	{
		return;
	}
	for (int32 Index = Stains.Num() - 1; Index >= 0; --Index)
	{
		Stains[Index].Amount *= FMath::Clamp(1.f - Share, 0.f, 1.f);
		if (Stains[Index].Amount < ItemStainGoneAmount)
		{
			Stains.RemoveAt(Index);
		}
	}
	RefreshStains();
}

void AAedirItemActor::OnRep_Stains()
{
	RefreshStains();
}

void AAedirItemActor::Use_Implementation(AAedirCreature* User)
{
	if (!HasAuthority() || !User || !User->Stats)
	{
		return;
	}

	if (ItemClass == EAedirItemClass::Poison)
	{
		User->Stats->ApplyDamage(PoisonDamage, EAedirHarm::Life);
	}

	OnUsed(User);
}

float AAedirItemActor::GetPommelBelowGripCm() const
{
	return GripSpanCm * ItemPommelBeyondGripShare;
}

void AAedirItemActor::AttachToCreatureHand(AAedirCreature* Creature, EAedirHand Hand, float GripShiftCm)
{
	if (!HasAuthority() || !Creature || !Creature->Interaction)
	{
		return;
	}

	HeldGripShiftCm = GripShiftCm;
	bLodged = false;
	// Drawn from the belt, the blade comes out of its scabbard, which stays where it hung.
	if (bHolstered)
	{
		LeaveSheathOnBelt();
	}
	const FName BoneName = Hand == EAedirHand::Left ? Creature->Interaction->LeftHandBone : Creature->Interaction->RightHandBone;
	AttachToBone(Creature, BoneName, bUseHandGrip ? ComputeHandGrip(Creature, Hand) : HeldTransform);

	Holder = Creature;
	HeldHand = Hand;
	bHolstered = false;
	ApplyHeldCollision(Creature);
}

void AAedirItemActor::SettleIntoCreatureHand(AAedirCreature* Creature, EAedirHand Hand)
{
	const FTransform Before = GetActorTransform();
	AttachToCreatureHand(Creature, Hand);
	if (Holder != Creature || !GetRootComponent())
	{
		return;
	}

	// Seen from the hand, where it was and where the grip wants it; it goes from one to the other, never through a jump.
	SettleTo = GetRootComponent()->GetRelativeTransform();
	// It slides into the grip first and becomes part of the hand once it is there.
	UnweldFromHand();
	SetActorTransform(Before);
	SettleFrom = GetRootComponent()->GetRelativeTransform();
	SettleAlpha = 0.f;
	SetActorTickEnabled(true);
}

void AAedirItemActor::AttachToHandInPlace(AAedirCreature* Creature, EAedirHand Hand)
{
	if (!HasAuthority() || !Creature || !Creature->Interaction)
	{
		return;
	}

	SetFreePhysics(false);
	const FName BoneName = Hand == EAedirHand::Left ? Creature->Interaction->LeftHandBone : Creature->Interaction->RightHandBone;
	AttachToComponent(Creature->GetMesh(), FAttachmentTransformRules::KeepWorldTransform, BoneName);

	Holder = Creature;
	HeldHand = Hand;
	bHolstered = false;
}

void AAedirItemActor::AttachCarried(AAedirCreature* Creature)
{
	if (HasAuthority() && Creature)
	{
		AttachToComponent(Creature->GetRootComponent(), FAttachmentTransformRules::KeepWorldTransform);
	}
}

bool AAedirItemActor::WasThrownFlying() const
{
	const UWorld* World = GetWorld();
	return World && World->GetTimeSeconds() - LastReleaseTime < ReleaseGraceSeconds && LastReleaseSpeed > BodyPushLimbLeastSpeedCm;
}

bool AAedirItemActor::WasJustReleasedBy(const AActor* Creature) const
{
	const UWorld* World = GetWorld();
	return World && LastHolder.Get() == Creature && World->GetTimeSeconds() - LastReleaseTime < ReleaseGraceSeconds;
}

bool AAedirItemActor::IsShield() const
{
	return ItemClass == EAedirItemClass::Armor && ArmorZone == EAedirBodyZone::Arm && BodyScale.Z < ItemShieldThinShare * FMath::Min(BodyScale.X, BodyScale.Y);
}

bool AAedirItemActor::IsPalmHeld() const
{
	if (ItemClass == EAedirItemClass::Weapon || ItemClass == EAedirItemClass::Object || IsShield() || bWorn || !FMath::IsNearlyZero(GripLocalCm))
	{
		return false;
	}
	// Small enough to lie in one hand: a jug or a carafe is held by its body as a grip is.
	const FVector Half = GetShownHalfSizeCm();
	return FMath::Max(Half.X, Half.Y) <= PalmHoldMostHalfCm && Half.Z <= PalmHoldMostHalfCm * 0.5f;
}

FVector AAedirItemActor::GetShownHalfSizeCm() const
{
	if (ShownHalfSizeCm.IsSet())
	{
		return ShownHalfSizeCm.GetValue();
	}
	// The box of every shown part, seen from the item itself.
	FBox Shown(ForceInit);
	const FTransform Self = GetActorTransform();
	TArray<UStaticMeshComponent*> Parts;
	GetComponents<UStaticMeshComponent>(Parts);
	for (const UStaticMeshComponent* Part : Parts)
	{
		if (!Part || !Part->IsVisible() || !Part->GetStaticMesh() || Part == Sheath)
		{
			continue;
		}
		const FBox Box = Part->GetStaticMesh()->GetBoundingBox();
		const FTransform Frame = Part->GetComponentTransform();
		for (int32 Corner = 0; Corner < 8; ++Corner)
		{
			const FVector Point((Corner & 1) ? Box.Max.X : Box.Min.X, (Corner & 2) ? Box.Max.Y : Box.Min.Y, (Corner & 4) ? Box.Max.Z : Box.Min.Z);
			Shown += Self.InverseTransformPositionNoScale(Frame.TransformPosition(Point));
		}
	}
	if (!Shown.IsValid)
	{
		return BodyScale * 50.0;
	}
	ShownHalfSizeCm = FVector(FMath::Max(FMath::Abs(Shown.Min.X), FMath::Abs(Shown.Max.X)), FMath::Max(FMath::Abs(Shown.Min.Y), FMath::Abs(Shown.Max.Y)), FMath::Max(FMath::Abs(Shown.Min.Z), FMath::Abs(Shown.Max.Z)));
	return ShownHalfSizeCm.GetValue();
}

float AAedirItemActor::GetHoldCurl() const
{
	if (!IsPalmHeld())
	{
		return 1.f;
	}
	if (CVarAedirPalmHoldCurl.GetValueOnGameThread() >= 0.f)
	{
		return FMath::Clamp(CVarAedirPalmHoldCurl.GetValueOnGameThread(), 0.f, 1.f);
	}
	// Its Y runs along the fingers and its Z out of the palm (see ComputeHandGrip).
	const FVector Half = GetShownHalfSizeCm();
	const float Curl = PalmHoldCurlBase - PalmHoldCurlPerThickCm * static_cast<float>(Half.Z) - PalmHoldCurlPerLongCm * static_cast<float>(Half.Y);
	return FMath::Clamp(Curl, static_cast<float>(PalmHoldCurlMinMax.X), static_cast<float>(PalmHoldCurlMinMax.Y));
}

FTransform AAedirItemActor::ComputeHandGrip(const AAedirCreature* Creature, EAedirHand Hand) const
{
	const USkeletalMesh* BodyAsset = Creature->GetMesh() ? Creature->GetMesh()->GetSkeletalMeshAsset() : nullptr;
	if (!BodyAsset)
	{
		return HeldTransform;
	}

	// The axes of a closed hand come from the skeleton: a handle runs across the knuckles, its blade out on the thumb side.
	const TCHAR* Suffix = Hand == EAedirHand::Left ? TEXT("_l") : TEXT("_r");
	const auto RefLocation = [&](const TCHAR* Bone)
	{
		return BodyAsset->GetComposedRefPoseMatrix(FName(*FString::Printf(TEXT("%s%s"), Bone, Suffix))).GetOrigin();
	};

	const FMatrix HandMatrix = BodyAsset->GetComposedRefPoseMatrix(FName(*FString::Printf(TEXT("hand%s"), Suffix)));
	const FQuat HandRotation = HandMatrix.ToQuat();
	const FVector HandLocation = HandMatrix.GetOrigin();
	const FVector KnuckleAxis = (RefLocation(TEXT("index_01")) - RefLocation(TEXT("pinky_01"))).GetSafeNormal();
	const FVector FingerAxis = (RefLocation(TEXT("middle_01")) - HandLocation).GetSafeNormal();
	// The handle lies in the hollow of the palm: part way to the knuckles and off the back of the hand, on the side the thumb is on.
	FVector PalmNormal = FVector::CrossProduct(KnuckleAxis, FingerAxis).GetSafeNormal();
	if (FVector::DotProduct(PalmNormal, RefLocation(TEXT("thumb_01")) - HandLocation) < 0.0)
	{
		PalmNormal = -PalmNormal;
	}
	// A thing with no handle lies on the skin of the palm, its middle out from it by half its own thickness.
	const float Depth = IsPalmHeld() ? PalmHoldSkinCm + static_cast<float>(GetShownHalfSizeCm().Z) : HandGripPalmDepthCm;
	const FVector Palm = HandLocation + (RefLocation(TEXT("middle_01")) - HandLocation) * HandGripPalmShare + PalmNormal * Depth;

	// A shield is gripped by the bar behind its boss: the fist goes into the boss and the face stands across the way the
	// knuckles point, its round side out.
	const FQuat ItemRotation = IsShield() ? FRotationMatrix::MakeFromXZ(KnuckleAxis, FingerAxis).ToQuat() : FRotationMatrix::MakeFromXY(KnuckleAxis, FingerAxis).ToQuat();
	// A blade is held edge on: its edge goes the way the fingers point, out to the enemy, and its flat faces the palm. A model
	// whose thin side lies the other way round is turned a quarter about its length.
	(void)GetFlatNormalWorld();
	const bool bEdgeOn = !IsShield() && ItemClass == EAedirItemClass::Weapon && bHasFlat && CVarAedirEdgeOn.GetValueOnGameThread() != 0;
	const FQuat EdgeRoll = bEdgeOn && FMath::Abs(FlatAxisLocal.Y) > 0.5 ? FQuat(FVector::ForwardVector, UE_HALF_PI) : FQuat::Identity;
	// A reversed blade lies end for end in the hand, turned about the palm.
	const FQuat Turn = (GripTurn == EGripTurn::Reversed ? FQuat(FVector::UpVector, UE_PI) : FQuat::Identity) * EdgeRoll;
	const FQuat RelativeRotation = HandRotation.Inverse() * ItemRotation * Turn;
	const FVector RelativePalm = HandRotation.Inverse().RotateVector(Palm - HandLocation);
	return FTransform(RelativeRotation, RelativePalm - RelativeRotation.RotateVector(FVector(GripLocalCm + HeldGripShiftCm, 0.f, 0.f)));
}

void AAedirItemActor::LeaveSheathOnBelt()
{
	USceneComponent* Hip = GetRootComponent() ? GetRootComponent()->GetAttachParent() : nullptr;
	UE_LOG(LogTemp, Verbose, TEXT("[Sheath] %s drawn: sheath %d visible %d on %s"), *GetName(), Sheath ? 1 : 0, Sheath && Sheath->IsVisible() ? 1 : 0, *GetNameSafe(Hip));
	if (!Sheath || !Sheath->IsVisible() || !Hip || BeltSheath)
	{
		return;
	}
	BeltSheath = NewObject<UStaticMeshComponent>(Hip->GetOwner(), NAME_None, RF_Transient);
	BeltSheath->SetStaticMesh(Sheath->GetStaticMesh());
	for (int32 Slot = 0; Slot < Sheath->GetNumMaterials(); ++Slot)
	{
		BeltSheath->SetMaterial(Slot, Sheath->GetMaterial(Slot));
	}
	BeltSheath->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BeltSheath->SetWorldTransform(Sheath->GetComponentTransform());
	BeltSheath->SetupAttachment(Hip, GetRootComponent()->GetAttachSocketName());
	BeltSheath->RegisterComponent();
	BeltSheath->AttachToComponent(Hip, FAttachmentTransformRules::KeepWorldTransform, GetRootComponent()->GetAttachSocketName());
	Sheath->SetVisibility(false);
}

void AAedirItemActor::TakeSheathBack()
{
	if (BeltSheath)
	{
		BeltSheath->DestroyComponent();
		BeltSheath = nullptr;
	}
	if (Sheath)
	{
		Sheath->SetVisibility(true);
	}
}

void AAedirItemActor::AttachToWaist(AAedirCreature* Creature, FName BoneName, const FVector& SlotOnBone, const FQuat& RotationOnBone, float PivotCm)
{
	if (!HasAuthority() || !Creature)
	{
		return;
	}

	HeldGripShiftCm = 0.f;
	AttachToBone(Creature, BoneName, FTransform(RotationOnBone, SlotOnBone - RotationOnBone.RotateVector(FVector(PivotCm, 0.f, 0.f))));
	// Put away, the blade goes back into its scabbard.
	TakeSheathBack();

	Holder = Creature;
	bHolstered = true;

	HangSlot = SlotOnBone;
	HangRotation = RotationOnBone;
	HangPivotCm = PivotCm;
	HangSwing = FVector::ZeroVector;
	HangSwingSpeed = FVector::ZeroVector;
	HangContactHold = 0.f;
	bHangTracking = false;
	SetActorTickEnabled(true);
}

void AAedirItemActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const USceneComponent* Parent = GetRootComponent() ? GetRootComponent()->GetAttachParent() : nullptr;
	if (SettleAlpha < 1.f && Parent && !bHolstered)
	{
		SettleAlpha = FMath::Min(SettleAlpha + DeltaSeconds / ItemSettleSeconds, 1.f);
		const float Share = FMath::SmoothStep(0.f, 1.f, SettleAlpha);
		FTransform Now;
		Now.Blend(SettleFrom, SettleTo, Share);
		SetActorRelativeTransform(Now);
		if (SettleAlpha >= 1.f && !bHolstered)
		{
			WeldToHand();
		}
		return;
	}
	SettleAlpha = 1.f;
	KeepWeldedToHand();
	if (!bHolstered || !Parent || DeltaSeconds <= KINDA_SMALL_NUMBER)
	{
		SetActorTickEnabled(false);
		return;
	}

	// A hanging item is a small pendulum: the acceleration of the bone it hangs from throws it around its pivot.
	const FTransform BoneWorld = Parent->GetSocketTransform(GetRootComponent()->GetAttachSocketName());
	const FVector BoneLocation = BoneWorld.GetLocation();
	FVector Acceleration = FVector::ZeroVector;
	if (bHangTracking)
	{
		const FVector Velocity = (BoneLocation - HangPreviousBone) / DeltaSeconds;
		Acceleration = ((Velocity - HangPreviousVelocity) / DeltaSeconds).GetClampedToMaxSize(HangMaxAcceleration);
		HangPreviousVelocity = Velocity;
	}
	HangPreviousBone = BoneLocation;
	bHangTracking = true;

	// The lever runs from the pivot to the middle of the item.
	const FVector Lever = HangRotation.RotateVector(FVector(-HangPivotCm >= 0.f ? 1.f : -1.f, 0.f, 0.f));
	const FVector Inertial = BoneWorld.GetRotation().Inverse().RotateVector(-Acceleration);
	const FVector Torque = FVector::CrossProduct(Lever, Inertial) * HangSwingGain;
	// Pushed aside it stays there a moment, or it would rattle against what it touches.
	HangContactHold = FMath::Max(HangContactHold - DeltaSeconds, 0.f);
	HangSwingSpeed = HangContactHold > 0.f ? FVector::ZeroVector : HangSwingSpeed + (Torque - HangSwing * HangSwingStiffness - HangSwingSpeed * HangSwingDamping) * DeltaSeconds;
	HangSwing = (HangSwing + HangSwingSpeed * DeltaSeconds).GetClampedToMaxSize(HangSwingMaxRadians);
	UpdateHangContact(BoneWorld, DeltaSeconds);

	const float Angle = static_cast<float>(HangSwing.Size());
	const FQuat Swing = Angle > KINDA_SMALL_NUMBER ? FQuat(HangSwing / Angle, Angle) : FQuat::Identity;
	const FQuat Rotation = Swing * HangRotation;
	SetActorRelativeTransform(FTransform(Rotation, HangSlot - Rotation.RotateVector(FVector(HangPivotCm, 0.f, 0.f)), GetRootScale()));
}

void AAedirItemActor::UpdateHangContact(const FTransform& BoneWorld, float DeltaSeconds)
{
	UWorld* World = GetWorld();
	// The length of a weapon runs from its grip to its point, and the mesh is centred on the actor.
	const float HalfLength = GetWeaponLength() > 0.f ? FMath::Max(GripLocalCm + GetWeaponLength(), -GripLocalCm) : (Mesh ? static_cast<float>(Mesh->Bounds.SphereRadius) : 0.f);
	if (!World || HalfLength <= 0.f)
	{
		return;
	}

	// Along its whole length, as it hangs this moment.
	const FVector Pivot = BoneWorld.TransformPosition(HangSlot);
	const FVector Axis = GetActorForwardVector();
	const FVector Middle = GetActorLocation();
	const FVector EndA = Middle + Axis * HalfLength;
	const FVector EndB = Middle - Axis * HalfLength;

	FCollisionObjectQueryParams Objects;
	Objects.AddObjectTypesToQuery(ECC_WorldStatic);
	Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
	Objects.AddObjectTypesToQuery(ECC_PhysicsBody);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirHangingItem), false);
	Params.AddIgnoredActor(this);
	if (AActor* HolderActor = GetAttachParentActor())
	{
		Params.AddIgnoredActor(HolderActor);
		TArray<AActor*> Attached;
		HolderActor->GetAttachedActors(Attached);
		Params.AddIgnoredActors(Attached);
	}

	FHitResult Hit;
	if (!World->SweepSingleByObjectType(Hit, EndA, EndB, FQuat::Identity, Objects, FCollisionShape::MakeSphere(HangSweepRadiusCm), Params))
	{
		return;
	}

	UPrimitiveComponent* Other = Hit.GetComponent();
	if (Other && Other->IsSimulatingPhysics() && Other->GetMass() <= HangBlockMassKg)
	{
		const FVector Motion = (HangPreviousVelocity).GetClampedToMaxSize(HangShoveMaxSpeed);
		if (HasAuthority() && Motion.SizeSquared() > FMath::Square(HangShoveMinSpeed))
		{
			Other->AddImpulseAtLocation(Motion * (Other->GetMass() * HangShoveShare * DeltaSeconds * 10.f), Hit.ImpactPoint);
		}
		return;
	}

	// The part that touches swings out of the way, around the pivot and away from what it touches. Pushed along its own length, as on the floor, it goes back behind the body.
	const FVector FarDirection = FVector::DotProduct(Hit.Location - Pivot, Axis) >= 0.0 ? Axis : -Axis;
	FVector Away = FVector::VectorPlaneProject(Hit.ImpactNormal, FarDirection);
	if (Away.SizeSquared() < FMath::Square(HangEndOnShare))
	{
		const AActor* Wearer = GetAttachParentActor();
		Away = FVector::VectorPlaneProject(Wearer ? -Wearer->GetActorForwardVector() : -GetActorRightVector(), FarDirection);
	}
	const FVector Turn = FVector::CrossProduct(FarDirection, Away.GetSafeNormal());
	HangSwing = (HangSwing + BoneWorld.GetRotation().Inverse().RotateVector(Turn) * (HangBlockRadiansPerSecond * DeltaSeconds)).GetClampedToMaxSize(HangSwingMaxRadians);
	HangSwingSpeed = FVector::ZeroVector;
	HangContactHold = HangContactHoldSeconds;
}

FAedirArmorHit AAedirItemActor::GetArmorAt(FName Bone, const FVector& Point, EAedirDamageType Type, const AActor* Wearer) const
{
	FAedirArmorHit Hit;
	const AAedirCreature* Body = Cast<AAedirCreature>(Wearer);
	const USkeletalMeshComponent* Mesh3 = Body ? Body->GetMesh() : nullptr;
	if (!Mesh3 || !ArmorBones.Contains(Bone))
	{
		return Hit;
	}
	const float Scale = static_cast<float>(Body->GetActorScale3D().Z);
	const FVector Forward = Body->GetActorForwardVector();
	const FVector Up = Body->GetActorUpVector();
	const FVector Rel = Point - Mesh3->GetBoneLocation(Bone);
	const FString Name = Bone.ToString();

	// An open helmet leaves the face bare: in front of the head and below the brow.
	if (bOpenFace && Name == TEXT("head") && FVector::DotProduct(Rel, Forward) > ArmorFaceForwardCm * Scale && FVector::DotProduct(Rel, Up) < ArmorBrowHeightCm * Scale)
	{
		return Hit;
	}
	// Plate over the shoulder and down the arm is open underneath, where the arm meets the trunk; a breastplate is open at the
	// sides high under the arms.
	const bool bLeft = Name.EndsWith(TEXT("_l"));
	const FVector Outward = Body->GetActorRightVector() * (bLeft ? -1.f : 1.f);
	if ((Name.StartsWith(TEXT("upperarm")) || Name.StartsWith(TEXT("clavicle"))) && FVector::DotProduct(Rel, Up) < -ArmorArmpitDropCm * Scale && FVector::DotProduct(Rel, Outward) < ArmorArmpitInsideCm * Scale)
	{
		return Hit;
	}
	if (Name == TEXT("spine_05") || Name == TEXT("spine_04"))
	{
		const FVector Side = FVector::VectorPlaneProject(Rel, Forward);
		if (FMath::Abs(FVector::DotProduct(Side, Body->GetActorRightVector())) > ArmorSideGapCm * Scale && FVector::DotProduct(Rel, Up) < 0.f && Name == TEXT("spine_05"))
		{
			return Hit;
		}
	}

	// What each material takes of an edge, a point and a blunt blow, before its make and thickness.
	static const float Takes[3][3] = {
		// Slash, Pierce, Blunt
		{ 0.45f, 0.30f, 0.35f }, // Soft
		{ 0.85f, 0.45f, 0.25f }, // Mail
		{ 0.95f, 0.90f, 0.50f }, // Plate
	};
	static const float Usual[3] = { 0.3f, 0.5f, 0.6f };
	const int32 MaterialIndex = static_cast<int32>(ArmorMaterial);
	const int32 TypeIndex = Type == EAedirDamageType::Slash ? 0 : Type == EAedirDamageType::Pierce ? 1 : 2;
	// The make counts for less than the material: thin plate is still plate.
	const float Make = FMath::Clamp(ArmorProtection / Usual[MaterialIndex], 0.85f, 1.1f);
	Hit.Protection = FMath::Min(Takes[MaterialIndex][TypeIndex] * Make, ArmorMaxTake) * (1.f - ArmorWearLoss * ArmorWear);
	Hit.bCovered = true;
	Hit.Material = ArmorMaterial;
	Hit.Piece = GetFName();
	Hit.PieceActor = const_cast<AAedirItemActor*>(this);
	return Hit;
}

void AAedirItemActor::TakeArmorBlow(float EnergyJoules)
{
	// Padding does not bend; metal does, a little for every blow past what it shrugs off.
	if (ArmorMaterial == EAedirArmorMaterial::Soft || EnergyJoules <= ArmorDentFromJoules)
	{
		return;
	}
	ArmorWear = FMath::Min(ArmorWear + (EnergyJoules - ArmorDentFromJoules) / ArmorWearJoules, 1.f);
}

FVector AAedirItemActor::GetGripWorld() const
{
	return GetActorLocation() + GetActorForwardVector() * GripLocalCm;
}

void AAedirItemActor::SetPassesOwnBody(bool bPasses)
{
	if (bPassesOwnBody == bPasses)
	{
		return;
	}
	bPassesOwnBody = bPasses;
	// Bodies are physics bodies; for the short while it passes them it passes everyone's, which a weapon coming out of a belt
	// does not notice.
	if (Mesh && bHeldCollision)
	{
		Mesh->SetCollisionResponseToChannel(ECC_PhysicsBody, bPassesOwnBody || bLodged || CVarAedirHeldPassesOwnBody.GetValueOnGameThread() != 0 ? ECR_Ignore : ECR_Block);
		// Clear of its own body, it becomes part of the hand now.
		if (!bPassesOwnBody && SettleAlpha >= 1.f)
		{
			WeldToHand();
		}
	}
}

void AAedirItemActor::RefreshHeldPhysics()
{
	const AAedirCreature* Creature = Holder.Get();
	if (!Mesh || !bHeldCollision || !Creature)
	{
		return;
	}
	UnweldFromHand();
	ApplyHeldCollision(Creature);
	UE_LOG(LogAedir, Display, TEXT("[HeldPhysics] %s in %s's hand: welded %d, blocks bodies %d, simulating hand %d"), *GetName(), *Creature->GetName(), Mesh->IsWelded() ? 1 : 0,
		Mesh->GetCollisionResponseToChannel(ECC_PhysicsBody) == ECR_Block ? 1 : 0, Mesh->GetAttachParent() && Mesh->GetAttachParent()->IsSimulatingPhysics(Mesh->GetAttachSocketName()) ? 1 : 0);
}

void AAedirItemActor::SetLodged(bool bNewLodged)
{
	if (bLodged == bNewLodged)
	{
		return;
	}
	bLodged = bNewLodged;
	// Stuck in a body it lies inside that body's flesh, which it must not shove out of its way.
	if (Mesh && bHeldCollision)
	{
		Mesh->SetCollisionResponseToChannel(ECC_PhysicsBody, bPassesOwnBody || bLodged || CVarAedirHeldPassesOwnBody.GetValueOnGameThread() != 0 ? ECR_Ignore : ECR_Block);
	}
}

void AAedirItemActor::SetInFixed(bool bNewInFixed)
{
	if (bInFixed == bNewInFixed || !Mesh)
	{
		return;
	}
	bInFixed = bNewInFixed;
	// In the wood it bit it lies inside the trunk, which must not throw it out again; let go of, it is solid as before.
	if (bInFixed)
	{
		FixedStaticResponse = Mesh->GetCollisionResponseToChannel(ECC_WorldStatic);
		FixedDynamicResponse = Mesh->GetCollisionResponseToChannel(ECC_WorldDynamic);
		Mesh->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Ignore);
		Mesh->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Ignore);
	}
	else
	{
		Mesh->SetCollisionResponseToChannel(ECC_WorldStatic, FixedStaticResponse);
		Mesh->SetCollisionResponseToChannel(ECC_WorldDynamic, FixedDynamicResponse);
	}
}

void AAedirItemActor::AttachToBackpack(AAedirCreature* Creature)
{
	if (!HasAuthority() || !Creature)
	{
		return;
	}

	SetFreePhysics(false);
	AttachToComponent(Creature->GetMesh(), FAttachmentTransformRules::SnapToTargetNotIncludingScale);

	Holder = Creature;
	bHolstered = false;
	bStowed = true;
	ApplyStowed(true);
}

void AAedirItemActor::Detach(const FVector& ThrowVelocity)
{
	if (!HasAuthority())
	{
		return;
	}

	bStowed = false;
	ApplyStowed(false);
	HeldGripShiftCm = 0.f;

	// Let go in the middle of a swing, it flies on as the hand was carrying it: the speed of the hand's body at the item and
	// the hand's spin go with it, on top of any toss.
	FVector CarriedVelocity = ThrowVelocity;
	FVector CarriedSpin = FVector::ZeroVector;
	{
		const USkeletalMeshComponent* HandMesh = Cast<USkeletalMeshComponent>(GetRootComponent() ? GetRootComponent()->GetAttachParent() : nullptr);
		const FName HandBone = GetRootComponent() ? GetRootComponent()->GetAttachSocketName() : NAME_None;
		const FBodyInstance* HandBody = HandMesh ? HandMesh->GetBodyInstance(HandMesh->GetSocketBoneName(HandBone)) : nullptr;
		if (HandBody && HandBody->IsInstanceSimulatingPhysics())
		{
			const FVector Center = Mesh ? FVector(Mesh->Bounds.Origin) : GetActorLocation();
			const FVector HolderVelocity = Holder ? Holder->GetVelocity() : FVector::ZeroVector;
			CarriedVelocity = HandBody->GetUnrealWorldVelocityAtPoint(Center) + (ThrowVelocity - HolderVelocity);
			CarriedSpin = HandBody->GetUnrealWorldAngularVelocityInRadians();
		}
	}

	if (bHolstered)
	{
		// Let go of from the belt, the blade falls in its scabbard.
		TakeSheathBack();
	}
	else if (Sheath && !BeltSheath)
	{
		Sheath->SetVisibility(false);
	}

	SetActorTickEnabled(false);
	DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
	if (Holder)
	{
		LastHolder = Holder;
		LastReleaseTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	}
	Holder = nullptr;
	bHolstered = false;

	SetFreePhysics(true);
	if (Mesh)
	{
		Mesh->SetPhysicsLinearVelocity(CarriedVelocity);
		LastReleaseSpeed = static_cast<float>(CarriedVelocity.Size());
		Mesh->SetPhysicsAngularVelocityInRadians(CarriedSpin);
	}
	WatchDropSound();
}

void AAedirItemActor::WatchDropSound()
{
	// Steel let fall rings as it comes down on whatever stops it: watched frame by frame while it falls and tumbles, a sudden
	// loss of speed is it striking something, heard by how much speed was lost.
	UWorld* World = GetWorld();
	if (!World || !Mesh || !IsSteelWeapon())
	{
		return;
	}
	DropWatchVelocity = Mesh->GetPhysicsLinearVelocity();
	DropWatchUntil = World->GetTimeSeconds() + DropSoundWatchSeconds;
	FTimerManagerTimerParameters Params;
	Params.bLoop = true;
	Params.bMaxOncePerFrame = true;
	World->GetTimerManager().SetTimer(DropWatchTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		UWorld* Now = GetWorld();
		if (!Now || !Mesh || IsHeld() || !Mesh->IsSimulatingPhysics() || Now->GetTimeSeconds() > DropWatchUntil)
		{
			if (Now)
			{
				Now->GetTimerManager().ClearTimer(DropWatchTimer);
			}
			return;
		}
		const FVector Velocity = Mesh->GetPhysicsLinearVelocity();
		// Struck: the speed it had going down, and any way, taken from it at once.
		const float Lost = static_cast<float>((Velocity - DropWatchVelocity).Size());
		const bool bStruck = Velocity.SizeSquared() < DropWatchVelocity.SizeSquared();
		const double Time = Now->GetTimeSeconds();
		const bool bOnBody = Time - LastBodyTouchTime < DropSoundBodyQuietSeconds;
		if (bStruck && !bOnBody && Lost > DropSoundLeastSpeedCm && Time - LastDropSoundTime > DropSoundEverySeconds)
		{
			LastDropSoundTime = Time;
			UAedirSfxSubsystem::Play(this, EAedirSfx::MetalDrop, Mesh->Bounds.Origin - FVector(0.f, 0.f, Mesh->Bounds.BoxExtent.Z), FMath::Clamp(FMath::GetRangePct(DropSoundLeastSpeedCm, DropSoundFullSpeedCm, Lost), 0.15f, 1.f));
			UE_CLOG(CVarAedirItemSoundLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[ItemSound] %s comes down, losing %.0f cm/s at once"), *GetName(), Lost);
		}
		// Struck hard on the ground while let fall, the dust comes off right under it, whether the physics told of the touch
		// or not; on a body the touch itself tells.
		if (bStruck && !bOnBody && Lost > DropSoundLeastSpeedCm)
		{
			FHitResult Under;
			Under.bBlockingHit = true;
			Under.ImpactPoint = Mesh->Bounds.Origin - FVector(0.f, 0.f, Mesh->Bounds.BoxExtent.Z);
			Under.ImpactNormal = FVector::UpVector;
			KnockLandingDust(Under, Lost, TEXT("comes down"));
		}
		DropWatchVelocity = Velocity;
	}), 0.001f, Params);
}

void AAedirItemActor::KnockLandingDust(const FHitResult& Hit, float LostSpeed, const TCHAR* What)
{
	// The energy it loses there, as much of it as what it struck gives off as dust; out along the face struck.
	UWorld* World = GetWorld();
	const float Kilos = Mesh ? Mesh->GetMass() : FMath::Max(Weight, 0.01f);
	const float Joules = 0.5f * Kilos * FMath::Square(LostSpeed / 100.f) * AAedirDustPuff::GroundShare(AAedirDustPuff::GroundOf(Hit));
	const FVector Normal = Hit.ImpactNormal.IsNearlyZero() ? FVector::UpVector : FVector(Hit.ImpactNormal);
	UE_CLOG(AAedirDustPuff::IsLogging() && LostSpeed > 60.f, LogAedir, Log, TEXT("[Dust] %s %s on %s losing %.0f cm/s, %.1f kg: %.0f J"), *GetName(), What, *GetNameSafe(Hit.GetActor()), LostSpeed, Kilos, Joules);
	AAedirDustPuff::Knock(World, this, Hit.ImpactPoint, Normal, Joules, LandingDustJoulesMinMax, What);
}

void AAedirItemActor::SetHighlighted(bool bNewHighlighted)
{
	if (!Mesh)
	{
		return;
	}

	Mesh->SetRenderCustomDepth(bNewHighlighted);
	Mesh->SetCustomDepthStencilValue(AedirHighlightStencilValue);

	if (HighlightOverlayMaterial)
	{
		Mesh->SetOverlayMaterial(bNewHighlighted ? HighlightOverlayMaterial.Get() : nullptr);
	}
}

float AAedirItemActor::GetHoldRadiusCm() const
{
	if (!Mesh || !Mesh->GetStaticMesh())
	{
		return 0.f;
	}

	// From the body itself: the box around a turned item in the world is larger than the item.
	const UAedirItemBodyComponent* Body = Cast<UAedirItemBodyComponent>(Mesh);
	const FVector Extent = Body ? Body->GetLocalBox().GetExtent() : Mesh->GetStaticMesh()->GetBounds().BoxExtent * Mesh->GetComponentScale().GetAbs();
	return static_cast<float>(FMath::Max(Extent.X, Extent.Y));
}

FVector AAedirItemActor::GetBoundsCenterWorld() const
{
	if (!Mesh)
	{
		return GetActorLocation();
	}

	return Mesh->GetComponentTransform().TransformPosition(GetStaticBoundsCenter());
}

bool AAedirItemActor::IsHeld() const
{
	return Holder != nullptr;
}

bool AAedirItemActor::IsUsable() const
{
	return ItemClass == EAedirItemClass::Poison || ItemClass == EAedirItemClass::Book || ItemClass == EAedirItemClass::Armor;
}

float AAedirItemActor::GetDamage() const
{
	return Damage;
}

float AAedirItemActor::GetWeaponLength() const
{
	return WeaponLength;
}

FVector AAedirItemActor::GetFlatNormalWorld() const
{
	// Across the blade the item is thin one way (the flat) and wide the other (from edge to edge, or from the edge of an axe
	// to its back): the thin way is read off the model's own shape, once.
	if (!bFlatAxisKnown)
	{
		bFlatAxisKnown = true;
		FBox Local(ForceInit);
		// In the actor's own frame without its scale: the root's scale is the size of its collision box, not of the model.
		const FTransform ToItem = FTransform(GetActorQuat(), GetActorLocation()).Inverse();
		TInlineComponentArray<UStaticMeshComponent*> Parts(this);
		// The root is the collision body, a box as big as the whole item: with drawn parts of its own model besides, it would
		// hide the thin way, so it counts only for an item that is nothing but its root.
		bool bHasParts = false;
		for (const UStaticMeshComponent* Part : Parts)
		{
			bHasParts |= Part && Part->GetStaticMesh() && Part != GetRootComponent() && Part != Sheath && Part != BeltSheath;
		}
		for (const UStaticMeshComponent* Part : Parts)
		{
			if (!Part || !Part->GetStaticMesh() || Part == Sheath || Part == BeltSheath || (bHasParts && Part == GetRootComponent()))
			{
				continue;
			}
			const FBox Box = Part->GetStaticMesh()->GetBoundingBox();
			for (int32 Corner = 0; Corner < 8; ++Corner)
			{
				const FVector P((Corner & 1) ? Box.Max.X : Box.Min.X, (Corner & 2) ? Box.Max.Y : Box.Min.Y, (Corner & 4) ? Box.Max.Z : Box.Min.Z);
				Local += ToItem.TransformPosition(Part->GetComponentTransform().TransformPosition(P));
			}
		}
		const FVector Size = Local.IsValid ? Local.GetSize() : FVector(1.0, 1.0, 0.1);
		const int32 Long = Size.X >= Size.Y && Size.X >= Size.Z ? 0 : Size.Y >= Size.Z ? 1 : 2;
		const int32 A = (Long + 1) % 3;
		const int32 B = (Long + 2) % 3;
		FlatAxisLocal = FVector::ZeroVector;
		FlatAxisLocal[Size[A] <= Size[B] ? A : B] = 1.0;
		// A round or square haft has no flat: it strikes the same whichever way it meets.
		bHasFlat = FMath::Min(Size[A], Size[B]) < FMath::Max(Size[A], Size[B]) * AedirItemFlatRatio;
	}
	return bHasFlat ? GetActorQuat().RotateVector(FlatAxisLocal) : FVector::ZeroVector;
}

FVector AAedirItemActor::GetFlatAxisLocal() const
{
	return GetFlatNormalWorld().IsZero() ? FVector::ZeroVector : FlatAxisLocal;
}

EAedirDamageType AAedirItemActor::GetDamageType() const
{
	// The back of an axe and the hilt of a sword held by its blade strike blunt.
	return GripTurn == EGripTurn::Back || GripTurn == EGripTurn::Murder ? EAedirDamageType::Blunt : DamageType;
}

bool AAedirItemActor::IsHafted() const
{
	return ItemClass == EAedirItemClass::Weapon && BodyScale.Y <= ItemHaftedBoxY;
}

void AAedirItemActor::MeasureGuard(const TArray<FBox>& Pieces)
{
	GuardCenterCm = FVector::ZeroVector;
	GuardHalfSizeCm = FVector::ZeroVector;
	const USceneComponent* Root = GetRootComponent();
	if (!Root || ItemClass != EAedirItemClass::Weapon || IsHafted() || (DamageType != EAedirDamageType::Slash && DamageType != EAedirDamageType::Pierce) || Pieces.Num() < 3)
	{
		return;
	}
	// The blade's own width is the usual width of its pieces; the cross is the widest piece near the grip, as far wider.
	const FTransform Frame(Root->GetComponentQuat(), Root->GetComponentLocation());
	const double GripAlong = Frame.InverseTransformPositionNoScale(GetGripWorld()).X;
	TArray<double> Widths;
	for (const FBox& Piece : Pieces)
	{
		Widths.Add(Piece.GetSize().Y);
	}
	Widths.Sort();
	const double Usual = Widths[Widths.Num() / 2];
	const FBox* Widest = nullptr;
	for (const FBox& Piece : Pieces)
	{
		if (FMath::Abs(Piece.GetCenter().X - GripAlong) <= GuardNearGripCm && Piece.GetSize().Y >= Usual * GuardLeastWidthShare && (!Widest || Piece.GetSize().Y > Widest->GetSize().Y))
		{
			Widest = &Piece;
		}
	}
	if (Widest)
	{
		GuardCenterCm = Widest->GetCenter();
		GuardHalfSizeCm = Widest->GetExtent();
	}
	UE_LOG(LogAedir, Log, TEXT("[Guard] %s: cross %.1f cm wide at %.1f cm along (blade %.1f cm wide, grip at %.1f)"), *GetName(), GuardHalfSizeCm.Y * 2.f, GuardCenterCm.X, Usual, GripAlong);
}

bool AAedirItemActor::GetGuardWorld(FVector& Center, FVector& Along, FVector& Across, FVector& HalfSize) const
{
	const USceneComponent* Root = GetRootComponent();
	if (!Root || !HasGuard())
	{
		return false;
	}
	const FTransform Frame(Root->GetComponentQuat(), Root->GetComponentLocation());
	Center = Frame.TransformPositionNoScale(GuardCenterCm);
	Along = Frame.GetUnitAxis(EAxis::X);
	Across = Frame.GetUnitAxis(EAxis::Y);
	HalfSize = GuardHalfSizeCm;
	return true;
}

AAedirItemActor::EGripTurn AAedirItemActor::TurnInHand(AAedirCreature* Creature, bool bHalfSword)
{
	if (!Creature || Holder != Creature || ItemClass != EAedirItemClass::Weapon || !GetRootComponent())
	{
		return GripTurn;
	}
	const EGripTurn Was = GripTurn;
	ResetGripTurn();
	if (Was == EGripTurn::Normal)
	{
		if (IsHafted())
		{
			// A hafted weapon (its body a thin round box) turns over: its head has a back to strike with and its haft is the
			// same all round, so the hand holds it as before.
			GripTurn = EGripTurn::Back;
			TurnLookOnHaft();
		}
		else if (bHalfSword)
		{
			// Held by the blade in both hands, a sword strikes with its hilt: the hand moves up the blade, and the reach is from
			// there back to the pommel.
			GripTurn = EGripTurn::Murder;
			MadeGripLocalCm = GripLocalCm;
			MadeWeaponLength = WeaponLength;
			const float BladeCm = static_cast<float>(BodyScale.X) * 100.f;
			const float HoldCm = BladeCm * ItemMurderHoldShare;
			const float PommelCm = GripLocalCm - GripSpanCm * ItemPommelBeyondGripShare;
			GripLocalCm = HoldCm;
			WeaponLength = HoldCm - PommelCm;
			// Its point now lies back towards the body that holds it, which it passes rather than shoves.
			SetPassesOwnBody(true);
		}
		else if (!bTwoHanded)
		{
			GripTurn = EGripTurn::Reversed;
		}
	}
	SettleAlpha = 1.f;
	SetActorRelativeTransform(ComputeHandGrip(Creature, HeldHand));
	return GripTurn;
}

void AAedirItemActor::ResetGripTurn()
{
	if (GripTurn == EGripTurn::Back)
	{
		TurnLookOnHaft();
	}
	else if (GripTurn == EGripTurn::Murder)
	{
		GripLocalCm = MadeGripLocalCm;
		WeaponLength = MadeWeaponLength;
		GripTurn = EGripTurn::Normal;
		SetPassesOwnBody(false);
	}
	GripTurn = EGripTurn::Normal;
}

void AAedirItemActor::TurnLookOnHaft()
{
	const FQuat Half(FVector::ForwardVector, UE_PI);
	if (Mesh)
	{
		for (USceneComponent* Part : Mesh->GetAttachChildren())
		{
			if (Part)
			{
				Part->SetRelativeLocationAndRotation(Half.RotateVector(Part->GetRelativeLocation()), Half * Part->GetRelativeRotation().Quaternion());
			}
		}
	}
}

const FName AAedirItemActor::ArmouryTag(TEXT("AedirArmoury"));

bool AAedirItemActor::IsPickable(const AAedirItemActor* Item)
{
	return Item && !Item->IsHeld() && !Item->bWorn;
}

void AAedirItemActor::OnRep_Holder()
{
	SetFreePhysics(Holder == nullptr);
	if (Holder && IsHeld())
	{
		ApplyHeldCollision(Holder);
	}
}

void AAedirItemActor::OnRep_Stowed()
{
	ApplyStowed(bStowed);
}

void AAedirItemActor::ApplyStowed(bool bNewStowed)
{
	SetActorHiddenInGame(bNewStowed);
	if (Mesh && bNewStowed)
	{
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
}

void AAedirItemActor::AttachToBone(AAedirCreature* Creature, FName BoneName, const FTransform& HoldOffset)
{
	if (bStowed)
	{
		bStowed = false;
		ApplyStowed(false);
	}

	SetActorTickEnabled(false);
	SetFreePhysics(false);

	AttachToComponent(Creature->GetMesh(), FAttachmentTransformRules::KeepRelativeTransform, BoneName);
	SetActorRelativeTransform(ComputeHoldTransform(HoldOffset));
}

void AAedirItemActor::AttachToWornBone(AAedirCreature* Creature)
{
	if (!HasAuthority() || !Creature || ArmorAttachBone.IsNone())
	{
		return;
	}

	AttachToBone(Creature, ArmorAttachBone, WornTransform);
	UE_LOG(LogAedir, Verbose, TEXT("[Worn] %s on %s's %s: %s from the bone, the body %.2f big, the piece %s"), *GetName(), *Creature->GetName(), *ArmorAttachBone.ToString(),
		*Creature->GetMesh()->GetBoneTransform(ArmorAttachBone).InverseTransformPosition(GetActorLocation()).ToCompactString(), Creature->GetActorScale3D().Z, *GetActorScale3D().ToCompactString());

	Holder = Creature;
	bHolstered = false;
	bWorn = true;
	ApplyWornLook();
}

void AAedirItemActor::TakeOff()
{
	if (!HasAuthority() || !bWorn)
	{
		return;
	}
	bWorn = false;
	// Its cuts no longer belong to the wounds of the one who wore it.
	for (FAedirClothCut& Cut : ClothCuts)
	{
		Cut.WoundId = 0;
	}
	ClearWornLook();
}

void AAedirItemActor::FitRestBox(const UStaticMeshComponent* Model)
{
	const UStaticMesh* Shown = Model ? Model->GetStaticMesh() : nullptr;
	if (!Mesh || !Shown)
	{
		return;
	}
	// The model's corners in the item's own frame, without the root's scale (the size of the slim box).
	const FBox Local = Shown->GetBoundingBox();
	const FTransform Root(Mesh->GetComponentQuat(), Mesh->GetComponentLocation());
	FBox InItem(ForceInit);
	for (int32 Corner = 0; Corner < 8; ++Corner)
	{
		const FVector At(Corner & 1 ? Local.Max.X : Local.Min.X, Corner & 2 ? Local.Max.Y : Local.Min.Y, Corner & 4 ? Local.Max.Z : Local.Min.Z);
		InItem += Root.InverseTransformPosition(Model->GetComponentTransform().TransformPosition(At));
	}
	if (!RestBox)
	{
		RestBox = NewObject<UBoxComponent>(this, TEXT("RestBox"), RF_Transient);
		RestBox->SetupAttachment(Mesh);
		RestBox->SetAbsolute(false, false, true);
		RestBox->SetCollisionObjectType(ECC_WorldDynamic);
		RestBox->SetCollisionResponseToAllChannels(ECR_Ignore);
		RestBox->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
		RestBox->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
		RestBox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		RestBox->SetGenerateOverlapEvents(false);
		RestBox->SetCanEverAffectNavigation(false);
		RestBox->RegisterComponent();
	}
	// A little inside the model, so it never seems to float.
	RestBox->SetBoxExtent(InItem.GetExtent() * 0.95);
	const FVector Scale = Mesh->GetRelativeScale3D();
	const FVector Middle = InItem.GetCenter();
	RestBox->SetRelativeLocation(FVector(Middle.X / FMath::Max(Scale.X, 0.001), Middle.Y / FMath::Max(Scale.Y, 0.001), Middle.Z / FMath::Max(Scale.Z, 0.001)));
	RestBox->SetRelativeRotation(FQuat::Identity);
	SetRestBoxSolid(Mesh->IsSimulatingPhysics() && !IsHeld() && !bWorn && !bHolstered && !bStowed);
}

void AAedirItemActor::SetRestBoxSolid(bool bSolid)
{
	if (!RestBox || !Mesh)
	{
		return;
	}
	// It is part of the thing's own body, welded to it, its weight still the thing's alone; solid only while it lies loose.
	if (bSolid && !RestBox->IsWelded())
	{
		RestBox->WeldTo(Mesh);
	}
	else if (!bSolid && RestBox->IsWelded())
	{
		RestBox->UnWeldFromParent();
	}
	RestBox->SetCollisionEnabled(bSolid ? ECollisionEnabled::PhysicsOnly : ECollisionEnabled::NoCollision);
	if (bSolid)
	{
		ApplyItemMass();
	}
}

void AAedirItemActor::SetFreePhysics(bool bFree)
{
	if (!Mesh)
	{
		return;
	}

	UnweldFromHand();
	SetInFixed(false);
	// Let go of, it is taken up again as it was made to be held.
	if (bFree)
	{
		ResetGripTurn();
	}
	Mesh->SetCollisionEnabled(bFree ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
	Mesh->SetSimulatePhysics(bFree);
	SetRestBoxSolid(bFree && !bWorn && !bHolstered && !bStowed);
	if (bHeldCollision)
	{
		bHeldCollision = false;
		Mesh->SetCollisionResponseToChannel(ECC_Pawn, FreePawnResponse);
		Mesh->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Block);
		Mesh->SetCollisionObjectType(ECC_PhysicsBody);
		Mesh->BodyInstance.SetMaskFilter(0);
	}
	bPassesOwnBody = false;
	UpdateNavObstacle(false);
}

void AAedirItemActor::ApplyHeldCollision(const AAedirCreature* Creature)
{
	if (!Mesh || !Creature || bWorn || bHolstered || bStowed)
	{
		return;
	}
	// In the hand it is solid against the world and against every body, also the holder's own trunk and limbs; it passes only
	// the holder's own hands, which close on it (the mask bit it shares with them), and the standing bodies' capsules.
	if (!bHeldCollision)
	{
		FreePawnResponse = Mesh->GetCollisionResponseToChannel(ECC_Pawn);
	}
	bHeldCollision = true;
	SetRestBoxSolid(false);
	Mesh->SetSimulatePhysics(false);
	UpdateNavObstacle(false);
	Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Mesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	Mesh->BodyInstance.SetMaskFilter(Creature->GetHeldMaskBit());
	Mesh->SetCollisionResponseToChannel(ECC_PhysicsBody, bPassesOwnBody || bLodged || CVarAedirHeldPassesOwnBody.GetValueOnGameThread() != 0 ? ECR_Ignore : ECR_Block);
	// A weapon in the hand is of its own kind, and stops on another one in a hand.
	if (ItemClass == EAedirItemClass::Weapon)
	{
		Mesh->SetCollisionObjectType(HeldWeaponChannel);
		Mesh->SetCollisionResponseToChannel(HeldWeaponChannel, ECR_Block);
		Mesh->SetNotifyRigidBodyCollision(true);
	}
	if (SettleAlpha >= 1.f)
	{
		WeldToHand();
	}
}

void AAedirItemActor::WeldToHand()
{
	// Held, the item becomes part of the hand's own body: its weight is in the arm, it stops against a wall or a shield, and
	// it shoves whatever it meets as hard as the arm behind it.
	// Not while it is still being drawn up past its own body: made part of the hand there, it lay in the hips and thigh and
	// the physics threw it, and the whole body with it, out of them. It is made so once it is clear.
	USceneComponent* Parent = Mesh ? Mesh->GetAttachParent() : nullptr;
	if (!bHeldCollision || !Parent || Mesh->IsWelded() || bPassesOwnBody || CVarAedirWeldHeld.GetValueOnGameThread() == 0)
	{
		return;
	}
	// The weld lays the item into the hand's body where it is now against where that body is in the physics. Just after the
	// body was made again (grown to its size on coming into the world) its physics can lie elsewhere than the bone the item
	// hangs from: welded then, the weight and the steel were put metres off the hand and the arm was flung about by them
	// until the whole body went down and bled out. It is welded only where the two agree, and undone if the weight still
	// came out away from the hand, to be tried again the next frame.
	const UPrimitiveComponent* Body = Cast<UPrimitiveComponent>(Parent);
	const FName Socket = Mesh->GetAttachSocketName();
	const FBodyInstance* Hand = Body ? Body->GetBodyInstance(Socket) : nullptr;
	if (Hand && Hand->IsValidBodyInstance() && FVector::Dist(Hand->GetUnrealWorldTransform().GetLocation(), Parent->GetSocketLocation(Socket)) > ItemWeldAgreeCm)
	{
		return;
	}
	Mesh->WeldTo(Parent, Socket);
	Hand = Body ? Body->GetBodyInstance(Socket) : nullptr;
	if (Hand && Mesh->IsWelded() && Hand->GetMassSpaceLocal().GetLocation().Size() > FMath::Max(GripLocalCm + GetWeaponLength(), static_cast<float>(Mesh->Bounds.SphereRadius) * 2.f) + ItemWeldAgreeCm)
	{
		UE_LOG(LogAedir, Warning, TEXT("[Weld] %s came out %.0f cm off %s's hand and is let go of the hand's body until it fits"), *GetName(), Hand->GetMassSpaceLocal().GetLocation().Size(), *GetNameSafe(Parent->GetOwner()));
		Mesh->UnWeldFromParent();
	}
}

void AAedirItemActor::KeepWeldedToHand()
{
	// Held and clear of its own body, it is part of the hand's body whenever that body simulates: a body made again (grown
	// to its size on coming into the world, or set going by the physics) has lost what was welded to it, and a weapon left
	// only moved along with the hand is not stopped by another, which goes through it.
	const USceneComponent* Parent = Mesh ? Mesh->GetAttachParent() : nullptr;
	if (bHeldCollision && !bHolstered && !bWorn && !bStowed && Parent && SettleAlpha >= 1.f && !Mesh->IsWelded() && !bPassesOwnBody && Parent->IsSimulatingPhysics(Mesh->GetAttachSocketName()))
	{
		WeldToHand();
	}
}

namespace
{
	TAutoConsoleVariable<int32> CVarAedirMendWelds(TEXT("aedir.MendWelds"), 1, TEXT("Weld a held item anew when the body it is part of was resized (1), or leave its shapes with a scale, which the physics complains of (0)."));

	// Any of the shapes Child put into Root's body is placed there with a scale.
	bool ItemIsWeldedScaled(FBodyInstance& Root, const FBodyInstance& Child)
	{
		bool bScaled = false;
		FPhysicsCommand::ExecuteRead(Root.GetPhysicsActor(), [&](const FPhysicsActorHandle&)
		{
			TArray<FPhysicsShapeHandle> Shapes;
			Root.GetAllShapes_AssumesLocked(Shapes);
			for (const FPhysicsShapeHandle& Shape : Shapes)
			{
				const Chaos::FImplicitObject& Geometry = Shape.GetGeometry();
				if (Root.GetOriginalBodyInstance(Shape) == &Child && Geometry.GetType() == Chaos::ImplicitObjectType::Transformed
					&& static_cast<const Chaos::TImplicitObjectTransformed<Chaos::FReal, 3>&>(Geometry).GetTransform().GetScale3D() != Chaos::FVec3(1))
				{
					bScaled = true;
					return;
				}
			}
		});
		return bScaled;
	}
}

void AAedirItemActor::MendWelds()
{
	if (CVarAedirMendWelds.GetValueOnGameThread() == 0)
	{
		return;
	}
	const auto Mend = [this](UPrimitiveComponent* Part, FVector& Seen)
	{
		FBodyInstance* Own = Part ? Part->GetBodyInstance(NAME_None, false) : nullptr;
		FBodyInstance* Root = Own ? Own->WeldParent : nullptr;
		if (!Root || !Root->IsValidBodyInstance() || Root->Scale3D == Seen)
		{
			return;
		}
		Seen = Root->Scale3D;
		if (ItemIsWeldedScaled(*Root, *Own))
		{
			USceneComponent* Parent = Part->GetAttachParent();
			const FName Socket = Part->GetAttachSocketName();
			Part->UnWeldFromParent();
			Part->WeldTo(Parent, Socket);
			UE_LOG(LogAedir, Log, TEXT("[Weld] %s's %s is welded anew: the body it is part of was resized to %s"), *GetName(), *Part->GetName(), *Seen.ToCompactString());
		}
	};
	Mend(Mesh, HandScaleSeen);
	Mend(RestBox, RestScaleSeen);
}

void AAedirItemActor::UnweldFromHand()
{
	if (Mesh && Mesh->IsWelded())
	{
		Mesh->UnWeldFromParent();
	}
}

void AAedirItemActor::ApplyItemMass()
{
	if (Mesh)
	{
		Mesh->SetMassOverrideInKg(NAME_None, Weight, true);
		Mesh->BodyInstance.SetOverrideMaxDepenetrationVelocity(true);
		Mesh->BodyInstance.SetMaxDepenetrationVelocity(ItemMaxDepenetrationSpeed);
	}
}

double AAedirItemActor::GetSecondsSinceReleased() const
{
	const UWorld* World = GetWorld();
	return World ? World->GetTimeSeconds() - LastReleaseTime : 1000.0;
}

FVector AAedirItemActor::GetRootScale() const
{
	const UAedirItemBodyComponent* Body = Cast<UAedirItemBodyComponent>(Mesh);
	return Body && Body->HasShapeBody() ? FVector::OneVector : BodyScale;
}

FTransform AAedirItemActor::ComputeHoldTransform(const FTransform& HoldOffset) const
{
	// The root transform maps mesh-local space to the parent, so the bounds center lands on the hold offset translation.
	const FVector CenterOffset = GetStaticBoundsCenter();
	return FTransform(HoldOffset.GetRotation(), HoldOffset.TransformPosition(-CenterOffset), HoldOffset.GetScale3D() * GetRootScale());
}

FVector AAedirItemActor::GetStaticBoundsCenter() const
{
	if (!Mesh || !Mesh->GetStaticMesh())
	{
		return FVector::ZeroVector;
	}

	return Mesh->GetStaticMesh()->GetBounds().Origin;
}
