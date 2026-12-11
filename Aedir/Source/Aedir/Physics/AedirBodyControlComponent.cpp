#include "Physics/AedirBodyControlComponent.h"
#include "Physics/AedirBalanceComponent.h"
#include "Wounds/AedirWoundComponent.h"
#include "Engine/SkinnedAsset.h"
#include "ReferenceSkeleton.h"

#include "Aedir.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "PhysicsControlComponent.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/PhysicsAsset.h"

static TAutoConsoleVariable<float> CVarAedirBodyPosture(TEXT("aedir.BodyPosture"), -1.f, TEXT("Hz of the trunk's upright hold in the world; below 0 uses the component's own."));
static TAutoConsoleVariable<float> CVarAedirBodyGravity(TEXT("aedir.BodyGravity"), -1.f, TEXT("Share of its weight a standing body carries; below 0 uses the component's own."));

static TAutoConsoleVariable<int32> CVarAedirBodyPlant(TEXT("aedir.BodyPlant"), 1, TEXT("Whether a planted foot is held by the pose rather than its muscles: held by them, a standing foot trembled on its springs."));

static TAutoConsoleVariable<float> CVarAedirBodyFoot(TEXT("aedir.BodyFoot"), -1.f, TEXT("Hz of the feet's hold on where the pose sets them; below 0 uses the component's own."));

static TAutoConsoleVariable<float> CVarAedirBodyHips(TEXT("aedir.BodyHips"), -1.f, TEXT("Hz of the hips' hold on the capsule; below 0 uses the component's own."));

static TAutoConsoleVariable<float> CVarAedirBodyArm(TEXT("aedir.BodyArm"), -1.f, TEXT("Hz of the arms' joints; below 0 uses the component's own."));
static TAutoConsoleVariable<float> CVarAedirBodySpine(TEXT("aedir.BodySpine"), -1.f, TEXT("Hz of the spine's joints; below 0 uses the component's own."));

static TAutoConsoleVariable<float> CVarAedirBodyRise(TEXT("aedir.BodyRise"), -1.f, TEXT("How hard the hips are lifted getting up, against standing; below 0 uses the component's own."));

namespace
{
	// Which part of the body a bone belongs to, by its name on the standard skeleton.
	enum class EAedirBodyPart : uint8 { Hips, Spine, Head, LeftArm, RightArm, Leg };

	EAedirBodyPart BodyPartOf(const FName Bone)
	{
		const FString Name = Bone.ToString();
		if (Name == TEXT("pelvis"))
		{
			return EAedirBodyPart::Hips;
		}
		if (Name.StartsWith(TEXT("neck")) || Name.StartsWith(TEXT("head")))
		{
			return EAedirBodyPart::Head;
		}
		if (Name.StartsWith(TEXT("thigh")) || Name.StartsWith(TEXT("calf")) || Name.StartsWith(TEXT("foot")) || Name.StartsWith(TEXT("ball")))
		{
			return EAedirBodyPart::Leg;
		}
		const bool bArm = Name.StartsWith(TEXT("clavicle")) || Name.StartsWith(TEXT("upperarm")) || Name.StartsWith(TEXT("lowerarm")) || Name.StartsWith(TEXT("hand"))
			|| Name.StartsWith(TEXT("thumb")) || Name.StartsWith(TEXT("index")) || Name.StartsWith(TEXT("middle")) || Name.StartsWith(TEXT("ring")) || Name.StartsWith(TEXT("pinky"));
		if (bArm)
		{
			return Name.EndsWith(TEXT("_l")) ? EAedirBodyPart::LeftArm : EAedirBodyPart::RightArm;
		}
		return EAedirBodyPart::Spine;
	}
}

UAedirBodyControlComponent::UAedirBodyControlComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UAedirBodyControlComponent::Setup(USkeletalMeshComponent* InMesh, UCapsuleComponent* InCapsule)
{
	if (!InMesh || !InCapsule || !InMesh->GetPhysicsAsset())
	{
		return;
	}
	Mesh = InMesh;
	if (Control)
	{
		Control->DestroyAllControlsAndBodyModifiers();
	}
	else
	{
		Control = NewObject<UPhysicsControlComponent>(GetOwner(), TEXT("AedirBodyControl"));
		Control->RegisterComponent();
	}
	SpineControls.Reset();
	PostureControls.Reset();
	FootControls.Reset();
	LegModifiers.Reset();
	ArmModifiers[0].Reset();
	ArmModifiers[1].Reset();
	bArmPosed[0] = bArmPosed[1] = false;
	bArmLoose[0] = bArmLoose[1] = false;
	// The bodies are made anew simulated: posed again from the next frame if they are to be.
	bWholePosed = false;
	LegBones.Reset();
	HeadControls.Reset();
	LeftArmControls.Reset();
	RightArmControls.Reset();
	MuscleBones.Reset();
	ShoulderControls[0] = ShoulderControls[1] = NAME_None;
	LeftHandControls.Reset();
	RightHandControls.Reset();
	ForearmControls[0].Reset();
	ForearmControls[1].Reset();
	LegControls.Reset();
	LeftLegControls.Reset();
	RightLegControls.Reset();

	// The mesh stays where the capsule has it; its bones take where the simulated bodies are.
	Mesh->PhysicsTransformUpdateMode = EPhysicsTransformUpdateMode::ComponentTransformIsKinematic;
	Mesh->SetAllBodiesBelowSimulatePhysics(TEXT("pelvis"), true, true);
	Mesh->SetAllBodiesPhysicsBlendWeight(1.f);

	FPhysicsControlData Muscle;
	Muscle.LinearStrength = 0.f;
	Muscle.AngularStrength = 1.f;
	Muscle.AngularDampingRatio = DampingRatio;
	Muscle.LinearDampingRatio = DampingRatio;
	Muscle.MaxTorque = 0.f;
	Muscle.bUseSkeletalAnimation = true;
	Muscle.AngularTargetVelocityMultiplier = 1.f;
	Muscle.LinearTargetVelocityMultiplier = 1.f;
	Muscle.bUseAccelerationDriveMode = true;
	Muscle.bDisableCollision = true;

	FPhysicsControlModifierData Simulated;
	Simulated.MovementType = EPhysicsMovementType::Simulated;
	Simulated.CollisionType = ECollisionEnabled::QueryAndPhysics;
	Simulated.GravityMultiplier = 1.f;
	Simulated.PhysicsBlendWeight = 1.f;

	for (int32 Index = 0; Index < Mesh->Bodies.Num(); ++Index)
	{
		const FBodyInstance* Body = Mesh->Bodies[Index];
		const FName Bone = Body && Body->BodySetup.IsValid() ? Body->BodySetup->BoneName : NAME_None;
		if (Bone.IsNone())
		{
			continue;
		}
		const EAedirBodyPart Part = BodyPartOf(Bone);
		const FName Modifier = Control->CreateBodyModifier(Mesh, Bone, TEXT("Body"), Simulated);
		ModifierBones.Add(Modifier, Bone);
		if (Part == EAedirBodyPart::Leg)
		{
			LegModifiers.Add(Modifier);
			LegBones.Add(Bone);
		}
		if ((Part == EAedirBodyPart::LeftArm || Part == EAedirBodyPart::RightArm) && !Bone.ToString().StartsWith(TEXT("clavicle")))
		{
			ArmModifiers[Part == EAedirBodyPart::LeftArm ? 0 : 1].Add(Modifier);
		}
		const FString BoneText = Bone.ToString();
		if (Part == EAedirBodyPart::Hips)
		{
			HipModifier = Modifier;
			continue;
		}
		if (BoneText == TEXT("foot_l") || BoneText == TEXT("ball_l"))
		{
			LeftFootModifiers[BoneText.StartsWith(TEXT("foot")) ? 0 : 1] = Modifier;
		}
		if (BoneText == TEXT("foot_r") || BoneText == TEXT("ball_r"))
		{
			RightFootModifiers[BoneText.StartsWith(TEXT("foot")) ? 0 : 1] = Modifier;
		}

		// Held to the pose by its joint to the nearest part above it that has a body of its own.
		FName Parent = Mesh->GetParentBone(Bone);
		while (!Parent.IsNone() && !Mesh->GetBodyInstance(Parent))
		{
			Parent = Mesh->GetParentBone(Parent);
		}
		if (Parent.IsNone())
		{
			continue;
		}
		const bool bArmPart = Part == EAedirBodyPart::LeftArm || Part == EAedirBodyPart::RightArm;
		FPhysicsControlData ArmMuscle = Muscle;
		ArmMuscle.AngularDampingRatio = ArmDampingRatio;
		ArmMuscle.LinearDampingRatio = ArmDampingRatio;
		const FName Name = Control->CreateControl(Mesh, Parent, Mesh, Bone, bArmPart ? ArmMuscle : Muscle, FPhysicsControlTarget(), TEXT("Muscles"));
		MuscleBones.Add(Name, TPair<FName, FName>(Parent, Bone));
		if (BoneText == TEXT("upperarm_l") || BoneText == TEXT("upperarm_r"))
		{
			ShoulderControls[BoneText.EndsWith(TEXT("_l")) ? 0 : 1] = Name;
		}
		const bool bWrist = bArmPart && !BoneText.StartsWith(TEXT("clavicle")) && !BoneText.StartsWith(TEXT("upperarm")) && !BoneText.StartsWith(TEXT("lowerarm"));
		if (BoneText == TEXT("foot_l") || BoneText == TEXT("foot_r"))
		{
			// A foot finds where the pose sets it down, in the world: the leg's joints alone carry it too late.
			FPhysicsControlData Step = Muscle;
			Step.LinearStrength = 1.f;
			const FName Foot = Control->CreateControl(nullptr, NAME_None, Mesh, Bone, Step, FPhysicsControlTarget(), TEXT("Feet"));
			FootControls.Add(Foot);
			(BoneText == TEXT("foot_l") ? LeftFootControl : RightFootControl) = Foot;
		}
		if (Part == EAedirBodyPart::Spine || Part == EAedirBodyPart::Head)
		{
			// The trunk's sense of up: each part turned towards the pose in the world, which the joints alone cannot do
			// against the weight of everything above them.
			PostureControls.Add(Control->CreateControl(nullptr, NAME_None, Mesh, Bone, Muscle, FPhysicsControlTarget(), TEXT("Posture")));
		}
		switch (Part)
		{
		case EAedirBodyPart::Head: HeadControls.Add(Name); break;
		case EAedirBodyPart::LeftArm:
			(bWrist ? LeftHandControls : LeftArmControls).Add(Name);
			if (BoneText.StartsWith(TEXT("lowerarm")))
			{
				ForearmControls[0].Add(Name);
			}
			break;
		case EAedirBodyPart::RightArm:
			(bWrist ? RightHandControls : RightArmControls).Add(Name);
			if (BoneText.StartsWith(TEXT("lowerarm")))
			{
				ForearmControls[1].Add(Name);
			}
			break;
		case EAedirBodyPart::Leg:
			LegControls.Add(Name);
			(BoneText.EndsWith(TEXT("_l")) ? LeftLegControls : RightLegControls).Add(Name);
			break;
		default: SpineControls.Add(Name); break;
		}
	}

	HipData = Muscle;
	HipData.LinearStrength = 1.f;
	HipData.MaxForce = 0.f;
	HipControl = NAME_None;
	ApplyLegContacts();
	RebindHips(InCapsule);
	AppliedKey = -1.f;
	ApplyMultipliers();
	UE_LOG(LogAedir, Log, TEXT("%s: physical body with %d spine, %d head, %d+%d arm, %d+%d wrist and %d leg muscles."), *GetNameSafe(GetOwner()),
		SpineControls.Num(), HeadControls.Num(), LeftArmControls.Num(), RightArmControls.Num(), LeftHandControls.Num(), RightHandControls.Num(), LegControls.Num());
}

void UAedirBodyControlComponent::SetStrengths(float InUpright, float LeftArm, float RightArm)
{
	Upright = FMath::Clamp(InUpright, 0.f, 1.f);
	LeftArmShare = FMath::Clamp(LeftArm, 0.f, 1.f);
	RightArmShare = FMath::Clamp(RightArm, 0.f, 1.f);
	ApplyMultipliers();
}

void UAedirBodyControlComponent::SetBlowSoftness(float Share)
{
	const float Clamped = FMath::Clamp(Share, 0.f, 1.f);
	if (FMath::Abs(Clamped - BlowSoftness) > 0.04f || (Clamped != BlowSoftness && Clamped == 0.f))
	{
		BlowSoftness = Clamped;
		AppliedKey = -1.f;
		ApplyMultipliers();
	}
}

void UAedirBodyControlComponent::SetPartBlowSoftness(const float (&Shares)[4])
{
	bool bChanged = false;
	for (int32 Part = 0; Part < 4; ++Part)
	{
		const float Clamped = FMath::Clamp(Shares[Part], 0.f, 1.f);
		if (FMath::Abs(Clamped - PartBlowSoftness[Part]) > 0.04f || (Clamped != PartBlowSoftness[Part] && Clamped == 0.f))
		{
			PartBlowSoftness[Part] = Clamped;
			bChanged = true;
		}
	}
	if (bChanged)
	{
		AppliedKey = -1.f;
		ApplyMultipliers();
	}
}

void UAedirBodyControlComponent::SetTwoHandGrip(float Alpha)
{
	const float Clamped = FMath::Clamp(Alpha, 0.f, 1.f);
	if (FMath::Abs(Clamped - TwoHandGrip) > 0.05f || (Clamped != TwoHandGrip && (Clamped == 0.f || Clamped == 1.f)))
	{
		TwoHandGrip = Clamped;
		AppliedKey = -1.f;
		ApplyMultipliers();
	}
}

void UAedirBodyControlComponent::SetHandsArmed(bool bLeft, bool bRight)
{
	if (bHandArmed[0] != bLeft || bHandArmed[1] != bRight)
	{
		bHandArmed[0] = bLeft;
		bHandArmed[1] = bRight;
		AppliedKey = -1.f;
		ApplyMultipliers();
	}
}

void UAedirBodyControlComponent::SetArmLoads(float Left, float Right)
{
	LeftLoadShare = FMath::Clamp(Left, 0.1f, 1.f);
	RightLoadShare = FMath::Clamp(Right, 0.1f, 1.f);
	ApplyMultipliers();
}

void UAedirBodyControlComponent::SetKickLeg(int32 Leg)
{
	if (KickLeg != Leg)
	{
		KickLeg = Leg;
		AppliedKey = -1.0;
		ApplyMultipliers();
	}
}

void UAedirBodyControlComponent::SetHoistFreeArm(int32 Arm)
{
	if (HoistFreeArm != Arm)
	{
		HoistFreeArm = Arm;
		AppliedKey = -1.0;
		ApplyMultipliers();
	}
}

void UAedirBodyControlComponent::SetAirborne(bool bInAirborne)
{
	if (bAirborne != bInAirborne)
	{
		bAirborne = bInAirborne;
		ApplyMultipliers();
	}
}

void UAedirBodyControlComponent::SetLimp(bool bInLimp)
{
	if (bInLimp)
	{
		ReleaseHandoverArms(true);
	}
	if (bLimp != bInLimp)
	{
		bLimp = bInLimp;
		ApplyLegContacts();
		AppliedKey = -1.f;
		ApplyMultipliers();
	}
}

void UAedirBodyControlComponent::SetDownAwake(float Share, float ArmShare)
{
	const float Clamped = FMath::Clamp(Share, 0.f, 1.f);
	const float ArmClamped = FMath::Clamp(ArmShare, 0.f, 1.f);
	if (!FMath::IsNearlyEqual(DownAwake, Clamped, 0.02f) || !FMath::IsNearlyEqual(DownAwakeArms, ArmClamped, 0.02f))
	{
		DownAwake = Clamped;
		DownAwakeArms = ArmClamped;
		AppliedKey = -1.f;
		ApplyMultipliers();
	}
}

void UAedirBodyControlComponent::SetLegSlack(float Share)
{
	const float Clamped = FMath::Clamp(Share, 0.f, 1.f);
	if (!FMath::IsNearlyEqual(LegSlack, Clamped, 0.02f) || (Clamped <= 0.f && LegSlack > 0.f))
	{
		LegSlack = Clamped;
		AppliedKey = -1.f;
		ApplyMultipliers();
	}
}

void UAedirBodyControlComponent::SetFaint(float BodyWeight, float LegWeight, float Tone)
{
	const float Body = FMath::Clamp(BodyWeight, 0.f, 1.f);
	const float Legs = FMath::Clamp(LegWeight, 0.f, 1.f);
	if (!FMath::IsNearlyEqual(FaintBodyWeight, Body, 0.02f) || !FMath::IsNearlyEqual(FaintLegWeight, Legs, 0.02f) || (Body <= 0.f && Legs <= 0.f && (FaintBodyWeight > 0.f || FaintLegWeight > 0.f)))
	{
		FaintBodyWeight = Body;
		FaintLegWeight = Legs;
		FaintTone = FMath::Clamp(Tone, 0.f, 1.f);
		AppliedKey = -1.f;
		ApplyMultipliers();
	}
}

void UAedirBodyControlComponent::SetHoist(float Share)
{
	Hoist = FMath::Clamp(Share, 0.f, 1.f);
	ApplyMultipliers();
}

void UAedirBodyControlComponent::HoldArmsThroughHandover(float Seconds)
{
	if (!Control || Seconds <= 0.f || bDead)
	{
		return;
	}
	HandoverArmsUntil = (GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0) + Seconds;
	for (int32 Side = 0; Side < 2; ++Side)
	{
		// A broken arm keeps the hang it has of its own.
		if (bArmLoose[Side] || BreakLevel[Side] > 0)
		{
			continue;
		}
		TArray<FName> Arm = Side == 0 ? LeftArmControls : RightArmControls;
		Arm.Append(Side == 0 ? LeftHandControls : RightHandControls);
		HoldShapeNow(Arm);
		bArmHeldForHandover[Side] = true;
	}
}

void UAedirBodyControlComponent::ReleaseHandoverArms(bool bForce)
{
	if (!Control || !(bArmHeldForHandover[0] || bArmHeldForHandover[1]) || (!bForce && GetWorld() && GetWorld()->GetTimeSeconds() < HandoverArmsUntil))
	{
		return;
	}
	for (int32 Side = 0; Side < 2; ++Side)
	{
		if (!bArmHeldForHandover[Side])
		{
			continue;
		}
		bArmHeldForHandover[Side] = false;
		TArray<FName> Arm = Side == 0 ? LeftArmControls : RightArmControls;
		Arm.Append(Side == 0 ? LeftHandControls : RightHandControls);
		FollowAnimation(Arm);
		// Still coming in, they go after where the pose is and not how fast it moves, as all the others do then.
		const float FollowSpeed = HoldEase >= 1.f ? 1.f : 0.f;
		for (const FName& Name : Arm)
		{
			Control->SetControlUseSkeletalAnimation(Name, true, FollowSpeed, FollowSpeed);
		}
	}
	ApplyBrokenArms();
}

void UAedirBodyControlComponent::SetHoldEase(float Share)
{
	ReleaseHandoverArms(false);
	const float Clamped = FMath::Clamp(Share, 0.f, 1.f);
	// Only as it changes enough to matter, and once more as it comes to its end.
	if (FMath::Abs(Clamped - HoldEase) > 0.02f || (Clamped != HoldEase && (Clamped == 0.f || Clamped == 1.f)))
	{
		// While it comes in, the muscles go after where the pose is, not after how fast it moves: the pose turns from getting
		// up to standing at once (the knees from bent double to straight in a frame), and that speed is no speed to follow.
		const bool bFollowSpeed = Clamped >= 1.f;
		if (Control && bFollowSpeed != (HoldEase >= 1.f))
		{
			for (const FName& Name : Control->GetAllControlNames())
			{
				FPhysicsControlData Data;
				if (Control->GetControlData(Name, Data) && Data.bUseSkeletalAnimation)
				{
					Control->SetControlUseSkeletalAnimation(Name, true, bFollowSpeed ? 1.f : 0.f, bFollowSpeed ? 1.f : 0.f);
				}
			}
		}
		HoldEase = Clamped;
		AppliedKey = -1.f;
		ApplyMultipliers();
	}
}

void UAedirBodyControlComponent::SetDead(bool bInDead)
{
	if (bDead != bInDead)
	{
		bDead = bInDead;
		DeadTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
		// Dead, the muscles hold what shape the body had, more and more weakly; not the pose the living one was asked.
		TArray<FName> All;
		All.Append(SpineControls);
		All.Append(HeadControls);
		All.Append(LeftArmControls);
		All.Append(RightArmControls);
		All.Append(LeftHandControls);
		All.Append(RightHandControls);
		All.Append(LegControls);
		if (bDead)
		{
			HoldShapeNow(All);
		}
		else
		{
			FollowAnimation(All);
			bArmLoose[0] = bArmLoose[1] = false;
			ApplyBrokenArms();
		}
		AppliedKey = -1.f;
		ApplyMultipliers();
	}
}

float UAedirBodyControlComponent::GetDeadShareNow() const
{
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : DeadTime;
	const float Share = DeadFadeSeconds > KINDA_SMALL_NUMBER ? FMath::Clamp(static_cast<float>(Now - DeadTime) / DeadFadeSeconds, 0.f, 1.f) : 1.f;
	return FMath::Lerp(DeadStartShare, DeadShare, Share);
}

void UAedirBodyControlComponent::HoldShapeNow(const TArray<FName>& Names)
{
	if (!Control || !Mesh)
	{
		return;
	}
	for (const FName& Name : Names)
	{
		const TPair<FName, FName>* Bones = MuscleBones.Find(Name);
		if (!Bones)
		{
			continue;
		}
		const FQuat Parent = Mesh->GetBoneQuaternion(Bones->Key);
		const FQuat Child = Mesh->GetBoneQuaternion(Bones->Value);
		Control->SetControlUseSkeletalAnimation(Name, false);
		Control->SetControlTargetOrientation(Name, (Parent.Inverse() * Child).Rotator(), 0.f, true, false);
	}
}

void UAedirBodyControlComponent::FollowAnimation(const TArray<FName>& Names)
{
	if (!Control)
	{
		return;
	}
	for (const FName& Name : Names)
	{
		Control->SetControlUseSkeletalAnimation(Name, true);
		Control->SetControlTargetOrientation(Name, FRotator::ZeroRotator, 0.f, true, false);
	}
}

void UAedirBodyControlComponent::HangBrokenArm(int32 Side)
{
	const FName Shoulder = ShoulderControls[Side];
	const TPair<FName, FName>* Bones = MuscleBones.Find(Shoulder);
	if (!Control || !Mesh || !Bones)
	{
		return;
	}
	const FName Elbow = Side == 0 ? FName(TEXT("lowerarm_l")) : FName(TEXT("lowerarm_r"));
	// Worked out on the body standing as it was made, not as it lies or rises now: hanging down the side of an upright
	// trunk, a little out, whatever way the trunk is turned when the bone breaks or the body gets up.
	const USkinnedAsset* Asset = Mesh->GetSkinnedAsset();
	if (!Asset)
	{
		return;
	}
	const FReferenceSkeleton& Skeleton = Asset->GetRefSkeleton();
	const auto Standing = [&Skeleton](FName Bone)
	{
		FTransform Pose = FTransform::Identity;
		for (int32 Index = Skeleton.FindBoneIndex(Bone); Index != INDEX_NONE; Index = Skeleton.GetParentIndex(Index))
		{
			Pose = Pose * Skeleton.GetRefBonePose()[Index];
		}
		return Pose;
	};
	const FTransform Clavicle = Standing(Bones->Key);
	const FTransform Upper = Standing(Bones->Value);
	const FVector Along = (Standing(Elbow).GetLocation() - Upper.GetLocation()).GetSafeNormal();
	// In the model's own frame up is +Z, and the left side +X.
	const FVector Out = FVector(Side == 0 ? 1.f : -1.f, 0.f, 0.f);
	const float OutRadians = FMath::DegreesToRadians(BrokenArmOutDegrees);
	const FVector Down = (FVector(0.f, 0.f, -1.f) * FMath::Cos(OutRadians) + Out * FMath::Sin(OutRadians)).GetSafeNormal();
	const FQuat Hanging = FQuat::FindBetweenNormals(Along, Down) * Upper.GetRotation();
	Control->SetControlUseSkeletalAnimation(Shoulder, false);
	Control->SetControlTargetOrientation(Shoulder, (Clavicle.GetRotation().Inverse() * Hanging).Rotator(), 0.f, true, false);
	// Below the shoulder the arm is held weakly as it hangs at rest, nearly straight, not in whatever bend it had.
	TArray<FName> Below = Side == 0 ? LeftArmControls : RightArmControls;
	Below.Remove(Shoulder);
	Below.Append(Side == 0 ? LeftHandControls : RightHandControls);
	for (const FName& Name : Below)
	{
		if (const TPair<FName, FName>* Joint = MuscleBones.Find(Name))
		{
			Control->SetControlUseSkeletalAnimation(Name, false);
			Control->SetControlTargetOrientation(Name, (Standing(Joint->Key).GetRotation().Inverse() * Standing(Joint->Value).GetRotation()).Rotator(), 0.f, true, false);
		}
	}
	// Every joint of it is dragged on by the body it hangs from, so running it is carried along and does not stream out
	// behind like a flag.
	Below.Add(Shoulder);
	for (const FName& Name : Below)
	{
		Control->SetControlAngularData(Name, 1.f, ArmDampingRatio * BrokenArmDampingShare, BrokenArmDrag, 0.f, true);
	}
}

void UAedirBodyControlComponent::HangBelowBreak(int32 Side)
{
	const USkinnedAsset* Asset = Mesh ? Mesh->GetSkinnedAsset() : nullptr;
	if (!Control || !Asset)
	{
		return;
	}
	// Each joint from the break out held weakly as it is in the body as it was made, nearly straight, and dragged on by the
	// arm above, which goes on as the pose has it.
	const FReferenceSkeleton& Skeleton = Asset->GetRefSkeleton();
	const auto Standing = [&Skeleton](FName Bone)
	{
		FTransform Pose = FTransform::Identity;
		for (int32 Index = Skeleton.FindBoneIndex(Bone); Index != INDEX_NONE; Index = Skeleton.GetParentIndex(Index))
		{
			Pose = Pose * Skeleton.GetRefBonePose()[Index];
		}
		return Pose;
	};
	for (const FName& Name : BrokenControls[Side])
	{
		if (const TPair<FName, FName>* Joint = MuscleBones.Find(Name))
		{
			Control->SetControlUseSkeletalAnimation(Name, false);
			Control->SetControlTargetOrientation(Name, (Standing(Joint->Key).GetRotation().Inverse() * Standing(Joint->Value).GetRotation()).Rotator(), 0.f, true, false);
			Control->SetControlAngularData(Name, 1.f, ArmDampingRatio * BrokenArmDampingShare, BrokenArmDrag, 0.f, true);
		}
	}
	for (const FName& Modifier : BrokenModifiers[Side])
	{
		Control->SetBodyModifierMovementType(Modifier, EPhysicsMovementType::Simulated);
		Control->SetBodyModifierPhysicsBlendWeight(Modifier, 1.f);
	}
}

void UAedirBodyControlComponent::SetPunchArm(int32 Side)
{
	if (PunchArm != Side)
	{
		PunchArm = Side;
		AppliedKey = -1.f;
		ApplyMultipliers();
	}
}

void UAedirBodyControlComponent::SetSwingArms(float Left, float Right)
{
	// Taken in quarter steps, so the muscles are not set anew every frame of a swing.
	const float Steps[2] = { FMath::RoundToFloat(FMath::Clamp(Left, 0.f, 1.f) * 4.f) / 4.f, FMath::RoundToFloat(FMath::Clamp(Right, 0.f, 1.f) * 4.f) / 4.f };
	if (Steps[0] != SwingArm[0] || Steps[1] != SwingArm[1])
	{
		SwingArm[0] = Steps[0];
		SwingArm[1] = Steps[1];
		AppliedKey = -1.f;
		ApplyMultipliers();
	}
}

void UAedirBodyControlComponent::SetArmBoost(bool bRight, bool bBoost)
{
	if (bArmBoost[bRight ? 1 : 0] != bBoost)
	{
		bArmBoost[bRight ? 1 : 0] = bBoost;
		AppliedKey = -1.f;
		ApplyMultipliers();
	}
}

void UAedirBodyControlComponent::SetBrokenLimbs(int32 LeftArm, int32 RightArm, int32 LeftLeg, int32 RightLeg)
{
	const int32 Now[4] = { LeftArm, RightArm, LeftLeg, RightLeg };
	if (FMemory::Memcmp(Now, BreakLevel, sizeof(Now)) != 0)
	{
		FMemory::Memcpy(BreakLevel, Now, sizeof(Now));
		// A whole arm hangs from the shoulder; a whole leg is weak from the hip.
		for (int32 Limb = 0; Limb < 4; ++Limb)
		{
			bBroken[Limb] = BreakLevel[Limb] >= 3;
		}
		GatherBroken();
		AppliedKey = -1.f;
		ApplyMultipliers();
		ApplyBrokenArms();
	}
}

void UAedirBodyControlComponent::GatherBroken()
{
	// What lies from the break out: for a broken hand the wrist and the fingers, for a broken forearm the elbow down.
	const auto Rank = [](FName Bone) { return UAedirWoundComponent::GetBoneBreakLevel(Bone); };
	for (int32 Limb = 0; Limb < 4; ++Limb)
	{
		BrokenControls[Limb].Reset();
		BrokenModifiers[Limb].Reset();
		const bool bArm = Limb < 2;
		const TCHAR* Side = Limb % 2 == 0 ? TEXT("_l") : TEXT("_r");
		const auto Belongs = [&](FName Bone)
		{
			const FString Name = Bone.ToString();
			const bool bArmBone = Name.StartsWith(TEXT("upperarm")) || Name.StartsWith(TEXT("lowerarm")) || Rank(Bone) == 1 && !Name.StartsWith(TEXT("foot")) && !Name.StartsWith(TEXT("ball"));
			const bool bLegBone = Name.StartsWith(TEXT("thigh")) || Name.StartsWith(TEXT("calf")) || Name.StartsWith(TEXT("foot")) || Name.StartsWith(TEXT("ball"));
			return Name.EndsWith(Side) && (bArm ? bArmBone : bLegBone) && Rank(Bone) > 0 && Rank(Bone) <= BreakLevel[Limb];
		};
		for (const TPair<FName, TPair<FName, FName>>& Muscle : MuscleBones)
		{
			if (Belongs(Muscle.Value.Value))
			{
				BrokenControls[Limb].Add(Muscle.Key);
			}
		}
		for (const TPair<FName, FName>& Modifier : ModifierBones)
		{
			if (Belongs(Modifier.Value))
			{
				BrokenModifiers[Limb].Add(Modifier.Key);
			}
		}
	}
}

void UAedirBodyControlComponent::ApplyBrokenArms()
{
	if (!Control)
	{
		return;
	}
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const bool bLoose = bBroken[Side];
		// Broken further out than the shoulder: only what lies from the break out hangs at rest, slack and dragged along.
		if (!bLoose && BreakLevel[Side] > 0 && !bDead)
		{
			if (bArmLoose[Side])
			{
				TArray<FName> Arm = Side == 0 ? LeftArmControls : RightArmControls;
				Arm.Append(Side == 0 ? LeftHandControls : RightHandControls);
				FollowAnimation(Arm);
				for (const FName& Name : Arm)
				{
					Control->SetControlAngularData(Name, 1.f, ArmDampingRatio, 0.f, 0.f, true);
				}
			}
			HangBelowBreak(Side);
			// Marked loose, so it is put back whole once it mends.
			bArmLoose[Side] = true;
			continue;
		}
		if (!bLoose && !bArmLoose[Side])
		{
			continue;
		}
		bArmLoose[Side] = bLoose;
		if (!bDead)
		{
			if (bLoose)
			{
				HangBrokenArm(Side);
			}
			else
			{
				TArray<FName> Arm = Side == 0 ? LeftArmControls : RightArmControls;
				Arm.Append(Side == 0 ? LeftHandControls : RightHandControls);
				FollowAnimation(Arm);
				for (const FName& Name : Arm)
				{
					Control->SetControlAngularData(Name, 1.f, ArmDampingRatio, 0.f, 0.f, true);
				}
			}
		}
		for (const FName& Modifier : ArmModifiers[Side])
		{
			const bool bKinematic = !bLoose && bWholePosed;
			Control->SetBodyModifierMovementType(Modifier, bKinematic ? EPhysicsMovementType::Kinematic : EPhysicsMovementType::Simulated);
			Control->SetBodyModifierPhysicsBlendWeight(Modifier, bLoose ? 1.f : bWholePosed || bArmPosed[Side] ? 0.f : 1.f);
			// It carries all its weight: no foot under it takes any of it.
			if (bLoose)
			{
				Control->SetBodyModifierGravityMultiplier(Modifier, 1.f);
			}
		}
	}
}

void UAedirBodyControlComponent::SetRising(bool bInRising)
{
	if (bRising != bInRising)
	{
		bRising = bInRising;
		ApplyLegContacts();
		AppliedKey = -1.f;
		ApplyMultipliers();
	}
}

void UAedirBodyControlComponent::ApplyLegContacts()
{
	if (!Control)
	{
		return;
	}
	// Down, or pushing up off the ground on hands and knees, the legs bear on the ground. Standing, the steps set them on it:
	// the floor or a step's edge would only push them out of place, so they pass the fixed world, but they stay solid to other
	// bodies, the dead, weapons and loose things, which can no more pass through a standing man's legs than through his trunk.
	const ECollisionResponse World = bLimp || bRising ? ECR_Block : ECR_Ignore;
	for (const FName& Bone : LegBones)
	{
		if (FBodyInstance* Body = Mesh ? Mesh->GetBodyInstance(Bone) : nullptr)
		{
			Body->SetResponseToChannel(ECC_WorldStatic, World);
			Body->SetResponseToChannel(ECC_WorldDynamic, World);
		}
	}
}

void UAedirBodyControlComponent::SetHipsCarried(bool bCarried)
{
	if (bHipsCarried != bCarried && Control && !HipModifier.IsNone())
	{
		bHipsCarried = bCarried;
		Control->SetBodyModifierMovementType(HipModifier, bCarried || bWholePosed ? EPhysicsMovementType::Kinematic : EPhysicsMovementType::Simulated);
		AppliedKey = -1.f;
		ApplyMultipliers();
	}
}

void UAedirBodyControlComponent::SetPassable(bool bPassable)
{
	if (Control && bPassable != bPassableNow)
	{
		bPassableNow = bPassable;
		Control->SetBodyModifiersInSetCollisionType(TEXT("Body"), bPassable ? ECollisionEnabled::QueryOnly : ECollisionEnabled::QueryAndPhysics);
	}
}

void UAedirBodyControlComponent::SetFeetPlanted(bool bLeft, bool bRight)
{
	if (!Control)
	{
		return;
	}
	// Down, no foot holds anything.
	const bool bPlanting = CVarAedirBodyPlant.GetValueOnGameThread() != 0;
	const bool bWantLeft = bLeft && !bLimp && bPlanting;
	const bool bWantRight = bRight && !bLimp && bPlanting;
	if (bWantLeft != bLeftPlanted)
	{
		bLeftPlanted = bWantLeft;
		for (const FName& Modifier : LeftFootModifiers)
		{
			if (!Modifier.IsNone())
			{
				Control->SetBodyModifierMovementType(Modifier, bWantLeft || bWholePosed ? EPhysicsMovementType::Kinematic : EPhysicsMovementType::Simulated);
			}
		}
	}
	if (bWantRight != bRightPlanted)
	{
		bRightPlanted = bWantRight;
		for (const FName& Modifier : RightFootModifiers)
		{
			if (!Modifier.IsNone())
			{
				Control->SetBodyModifierMovementType(Modifier, bWantRight || bWholePosed ? EPhysicsMovementType::Kinematic : EPhysicsMovementType::Simulated);
			}
		}
	}
}

FVector UAedirBodyControlComponent::GetPoseLocation(FName Bone) const
{
	return Control && Mesh ? Control->GetCachedBoneTransform(Mesh, Bone).GetLocation() : FVector::ZeroVector;
}

FTransform UAedirBodyControlComponent::GetPoseTransform(FName Bone) const
{
	return Control && Mesh ? Control->GetCachedBoneTransform(Mesh, Bone) : FTransform::Identity;
}

void UAedirBodyControlComponent::RebindHips(UCapsuleComponent* InCapsule)
{
	if (!Control || !Mesh || !InCapsule)
	{
		return;
	}
	if (!HipControl.IsNone())
	{
		Control->DestroyControl(HipControl);
	}
	// The hips are held where the pose has them on the capsule, in place and in turn.
	HipControl = Control->CreateControl(InCapsule, NAME_None, Mesh, TEXT("pelvis"), HipData, FPhysicsControlTarget(), TEXT("Hips"));
	bReady = !HipControl.IsNone();
	UE_LOG(LogAedir, Verbose, TEXT("[Body] %s: hips tied to the capsule as %s."), *GetNameSafe(GetOwner()), *HipControl.ToString());
	AppliedKey = -1.f;
	ApplyMultipliers();
}

void UAedirBodyControlComponent::Teleported(const FVector& Offset)
{
	if (!Control || !bReady || !Mesh)
	{
		return;
	}
	// The whole body is carried over as it is, every part by the same move, and set at rest: whatever speed the parts had
	// from being torn after the capsule goes with it.
	for (FBodyInstance* Body : Mesh->Bodies)
	{
		if (Body && Body->IsValidBodyInstance())
		{
			FTransform Moved = Body->GetUnrealWorldTransform();
			Moved.SetScale3D(FVector::OneVector);
			Moved.AddToTranslation(Offset);
			Body->SetBodyTransform(Moved, ETeleportType::TeleportPhysics);
		}
	}
	Mesh->SetAllPhysicsLinearVelocity(FVector::ZeroVector);
	Mesh->SetAllPhysicsAngularVelocityInRadians(FVector::ZeroVector);
	Control->SetCachedBoneVelocitiesToZero();
}

void UAedirBodyControlComponent::ApplyMultipliers()
{
	if (!Control || !bReady)
	{
		return;
	}
	// Only when something changed enough to matter.
	const auto Step = [](float Share) { return static_cast<double>(FMath::RoundToInt(Share * 50.f)); };
	const float DeadNow = bDead ? GetDeadShareNow() : 0.f;
	const double Key = (bLimp ? 1.0 : 0.0) + (bHipsCarried ? 2.0 : 0.0) + (bAirborne ? 4.0 : 0.0) + (bRising ? 8.0 : 0.0)
		+ 16.0 * (Step(Upright) + 64.0 * (Step(LeftArmShare) + 64.0 * (Step(RightArmShare) + 64.0 * (Step(LeftLoadShare) + 64.0 * (Step(RightLoadShare) + 64.0 * Step(DeadNow * 10.f)))))) + 1.0e13 * Step(bLimp ? Hoist : 0.f) + 1.0e15 * Step(bLimp ? DownAwake : 0.f);
	// A tuning console variable changed counts as a change too.
	const float Tuning = CVarAedirBodyPosture.GetValueOnGameThread() + 3.f * CVarAedirBodyGravity.GetValueOnGameThread() + 7.f * CVarAedirBodyFoot.GetValueOnGameThread()
		+ 13.f * CVarAedirBodyHips.GetValueOnGameThread() + 17.f * CVarAedirBodyRise.GetValueOnGameThread() + 19.f * CVarAedirBodySpine.GetValueOnGameThread();
	if (Key == AppliedKey && Tuning == AppliedTuning)
	{
		return;
	}
	AppliedKey = Key;
	AppliedTuning = Tuning;
	const float SpineHz = CVarAedirBodySpine.GetValueOnGameThread() >= 0.f ? CVarAedirBodySpine.GetValueOnGameThread() : SpineStrength;

	// A dead body keeps less of its muscles than a living one that is down.
	// Down but awake, the muscles keep what they have standing; only the senseless are slack.
	const float Awake = bLimp && !bDead ? DownAwake : 0.f;
	const float LimpBase = bDead ? DeadNow : FMath::Lerp(LimpShare, 1.f, Awake);
	// Just gone out on its feet the muscles let go over a moment, the legs as fast as the faint has them.
	const float Limp = bLimp ? FMath::Lerp(LimpBase, FMath::Max(FaintTone, LimpBase), FaintBodyWeight) : LimpBase;
	// Down but awake, the legs keep less still: pulled to the pose as hard as the trunk, they straightened out as the body came
	// down and pushed it along the ground and off it.
	// Just knocked down they are slacker still for a moment (LegSlack), as a senseless body's.
	const float LegBase = bDead ? DeadNow : FMath::Lerp(FMath::Lerp(LimpShare, 1.f, Awake * DownAwakeLegShare), LimpShare, LegSlack);
	const float LegLimp = bLimp ? FMath::Lerp(LegBase, FMath::Max(FaintTone, LegBase), FaintLegWeight) : LimpBase;
	const float Hauled = bLimp && !bDead ? Hoist : 0.f;
	// Just hauled up, the muscles come from the strength they lifted with to all of it (HoldEase), taking the body into the
	// standing pose over a moment rather than straightening the legs from kneeling in a step or two.
	const float Standing = FMath::Lerp(0.35f, 1.f, Upright);
	const float Body = bLimp ? FMath::Lerp(Limp, HoistMuscleShare, Hauled) : FMath::Lerp(HoistMuscleShare, Standing, HoldEase);
	// Just hauled up, the legs come from a little of their strength to all of it: started at what lifted the body, they
	// straightened from the crouch it ended in at once and threw the hips up a fifth of a metre in two frames.
	const float LegBody = bLimp ? FMath::Lerp(LegLimp, HoistLegShare, Hauled) : FMath::Lerp(SettleLegStartShare, Standing, HoldEase);
	const auto Apply = [this](const TArray<FName>& Names, float AngularHz, float LinearHz)
	{
		FPhysicsControlMultiplier Multiplier;
		Multiplier.AngularStrengthMultiplier = AngularHz;
		Multiplier.LinearStrengthMultiplier = FVector(LinearHz);
		for (const FName& Name : Names)
		{
			Control->SetControlMultiplier(Name, Multiplier, true);
		}
	};
	// Getting up the trunk, the head and the arms give more.
	// A blow just now slackens the trunk, the head and the arms for a moment, and the trunk and head always give a little.
	const float Blow = bLimp ? 1.f : 1.f - BlowSoftness;
	const float Soft = (bRising && !bLimp ? RisingMuscleShare : 1.f) * Blow;
	const float Trunk = Soft * (bLimp ? 1.f : TrunkMuscleShare);
	// The part struck goes slacker still for a moment.
	const auto PartSoft = [&](int32 Part) { return bLimp ? 1.f : 1.f - PartBlowSoftness[Part]; };
	Apply(SpineControls, SpineHz * Body * Trunk * PartSoft(0), 0.f);
	Apply(HeadControls, HeadStrength * (bLimp ? FMath::Lerp(Limp, HoistHeadShare, Hauled) : FMath::Lerp(HoistHeadShare, Standing, HoldEase)) * Trunk * PartSoft(1), 0.f);
	Apply(LeftLegControls, LegStrength * LegBody, 0.f);
	Apply(RightLegControls, LegStrength * LegBody, 0.f);
	// A broken leg is weak only from the break down, down on the ground as well as standing: there, as strong as the other, a
	// broken knee straightened and threw the body along.
	for (int32 Limb = 2; Limb < 4; ++Limb)
	{
		Apply(BrokenControls[Limb], LegStrength * LegBody * BrokenShare, 0.f);
	}
	const float ArmHz = CVarAedirBodyArm.GetValueOnGameThread() >= 0.f ? CVarAedirBodyArm.GetValueOnGameThread() : ArmStrength;
	// A broken arm hangs as a limp body's arm does, the muscle in it still there (LimpShare, its forearm and wrist slacker
	// as a limp one's); a hurt one keeps at least some of its strength.
	const float ArmAwake = bLimp && !bDead ? DownAwakeArms : 0.f;
	const auto LimpArmOf = [&](int32 Side) { return FMath::Lerp(FMath::Lerp(bDead ? LimpBase : FMath::Lerp(LimpShare, 1.f, ArmAwake), FMath::Max(FaintTone, LimpBase), FaintBodyWeight), Side == HoistFreeArm || HoistFreeArm == AedirBothHands ? HoistFreeArmShare : HoistArmShare, Hauled); };
	const float LimpArm[2] = { LimpArmOf(0), LimpArmOf(1) };
	const float LeftArmHz = ArmHz * (bLimp ? LimpArm[0] : bBroken[0] ? LimpShare : FMath::Lerp(0.3f, 1.f, LeftArmShare) * LeftLoadShare) * (bArmBoost[0] ? ArmFreeBoost : 1.f) * (PunchArm == 0 && !bLimp ? PunchArmBoost : bLimp ? 1.f : FMath::Lerp(1.f, SwingArmBoost, SwingArm[0]));
	const float RightArmHz = ArmHz * (bLimp ? LimpArm[1] : bBroken[1] ? LimpShare : FMath::Lerp(0.3f, 1.f, RightArmShare) * RightLoadShare) * (bArmBoost[1] ? ArmFreeBoost : 1.f) * (PunchArm == 1 && !bLimp ? PunchArmBoost : bLimp ? 1.f : FMath::Lerp(1.f, SwingArmBoost, SwingArm[1]));
	// The arms keep most of their muscle through a blow.
	const float ArmSoft = (bRising && !bLimp ? RisingMuscleShare : 1.f) * (bLimp ? 1.f : 1.f - BlowSoftness * FMath::Clamp(BlowArmSlackShare, 0.f, 1.f));
	Apply(LeftArmControls, LeftArmHz * ArmSoft * PartSoft(2), 0.f);
	Apply(RightArmControls, RightArmHz * ArmSoft * PartSoft(3), 0.f);
	// A broken arm's shoulder still holds it hanging.
	for (int32 Side = 0; Side < 2; ++Side)
	{
		if (bBroken[Side] && !bLimp && !ShoulderControls[Side].IsNone())
		{
			Apply({ ShoulderControls[Side] }, ArmHz * BrokenShoulderShare, 0.f);
		}
	}
	// The wrists are looser than the arm above them, less so with both hands on one thing.
	// A hand on a weapon braces its wrist.
	const float WristOf[2] = { FMath::Lerp(bHandArmed[0] ? ArmedWristShare : WristShare, TwoHandWristShare, TwoHandGrip), FMath::Lerp(bHandArmed[1] ? ArmedWristShare : WristShare, TwoHandWristShare, TwoHandGrip) };
	// Down or dead, the elbows and the wrists go slacker still than the rest of the arm.
	const float LimpForearm = FMath::Lerp(LimpForearmShare, 1.f, ArmAwake);
	const float Slack[2] = { bBroken[0] ? LimpForearmShare : bLimp ? LimpForearm : 1.f, bBroken[1] ? LimpForearmShare : bLimp ? LimpForearm : 1.f };
	Apply(LeftHandControls, LeftArmHz * WristOf[0] * Slack[0], 0.f);
	Apply(RightHandControls, RightArmHz * WristOf[1] * Slack[1], 0.f);
	for (int32 Side = 0; Side < 2; ++Side)
	{
		if (bLimp || bBroken[Side])
		{
			Apply(ForearmControls[Side], (Side == 0 ? LeftArmHz : RightArmHz) * ArmSoft * Slack[Side], 0.f);
		}
		// Broken further out, what hangs from the break is as slack as a limp forearm; the rest of the arm keeps its strength.
		else if (BreakLevel[Side] > 0)
		{
			Apply(BrokenControls[Side], ArmHz * LimpShare * LimpForearmShare * ArmSoft, 0.f);
		}
	}
	// Down, the hips are free; carried, the pose places them and the control rests.
	const bool bHold = !bLimp && !bHipsCarried;
	const float Hips = CVarAedirBodyHips.GetValueOnGameThread() >= 0.f ? CVarAedirBodyHips.GetValueOnGameThread() : HipLinearStrength;
	// Rising, the hips are lifted along the moves by the muscles, as hard as the body has it in it, never carried.
	const float Rise = CVarAedirBodyRise.GetValueOnGameThread() >= 0.f ? CVarAedirBodyRise.GetValueOnGameThread() : RiseHipShare;
	const float HipShare = bRising ? Rise * Body : Body;
	const float HipHold = FMath::Lerp(SettleHipStartShare, 1.f, HoldEase);
	Apply({ HipControl }, bHold ? HipAngularStrength * HipShare * HipHold : 0.f, bHold ? Hips * HipShare * HipHold : 0.f);
	Control->SetControlEnabled(HipControl, bHold);

	// The trunk is kept upright as a whole, and standing it carries only part of its weight.
	const float Posture = CVarAedirBodyPosture.GetValueOnGameThread() >= 0.f ? CVarAedirBodyPosture.GetValueOnGameThread() : PostureStrength;
	Apply(PostureControls, bLimp ? 0.f : Posture * Body * Soft, 0.f);
	for (const FName& Name : PostureControls)
	{
		Control->SetControlEnabled(Name, !bLimp && Posture > 0.f);
	}
	const float Foot = CVarAedirBodyFoot.GetValueOnGameThread() >= 0.f ? CVarAedirBodyFoot.GetValueOnGameThread() : FootStrength;
	// Hauled up with its feet on the ground, they are held there from the start.
	const float FootHold = FMath::Lerp(SettleFootStartShare, 1.f, HoldEase);
	Apply(FootControls, bLimp ? 0.f : Foot * Body * FootHold, bLimp ? 0.f : Foot * Body * FootHold);
	// A kicking foot is thrown along its arc by the whole leg, much harder than a step sets a foot down.
	if (!bLimp && KickLeg >= 0)
	{
		Apply({ KickLeg == 0 ? LeftFootControl : RightFootControl }, Foot * Body * KickFootShare, Foot * Body * KickFootShare);
	}
	for (const FName& Name : FootControls)
	{
		Control->SetControlEnabled(Name, !bLimp && Foot > 0.f);
	}
	const float Weight = CVarAedirBodyGravity.GetValueOnGameThread() >= 0.f ? CVarAedirBodyGravity.GetValueOnGameThread() : StandingGravity;
	// The feet carry part of the weight only while they stand on something; in the air it all falls alike.
	// Getting up the body has the weight of a body lying down to lift: the muscles bring up all of it, not a lightened one.
	const float Carried = bRising ? FMath::Lerp(1.f, Weight, Upright * (1.f - RisingWeightShare)) : FMath::Lerp(1.f, Weight, Upright);
	Control->SetBodyModifiersInSetGravityMultiplier(TEXT("Body"), bLimp || bAirborne ? 1.f : Carried);
	for (int32 Side = 0; Side < 2; ++Side)
	{
		if (bArmLoose[Side])
		{
			Control->SetBodyModifiersGravityMultiplier(ArmModifiers[Side], 1.f);
		}
	}
}

void UAedirBodyControlComponent::SetArmsPosed(bool bLeft, bool bRight)
{
	const bool Wanted[2] = { bLeft, bRight };
	for (int32 Side = 0; Side < 2; ++Side)
	{
		if (!Control || bWholePosed || bArmPosed[Side] == Wanted[Side] || bArmLoose[Side])
		{
			continue;
		}
		bArmPosed[Side] = Wanted[Side];
		// The arm is shown as the pose has it; its bodies still simulate under it, held to the pose by their muscles, for
		// what they strike and are struck by. Made kinematic instead they were moved by two systems at once and ran off.
		for (const FName& Modifier : ArmModifiers[Side])
		{
			Control->SetBodyModifierPhysicsBlendWeight(Modifier, Wanted[Side] ? 0.f : 1.f);
		}
	}
}


void UAedirBodyControlComponent::SetWholePosed(bool bPosed)
{
	if (!Control || bWholePosed == bPosed)
	{
		return;
	}
	bWholePosed = bPosed;
	Control->SetBodyModifiersInSetMovementType(TEXT("Body"), bPosed ? EPhysicsMovementType::Kinematic : EPhysicsMovementType::Simulated);
	Control->SetBodyModifiersInSetPhysicsBlendWeight(TEXT("Body"), bPosed ? 0.f : 1.f);
	// The hips and the feet have modifiers of their own, held kinematic by their own states when physics comes back.
	TArray<FName> Own = { HipModifier, LeftFootModifiers[0], LeftFootModifiers[1], RightFootModifiers[0], RightFootModifiers[1] };
	for (const FName& Modifier : Own)
	{
		if (Modifier.IsNone())
		{
			continue;
		}
		const bool bOwnKinematic = Modifier == HipModifier ? bHipsCarried : (Modifier == LeftFootModifiers[0] || Modifier == LeftFootModifiers[1] ? bLeftPlanted : bRightPlanted);
		Control->SetBodyModifierMovementType(Modifier, bPosed || bOwnKinematic ? EPhysicsMovementType::Kinematic : EPhysicsMovementType::Simulated);
		Control->SetBodyModifierPhysicsBlendWeight(Modifier, bPosed ? 0.f : 1.f);
	}
	// Back to physics, the arms take up their own posing again.
	bArmPosed[0] = bArmPosed[1] = false;
	// A broken arm still hangs loose.
	bArmLoose[0] = bArmLoose[1] = false;
	ApplyBrokenArms();
}
