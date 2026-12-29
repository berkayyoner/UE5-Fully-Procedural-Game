#include "Combat/AedirCombatComponent.h"

#include "Aedir.h"
#include "Components/SkeletalMeshComponent.h"
#include "Creature/AedirCreature.h"
#include "Creature/AedirStatsComponent.h"
#include "Fists/AedirFistArms.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Items/AedirInteractionComponent.h"
#include "Items/AedirItemActor.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "Physics/AedirBalanceComponent.h"
#include "Physics/AedirBodyControlComponent.h"
#include "Wounds/AedirWoundComponent.h"

namespace
{
	TAutoConsoleVariable<int32> CVarAedirHeldWeight(TEXT("aedir.HeldWeight"), 1, TEXT("Let the weight of a held weapon pull on the hand."));
	TAutoConsoleVariable<int32> CVarAedirGripForceLog(TEXT("aedir.GripForceLog"), 0, TEXT("Logs every frame how hard the player's second hand is pulled onto the weapon and the most it may be."));
	TAutoConsoleVariable<int32> CVarAedirGripSteady(TEXT("aedir.GripSteady"), 1, TEXT("The second hand's turn on a weapon follows the pose's at a steady pace and its own wrist yields to the grip (1), or follows the pose's every frame against a wrist as firm as the first's (0)."));
	TAutoConsoleVariable<int32> CVarAedirGripHold(TEXT("aedir.GripHold"), 1, TEXT("The second hand on a weapon closes on it the carrying hand's way round and is held to it in its turn too (1), or turns about it with its own elbow and is held only in place (0)."));
	TAutoConsoleVariable<int32> CVarAedirGripJoint(TEXT("aedir.GripJoint"), 1, TEXT("Hold the second hand on a weapon with a physical joint."));

	// A held weapon is not part of the arm: its weight and the force it takes to swing it pull on the hand that holds it.
	constexpr float HeldAccelSmoothing = 25.f;
	constexpr float HeldMaxAccel = 6000.f;
	// What a grip can hold against, in N m of twist at the wrist: a weak hand a little, a strong one much more, two hands more still.
	constexpr float HeldGripBaseNm = 40.f;
	constexpr float HeldGripPerStrengthNm = 0.45f;
	constexpr float HeldGripTiredShare = 0.6f;
	constexpr float HeldGripTwoHandShare = 1.8f;
	constexpr float HeldStrainSeconds = 0.25f;
	constexpr float HeldOneHandedTwoHanderShare = 1.8f;
	constexpr float HeldStrainDecay = 2.f;
	// The second hand on a weapon is pulled onto its grip and held there, and lets go when it is torn off.
	constexpr float GripJointMinAlpha = 0.3f;
	constexpr float GripJointPalmShare = 0.7f;
	// The same reach rule the pose uses for the second hand (see the procedural anim instance): the palm reaches this much
	// past the wrist, the hands stay at least this far apart, and the hand moves back this far at a time.
	constexpr double GripJointPalmReachCm = 4.0;
	constexpr double GripJointMinHandsApartCm = 12.0;
	constexpr double GripJointSlideStepCm = 2.0;
	constexpr float GripJointStiffness = 300000.f;
	constexpr float GripJointDamping = 9000.f;
	constexpr float GripJointTearCm = 14.f;
	constexpr float GripJointBreakSeconds = 0.3f;
	constexpr float GripLostSecondsAfterTear = 0.6f;
	// The second hand lets go when its place on the grip is this far past what its arm reaches, for this long; it tries again after.
	constexpr float GripReleaseBeyondReachCm = 8.f;
	constexpr float GripReleaseAfterSeconds = 0.12f;
	constexpr float GripLostSecondsOutOfReach = 0.4f;
}

void UAedirCombatComponent::UpdateHeldWeight(float DeltaTime)
{
	USkeletalMeshComponent* Body = Creature ? Creature->GetMesh() : nullptr;
	const UAedirInteractionComponent* Interaction = Creature ? Creature->Interaction.Get() : nullptr;
	if (!Body || !Interaction || DeltaTime <= KINDA_SMALL_NUMBER || CVarAedirHeldWeight.GetValueOnGameThread() == 0)
	{
		return;
	}

	const UAedirStatsComponent* Stats = Creature->Stats.Get();
	const float Strength = Stats ? Stats->Strength : 10.f;
	const float StaminaShare = Stats ? Stats->GetStaminaFraction() : 1.f;
	const float GravityZ = GetWorld() ? GetWorld()->GetGravityZ() : -980.f;

	for (int32 Index = 0; Index < 2; ++Index)
	{
		const EAedirHand Hand = static_cast<EAedirHand>(Index);
		FAedirHeldWeight& State = HeldWeight[Index];
		AAedirItemActor* Item = GetHeldItem(Hand);
		const FName HandBone = Hand == EAedirHand::Left ? Interaction->LeftHandBone : Interaction->RightHandBone;
		FBodyInstance* HandBody = Body->GetBodyInstance(HandBone);
		// The second hand of a two-handed hold takes its share from the first; a big object in both arms is carried, not gripped.
		if (!Item || Item->ItemClass == EAedirItemClass::Object || Item->bWorn || Item->bHolstered || IsSecondaryGripHand(Hand) || !HandBody || !HandBody->IsInstanceSimulatingPhysics())
		{
			State = FAedirHeldWeight();
			continue;
		}

		const FVector Center = Item->GetBoundsCenterWorld();
		if (State.Item.Get() != Item)
		{
			State = FAedirHeldWeight();
			State.Item = Item;
			State.LastCenter = Center;
			continue;
		}

		// How the arm means to move it, not how the body happened to wobble this frame: reading the wobble back would feed it.
		const FVector Velocity = GetArm(Hand).HandVelocity;
		const FVector Accel = State.bHasVelocity ? (Velocity - State.LastVelocity) / DeltaTime : FVector::ZeroVector;
		State.Accel = FMath::Lerp(State.Accel, Accel.GetClampedToMaxSize(HeldMaxAccel), 1.f - FMath::Exp(-HeldAccelSmoothing * DeltaTime));
		State.LastCenter = Center;
		State.LastVelocity = Velocity;
		State.bHasVelocity = true;

		// What it takes to hold it up and to move it, applied where its weight is, so a long blade twists the wrist as well.
		const bool bShared = bTwoHandGrip && GetHeldItem(Hand == EAedirHand::Left ? EAedirHand::Right : EAedirHand::Left) == Item;
		// A weapon made for two hands, held out in one, hangs far from the wrist and pulls it down much harder.
		const float Leverage = Item->bTwoHanded && !bShared ? HeldOneHandedTwoHanderShare : 1.f;
		const FVector Force = (FVector(0.f, 0.f, GravityZ) - State.Accel) * (Item->Weight * Leverage);
		const float Share = bShared ? 0.5f : 1.f;
		// A weapon made part of the hand already weighs on it through the physics; only a loose one is added by hand here.
		const UPrimitiveComponent* ItemBody = Cast<UPrimitiveComponent>(Item->GetRootComponent());
		const bool bWelded = ItemBody && ItemBody->IsWelded();
		if (!bWelded)
		{
			Body->AddForceAtLocation(Force * Share, Center, HandBone);
		}
		if (bShared && !bWelded)
		{
			const FName OtherBone = Hand == EAedirHand::Left ? Interaction->RightHandBone : Interaction->LeftHandBone;
			Body->AddForceAtLocation(Force * (1.f - Share), Center, OtherBone);
		}

		// A grip too weak or worn out for the weapon's weight lets it go after a moment. How hard the arm itself swings it is
		// not asked: one's own swing never opens the hand.
		const FVector Lever = Center - Body->GetBoneLocation(HandBone);
		const FVector Hanging = FVector(0.f, 0.f, GravityZ) * (Item->Weight * Leverage);
		const float TwistNm = static_cast<float>(FVector::CrossProduct(Lever, Hanging).Size()) / 10000.f;
		// A struck or wounded arm holds it with what it has left; in two hands each gives its part.
		const UAedirBodyControlComponent* Weakness = Creature->FindComponentByClass<UAedirBodyControlComponent>();
		const float HoldNm = (HeldGripBaseNm + Strength * HeldGripPerStrengthNm) * FMath::Lerp(HeldGripTiredShare, 1.f, StaminaShare) * (bShared ? HeldGripTwoHandShare : 1.f)
			* (Weakness ? (bShared ? 0.5f * (Weakness->GetArmLeft(0) + Weakness->GetArmLeft(1)) : Weakness->GetArmLeft(Index)) : 1.f);
		State.StrainSeconds = TwistNm > HoldNm ? State.StrainSeconds + DeltaTime : FMath::Max(State.StrainSeconds - HeldStrainDecay * DeltaTime, 0.f);
		if (State.StrainSeconds >= HeldStrainSeconds && IsAuthoritative())
		{
			UE_LOG(LogAedir, Log, TEXT("[Drop] %s cannot hold %s up any longer: its weight twists the hand with %.0f N m against a grip of %.0f"), *Creature->GetName(), *Item->GetName(), TwistNm, HoldNm);
			State = FAedirHeldWeight();
			Creature->Interaction->DropHeld(Hand);
		}
	}
}

void UAedirCombatComponent::LoseGrip(float Seconds)
{
	GripLostSeconds = FMath::Max(GripLostSeconds, Seconds);
	ReleaseGripJoint();
}

void UAedirCombatComponent::ReleaseGripJoint()
{
	if (UPhysicsConstraintComponent* Joint = GripJoint.Get())
	{
		Joint->BreakConstraint();
		Joint->DestroyComponent();
	}
	GripJoint.Reset();
	GripJointStrain = 0.f;
	bGripTurnHeld = false;
	if (UAedirBodyControlComponent* Muscles = Creature ? Creature->FindComponentByClass<UAedirBodyControlComponent>() : nullptr)
	{
		Muscles->SetSecondHand(-1);
	}
}

void UAedirCombatComponent::UpdateGripJoint(float DeltaTime)
{
	GripLostSeconds = FMath::Max(GripLostSeconds - DeltaTime, 0.f);

	USkeletalMeshComponent* Body = Creature ? Creature->GetMesh() : nullptr;
	const UAedirInteractionComponent* Interaction = Creature ? Creature->Interaction.Get() : nullptr;
	EAedirHand OtherHand = EAedirHand::Left;
	FVector PointInPrimary;
	FVector BladeInPrimary;
	float Alpha = 0.f;
	const bool bRagdoll = Creature && Creature->Balance && Creature->Balance->IsRagdoll();
	bool bGrip = GetSecondaryGrip(OtherHand, PointInPrimary, BladeInPrimary, Alpha);
	// A one-handed blade the fists hold in both hands: the left palm goes on the grip a hand's width below the right one's,
	// where the pose puts it too.
	const UAedirFistArms* Fists = Creature ? Creature->FindComponentByClass<UAedirFistArms>() : nullptr;
	const AAedirItemActor* FistBlade = GetHeldItem(EAedirHand::Right);
	static const IConsoleVariable* Guard = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.LostArmGuard"));
	const bool bLeftHandThere = (Guard && Guard->GetInt() == 0) || !(Creature && Creature->Wounds && Creature->Wounds->HasUselessHand(true));
	if (!bGrip && bLeftHandThere && Fists && FistBlade && FistBlade->GetRootComponent() && Fists->IsArmed(EAedirHand::Right) && Fists->GetGripAlpha() > 0.f)
	{
		const FTransform InHand = FistBlade->GetRootComponent()->GetRelativeTransform();
		BladeInPrimary = InHand.GetRotation().GetAxisX();
		PointInPrimary = InHand.GetLocation() + BladeInPrimary * (FistBlade->GripLocalCm + FistBlade->HeldGripShiftCm - Fists->GetGripGapCm(FistBlade));
		OtherHand = EAedirHand::Left;
		Alpha = Fists->GetGripAlpha();
		bGrip = true;
	}
	const bool bWanted = CVarAedirGripJoint.GetValueOnGameThread() != 0 && Body && Interaction && !bRagdoll && bGrip && Alpha >= GripJointMinAlpha;
	const EAedirHand PrimaryHand = OtherHand == EAedirHand::Left ? EAedirHand::Right : EAedirHand::Left;
	const AAedirItemActor* Item = bWanted ? GetHeldItem(PrimaryHand) : nullptr;
	if (!bWanted || !Item || Item->ItemClass != EAedirItemClass::Weapon)
	{
		if (GripJoint.IsValid() || GripJointStrain > 0.f)
		{
			ReleaseGripJoint();
		}
		return;
	}

	const FName PrimaryBone = PrimaryHand == EAedirHand::Left ? Interaction->LeftHandBone : Interaction->RightHandBone;
	const FName OtherBone = OtherHand == EAedirHand::Left ? Interaction->LeftHandBone : Interaction->RightHandBone;
	const FBodyInstance* PrimaryBody = Body->GetBodyInstance(PrimaryBone);
	const FBodyInstance* OtherBody = Body->GetBodyInstance(OtherBone);
	if (!PrimaryBody || !OtherBody || !PrimaryBody->IsInstanceSimulatingPhysics() || !OtherBody->IsInstanceSimulatingPhysics())
	{
		return;
	}

	// The palm, not the wrist, is what closes on the weapon.
	const TCHAR* Suffix = OtherHand == EAedirHand::Left ? TEXT("_l") : TEXT("_r");
	// Where the hands' bodies are, which the spring holds together: an arm shown as its pose has it is not where its body is.
	const FTransform OtherBoneWorld = Body->GetBoneTransform(Body->GetBoneIndex(OtherBone));
	const FVector MiddleInHand = OtherBoneWorld.InverseTransformPosition(Body->GetBoneLocation(FName(*FString::Printf(TEXT("middle_01%s"), Suffix))));
	const FTransform OtherWorld = OtherBody->GetUnrealWorldTransform();
	const FVector PalmWorld = FMath::Lerp(OtherWorld.GetLocation(), OtherWorld.TransformPosition(MiddleInHand), GripJointPalmShare);
	const FTransform PrimaryWorld = PrimaryBody->GetUnrealWorldTransform();
	FVector TargetWorld = PrimaryWorld.TransformPosition(PointInPrimary);

	// The pose takes hold nearer the carrying hand where the arm cannot reach the place on the weapon; the spring pulls to
	// that same nearer place, or the two would pull the hand back and forth between them and set both arms shaking.
	{
		const FVector Shoulder = Body->GetBoneLocation(FName(*FString::Printf(TEXT("upperarm%s"), Suffix)));
		const FVector Elbow = Body->GetBoneLocation(FName(*FString::Printf(TEXT("lowerarm%s"), Suffix)));
		// The reach is judged on the pose, the shoulder, elbow and both hands where it has them, all from the same frame.
		const FTransform PrimaryBoneWorld = Body->GetBoneTransform(Body->GetBoneIndex(PrimaryBone));
		FVector TargetPose = PrimaryBoneWorld.TransformPosition(PointInPrimary);
		const double ArmCm = FVector::Dist(Shoulder, Elbow) + FVector::Dist(Elbow, OtherBoneWorld.GetLocation()) + GripJointPalmReachCm;
		const FVector BladeWorld = PrimaryWorld.TransformVectorNoScale(BladeInPrimary).GetSafeNormal();
		const FVector BladePose = PrimaryBoneWorld.TransformVectorNoScale(BladeInPrimary).GetSafeNormal();
		double Slide = FVector::DotProduct(TargetPose - PrimaryBoneWorld.GetLocation(), BladePose) - GripJointMinHandsApartCm;
		while (Slide > 0.0 && FVector::Dist(TargetPose, Shoulder) > ArmCm)
		{
			TargetPose -= BladePose * GripJointSlideStepCm;
			TargetWorld -= BladeWorld * GripJointSlideStepCm;
			PointInPrimary -= BladeInPrimary.GetSafeNormal() * GripJointSlideStepCm;
			Slide -= GripJointSlideStepCm;
		}
		// Out at the far side the weapon goes beyond where the second arm reaches even at the near end of the grip: the hand
		// lets go, as a fighter's does when the swing carries the sword out on one arm, and takes hold again after.
		const double Short = FVector::Dist(TargetPose, Shoulder) - ArmCm;
		GripOutOfReachSeconds = Short > GripReleaseBeyondReachCm ? GripOutOfReachSeconds + DeltaTime : 0.f;
		if (GripOutOfReachSeconds >= GripReleaseAfterSeconds)
		{
			GripOutOfReachSeconds = 0.f;
			UE_LOG(LogAedir, Log, TEXT("%s let go with the second hand on %s, %.0f cm beyond reach"), *Creature->GetName(), *Item->GetName(), Short);
			LoseGrip(GripLostSecondsOutOfReach);
			return;
		}
	}

	// A spring from the palm to its place on the weapon: the hand is pulled onto the grip and kept there wherever the arms go,
	// as the place itself moves when the hand slides up the blade.
	if (!GripJoint.IsValid())
	{
		UPhysicsConstraintComponent* Joint = NewObject<UPhysicsConstraintComponent>(Creature);
		Joint->SetWorldLocation(TargetWorld);
		Joint->SetDisableCollision(true);
		Joint->SetLinearXLimit(LCM_Free, 0.f);
		Joint->SetLinearYLimit(LCM_Free, 0.f);
		Joint->SetLinearZLimit(LCM_Free, 0.f);
		Joint->SetAngularSwing1Limit(ACM_Free, 0.f);
		Joint->SetAngularSwing2Limit(ACM_Free, 0.f);
		Joint->SetAngularTwistLimit(ACM_Free, 0.f);
		Joint->SetLinearPositionDrive(true, true, true);
		Joint->SetLinearVelocityDrive(true, true, true);
		Joint->SetAngularDriveMode(EAngularDriveMode::SLERP);
		Joint->SetOrientationDriveSLERP(true);
		Joint->SetAngularVelocityDriveSLERP(true);
		Joint->RegisterComponent();
		Joint->SetConstrainedComponents(Body, PrimaryBone, Body, OtherBone);
		Joint->SetConstraintReferencePosition(EConstraintFrame::Frame2, OtherWorld.InverseTransformPosition(PalmWorld));
		GripJoint = Joint;
		GripJointStrain = 0.f;
	}
	GripJoint->SetConstraintReferencePosition(EConstraintFrame::Frame1, PointInPrimary);
	GripJoint->SetLinearPositionTarget(FVector::ZeroVector);
	GripJoint->SetLinearVelocityTarget(FVector::ZeroVector);
	// The joint's drives pull by how fast they move what they hold, so a force is turned into that by what the two hands weigh.
	const UAedirBodyControlComponent* Force = Creature->FindComponentByClass<UAedirBodyControlComponent>();
	const FBodyInstance* FirstBody = Body->GetBodyInstance(PrimaryBone);
	const FBodyInstance* SecondBody = Body->GetBodyInstance(OtherBone);
	float MostPull = 0.f;
	float MostTurn = 0.f;
	if (Force && FirstBody && SecondBody && (Force->IsArmForceCapped() || CVarAedirGripForceLog.GetValueOnGameThread() != 0))
	{
		const double Swinging = 1.0 - FMath::Max(Force->GetArmPressing(0), Force->GetArmPressing(1));
		const double Share = Force->GetArmForceShare() * Force->GetArmLeft(OtherHand == EAedirHand::Left ? 0 : 1);
		const double PullGive = UAedirBodyControlComponent::GetPullGive(SecondBody, FirstBody, PalmWorld, FirstBody->GetUnrealWorldTransform().GetRotation());
		const double TurnGive = UAedirBodyControlComponent::GetTurnGive(SecondBody, FirstBody, SecondBody->GetUnrealWorldTransform().GetRotation());
		const double Newtons = FMath::Lerp(GripMostNewtonsMinMax.X, GripMostNewtonsMinMax.Y, Swinging) * Share;
		const double TorqueNm = FMath::Lerp(GripMostTorqueNmMinMax.X, GripMostTorqueNmMinMax.Y, Swinging) * Share;
		if (Force->IsArmForceCapped())
		{
			MostPull = static_cast<float>(FMath::Max(Newtons, 1.0) * 100.0 * PullGive);
			MostTurn = static_cast<float>(FMath::Max(TorqueNm, 0.1) * 1.0e4 * TurnGive);
		}
		UE_CLOG(CVarAedirGripForceLog.GetValueOnGameThread() != 0 && Creature->IsPlayerControlled(), LogAedir, Display, TEXT("[GripForce] t %.4f gap %.2f asks %.0f N most %.0f N, turn most %.1f N m"), GetWorld()->GetTimeSeconds(), FVector::Dist(PalmWorld, TargetWorld),
			GripJointStiffness * Alpha * FVector::Dist(PalmWorld, TargetWorld) / FMath::Max(PullGive, 1.e-6) / 100.0, MostPull > 0.f ? Newtons : 0.0, MostTurn > 0.f ? TorqueNm : 0.0);
	}
	GripJoint->SetLinearDriveParams(GripJointStiffness * Alpha, GripJointDamping * Alpha, MostPull);
	// In its turn too: the second hand is held to the carrying one as the pose has the two of them, closed on the handle the
	// same way round, so it neither turns about the handle nor lies crooked on it.
	UAedirBodyControlComponent* Muscles = Creature->FindComponentByClass<UAedirBodyControlComponent>();
	const bool bSteady = CVarAedirGripSteady.GetValueOnGameThread() != 0;
	// The second hand's own wrist gives to the grip, which holds it in its turn on the handle.
	if (Muscles)
	{
		Muscles->SetSecondHand(bSteady ? (OtherHand == EAedirHand::Left ? 0 : 1) : -1);
	}
	const FTransform PrimaryPose = Muscles ? Muscles->GetPoseTransform(PrimaryBone) : FTransform::Identity;
	const FTransform OtherPose = Muscles ? Muscles->GetPoseTransform(OtherBone) : FTransform::Identity;
	if (CVarAedirGripHold.GetValueOnGameThread() == 0)
	{
		GripJoint->SetAngularDriveParams(0.f, 0.f, 0.f);
	}
	else if (!PrimaryPose.Equals(FTransform::Identity) && !OtherPose.Equals(FTransform::Identity))
	{
		const FQuat PoseInPrimary = (PrimaryPose.GetRotation().Inverse() * OtherPose.GetRotation()).GetNormalized();
		// Taken from the pose as the hand closes on the handle, then brought round after it at a steady pace.
		if (!bGripTurnHeld || !bSteady)
		{
			GripTurnHeld = PoseInPrimary;
			bGripTurnHeld = true;
		}
		else
		{
			const float Off = FMath::RadiansToDegrees(static_cast<float>(GripTurnHeld.AngularDistance(PoseInPrimary)));
			const float Step = GripJointTurnFollowDegreesPerSecond * DeltaTime;
			GripTurnHeld = Off <= Step ? PoseInPrimary : FQuat::Slerp(GripTurnHeld, PoseInPrimary, Step / Off).GetNormalized();
		}
		const FQuat OtherInPrimary = GripTurnHeld;
		GripJoint->SetConstraintReferenceOrientation(EConstraintFrame::Frame1, OtherInPrimary.GetAxisX(), OtherInPrimary.GetAxisY());
		GripJoint->SetConstraintReferenceOrientation(EConstraintFrame::Frame2, FVector::ForwardVector, FVector::RightVector);
		GripJoint->SetAngularOrientationTarget(FRotator::ZeroRotator);
		GripJoint->SetAngularVelocityTarget(FVector::ZeroVector);
		GripJoint->SetAngularDriveParams(GripJointTurnStiffness * Alpha, GripJointTurnDamping * Alpha, MostTurn);
	}

	// Torn away by a blow or by the arms pulling apart: the hand lets go for a moment before it takes hold again.
	const float Gap = static_cast<float>(FVector::Dist(PalmWorld, TargetWorld));
	GripJointStrain = Gap > GripJointTearCm && Alpha >= 1.f ? GripJointStrain + DeltaTime : 0.f;
	if (GripJointStrain >= GripJointBreakSeconds)
	{
		UE_LOG(LogAedir, Log, TEXT("%s lost the second hand on %s, %.0f cm off"), *Creature->GetName(), *Item->GetName(), Gap);
		LoseGrip(GripLostSecondsAfterTear);
	}
}

float UAedirCombatComponent::GetGripJointForce() const
{
	if (!GripJoint.IsValid())
	{
		return -1.f;
	}
	FVector LinearForce;
	FVector AngularForce;
	GripJoint->GetConstraintForce(LinearForce, AngularForce);
	return static_cast<float>(LinearForce.Size());
}
