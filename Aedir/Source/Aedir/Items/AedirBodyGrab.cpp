#include "Items/AedirInteractionComponent.h"

#include "Aedir.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Combat/AedirCombatComponent.h"
#include "Fists/AedirFistArms.h"
#include "Creature/AedirCreature.h"
#include "Creature/AedirStatsComponent.h"
#include "Physics/AedirBalanceComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "Game/AedirDoor.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Items/AedirItemActor.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"

static TAutoConsoleVariable<int32> CVarAedirDoorLog(TEXT("aedir.DoorLog"), 0, TEXT("1: logs a hand holding a door four times a second: the door, the body, the arm and how far the wrist is off the handle."));

namespace
{
	// A free hand closes on whatever body or loose part of one is in front of it: an arm, a collar, a cut-off leg.
	constexpr float BodyGrabForwardCm = 55.f;
	constexpr float BodyGrabHeightCm = 20.f;
	constexpr float BodyGrabRadiusCm = 50.f;
	constexpr float BodyGrabLowCm = -80.f;
	constexpr float BodyGrabLowRadiusCm = 75.f;
	constexpr float BodyGrabWideForwardCm = 70.f;
	constexpr float BodyGrabWideHeightCm = -40.f;
	constexpr float BodyGrabWideRadiusCm = 140.f;
	// The hand is kept on what it holds by no more than this: it is the arm as a whole that carries it (see the carry), and a
	// hand that cannot come up with what it holds, held hard to it, held it down with all the arm's muscles.
	constexpr float BodyGrabHandStiffness = 150.f;
	constexpr float BodyGrabHandDamping = 25.f;
	// Holding on: how far what is held must be behind before the holder is held back by it, and by how much all the way.
	constexpr float BodyGrabDragFromCm = 8.f;
	constexpr float BodyGrabDragFullCm = 30.f;
	constexpr float BodyGrabGravityCm = 981.f;
	// A living body pulled by the hand: how hard it is drawn after the hand, and how much of its balance that costs.
	constexpr float BodyGrabLivePullPerCm = 22.f;
	constexpr float BodyGrabLivePullMax = 420.f;
	constexpr float BodyGrabLiveBalancePerSecond = 0.35f;
	// How much of its going away from the hand a living body held loses, all of the hold's share.
	constexpr float BodyGrabHoldBackShare = 0.9f;
	constexpr float BodyGrabCloseCm = 28.f;
	constexpr float BodyGrabReachSeconds = 2.f;
	constexpr float BodyGrabAimRangeCm = 230.f;
	constexpr float BodyGrabAimRadiusCm = 20.f;
	// A throat within this reach is taken first; one hand on it takes this many points of the senses a second from an even
	// match, so it takes several seconds to choke a man senseless and as long again to kill him.
	constexpr float BodyGrabThroatCm = 26.f;
	constexpr float BodyGrabChokePerSecond = 14.f;
	constexpr float BodyGrabChokeKillPerSecond = 9.f;
}

bool UAedirInteractionComponent::FindAimedBody(FVector& OutPoint) const
{
	// What the eyes are on, if it is a body or a piece of one within arm's reach of a step.
	const AAedirCreature* Creature = GetCreature();
	const UWorld* World = GetWorld();
	if (!Creature || !World)
	{
		return false;
	}
	const FVector From = Creature->GetPawnViewLocation();
	const FVector Aim = (Creature->Controller ? Creature->GetControlRotation() : Creature->GetActorRotation()).Vector();
	FCollisionObjectQueryParams Objects;
	Objects.AddObjectTypesToQuery(ECC_PhysicsBody);
	Objects.AddObjectTypesToQuery(ECC_Pawn);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirBodyAim), false, Creature);
	// The eyes stop at the ground or a wall where they meet it, but the hand is not as narrow as a look: a head lying on
	// the ground looked at counts, though a sweep the width of a hand meets the ground round it first. Only what is
	// behind the wall the look itself ends on is out of reach.
	FHitResult Wall;
	const double WallAt = World->LineTraceSingleByObjectType(Wall, From, From + Aim * BodyGrabAimRangeCm, FCollisionObjectQueryParams(ECC_WorldStatic), Params) ? Wall.Distance : BodyGrabAimRangeCm;
	TArray<FHitResult> Hits;
	World->SweepMultiByObjectType(Hits, From, From + Aim * BodyGrabAimRangeCm, FQuat::Identity, Objects, FCollisionShape::MakeSphere(BodyGrabAimRadiusCm), Params);
	for (const FHitResult& Hit : Hits)
	{
		const UPrimitiveComponent* Component = Hit.GetComponent();
		if (!Component || Hit.Distance > WallAt + BodyGrabAimRadiusCm)
		{
			continue;
		}
		// A body's capsule stands for the body inside it.
		const AActor* Owner = Component->GetOwner();
		if (Owner && !Cast<AAedirItemActor>(Owner) && (Component->IsAnySimulatingPhysics() || Cast<AAedirCreature>(Owner)))
		{
			OutPoint = Hit.ImpactPoint;
			return true;
		}
	}
	return false;
}

AAedirCreature* UAedirInteractionComponent::GetGrabbedCreature(EAedirHand Hand, FName* OutBone) const
{
	const FAedirBodyGrab& Grab = BodyGrabs[static_cast<int32>(Hand)];
	const UPrimitiveComponent* Target = Grab.Target.Get();
	if (!(Grab.Joint.IsValid() || Grab.bReaching) || !Target)
	{
		return nullptr;
	}
	if (OutBone)
	{
		*OutBone = Grab.Bone;
	}
	return Cast<AAedirCreature>(Target->GetOwner());
}

AAedirItemActor* UAedirInteractionComponent::FindWornOn(FName Bone) const
{
	const EAedirBodyZone Zone = UAedirCombatComponent::ClassifyBodyZone(Bone);
	for (const TObjectPtr<AAedirItemActor>& Worn : WornItems)
	{
		if (Worn && Worn->ArmorZone == Zone)
		{
			return Worn;
		}
	}
	return nullptr;
}

void UAedirInteractionComponent::TakeOffWornLoose(AAedirItemActor* Item)
{
	AAedirCreature* Creature = GetCreature();
	const int32 WornIndex = WornItems.IndexOfByKey(Item);
	if (!IsAuthoritative() || !Creature || !Item || WornIndex == INDEX_NONE)
	{
		return;
	}
	WornItems.RemoveAt(WornIndex);
	Item->TakeOff();
	Item->Detach(FVector::ZeroVector);
	if (Creature->Combat)
	{
		Creature->Combat->SetArmorProtection(Item->ArmorZone, GetWornArmorProtection(Item->ArmorZone));
	}
	UpdateCarriedWeight();
}

bool UAedirInteractionComponent::StripGrabbedArmor(EAedirHand Hand)
{
	if (!IsAuthoritative())
	{
		ServerStripGrabbedArmor(Hand);
		return true;
	}
	FName Bone;
	AAedirCreature* Body = GetGrabbedCreature(Hand, &Bone);
	AAedirCreature* Creature = GetCreature();
	if (!Body || !Creature || !Body->Interaction || !(Body->Stats && Body->Stats->IsDead()))
	{
		return false;
	}
	// Holding it, or with the hand on it as it closes.
	const FAedirBodyGrab& Grab = BodyGrabs[static_cast<int32>(Hand)];
	if (!Grab.Joint.IsValid() && Creature->GetMesh() && Body->GetMesh())
	{
		const float Off = static_cast<float>(FVector::Dist(Creature->GetMesh()->GetBoneLocation(Hand == EAedirHand::Left ? LeftHandBone : RightHandBone), Body->GetMesh()->GetBoneLocation(Bone)));
		if (Off > StripReachCm)
		{
			UE_LOG(LogAedir, Log, TEXT("[Strip] %s's hand is still %.0f cm from %s's %s"), *Creature->GetName(), Off, *Body->GetName(), *Bone.ToString());
			return false;
		}
	}
	AAedirItemActor* Piece = Body->Interaction->FindWornOn(Bone);
	if (!Piece)
	{
		UE_LOG(LogAedir, Log, TEXT("[Strip] %s finds nothing worn on %s's %s"), *Creature->GetName(), *Body->GetName(), *Bone.ToString());
		return false;
	}
	// Let go of the body, the piece comes off it into that hand.
	ReleaseBodyGrab(Hand);
	Body->Interaction->TakeOffWornLoose(Piece);
	const bool bTaken = EquipImmediate(Hand, Piece);
	UE_LOG(LogAedir, Log, TEXT("[Strip] %s takes %s off %s's %s%s"), *Creature->GetName(), *Piece->GetName(), *Body->GetName(), *Bone.ToString(), bTaken ? TEXT("") : TEXT(", but cannot hold it"));
	return bTaken;
}

void UAedirInteractionComponent::ServerStripGrabbedArmor_Implementation(EAedirHand Hand)
{
	StripGrabbedArmor(Hand);
}

bool UAedirInteractionComponent::IsGrabbingBody(EAedirHand Hand) const
{
	const FAedirBodyGrab& Grab = BodyGrabs[static_cast<int32>(Hand)];
	return Grab.Joint.IsValid() || Grab.bReaching;
}

bool UAedirInteractionComponent::IsHoldingBody(EAedirHand Hand) const
{
	// On its way to a door's handle it is no fist either.
	if (GetHeldDoor(Hand))
	{
		return true;
	}
	return BodyGrabs[static_cast<int32>(Hand)].Joint.IsValid();
}

bool UAedirInteractionComponent::TryGrabBody(EAedirHand Hand, const FVector* AimedPoint)
{
	AAedirCreature* Creature = GetCreature();
	UWorld* World = GetWorld();
	USkeletalMeshComponent* Own = Creature ? Creature->GetMesh() : nullptr;
	if (!Creature || !World || !Own || !IsAuthoritative() || IsGrabbingBody(Hand))
	{
		return false;
	}

	const FName HandBone = Hand == EAedirHand::Left ? LeftHandBone : RightHandBone;
	const FBodyInstance* HandBody = Own->GetBodyInstance(HandBone);
	if (!HandBody)
	{
		UE_LOG(LogAedir, Log, TEXT("%s has no physical hand to take hold with: %s %s"), *Creature->GetName(), *HandBone.ToString(), HandBody ? TEXT("not simulating") : TEXT("has no body"));
		return false;
	}

	const float Scale = static_cast<float>(Creature->GetActorScale3D().X);
	// Without anything looked at, the hand feels in front of the chest, and then low in front of the feet for whoever lies there.
	FVector Center = AimedPoint ? *AimedPoint : Creature->GetActorTransform().TransformPositionNoScale(FVector(BodyGrabForwardCm, 0.f, BodyGrabHeightCm) * Scale);
	FCollisionObjectQueryParams Objects;
	Objects.AddObjectTypesToQuery(ECC_PhysicsBody);
	Objects.AddObjectTypesToQuery(ECC_Pawn);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirBodyGrab), false, Creature);
	TArray<FOverlapResult> Overlaps;
	World->OverlapMultiByObjectType(Overlaps, Center, FQuat::Identity, Objects, FCollisionShape::MakeSphere((AimedPoint ? BodyGrabRadiusCm * 0.6f : BodyGrabRadiusCm) * Scale), Params);
	if (Overlaps.IsEmpty() && !AimedPoint)
	{
		Center = Creature->GetActorTransform().TransformPositionNoScale(FVector(BodyGrabForwardCm, 0.f, BodyGrabLowCm) * Scale);
		World->OverlapMultiByObjectType(Overlaps, Center, FQuat::Identity, Objects, FCollisionShape::MakeSphere(BodyGrabLowRadiusCm * Scale), Params);
	}
	if (Overlaps.IsEmpty() && !AimedPoint)
	{
		// Anything within a step and a bend of the body, the one nearest to where the eyes are turned first.
		Center = Creature->GetActorTransform().TransformPositionNoScale(FVector(BodyGrabWideForwardCm, 0.f, BodyGrabWideHeightCm) * Scale);
		World->OverlapMultiByObjectType(Overlaps, Center, FQuat::Identity, Objects, FCollisionShape::MakeSphere(BodyGrabWideRadiusCm * Scale), Params);
	}
	const FVector Eyes = Creature->GetPawnViewLocation();
	const FVector Look = (Creature->Controller ? Creature->GetControlRotation() : Creature->GetActorRotation()).Vector();

	// The nearest simulated part that is not an item: a body's bone, or a piece cut from one.
	UPrimitiveComponent* Best = nullptr;
	FName BestBone = NAME_None;
	FVector BestPoint = FVector::ZeroVector;
	double BestDistance = TNumericLimits<double>::Max();
	for (const FOverlapResult& Overlap : Overlaps)
	{
		UPrimitiveComponent* Component = Overlap.GetComponent();
		// A body's root may be held still by its pose while its limbs move freely, so a body counts by its bones.
		if (!Component || Component->GetOwner() == Creature || Cast<AAedirItemActor>(Component->GetOwner()) || (!Cast<USkeletalMeshComponent>(Component) && !Component->IsSimulatingPhysics()))
		{
			continue;
		}

		// A loose part or a prop is taken at the point of its surface nearest to the hand's way, not at its middle.
		FName Bone = NAME_None;
		FVector Point = Component->Bounds.Origin;
		FVector Surface;
		if (!Cast<USkeletalMeshComponent>(Component) && Component->GetClosestPointOnCollision(Center, Surface) >= 0.f)
		{
			Point = Surface;
		}
		if (USkeletalMeshComponent* Skeletal = Cast<USkeletalMeshComponent>(Component))
		{
			// The closest bone that has a body of its own, walking up from fingers and twist bones.
			Bone = Skeletal->FindClosestBone(Center);
			while (!Bone.IsNone() && !Skeletal->GetBodyInstance(Bone))
			{
				Bone = Skeletal->GetParentBone(Bone);
			}
			// A hand that comes near a living throat takes the throat before anything else.
			const FName Throat(TEXT("neck_01"));
			if (Cast<AAedirCreature>(Skeletal->GetOwner()) && Skeletal->GetBodyInstance(Throat) && FVector::Dist(Skeletal->GetBoneLocation(Throat), Center) < BodyGrabThroatCm * Scale)
			{
				Bone = Throat;
			}
			const FBodyInstance* Part = Bone.IsNone() ? nullptr : Skeletal->GetBodyInstance(Bone);
			// A living body's part may be carried by its pose just now rather than loose; it can be held all the same.
			const AAedirCreature* Living = Cast<AAedirCreature>(Skeletal->GetOwner());
			if (!Part || (!Part->IsInstanceSimulatingPhysics() && !(Living && !(Living->Stats && Living->Stats->IsDead()))))
			{
				continue;
			}
			Point = Skeletal->GetBoneLocation(Bone);
		}

		const double Off = 1.0 - FVector::DotProduct((Point - Eyes).GetSafeNormal(), Look);
		// Bodies and the parts cut from them come before props lying about.
		const bool bBodily = Cast<USkeletalMeshComponent>(Component) || Cast<AAedirCreature>(Component->GetOwner()) || Component->GetOwner()->GetClass() == AActor::StaticClass();
		const double Distance = FVector::DistSquared(Point, Center) * (1.0 + 4.0 * Off) * (bBodily ? 1.0 : 4.0);
		if (Distance < BestDistance)
		{
			BestDistance = Distance;
			Best = Component;
			BestBone = Bone;
			BestPoint = Point;
		}
	}
	if (!Best)
	{
		UE_LOG(LogAedir, Log, TEXT("%s found no body to take hold of among %d nearby"), *Creature->GetName(), Overlaps.Num());
		return false;
	}

	// The hand reaches for it first; it closes only when it gets there.
	const FTransform PartWorld = BestBone.IsNone() ? Best->GetComponentTransform() : Cast<USkeletalMeshComponent>(Best)->GetBoneTransform(Cast<USkeletalMeshComponent>(Best)->GetBoneIndex(BestBone));
	FAedirBodyGrab& Grab = BodyGrabs[static_cast<int32>(Hand)];
	Grab = FAedirBodyGrab();
	Grab.Target = Best;
	Grab.Bone = BestBone;
	Grab.LocalPoint = PartWorld.InverseTransformPosition(BestPoint);
	Grab.bReaching = true;
	UE_LOG(LogAedir, Log, TEXT("%s reaches for %s %s"), *Creature->GetName(), *GetNameSafe(Best->GetOwner()), *BestBone.ToString());
	return true;
}

void UAedirInteractionComponent::CloseHandOnBody(EAedirHand Hand)
{
	AAedirCreature* Creature = GetCreature();
	USkeletalMeshComponent* Own = Creature ? Creature->GetMesh() : nullptr;
	FAedirBodyGrab& Grab = BodyGrabs[static_cast<int32>(Hand)];
	UPrimitiveComponent* Target = Grab.Target.Get();
	FVector Point;
	if (!Own || !Target || !GetBodyGrabPoint(Hand, Point))
	{
		ReleaseBodyGrab(Hand);
		return;
	}

	const FName HandBone = Hand == EAedirHand::Left ? LeftHandBone : RightHandBone;
	UPhysicsConstraintComponent* Joint = NewObject<UPhysicsConstraintComponent>(Creature);
	Joint->SetWorldLocation(Point);
	Joint->SetDisableCollision(true);
	Joint->SetLinearXLimit(LCM_Free, 0.f);
	Joint->SetLinearYLimit(LCM_Free, 0.f);
	Joint->SetLinearZLimit(LCM_Free, 0.f);
	Joint->SetAngularSwing1Limit(ACM_Free, 0.f);
	Joint->SetAngularSwing2Limit(ACM_Free, 0.f);
	Joint->SetAngularTwistLimit(ACM_Free, 0.f);
	Joint->SetLinearPositionDrive(true, true, true);
	Joint->SetLinearVelocityDrive(true, true, true);
	Joint->RegisterComponent();
	Joint->SetConstrainedComponents(Own, HandBone, Target, Grab.Bone);
	// The hand's own frame is its palm, the part's is where it was taken hold of.
	Joint->SetConstraintReferencePosition(EConstraintFrame::Frame1, FVector::ZeroVector);
	Joint->SetConstraintReferencePosition(EConstraintFrame::Frame2, Grab.LocalPoint);
	Joint->SetLinearPositionTarget(FVector::ZeroVector);
	Joint->SetLinearVelocityTarget(FVector::ZeroVector);
	// In newtons, whatever the part weighs.
	Joint->SetLinearDriveAccelerationMode(false);
	Joint->SetLinearDriveParams(BodyGrabHandStiffness, BodyGrabHandDamping, 0.f);

	if (GetHeldDoor(Hand))
	{
		// A door hangs on its own hinge: the arm only pushes and pulls it.
		Grab.Joint = Joint;
		Grab.bReaching = false;
		Grab.TearSeconds = 0.f;
		UE_LOG(LogAedir, Log, TEXT("[Door] %s's %s hand takes the handle of %s, the wrist %.1f cm off its place."), *Creature->GetName(), Hand == EAedirHand::Left ? TEXT("left") : TEXT("right"), *Target->GetOwner()->GetName(), FVector::Dist(Point, Own->GetBoneLocation(HandBone)));
		return;
	}

	// The arm as a whole carries it: a joint from the holder's own body to where the part was taken hold of, pulled to where
	// the hand would have it.
	UCapsuleComponent* Capsule = Creature->GetCapsuleComponent();
	UPhysicsConstraintComponent* Carry = NewObject<UPhysicsConstraintComponent>(Creature);
	Carry->SetupAttachment(Capsule);
	Carry->SetDisableCollision(true);
	Carry->SetLinearXLimit(LCM_Free, 0.f);
	Carry->SetLinearYLimit(LCM_Free, 0.f);
	Carry->SetLinearZLimit(LCM_Free, 0.f);
	Carry->SetAngularSwing1Limit(ACM_Free, 0.f);
	Carry->SetAngularSwing2Limit(ACM_Free, 0.f);
	Carry->SetAngularTwistLimit(ACM_Free, 0.f);
	Carry->SetLinearPositionDrive(true, true, true);
	Carry->SetLinearVelocityDrive(true, true, true);
	Carry->RegisterComponent();
	Carry->SetConstrainedComponents(Capsule, NAME_None, Target, Grab.Bone);
	Carry->ConstraintInstance.SetRefFrame(EConstraintFrame::Frame1, FTransform::Identity);
	Carry->ConstraintInstance.SetRefFrame(EConstraintFrame::Frame2, FTransform(Grab.LocalPoint));
	Carry->SetLinearDriveAccelerationMode(false);
	Carry->SetLinearVelocityTarget(FVector::ZeroVector);
	Grab.Carry = Carry;
	Grab.Where = Creature->GetActorTransform().InverseTransformPositionNoScale(Point);
	{
		const bool bLeft = Hand == EAedirHand::Left;
		const FVector Shoulder = Own->GetBoneLocation(bLeft ? TEXT("upperarm_l") : TEXT("upperarm_r"));
		const FVector Elbow = Own->GetBoneLocation(bLeft ? TEXT("lowerarm_l") : TEXT("lowerarm_r"));
		Grab.BeyondReachCm = FMath::Clamp(static_cast<float>(FVector::Dist(Shoulder, Point) - FVector::Dist(Shoulder, Elbow) - FVector::Dist(Elbow, Own->GetBoneLocation(HandBone))), 0.f, BodyGrabCloseCm);
	}
	Grab.LagCm = 0.f;
	Grab.bLifting = false;
	Grab.LiftSeconds = 0.f;
	Grab.Joint = Joint;
	Grab.bReaching = false;
	Grab.TearSeconds = 0.f;
	UE_LOG(LogAedir, Log, TEXT("%s took hold of %s %s"), *Creature->GetName(), *GetNameSafe(Target->GetOwner()), *Grab.Bone.ToString());
}

void UAedirInteractionComponent::ReleaseBodyGrab(EAedirHand Hand)
{
	FAedirBodyGrab& Grab = BodyGrabs[static_cast<int32>(Hand)];
	if (AAedirDoor* Door = HeldDoors[static_cast<int32>(Hand)].Get())
	{
		if (Grab.Joint.IsValid())
		{
			UE_LOG(LogAedir, Log, TEXT("[Door] %s's %s hand lets go of %s at %.0f deg."), *GetNameSafe(GetOwner()), Hand == EAedirHand::Left ? TEXT("left") : TEXT("right"), *Door->GetName(), Door->GetOpenDegrees());
			Door->LetGoOfHandle();
		}
	}
	HeldDoors[static_cast<int32>(Hand)].Reset();
	if (const USkeletalMeshComponent* Let = Grab.Joint.IsValid() ? Cast<USkeletalMeshComponent>(Grab.Target.Get()) : nullptr)
	{
		UE_LOG(LogAedir, Log, TEXT("[Carry] %s lets go of %s by the %s, its middle going %s"), *GetNameSafe(GetOwner()), *GetNameSafe(Let->GetOwner()), *Grab.Bone.ToString(), *Let->GetPhysicsLinearVelocity(TEXT("pelvis")).ToCompactString());
	}
	for (UPhysicsConstraintComponent* Joint : { Grab.Joint.Get(), Grab.Carry.Get() })
	{
		if (Joint)
		{
			Joint->BreakConstraint();
			Joint->DestroyComponent();
		}
	}
	Grab = FAedirBodyGrab();
}

AAedirDoor* UAedirInteractionComponent::GetHeldDoor(EAedirHand Hand) const
{
	const int32 Index = static_cast<int32>(Hand);
	AAedirDoor* Door = HeldDoors[Index].Get();
	return Door && BodyGrabs[Index].Target.Get() == Door->GetLeaf() ? Door : nullptr;
}

AActor* UAedirInteractionComponent::GetLookedAtActor() const
{
	AAedirItemActor* Item = GetHighlightedItem();
	AAedirDoor* Door = FindLookedAtDoor(Item);
	return Door ? static_cast<AActor*>(Door) : Item;
}

AAedirDoor* UAedirInteractionComponent::FindLookedAtDoor(const AAedirItemActor* Instead) const
{
	const AAedirCreature* Creature = GetCreature();
	AAedirDoor* Door = Creature && AAedirDoor::IsByHand() ? AAedirDoor::FindUsable(Creature) : nullptr;
	if (!Door || Door->IsHandOn() || GetHeldDoor(EAedirHand::Left) == Door || GetHeldDoor(EAedirHand::Right) == Door)
	{
		return nullptr;
	}
	// As far off as an item may lie, and looked at as an item is.
	const FVector Handle = Door->GetGripWorld(Door->GetFace(Creature->GetActorLocation()));
	const float Range = PickupRange * (Creature->Stats ? FMath::Max(Creature->Stats->GetStrengthGrowth(), 0.1f) : 1.f);
	if (FVector::Dist(Creature->GetActorLocation(), Handle) > Range)
	{
		return nullptr;
	}
	const FVector Eyes = Creature->GetPawnViewLocation();
	const FVector Aim = (Creature->Controller ? Creature->GetControlRotation() : Creature->GetActorRotation()).Vector();
	const double Straight = FVector::DotProduct(Aim, (Handle - Eyes).GetSafeNormal());
	// Right before the door the handle lies far down and aside, though the door is all there is to be seen.
	const bool bNearlyAt = Straight > 0.0 && FMath::PointDistToLine(Handle, Aim, Eyes) <= DoorLookMissCm;
	return (Straight >= DoorLookCos || bNearlyAt) && (!Instead || Straight >= FVector::DotProduct(Aim, (Instead->GetBoundsCenterWorld() - Eyes).GetSafeNormal())) ? Door : nullptr;
}

bool UAedirInteractionComponent::TryGrabDoor(EAedirHand Hand, AAedirDoor* Door)
{
	const AAedirCreature* Creature = GetCreature();
	const FName HandBone = Hand == EAedirHand::Left ? LeftHandBone : RightHandBone;
	if (!Door || !Creature || !Creature->GetMesh() || !Creature->GetMesh()->GetBodyInstance(HandBone) || !IsAuthoritative() || IsGrabbingBody(Hand))
	{
		return false;
	}
	const int32 Index = static_cast<int32>(Hand);
	HeldDoors[Index] = Door;
	DoorMouseGoing[Index] = FVector2D::ZeroVector;
	DoorMouseOwed[Index] = FVector2D::ZeroVector;
	HeldDoorFace[Index] = Door->GetFace(Creature->GetActorLocation());
	FAedirBodyGrab& Grab = BodyGrabs[Index];
	Grab = FAedirBodyGrab();
	Grab.Target = Door->GetLeaf();
	Grab.LocalPoint = Door->GetGripLocal(HeldDoorFace[Index]);
	Grab.bReaching = true;
	UE_LOG(LogAedir, Log, TEXT("[Door] %s's %s hand reaches for the handle of %s."), *Creature->GetName(), Hand == EAedirHand::Left ? TEXT("left") : TEXT("right"), *Door->GetName());
	return true;
}

void UAedirInteractionComponent::StepUpToDoor(EAedirHand Hand, const AAedirDoor* Door, const FVector& Point) const
{
	AAedirCreature* Creature = GetCreature();
	const USkeletalMeshComponent* Own = Creature->GetMesh();
	const UCharacterMovementComponent* Movement = Creature->GetCharacterMovement();
	const bool bLeft = Hand == EAedirHand::Left;
	const FVector Shoulder = Own->GetBoneLocation(bLeft ? TEXT("upperarm_l") : TEXT("upperarm_r"));
	const FVector Elbow = Own->GetBoneLocation(bLeft ? TEXT("lowerarm_l") : TEXT("lowerarm_r"));
	const double ArmCm = FVector::Dist(Shoulder, Elbow) + FVector::Dist(Elbow, Own->GetBoneLocation(bLeft ? LeftHandBone : RightHandBone));
	const float Face = HeldDoorFace[static_cast<int32>(Hand)];
	const float Room = Door->GetOutCm(Shoulder, Face);
	if (Room < DoorReachRoomCm && Movement && Movement->IsMovingOnGround() && Creature->GetPendingMovementInputVector().IsNearlyZero())
	{
		// Nose to the door: back from it first.
		Creature->AddMovementInput(Door->GetOpeningWay(Point) * Face, DoorStepShare);
		return;
	}
	const FVector To = Point - Shoulder;
	const double Level = FMath::Sqrt(FMath::Max(FMath::Square(ArmCm * DoorStepToArmShare) - FMath::Square(To.Z), FMath::Square(ArmCm * 0.3)));
	const double Short = To.Size2D() - Level;
	if (Movement && Movement->IsMovingOnGround() && Short > 0.0 && Creature->GetPendingMovementInputVector().IsNearlyZero())
	{
		// Slower over the last few centimetres, so it stops there rather than walking into the door.
		Creature->AddMovementInput(To.GetSafeNormal2D(), DoorStepShare * FMath::Clamp(static_cast<float>(Short) / 12.f, 0.25f, 1.f));
	}
}

void UAedirInteractionComponent::UpdateDoorHold(EAedirHand Hand, AAedirDoor* Door, const FVector& Point, const FVector& HandWorld, float DeltaTime)
{
	const AAedirCreature* Creature = GetCreature();
	const USkeletalMeshComponent* Own = Creature->GetMesh();
	UCharacterMovementComponent* Movement = Creature->GetCharacterMovement();
	const int32 Index = static_cast<int32>(Hand);
	const bool bLeft = Hand == EAedirHand::Left;
	FAedirBodyGrab& Grab = BodyGrabs[Index];
	if (Creature->Balance)
	{
		Creature->Balance->LetArmThrough(Index, 0.5f);
	}
	const FVector Shoulder = Own->GetBoneLocation(bLeft ? TEXT("upperarm_l") : TEXT("upperarm_r"));
	const FVector Elbow = Own->GetBoneLocation(bLeft ? TEXT("lowerarm_l") : TEXT("lowerarm_r"));
	const float ArmCm = static_cast<float>(FVector::Dist(Shoulder, Elbow) + FVector::Dist(Elbow, HandWorld));
	const float Beyond = static_cast<float>(FVector::Dist(Shoulder, Point)) - ArmCm;
	const float RoundEdge = -Door->GetOutCm(Shoulder, HeldDoorFace[Index]);
	Grab.TearSeconds = Beyond > DoorBreakCm ? Grab.TearSeconds + DeltaTime : 0.f;
	if (Grab.TearSeconds >= DoorBreakSeconds || RoundEdge > DoorRoundEdgeCm)
	{
		UE_LOG(LogAedir, Log, TEXT("[Door] %s loses the handle: %.0f cm beyond the arm, %.0f cm round the edge."), *Creature->GetName(), Beyond, RoundEdge);
		ReleaseBodyGrab(Hand);
		return;
	}

	// The body's own going, or what the walking keys would have of it while the door holds it up. A step it takes only to come
	// after its hand moves the door no further.
	const bool bKeys = !Creature->GetPendingMovementInputVector().IsNearlyZero() || !(Creature->GetLastMovementInputVector() - DoorStepGiven).IsNearlyZero(0.05);
	DoorStepLeft = bKeys ? 0.f : FMath::Max(DoorStepLeft - DeltaTime, 0.f);
	DoorStepGiven = FVector::ZeroVector;
	const bool bStepping = DoorStepLeft > 0.f;
	FVector Going = Movement && !bStepping ? FVector(Movement->Velocity.X, Movement->Velocity.Y, 0.0) : FVector::ZeroVector;
	const FVector Wish = Movement && !bStepping ? Movement->GetCurrentAcceleration().GetSafeNormal2D() : FVector::ZeroVector;
	if (!Wish.IsNearlyZero())
	{
		Going += Wish * FMath::Max(DoorPushLeastCm - FVector::DotProduct(Going, Wish), 0.0);
	}
	// Its button down, the hand goes where the mouse takes it: ahead and back, right and left of the body.
	const UAedirFistArms* Fists = Creature->IsPlayerControlled() ? Creature->FindComponentByClass<UAedirFistArms>() : nullptr;
	FVector2D MouseGoing = FVector2D::ZeroVector;
	const bool bByMouse = Fists && Fists->IsHeld(Hand);
	if (bByMouse && DeltaTime > UE_SMALL_NUMBER)
	{
		// What the handle has gone of the mouse's way is taken off it; the rest is still to go.
		FVector2D& Owed = DoorMouseOwed[Index];
		const FVector Gone = Door->GetLeaf()->GetPhysicsLinearVelocityAtPoint(Point) * DeltaTime;
		const FVector2D Went(FVector::DotProduct(Gone, Creature->GetActorRightVector()), FVector::DotProduct(Gone, Creature->GetActorForwardVector()));
		const double Along = FMath::Clamp(FVector2D::DotProduct(Went, Owed.GetSafeNormal()), 0.0, Owed.Size());
		const bool bStuck = Went.Size() < 4.0 * DeltaTime;
		Owed = (Owed - Owed.GetSafeNormal() * Along) * (bStuck ? FMath::Exp(-DeltaTime / DoorMouseForgetSeconds) : 1.f) + DoorMouse * DoorMouseCm;
		Owed = Owed.GetSafeNormal() * FMath::Min(Owed.Size(), static_cast<double>(DoorMouseOwedMostCm));
		MouseGoing = Owed / FMath::Max(0.15f, DeltaTime);
		MouseGoing = MouseGoing.GetSafeNormal() * FMath::Min(MouseGoing.Size(), static_cast<double>(DoorMouseMostCm));
	}
	else
	{
		DoorMouseOwed[Index] = FVector2D::ZeroVector;
	}
	DoorMouseGoing[Index] += (MouseGoing - DoorMouseGoing[Index]) * (1.f - FMath::Exp(-DeltaTime / 0.08f));
	Going += Creature->GetActorRightVector() * DoorMouseGoing[Index].X + Creature->GetActorForwardVector() * DoorMouseGoing[Index].Y;
	const FVector Way = Door->GetOpeningWay(Point);
	double Speed = FVector::DotProduct(Going, Way);
	// The arm neither folds up nor stretches without end: near either end of its way the handle goes along with the body.
	const FVector ToShoulder = Shoulder - Point;
	const double Level = FMath::Sqrt(FMath::Max(FMath::Square(static_cast<double>(ArmCm)) - FMath::Square(ToShoulder.Z), FMath::Square(ArmCm * 0.3)));
	// Standing still, a straight arm is no pull: the door does not creep.
	const double Over = FMath::Max(ToShoulder.Size2D() - Level * (Going.Size2D() > 5.0 ? DoorArmShareMinMax.Y : 1.02), 0.0);
	const double Under = FMath::Max(Level * DoorArmShareMinMax.X - ToShoulder.Size2D(), 0.0);
	const FVector Back = ToShoulder.GetSafeNormal2D();
	double Reel = Over - Under;
	if (bByMouse && !bKeys && (Over > 0.0 || Under > 0.0) && Movement && Movement->IsMovingOnGround())
	{
		// Led by the mouse, the hand goes on and the body steps after it; only at the arm's full length does it hold the door back.
		DoorStepGiven = Back * ((Over > 0.0 ? -1.0 : 1.0) * DoorStepShare * FMath::Clamp(FMath::Max(Over, Under) / 6.0, 0.25, 1.0));
		DoorStepLeft = 0.25f;
		GetCreature()->AddMovementInput(DoorStepGiven);
		Reel = FMath::Max(ToShoulder.Size2D() - Level, 0.0);
	}
	Speed += Reel * DoorArmPerSecond * FVector::DotProduct(Back, Way);
	const float Strength = Creature->Stats ? Creature->Stats->Strength : 10.f;
	const float Breath = FMath::Lerp(BodyForceTiredShare, 1.f, Creature->Stats ? Creature->Stats->GetStaminaFraction() : 1.f);
	Door->PullByHand(static_cast<float>(Speed), (DoorHandForceN + Strength * DoorHandForcePerStrengthN) * Breath, DoorFollowSeconds);

	// At the arm's length the door holds the body back a little, the same at any frame rate; it never holds it fast.
	if (Movement && Over > 0.0)
	{
		const double Leaving = FVector::DotProduct(Movement->Velocity, Back);
		const float Hold = DoorHoldBackShare * FMath::Clamp(static_cast<float>(Over) / FMath::Max(DoorBreakCm, 1.f), 0.f, 1.f);
		Movement->Velocity -= Back * (FMath::Max(Leaving, 0.0) * (1.f - FMath::Pow(1.f - Hold, DeltaTime * 60.f)));
	}

	Grab.NextLog -= DeltaTime;
	if (CVarAedirDoorLog.GetValueOnGameThread() != 0 && Grab.NextLog <= 0.f)
	{
		Grab.NextLog = 0.25f;
		UE_LOG(LogAedir, Log, TEXT("[DoorHold] %s hand, door at %.0f deg, body going %.0f cm/s, handle asked for %.0f cm/s, wrist %.1f cm off its place, %.0f cm beyond the arm, %.0f cm round the edge, elbow %.0f deg."), bLeft ? TEXT("left") : TEXT("right"), Door->GetOpenDegrees(),
			Movement ? Movement->Velocity.Size2D() : 0.0, Speed, FVector::Dist(Point, HandWorld), Beyond, RoundEdge, FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct((Shoulder - Elbow).GetSafeNormal(), (HandWorld - Elbow).GetSafeNormal()), -1.0, 1.0))));
	}
}

bool UAedirInteractionComponent::GetBodyGrabPoint(EAedirHand Hand, FVector& OutWorld) const
{
	const FAedirBodyGrab& Grab = BodyGrabs[static_cast<int32>(Hand)];
	const UPrimitiveComponent* Target = Grab.Target.Get();
	if ((!Grab.Joint.IsValid() && !Grab.bReaching) || !Target)
	{
		return false;
	}
	const USkeletalMeshComponent* Skeletal = Cast<USkeletalMeshComponent>(Target);
	const FTransform PartWorld = Skeletal && !Grab.Bone.IsNone() ? Skeletal->GetBoneTransform(Skeletal->GetBoneIndex(Grab.Bone)) : Target->GetComponentTransform();
	OutWorld = PartWorld.TransformPosition(Grab.LocalPoint);
	return true;
}

void UAedirInteractionComponent::UpdateBodyGrabs(float DeltaTime)
{
	const AAedirCreature* Creature = GetCreature();
	const USkeletalMeshComponent* Own = Creature ? Creature->GetMesh() : nullptr;
	const float Strength = Creature && Creature->Stats ? Creature->Stats->Strength : 10.f;
	const float StaminaShare = Creature && Creature->Stats ? Creature->Stats->GetStaminaFraction() : 1.f;
	for (int32 Index = 0; Index < 2; ++Index)
	{
		FAedirBodyGrab& Grab = BodyGrabs[Index];
		if (!Grab.Joint.IsValid() && !Grab.bReaching)
		{
			continue;
		}

		const EAedirHand Hand = static_cast<EAedirHand>(Index);
		FVector Point;
		if (!Own || !GetBodyGrabPoint(Hand, Point) || GetHeldItem(Hand))
		{
			ReleaseBodyGrab(Hand);
			continue;
		}

		const FVector HandWorld = Own->GetBoneLocation(Hand == EAedirHand::Left ? LeftHandBone : RightHandBone);
		const float Gap = static_cast<float>(FVector::Dist(Point, HandWorld));

		AAedirDoor* Door = GetHeldDoor(Hand);
		// Knocked off balance, down or out, the hand loses the door.
		if (Door && ((Creature->Stats && (Creature->Stats->IsDead() || Creature->Stats->IsDying() || Creature->Stats->IsKnockedOut()))
			|| (Creature->Balance && (Creature->Balance->IsRagdoll() || Creature->Balance->IsGettingUp() || Creature->Balance->IsStaggering()))))
		{
			ReleaseBodyGrab(Hand);
			continue;
		}

		// Still on its way: it closes on the part when it touches it, and gives up when it cannot get there.
		if (Grab.bReaching)
		{
			Grab.ReachSeconds += DeltaTime;
			if (Door)
			{
				StepUpToDoor(Hand, Door, Point);
			}
			if (Gap <= (Door ? DoorHandCloseCm : BodyGrabCloseCm))
			{
				if (Door)
				{
					// The latch is up before the hand is joined to the leaf.
					Door->TakeHandle();
				}
				CloseHandOnBody(Hand);
			}
			else if (Grab.ReachSeconds >= (Door ? DoorReachSeconds : BodyGrabReachSeconds))
			{
				UE_LOG(LogAedir, Log, TEXT("%s's hand does not get to %s, %.0f cm short"), *Creature->GetName(), Door ? *Door->GetName() : *Grab.Bone.ToString(), Gap);
				ReleaseBodyGrab(Hand);
			}
			continue;
		}
		if (Door)
		{
			UpdateDoorHold(Hand, Door, Point, HandWorld, DeltaTime);
			continue;
		}

		if (Creature->Balance)
		{
			Creature->Balance->LetArmThrough(Index, 0.5f);
			// What lies is taken up over the holder's own feet and held close before the chest.
			if (!IsStandingHeld(Grab))
			{
				Creature->Balance->LetBodyThrough(BodyThroughSeconds);
			}
		}
		// The arm pulls as hard as a body of that strength can, and no harder: a cut-off hand comes up with it, a dead man is
		// dragged along the ground, and with the hand's button held it strains to lift whoever it holds.
		const FVector Place = UpdateBodyCarryPlace(Hand, Point, DeltaTime);
		const float Breath = FMath::Lerp(BodyForceTiredShare, 1.f, StaminaShare);
		// Held out at the arm's length, and raised over the shoulder, the arms bear the less: the weight hangs from a lever.
		float Lever = 1.f;
		{
			const FVector Shoulder = Own->GetBoneLocation(Hand == EAedirHand::Left ? TEXT("upperarm_l") : TEXT("upperarm_r"));
			const FVector Elbow = Own->GetBoneLocation(Hand == EAedirHand::Left ? TEXT("lowerarm_l") : TEXT("lowerarm_r"));
			const float Arm = FMath::Max(static_cast<float>(FVector::Dist(Shoulder, Elbow) + FVector::Dist(Elbow, HandWorld)), 1.f);
			const float Up = FMath::Clamp(static_cast<float>(Place.Z - Shoulder.Z) / Arm, 0.f, 1.f);
			const float Out = FMath::Clamp(static_cast<float>(FVector::Dist2D(Place, Shoulder)) / Arm, 0.f, 1.f);
			Lever = FMath::Lerp(1.f, LiftOverheadShare, Up) * FMath::Lerp(1.f, LiftHeldOutShare, FMath::Square(Out));
		}
		const float MostN = (Grab.bLifting ? (BodyLiftForceN + Strength * BodyLiftForcePerStrengthN) * Lever : BodyHoldForceN + Strength * BodyHoldForcePerStrengthN) * Breath;
		const FVector Lag = Place - Point;
		Grab.LagCm = static_cast<float>(Lag.Size());
		Grab.WhereWorld = Place;
		const float Stiffness = MostN * 100.f / FMath::Max(BodyHoldFullCm, 1.f);
		Grab.PullN = MostN * FMath::Min(Grab.LagCm / FMath::Max(BodyHoldFullCm, 1.f), 1.f);
		if (UPhysicsConstraintComponent* Carry = Grab.Carry.Get())
		{
			const FTransform Frame = Creature->GetCapsuleComponent()->GetComponentTransform();
			// Somebody on their feet is held by it. A body lying, hanging or dead, and a piece of one, is carried by the arm's own
			// pull, its whole weight at once: the joint alone, strong enough to bear that, would throw it about.
			const bool bStands = IsStandingHeld(Grab);
			const float Hold = bStands ? Stiffness : 0.f;
			Carry->SetLinearPositionDrive(bStands, bStands, bStands);
			Carry->SetLinearVelocityDrive(bStands, bStands, bStands);
			Carry->SetLinearDriveParams(Hold, Hold * BodyHoldDampingShare, 0.f);
			Carry->SetLinearPositionTarget(Frame.InverseTransformPositionNoScale(Point + Lag.GetClampedToMaxSize(BodyHoldFullCm)));
			Grab.BorneKilos = 0.f;
			if (!bStands)
			{
				Grab.PullN = PullBody(Grab, Point, Lag, MostN, Grab.BorneKilos);
				KeepHeldOutOfHolder(Grab);
			}
		}
		if (Grab.bLifting && Creature->Stats && Grab.PullN > 0.f)
		{
			Creature->Stats->ConsumeStamina(FMath::Min(BodyLiftStaminaPerSecond * Grab.PullN / FMath::Max(MostN, 1.f) * DeltaTime, Creature->Stats->GetStamina()));
		}
		static const IConsoleVariable* CarryLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitLog"));
		Grab.NextLog -= DeltaTime;
		if (CarryLog && CarryLog->GetInt() != 0 && Grab.NextLog <= 0.f)
		{
			Grab.NextLog = 0.25f;
			const USkeletalMeshComponent* HeldMesh = Cast<USkeletalMeshComponent>(Grab.Target.Get());
			const FVector Feet = Creature->GetActorLocation() - FVector(0.f, 0.f, Creature->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
			double Lowest = UE_BIG_NUMBER;
			FName LowestPart = NAME_None;
			double Rising = 0.0;
			double Kilos = 0.0;
			for (const FBodyInstance* Body : HeldMesh ? HeldMesh->Bodies : TArray<FBodyInstance*>())
			{
				if (Body && Body->IsInstanceSimulatingPhysics())
				{
					Rising += Body->GetUnrealWorldVelocity().Z * Body->GetBodyMass();
					Kilos += Body->GetBodyMass();
					if (Body->GetBodyBounds().Min.Z < Lowest)
					{
						Lowest = Body->GetBodyBounds().Min.Z;
						LowestPart = Body->BodySetup->BoneName;
					}
				}
			}
			FVector BodyAt = FVector::ZeroVector;
			FVector BodyGoing = FVector::ZeroVector;
			for (const FBodyInstance* Body : HeldMesh ? HeldMesh->Bodies : TArray<FBodyInstance*>())
			{
				if (Body && Body->IsInstanceSimulatingPhysics() && Kilos > 0.0)
				{
					BodyAt += Body->GetCOMPosition() * (Body->GetBodyMass() / Kilos);
					BodyGoing += Body->GetUnrealWorldVelocity() * (Body->GetBodyMass() / Kilos);
				}
			}
			const FVector BodyIn = Creature->GetActorTransform().InverseTransformPositionNoScale(BodyAt);
			const FVector PointIn = Creature->GetActorTransform().InverseTransformPositionNoScale(Point);
			UE_LOG(LogAedir, Log, TEXT("[Lift] aim %.2f %.2f, the place %.0f deg to the right and %.0f cm up, the held part %.0f deg and %.0f cm, the body's middle %.0f deg, %.0f cm ahead of and %.0f cm over the feet, going %.0f cm/s (%.0f up), the holder's view %.0f"), LiftAim.X, LiftAim.Y,
				FMath::RadiansToDegrees(FMath::Atan2(Grab.Where.Y, Grab.Where.X)), Place.Z - Feet.Z, FMath::RadiansToDegrees(FMath::Atan2(PointIn.Y, PointIn.X)), Point.Z - Feet.Z,
				FMath::RadiansToDegrees(FMath::Atan2(BodyIn.Y, BodyIn.X)), BodyIn.Size2D(), BodyAt.Z - Feet.Z, BodyGoing.Size(), BodyGoing.Z, Creature->GetControlRotation().Yaw);
			UE_LOG(LogAedir, Log, TEXT("[Carry] %s's lowest part %s is %.0f cm up, its %.0f kg rise at %.0f cm/s"), *GetNameSafe(Grab.Target->GetOwner()), *LowestPart.ToString(), Lowest - Feet.Z, Kilos, Kilos > 0.0 ? Rising / Kilos : 0.0);
			UE_LOG(LogAedir, Log, TEXT("[Carry] %s's %s hand has %s %s %.0f cm up, %.0f cm behind where it would (%.0f up), lifting %d, pulls %.0f of %.0f N, the hand %.0f cm off it, its hips %.0f cm up, head %.0f, feet %.0f and %.0f, breath %.0f%%"), *Creature->GetName(), Index == 0 ? TEXT("left") : TEXT("right"),
				*GetNameSafe(Grab.Target->GetOwner()), *Grab.Bone.ToString(), Point.Z - Feet.Z, Grab.LagCm, Lag.Z, Grab.bLifting ? 1 : 0, Grab.PullN, MostN, Gap,
				HeldMesh ? HeldMesh->GetBoneLocation(TEXT("pelvis")).Z - Feet.Z : 0.0, HeldMesh ? HeldMesh->GetBoneLocation(TEXT("head")).Z - Feet.Z : 0.0,
				HeldMesh ? HeldMesh->GetBoneLocation(TEXT("foot_l")).Z - Feet.Z : 0.0, HeldMesh ? HeldMesh->GetBoneLocation(TEXT("foot_r")).Z - Feet.Z : 0.0, StaminaShare * 100.f);
		}

		// What is held holds back: walking away from it, the body only gets as far as the arm can drag it.
		if (UCharacterMovementComponent* Movement = Creature->GetCharacterMovement(); Movement && Grab.LagCm > BodyGrabDragFromCm)
		{
			const FVector Away = Lag.GetSafeNormal2D();
			const double Outward = FVector::DotProduct(Movement->Velocity, Away);
			if (Outward > 0.0)
			{
				const float Hold = FMath::Clamp((Grab.LagCm - BodyGrabDragFromCm) / (BodyGrabDragFullCm - BodyGrabDragFromCm), 0.f, 1.f);
				Movement->Velocity -= Away * (Outward * Hold);
			}
		}
		// A living body standing on its feet is not dragged by its limbs alone: the pull reaches its whole body, which gives
		// a little, the more the stronger the hand and the lighter the body, and is thrown off balance by it.
		AAedirCreature* Held = Cast<AAedirCreature>(Grab.Target.IsValid() ? Grab.Target->GetOwner() : nullptr);
		if (Held && Held != Creature && Held->Stats && !Held->Stats->IsDead() && Held->Balance && !Held->Balance->IsRagdoll())
		{
			// Held, a living body is held back: going away from the hand it gets only as far as it outmatches the arm, by
			// strength against strength and the holder's breath.
			const float HeldStrengthNow = FMath::Max(Held->Stats->Strength, 1.f);
			const float Hold = FMath::Clamp(Strength / (Strength + HeldStrengthNow), 0.1f, 0.9f) * FMath::Lerp(0.5f, 1.f, StaminaShare);
			if (UCharacterMovementComponent* HeldMove = Held->GetCharacterMovement())
			{
				const FVector FromHand = (Point - HandWorld).GetSafeNormal2D();
				const FVector Off = FromHand.IsNearlyZero() ? (Held->GetActorLocation() - Creature->GetActorLocation()).GetSafeNormal2D() : FromHand;
				const double Leaving = FVector::DotProduct(HeldMove->Velocity, Off);
				if (Leaving > 0.0)
				{
					HeldMove->Velocity -= Off * (Leaving * Hold * BodyGrabHoldBackShare);
				}
				// Drawn after the hand: held further from where the hand would have it than the arm gives, the body is pulled
				// along, as fast as the hand outmatches it, and its balance with it.
				const FVector Toward = Lag.GetSafeNormal2D();
				const float Want = FMath::Clamp((Grab.LagCm - BodyGrabDragFromCm) * BodyPullGain, 0.f, BodyPullSpeedCm) * Hold;
				const double Coming = FVector::DotProduct(HeldMove->Velocity, Toward);
				if (!Toward.IsNearlyZero() && Want > Coming && HeldMove->IsMovingOnGround())
				{
					const float DeltaTime = GetWorld() ? GetWorld()->GetDeltaSeconds() : 0.f;
					HeldMove->Velocity += Toward * ((Want - Coming) * FMath::Clamp(DeltaTime * 10.f, 0.f, 1.f));
					Held->Balance->ApplyBalanceImpact(Toward, BodyPullBalancePerSecond * DeltaTime * (Want / FMath::Max(BodyPullSpeedCm, 1.f)));
				}
				static const IConsoleVariable* HoldLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitLog"));
				if (HoldLog && HoldLog->GetInt() != 0 && GFrameCounter % 15 == 0)
				{
					UE_LOG(LogAedir, Log, TEXT("[Hold] %s holds %s by the %s (%.0f%% of the struggle): it was going away at %.0f cm/s, held back by %.0f"), *Creature->GetName(), *Held->GetName(), *Grab.Bone.ToString(), Hold * 100.f,
						FMath::Max(Leaving, 0.0), FMath::Max(Leaving, 0.0) * Hold * BodyGrabHoldBackShare);
				}
			}
			// An arm or a hand held cannot strike freely: its fist is kept near the holding hand and thrown the slower.
			const FString HeldBone = Grab.Bone.ToString();
			const bool bArm = HeldBone.StartsWith(TEXT("hand")) || HeldBone.StartsWith(TEXT("lowerarm")) || HeldBone.StartsWith(TEXT("upperarm"))
				|| HeldBone.StartsWith(TEXT("thumb")) || HeldBone.StartsWith(TEXT("index")) || HeldBone.StartsWith(TEXT("middle")) || HeldBone.StartsWith(TEXT("ring")) || HeldBone.StartsWith(TEXT("pinky"));
			if (bArm)
			{
				if (UAedirFistArms* HeldArms = Held->FindComponentByClass<UAedirFistArms>())
				{
					// Held by the hand the fist is held all but still; by the upper arm, less.
					const float ByPart = HeldBone.StartsWith(TEXT("upperarm")) ? 0.5f : HeldBone.StartsWith(TEXT("lowerarm")) ? 0.8f : 1.f;
					HeldArms->SetHeldBy(HeldBone.EndsWith(TEXT("_l")) ? EAedirHand::Left : EAedirHand::Right, HandWorld, FMath::Clamp(Hold * 1.6f, 0.f, 1.f) * ByPart);
				}
			}
		}
		if (Held && Held != Creature && Held->Balance && !Held->Balance->IsRagdoll() && Grab.LagCm > BodyGrabCloseCm * 0.5f)
		{
			const FVector Pull = Lag.GetSafeNormal2D();
			const float HeldStrength = Held->Stats ? FMath::Max(Held->Stats->Strength, 1.f) : 10.f;
			const float Share = FMath::Clamp(Strength / (Strength + HeldStrength), 0.2f, 0.8f) * FMath::Lerp(0.5f, 1.f, StaminaShare);
			const float Accel = FMath::Min((Grab.LagCm - BodyGrabCloseCm * 0.5f) * BodyGrabLivePullPerCm, BodyGrabLivePullMax) * Share;
			if (UCharacterMovementComponent* HeldMovement = Held->GetCharacterMovement())
			{
				HeldMovement->AddImpulse(Pull * Accel * DeltaTime, true);
			}
			if (IsAuthoritative())
			{
				Held->Balance->ApplyBalanceImpact(Pull, BodyGrabLiveBalancePerSecond * Share * FMath::Clamp(Grab.LagCm / BodyGrabDragFullCm, 0.f, 1.f) * DeltaTime);
			}
		}

		// A hand closed on a living throat chokes it: the senses go the faster the stronger the hand against the neck, and
		// with them the strength to fight it.
		AAedirCreature* Choked = Cast<AAedirCreature>(Grab.Target.IsValid() ? Grab.Target->GetOwner() : nullptr);
		if (Choked && Choked != Creature && Choked->Stats && !Choked->Stats->IsDead() && Grab.Bone.ToString().StartsWith(TEXT("neck")) && Gap < BodyGrabCloseCm * 1.5f && IsAuthoritative())
		{
			const float ChokedStrength = FMath::Max(Choked->Stats->Strength, 1.f);
			const float Grip = FMath::Clamp(Strength / ChokedStrength, 0.4f, 2.f) * FMath::Lerp(0.5f, 1.f, StaminaShare);
			const bool bWasOut = Choked->Stats->IsKnockedOut();
			Choked->Stats->LoseConsciousness(BodyGrabChokePerSecond * Grip * DeltaTime);
			// Held on past senselessness, the choking kills.
			if (bWasOut)
			{
				Choked->ReceiveCreatureDamage(BodyGrabChokeKillPerSecond * Grip * DeltaTime, EAedirHarm::Life);
			}
		}

		// Lifted, it does not get up meanwhile: there is nothing under it to get up from.
		if (Grab.bLifting && Held && Held->Balance)
		{
			Held->Balance->SetHeldUp(0.6f);
		}

		// Whatever goes further from the shoulder than the arm reaches tears out of the hand.
		const bool bLeft = Hand == EAedirHand::Left;
		const FVector Shoulder = Own->GetBoneLocation(bLeft ? TEXT("upperarm_l") : TEXT("upperarm_r"));
		const FVector Elbow = Own->GetBoneLocation(bLeft ? TEXT("lowerarm_l") : TEXT("lowerarm_r"));
		const float ArmCm = static_cast<float>(FVector::Dist(Shoulder, Elbow) + FVector::Dist(Elbow, HandWorld));
		const float Beyond = static_cast<float>(FVector::Dist(Shoulder, Point)) - ArmCm;
		Grab.TearSeconds = Beyond > BodyHoldTearCm ? Grab.TearSeconds + DeltaTime : 0.f;
		if (Grab.TearSeconds >= BodyHoldTearSeconds)
		{
			UE_LOG(LogAedir, Log, TEXT("%s lost hold of %s, %.0f cm out of its arm's reach"), *Creature->GetName(), *GetNameSafe(Grab.Target.IsValid() ? Grab.Target->GetOwner() : nullptr), Beyond);
			ReleaseBodyGrab(Hand);
		}
	}
	DoorMouse = FVector2D::ZeroVector;
	UpdateBodyLiftOff();
	// What the hands bear weighs on the holder as a load.
	if (AAedirCreature* Holder = GetCreature(); Holder && IsAuthoritative())
	{
		float Borne = 0.f;
		for (const FAedirBodyGrab& Grab : BodyGrabs)
		{
			Borne += Grab.Joint.IsValid() ? Grab.BorneKilos : 0.f;
		}
		const float Load = GetCarriedWeight() + Borne * BodyBorneLoadShare;
		if (!FMath::IsNearlyEqual(Load, Holder->GetCarriedWeight(), 0.5f))
		{
			Holder->SetCarriedWeight(Load);
		}
	}
}

void UAedirInteractionComponent::KeepHeldOutOfHolder(const FAedirBodyGrab& Grab) const
{
	const AAedirCreature* Holder = GetCreature();
	const USkeletalMeshComponent* Own = Holder ? Holder->GetMesh() : nullptr;
	USkeletalMeshComponent* Held = Cast<USkeletalMeshComponent>(Grab.Target.Get());
	if (!Own || !Held || Held->GetOwner() == Holder)
	{
		return;
	}
	const float Scale = static_cast<float>(Holder->GetActorScale3D().X);
	// The holder as a few round segments: the trunk, the head, each thigh and shin.
	struct FSegment { FVector A; FVector B; float Radius; };
	const auto Bone = [Own](const TCHAR* Name) { return Own->GetBoneLocation(FName(Name)); };
	const FSegment Mine[] =
	{
		{ Bone(TEXT("pelvis")), Bone(TEXT("spine_05")), 17.f * Scale },
		{ Bone(TEXT("neck_01")), Bone(TEXT("head")) + FVector(0.f, 0.f, 10.f * Scale), 11.f * Scale },
		{ Bone(TEXT("thigh_l")), Bone(TEXT("calf_l")), 9.f * Scale },
		{ Bone(TEXT("thigh_r")), Bone(TEXT("calf_r")), 9.f * Scale },
		{ Bone(TEXT("calf_l")), Bone(TEXT("foot_l")), 7.f * Scale },
		{ Bone(TEXT("calf_r")), Bone(TEXT("foot_r")), 7.f * Scale },
	};
	const FVector HolderGoing = Holder->GetVelocity();
	float Deepest = 0.f;
	FName DeepestPart = NAME_None;
	for (FBodyInstance* Body : Held->Bodies)
	{
		if (!Body || !Body->IsInstanceSimulatingPhysics())
		{
			continue;
		}
		const FBox Box = Body->GetBodyBounds();
		const FVector At = Box.GetCenter();
		const float Radius = static_cast<float>(Box.GetExtent().GetMin());
		for (const FSegment& Part : Mine)
		{
			const FVector Nearest = FMath::ClosestPointOnSegment(At, Part.A, Part.B);
			const FVector Off = At - Nearest;
			const float Depth = Part.Radius + Radius + BodyKeptOutCm - static_cast<float>(Off.Size());
			if (Depth <= 0.f)
			{
				continue;
			}
			if (Depth - BodyKeptOutCm > Deepest)
			{
				Deepest = Depth - BodyKeptOutCm;
				DeepestPart = Body->BodySetup.IsValid() ? Body->BodySetup->BoneName : NAME_None;
			}
			// Out the way it already is from the holder, or ahead of it when right inside.
			FVector Out = Off.GetSafeNormal();
			if (Out.IsNearlyZero())
			{
				Out = Holder->GetActorForwardVector();
			}
			const FVector Going = Body->GetUnrealWorldVelocity() - HolderGoing;
			const double Into = FVector::DotProduct(Going, Out);
			const float Push = FMath::Min(Depth * 10.f, BodyKeptOutSpeedCm);
			const double Change = FMath::Max(Push - Into, 0.0);
			if (Change > 0.0)
			{
				Body->SetLinearVelocity(Body->GetUnrealWorldVelocity() + Out * Change, false);
			}
		}
	}
	static const IConsoleVariable* KeptLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitLog"));
	UE_CLOG(KeptLog && KeptLog->GetInt() != 0 && Deepest > 0.f && GFrameCounter % 10 == 0, LogAedir, Log, TEXT("[Carry] %s's %s is %.1f cm into %s and is pushed out"), *GetNameSafe(Held->GetOwner()), *DeepestPart.ToString(), Deepest, *Holder->GetName());
}

void UAedirInteractionComponent::AddLiftMouse(const FVector2D& Delta)
{
	DoorMouse += Delta;
	if (!IsLiftingBody())
	{
		return;
	}
	// The view turns as it does with a blade in one hand, by a small share of the mouse all the way, and the body after it:
	// it is not swung round once the arms are at the end of their way.
	LiftAim.X = FMath::Clamp(LiftAim.X + Delta.X / FMath::Max(LiftMouseAcross, 1.f), -1.0, 1.0);
	LiftAim.Y = FMath::Clamp(LiftAim.Y + Delta.Y / FMath::Max(LiftMouseUpDown, 1.f), -1.0, 1.0);
}

FVector UAedirInteractionComponent::UpdateBodyCarryPlace(EAedirHand Hand, const FVector& Point, float DeltaTime)
{
	const AAedirCreature* Creature = GetCreature();
	const USkeletalMeshComponent* Own = Creature->GetMesh();
	FAedirBodyGrab& Grab = BodyGrabs[static_cast<int32>(Hand)];
	FAedirBodyGrab& With = BodyGrabs[1 - static_cast<int32>(Hand)];
	const FTransform Frame = Creature->GetActorTransform();
	const float Scale = static_cast<float>(Creature->GetActorScale3D().X);
	const bool bLeft = Hand == EAedirHand::Left;
	const FVector LeftShoulder = Own->GetBoneLocation(TEXT("upperarm_l"));
	const FVector RightShoulder = Own->GetBoneLocation(TEXT("upperarm_r"));
	const FVector Shoulder = bLeft ? LeftShoulder : RightShoulder;
	const FVector Elbow = Own->GetBoneLocation(bLeft ? TEXT("lowerarm_l") : TEXT("lowerarm_r"));
	const FVector Wrist = Own->GetBoneLocation(bLeft ? LeftHandBone : RightHandBone);
	const double ArmCm = FVector::Dist(Shoulder, Elbow) + FVector::Dist(Elbow, Wrist);
	const bool bWasLifting = Grab.bLifting;

	// A hand's button held, it lifts, and the other one with it if both hold the same: what they hold goes where the mouse
	// takes it, up, down and round.
	const UAedirFistArms* Fists = Creature->IsPlayerControlled() ? Creature->FindComponentByClass<UAedirFistArms>() : nullptr;
	const bool bTogether = With.Joint.IsValid() && With.Target == Grab.Target;
	Grab.bLifting = Fists && (Fists->IsHeld(Hand) || (bTogether && Fists->IsHeld(bLeft ? EAedirHand::Right : EAedirHand::Left)));
	FVector Place;
	const FVector Before = Grab.Where;
	if (Grab.bLifting)
	{
		// About where the shoulders are standing straight, however the body bends down to what it holds.
		const float HalfHeight = Creature->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		const FVector Middle(LiftShoulderAheadCm * Scale, 0.f, HalfHeight * (2.f * LiftShoulderShare - 1.f));
		if (!bWasLifting)
		{
			Grab.Where = Frame.InverseTransformPositionNoScale(Point);
			FVector Other;
			const bool bOther = bTogether && GetBodyGrabPoint(bLeft ? EAedirHand::Right : EAedirHand::Left, Other);
			const FVector Centre = bOther ? (Grab.Where + Frame.InverseTransformPositionNoScale(Other)) * 0.5 : Grab.Where;
			// From where it is held: the first hand to lift sets where the mouse starts.
			if (!With.bLifting || !bTogether)
			{
				const FVector Way = (Centre - Middle).GetSafeNormal();
				const double Yaw = FMath::RadiansToDegrees(FMath::Atan2(Centre.Y, FMath::Max(Centre.X, 15.0)));
				const double Pitch = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(Way.Z, -1.0, 1.0)));
				LiftAim.X = FMath::Clamp(Yaw / FMath::Max(LiftSideDegrees, 1.f), -1.0, 1.0);
				LiftAim.Y = FMath::Clamp(Pitch / FMath::Max(Pitch > 0.0 ? LiftUpDegrees : LiftDownDegrees, 1.f), static_cast<double>(LiftStartLeast), 1.0);
			}
			const FVector Off = FRotator(0.f, LiftAim.X * LiftSideDegrees, 0.f).UnrotateVector(Grab.Where - Centre);
			Grab.LiftOffset = Off.GetClampedToMaxSize(BodyLiftHandsApartCm * Scale);
		}
		const FRotator Aim(static_cast<float>(LiftAim.Y) * (LiftAim.Y > 0.0 ? LiftUpDegrees : LiftDownDegrees), static_cast<float>(LiftAim.X) * LiftSideDegrees, 0.f);
		// Low down the body bends after it, to set it on the ground.
		const double Low = FMath::Square(FMath::Max(-LiftAim.Y, 0.0));
		FVector Wanted = Middle + Aim.Vector() * (ArmCm * 0.95 + FMath::Clamp(Grab.BeyondReachCm, 0.f, LiftBeyondMostCm) + LiftLowBendCm * Scale * Low) + FRotator(0.f, Aim.Yaw, 0.f).RotateVector(Grab.LiftOffset);
		Wanted.Z = FMath::Max(Wanted.Z, -HalfHeight + LiftLowestCm * Scale);
		// The heavier what each hand bears, the slower it goes where the mouse has it.
		float Kilos = 0.f;
		if (const USkeletalMeshComponent* Lifted = Cast<USkeletalMeshComponent>(Grab.Target.Get()))
		{
			for (const FBodyInstance* Body : Lifted->Bodies)
			{
				Kilos += Body && Body->IsInstanceSimulatingPhysics() ? Body->GetBodyMass() : 0.f;
			}
		}
		else if (const UPrimitiveComponent* Piece = Grab.Target.Get(); Piece && Piece->IsSimulatingPhysics())
		{
			Kilos = Piece->GetMass();
		}
		const float PerHand = Kilos / (bTogether ? 2.f : 1.f);
		Grab.Where = FMath::VInterpConstantTo(Grab.Where, Wanted, DeltaTime, LiftSpeedCm * Scale * FMath::Sqrt(LiftSpeedKilos / (LiftSpeedKilos + PerHand)));
	}
	else
	{
		if (bWasLifting)
		{
			Grab.Where = Frame.InverseTransformPositionNoScale(Point);
		}
		// Let hang, what lies on the ground is brought up to the hand at the side of the hip; somebody standing is held where
		// they were taken hold of.
		if (!IsStandingHeld(Grab))
		{
			const float FeetZ = -Creature->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
			const FVector Hang(BodyCarryPlaceCm.X * Scale, BodyCarryPlaceCm.Y * Scale * (bLeft ? -1.f : 1.f), FeetZ + BodyCarryPlaceCm.Z * Scale);
			Grab.Where = FMath::VInterpConstantTo(Grab.Where, Hang, DeltaTime, BodyCarrySpeedCm);
		}
	}
	// How fast the place goes, turned and carried along with the holder as it is.
	const FVector Last = Grab.WhereWorld;
	Place = Frame.TransformPositionNoScale(Grab.Where);

	// No further from the shoulder than the arm reaches.
	const double Reach = ArmCm * 0.96 + (Grab.bLifting ? FMath::Clamp(Grab.BeyondReachCm, 0.f, LiftBeyondMostCm) : Grab.BeyondReachCm);
	Place = Shoulder + (Place - Shoulder).GetClampedToMaxSize(Reach);
	const FVector Speed = DeltaTime > KINDA_SMALL_NUMBER && Grab.bLifting && bWasLifting && !Last.IsNearlyZero() ? (Place - Last) / DeltaTime : FVector::ZeroVector;
	Grab.WhereVelocity = FMath::VInterpTo(Grab.WhereVelocity, Speed.GetClampedToMaxSize(LiftSpeedCm * Scale * 1.5f), DeltaTime, 18.f);
	return Place;
}

bool UAedirInteractionComponent::IsStandingHeld(const FAedirBodyGrab& Grab) const
{
	const AAedirCreature* Held = Cast<AAedirCreature>(Grab.Target.IsValid() ? Grab.Target->GetOwner() : nullptr);
	return Held && Held->Stats && !Held->Stats->IsDead() && Held->Balance && !Held->Balance->IsRagdoll();
}

float UAedirInteractionComponent::PullBody(const FAedirBodyGrab& Grab, const FVector& Point, const FVector& Lag, float MostN, float& OutBorneKilos) const
{
	OutBorneKilos = 0.f;
	UPrimitiveComponent* Target = Grab.Target.Get();
	const AAedirCreature* Creature = GetCreature();
	const UWorld* World = GetWorld();
	if (!Target || !Creature || !World)
	{
		return 0.f;
	}
	USkeletalMeshComponent* Skeletal = Cast<USkeletalMeshComponent>(Target);
	// Both hands on the same body bear it between them.
	int32 Hands = 0;
	for (const FAedirBodyGrab& Any : BodyGrabs)
	{
		Hands += Any.Joint.IsValid() && Any.Target == Grab.Target ? 1 : 0;
	}
	float Kilos = 0.f;
	FVector Momentum = FVector::ZeroVector;
	if (Skeletal)
	{
		for (const FBodyInstance* Body : Skeletal->Bodies)
		{
			if (Body && Body->IsInstanceSimulatingPhysics())
			{
				Kilos += Body->GetBodyMass();
				Momentum += Body->GetUnrealWorldVelocity() * Body->GetBodyMass();
			}
		}
	}
	else if (Target->IsSimulatingPhysics())
	{
		Kilos = Target->GetMass();
		Momentum = Target->GetPhysicsLinearVelocity() * Kilos;
	}
	if (Kilos <= KINDA_SMALL_NUMBER)
	{
		return 0.f;
	}
	// Lying still it is asleep, and a push on a body asleep is dropped again and again.
	if (Skeletal)
	{
		Skeletal->WakeAllRigidBodies();
	}
	// As a weight on a spring: its whole weight borne as far as it is below where the hand would have it, and drawn there, the
	// more slowly the nearer; lifted, along with the place it is taken to, so it swings with the arms and keeps its way.
	const bool bLift = Grab.bLifting;
	const FVector Wanted = Lag.GetClampedToMaxSize(bLift ? LiftPullFullCm : BodyPullFullCm);
	const FVector Going = Momentum / Kilos - (bLift ? Grab.WhereVelocity * LiftFollowShare + Creature->GetVelocity() * (1.f - LiftFollowShare) : Creature->GetVelocity());
	const float Spring = bLift ? LiftPullPerSecondSq : BodyPullPerSecondSq;
	const float Damping = 2.f * FMath::Sqrt(Spring);
	const bool bMan = Cast<AAedirCreature>(Target->GetOwner()) != nullptr;
	const float Bear = FMath::Clamp(0.5f + static_cast<float>(Lag.Z) / FMath::Max(BodyPullBearCm, 1.f), 0.f, 1.f) * (bMan && !bLift ? BodyDragBearShare : 1.f);
	const float Mine = Kilos / FMath::Max(Hands, 1);
	// The weight is borne first; what strength is left moves it.
	const FVector Weight = FVector(0.f, 0.f, BodyGrabGravityCm * Bear) * Mine;
	const FVector Borne = Weight.GetClampedToMaxSize(MostN * 100.f);
	const FVector Moving = (Wanted * Spring - Going * Damping) * Mine;
	const double Ahead = FVector::DotProduct(Borne, Moving.GetSafeNormal());
	const double Spare = -Ahead + FMath::Sqrt(FMath::Max(Ahead * Ahead + FMath::Square(static_cast<double>(MostN) * 100.0) - Borne.SizeSquared(), 0.0));
	FVector Force = Borne + Moving.GetClampedToMaxSize(FMath::Max(Spare, 0.0) * (bLift ? LiftSwingForceShare : 1.f));
	OutBorneKilos = static_cast<float>(FMath::Max(Force.Z, 0.0)) / BodyGrabGravityCm;
	const float PullN = static_cast<float>(Force.Size()) * 0.01f;
	if (!Skeletal)
	{
		Target->AddForceAtLocation(Force, Point);
		return PullN;
	}
	// A light part is pulled no harder than it can bear without being flung: what is left goes to what it hangs on.
	const FVector Way = Force.GetSafeNormal();
	// A share of it reaches the whole body at once, each part by its weight: handed from joint to joint alone, part of the
	// pull on a light hand or a thigh is lost on the way and the body stays on the ground under it.
	// Lifted, only the trunk: the head and the limbs hang from it.
	const float Spread = FMath::Clamp(bLift ? LiftSpreadShare : BodyPullSpreadShare, 0.f, 1.f);
	const auto Bears = [bLift](const FBodyInstance* Body)
	{
		if (!Body || !Body->IsInstanceSimulatingPhysics())
		{
			return false;
		}
		const FString Name = Body->BodySetup.IsValid() ? Body->BodySetup->BoneName.ToString() : FString();
		return !bLift || Name.StartsWith(TEXT("pelvis")) || Name.StartsWith(TEXT("spine"));
	};
	float TrunkKilos = 0.f;
	for (const FBodyInstance* Body : Skeletal->Bodies)
	{
		TrunkKilos += Bears(Body) ? Body->GetBodyMass() : 0.f;
	}
	for (FBodyInstance* Body : Skeletal->Bodies)
	{
		if (Bears(Body))
		{
			Body->AddForce(Force * (Spread * Body->GetBodyMass() / FMath::Max(TrunkKilos, 1.f)), true, false);
		}
	}
	float Left = static_cast<float>(Force.Size()) * (1.f - Spread);
	const float Step = FMath::Clamp(World->GetDeltaSeconds(), 1.f / 240.f, 1.f / 20.f);
	FName Bone = Grab.Bone;
	while (Left > KINDA_SMALL_NUMBER && !Bone.IsNone())
	{
		FBodyInstance* Body = Skeletal->GetBodyInstance(Bone);
		if (Body && Body->IsInstanceSimulatingPhysics())
		{
			const float Here = FMath::Min(Left, Body->GetBodyMass() * BodyPullPartSpeedCm / Step);
			Body->AddForce(Way * Here, true, false);
			Left -= Here;
		}
		Bone = Skeletal->GetParentBone(Bone);
	}
	return PullN;
}

void UAedirInteractionComponent::UpdateBodyLiftOff()
{
	// Somebody standing, pulled up at by hands that together pull with more than their weight, leaves the ground.
	const UWorld* World = GetWorld();
	AAedirCreature* Creature = GetCreature();
	if (!World || !Creature)
	{
		return;
	}
	for (int32 Index = 0; Index < 2; ++Index)
	{
		FAedirBodyGrab& Grab = BodyGrabs[Index];
		AAedirCreature* Held = Grab.Joint.IsValid() && Grab.Target.IsValid() ? Cast<AAedirCreature>(Grab.Target->GetOwner()) : nullptr;
		FVector Point;
		if (!Held || Held == Creature || !Held->Balance || Held->Balance->IsRagdoll() || !Grab.bLifting || !GetBodyGrabPoint(static_cast<EAedirHand>(Index), Point))
		{
			Grab.LiftSeconds = 0.f;
			Grab.bRaising = false;
			continue;
		}
		float UpN = 0.f;
		for (int32 Other = 0; Other < 2; ++Other)
		{
			const FAedirBodyGrab& With = BodyGrabs[Other];
			if (With.Joint.IsValid() && With.bLifting && With.Target == Grab.Target)
			{
				const float MostN = (BodyLiftForceN + (Creature->Stats ? Creature->Stats->Strength : 10.f) * BodyLiftForcePerStrengthN) * FMath::Lerp(BodyForceTiredShare, 1.f, Creature->Stats ? Creature->Stats->GetStaminaFraction() : 1.f);
				UpN += MostN;
			}
		}
		const float Kilos = FMath::Max(Held->Balance->GetBodyKilos(), 1.f);
		const float WeighsN = Kilos * BodyGrabGravityCm * 0.01f;
		// The arm held is drawn up first; only once it goes no higher than the hands are the whole body raised by it.
		const float Above = static_cast<float>(Grab.WhereWorld.Z - Point.Z);
		const bool bPullsUp = Above > BodyLiftOffCm && UpN > WeighsN;
		UCharacterMovementComponent* HeldMoves = Held->GetCharacterMovement();
		const UCapsuleComponent* HeldCapsule = Held->GetCapsuleComponent();
		if (!HeldMoves || !HeldCapsule)
		{
			continue;
		}
		const float FeetZ = static_cast<float>(HeldCapsule->GetComponentLocation().Z - HeldCapsule->GetScaledCapsuleHalfHeight());
		if (!Grab.bRaising && HeldMoves->IsMovingOnGround())
		{
			Grab.LiftFromZ = FeetZ;
		}
		if (bPullsUp)
		{
			// Raised as fast as the hands are above it, no faster than the spare force would carry its weight.
			const float Spare = (UpN - WeighsN) / Kilos * 100.f;
			const float Rise = FMath::Min3((Above - BodyLiftOffCm) * 10.f, BodyLiftRiseSpeedCm, static_cast<float>(HeldMoves->Velocity.Z) + Spare * World->GetDeltaSeconds() + BodyGrabGravityCm * World->GetDeltaSeconds());
			if (HeldMoves->IsMovingOnGround())
			{
				HeldMoves->SetMovementMode(MOVE_Falling);
			}
			HeldMoves->Velocity.Z = FMath::Max(HeldMoves->Velocity.Z, static_cast<double>(Rise));
			Grab.bRaising = true;
		}
		else if (HeldMoves->IsMovingOnGround())
		{
			Grab.bRaising = false;
		}
		const bool bOffFeet = Grab.bRaising && FeetZ - Grab.LiftFromZ > BodyLiftOffFeetCm;
		Grab.LiftSeconds = bOffFeet ? Grab.LiftSeconds + World->GetDeltaSeconds() : 0.f;
		if (Grab.LiftSeconds >= BodyLiftOffSeconds)
		{
			UE_LOG(LogAedir, Log, TEXT("[Carry] %s lifts %s off the ground by the %s, feet %.0f cm up: %.0f N against its %.0f N"), *Creature->GetName(), *Held->GetName(), *Grab.Bone.ToString(), FeetZ - Grab.LiftFromZ, UpN, WeighsN);
			Held->Balance->LiftOffFeet();
			Held->Balance->SetHeldUp(0.3f);
			Grab.LiftSeconds = 0.f;
			Grab.bRaising = false;
		}
	}
}
