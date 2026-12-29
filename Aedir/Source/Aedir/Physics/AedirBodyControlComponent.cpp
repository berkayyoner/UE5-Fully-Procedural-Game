#include "Physics/AedirBodyControlComponent.h"
#include "Physics/AedirBalanceComponent.h"
#include "Wounds/AedirWoundComponent.h"
#include "Creature/AedirCreature.h"
#include "Creature/AedirStatsComponent.h"
#include "Engine/SkinnedAsset.h"
#include "ReferenceSkeleton.h"

#include "Aedir.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "PhysicsControlComponent.h"
#include "Physics/AedirPhysicsControl.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/ConstraintInstance.h"
#include "GameFramework/Controller.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "HAL/IConsoleManager.h"
#include "Chaos/ParticleHandle.h"
#include "PhysicsProxy/SingleParticlePhysicsProxy.h"

static TAutoConsoleVariable<float> CVarAedirHeadPosture(TEXT("aedir.HeadPosture"), -1.f, TEXT("Share of the trunk's upright hold in the world that the neck and the head get; below 0 uses the component's HeadPostureShare."));
static TAutoConsoleVariable<float> CVarAedirBodyPosture(TEXT("aedir.BodyPosture"), -1.f, TEXT("Hz of the trunk's upright hold in the world; below 0 uses the component's own."));
static TAutoConsoleVariable<float> CVarAedirBodyGravity(TEXT("aedir.BodyGravity"), -1.f, TEXT("Share of its weight a standing body carries; below 0 uses the component's own."));

static TAutoConsoleVariable<int32> CVarAedirBodyPlant(TEXT("aedir.BodyPlant"), 1, TEXT("Whether a planted foot is held by the pose rather than its muscles: held by them, a standing foot trembled on its springs."));

static TAutoConsoleVariable<float> CVarAedirBodyFoot(TEXT("aedir.BodyFoot"), -1.f, TEXT("Hz of the feet's hold on where the pose sets them; below 0 uses the component's own."));

static TAutoConsoleVariable<float> CVarAedirBodyHips(TEXT("aedir.BodyHips"), -1.f, TEXT("Hz of the hips' hold on the capsule; below 0 uses the component's own."));

// As much as asked up to Knee, and from there eased in so it never gets past Most.
static float AedirSoftMostOf(float Asked, float Knee, float Most)
{
	if (Asked <= Knee || Most <= Knee)
	{
		return FMath::Min(Asked, FMath::Max(Most, Knee));
	}
	return Knee + (Most - Knee) * FMath::Tanh((Asked - Knee) / (Most - Knee));
}

static TAutoConsoleVariable<int32> CVarAedirArmEndLog(TEXT("aedir.ArmEndLog"), 0, TEXT("Logs every frame, for each arm joint of the player, its turns and their limits and how near its end it is held."));
static TAutoConsoleVariable<float> CVarAedirBodyArm(TEXT("aedir.BodyArm"), -1.f, TEXT("Hz of the arms' joints; below 0 uses the component's own."));
static TAutoConsoleVariable<float> CVarAedirArmMostAccel(TEXT("aedir.ArmMostAccel"), -1.f, TEXT("How fast up an arm's joints can be turned at the reference strength, empty-handed and rested (rad/s2); 0 leaves them unbounded, below 0 uses the component's own."));
static TAutoConsoleVariable<int32> CVarAedirArmForceCap(TEXT("aedir.ArmForceCap"), -1, TEXT("The arms' joints and the second hand's hold have no more than a person's force (1) or are bounded only by how fast they turn a joint (0); below 0 as set on the body."));
static TAutoConsoleVariable<int32> CVarAedirArmWeakens(TEXT("aedir.ArmWeakens"), -1, TEXT("A struck, wounded or broken arm is weaker in all it does: 0 off, 1 on, -1 the component's own (bArmWeakens)."));
static TAutoConsoleVariable<float> CVarAedirSecondWristShare(TEXT("aedir.SecondWristShare"), -1.f, TEXT("Wrist strength share of the second hand on a weapon held in both; below 0 uses the component's own."));
static TAutoConsoleVariable<float> CVarAedirHandDepenetration(TEXT("aedir.HandDepenetration"), -1.f, TEXT("How fast (cm/s) a hand or forearm inside something is pushed out of it; 0 as fast as the physics likes; below 0 uses the component's own."));
static TAutoConsoleVariable<int32> CVarAedirHandsSwept(TEXT("aedir.HandsSwept"), -1, TEXT("The hands and what they hold are swept between frames (1) or not (0); below 0 uses the component's own."));
static TAutoConsoleVariable<float> CVarAedirSecondForearmShare(TEXT("aedir.SecondForearmShare"), -1.f, TEXT("Forearm strength share of the second hand's arm on a weapon held in both; below 0 uses the component's own."));
static TAutoConsoleVariable<float> CVarAedirWristMostAccel(TEXT("aedir.WristMostAccel"), -1.f, TEXT("How fast up a wrist can be turned at the reference strength, empty-handed and rested (rad/s2); 0 leaves it unbounded, below 0 uses the component's own."));
static TAutoConsoleVariable<float> CVarAedirArmSteady(TEXT("aedir.ArmSteady"), -1.f, TEXT("Dev: how much of the trunk's and collarbone's swing off the pose an arm held up makes good at the shoulder (0 to 1; below 0 as set in ArmSteadyShare)."));
static TAutoConsoleVariable<float> CVarAedirCollarHz(TEXT("aedir.CollarHz"), -1.f, TEXT("Dev: how many times as hard the collarbones' muscles pull in the fight stance (below 0 as set in ArmCarryHzShares)."));
static TAutoConsoleVariable<float> CVarAedirUpperArmHz(TEXT("aedir.UpperArmHz"), -1.f, TEXT("Dev: how many times as hard the upper arms' muscles pull in the fight stance (below 0 as set in ArmCarryHzShares)."));
static TAutoConsoleVariable<float> CVarAedirForearmHz(TEXT("aedir.ForearmHz"), -1.f, TEXT("Dev: how many times as hard the rest of the arm's muscles pull in the fight stance (below 0 as set in ArmCarryHzShares)."));
static TAutoConsoleVariable<float> CVarAedirCollarDamping(TEXT("aedir.CollarDamping"), -1.f, TEXT("Dev: how many times as much the collarbones' muscles are damped (below 0 as set in the body's settings)."));
static TAutoConsoleVariable<float> CVarAedirUpperArmDamping(TEXT("aedir.UpperArmDamping"), -1.f, TEXT("Dev: how many times as much the upper arms' muscles are damped (below 0 as set in the body's settings)."));
static TAutoConsoleVariable<float> CVarAedirBodySoftness(TEXT("aedir.BodySoftness"), 0.f, TEXT("How soft and free a body on its feet is held, 0 (as before) to 1 (loose: the trunk, the neck and loose arms follow late, swing through once and settle)."));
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
		Control = NewObject<UAedirPhysicsControl>(GetOwner(), TEXT("AedirBodyControl"));
		Control->RegisterComponent();
	}
	PoseCacheEmptiedFrame = GFrameCounter;
	SpineControls.Reset();
	PostureControls.Reset();
	HeadPostureControls.Reset();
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
	ShoulderControls[0] = ShoulderControls[1] = CollarControls[0] = CollarControls[1] = NAME_None;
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
	// A hand or forearm made solid again inside something is eased out of it.
	for (const TCHAR* Bone : { TEXT("hand_l"), TEXT("hand_r"), TEXT("lowerarm_l"), TEXT("lowerarm_r") })
	{
		if (FBodyInstance* Body = Mesh->GetBodyInstance(FName(Bone)))
		{
			const float Depenetration = CVarAedirHandDepenetration.GetValueOnGameThread() >= 0.f ? CVarAedirHandDepenetration.GetValueOnGameThread() : HandMostDepenetrationSpeed;
			Body->SetMaxDepenetrationVelocity(Depenetration);
		}
	}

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
		// The arms' muscles are bounded by their strength (ArmMostAcceleration), set with the other multipliers.
		ArmMuscle.MaxTorque = 1.f;
		const FName Name = Control->CreateControl(Mesh, Parent, Mesh, Bone, bArmPart ? ArmMuscle : Muscle, FPhysicsControlTarget(), TEXT("Muscles"));
		MuscleBones.Add(Name, TPair<FName, FName>(Parent, Bone));
		if (BoneText == TEXT("upperarm_l") || BoneText == TEXT("upperarm_r"))
		{
			ShoulderControls[BoneText.EndsWith(TEXT("_l")) ? 0 : 1] = Name;
		}
		if (BoneText == TEXT("clavicle_l") || BoneText == TEXT("clavicle_r"))
		{
			CollarControls[BoneText.EndsWith(TEXT("_l")) ? 0 : 1] = Name;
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
			(Part == EAedirBodyPart::Head ? HeadPostureControls : PostureControls).Add(Control->CreateControl(nullptr, NAME_None, Mesh, Bone, Muscle, FPhysicsControlTarget(), TEXT("Posture")));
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
	// The arm controls held at their ends, and which joint each is.
	ArmEndJointKind.Reset();
	AppliedArmTargets.Reset();
	for (int32 Side = 0; Side < 2; ++Side)
	{
		ArmEndControls[Side].Reset();
		for (const TArray<FName>* Controls : { Side == 0 ? &LeftArmControls : &RightArmControls, Side == 0 ? &LeftHandControls : &RightHandControls })
		{
			for (const FName& Name : *Controls)
			{
				const TPair<FName, FName>* Bones = MuscleBones.Find(Name);
				const FString Bone = Bones ? Bones->Value.ToString() : FString();
				if (Bone.StartsWith(TEXT("clavicle")) || Bone.StartsWith(TEXT("upperarm")) || Bone.StartsWith(TEXT("lowerarm")) || Bone.StartsWith(TEXT("hand")))
				{
					ArmEndControls[Side].Add(Name);
					ArmEndJointKind.Add(Name, Bone.StartsWith(TEXT("lowerarm")) ? 1 : Bone.StartsWith(TEXT("hand")) ? 2 : 0);
				}
			}
		}
	}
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
	// The arms' strength goes with the breath: set anew once it has changed by more than a little.
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const float Most = GetArmMostAcceleration(Side);
		const float Wrist = GetArmMostAcceleration(Side, true);
		if (FMath::Abs(Most - AppliedArmMost[Side]) > 0.03f * FMath::Max(Most, AppliedArmMost[Side]) || FMath::Abs(Wrist - AppliedWristMost[Side]) > 0.03f * FMath::Max(Wrist, AppliedWristMost[Side]))
		{
			AppliedKey = -1.f;
		}
	}
	// What a torque comes to goes with how the bodies lie and what the hand holds: set anew as that changes.
	const bool bCap = IsArmForceCapped();
	if (bCap != bAppliedForceCap)
	{
		bAppliedForceCap = bCap;
		AppliedKey = -1.f;
		for (TPair<FName, FVector2f>& End : AppliedArmEnds)
		{
			End.Value = FVector2f(-1.f, -1.f);
		}
	}
	if (bCap && !bLimp)
	{
		AppliedKey = -1.f;
	}
	ApplyMultipliers();
	UpdateArmEnds();
	UpdateControlRate();
}

static TAutoConsoleVariable<int32> CVarAedirBodyFarRate(TEXT("aedir.BodyFarRate"), 1, TEXT("Far from the player's view the muscles' targets are set less often (1), or every frame for everyone (0)."));

void UAedirBodyControlComponent::UpdateControlRate()
{
	if (!Control)
	{
		return;
	}
	float Seconds = 0.f;
	const APawn* OwnerPawn = Cast<APawn>(GetOwner());
	if (CVarAedirBodyFarRate.GetValueOnGameThread() != 0 && OwnerPawn && !OwnerPawn->IsPlayerControlled())
	{
		if (bDead)
		{
			Seconds = DeadControlSeconds;
		}
		else if (const APlayerController* Viewer = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr; Viewer && Viewer->PlayerCameraManager)
		{
			const double Distance = FVector::Dist(Viewer->PlayerCameraManager->GetCameraLocation(), OwnerPawn->GetActorLocation());
			Seconds = Distance > FarControlCmMinMax.Y ? VeryFarControlSeconds : Distance > FarControlCmMinMax.X ? FarControlSeconds : 0.f;
		}
	}
	if (!FMath::IsNearlyEqual(Control->PrimaryComponentTick.TickInterval, Seconds))
	{
		Control->SetComponentTickInterval(Seconds);
	}
}

void UAedirBodyControlComponent::UpdateArmEnds()
{
	if (!Control || !Mesh || !bReady)
	{
		return;
	}
	const float From = FMath::Clamp(static_cast<float>(ArmEndNearShareMinMax.X), 0.f, 0.99f);
	const float To = FMath::Clamp(static_cast<float>(ArmEndNearShareMinMax.Y), From + 0.01f, 1.5f);
	const float Power = FMath::Max(ArmEndRisePower, 1.f);
	const float InFrom = FMath::Clamp(static_cast<float>(ArmPoseInRangeShareMinMax.X), 0.1f, 1.f);
	const float InTo = FMath::Clamp(static_cast<float>(ArmPoseInRangeShareMinMax.Y), InFrom + 0.01f, 1.f);
	const bool bPoseKnown = GFrameCounter > PoseCacheEmptiedFrame + 1;
	const bool bLog = CVarAedirArmEndLog.GetValueOnGameThread() != 0 && GetOwner() && GetOwner()->GetInstigatorController() && GetOwner()->GetInstigatorController()->IsPlayerController();
	// The shoulder's turn about the upper arm set to a person's, wherever the body's joints were made anew with the asset's.
	for (const TCHAR* Bone : { TEXT("upperarm_l"), TEXT("upperarm_r") })
	{
		FConstraintInstance* Joint = Mesh->FindConstraintInstance(Bone);
		if (Joint && UpperArmTwistDegrees > 0.f && Joint->GetAngularTwistMotion() == ACM_Limited && FMath::Abs(Joint->GetAngularTwistLimit() - UpperArmTwistDegrees) > 0.5f)
		{
			UE_LOG(LogAedir, Log, TEXT("%s: %s turns about itself %.0f degrees either way, now %.0f."), *GetNameSafe(GetOwner()), Bone, Joint->GetAngularTwistLimit(), UpperArmTwistDegrees);
			Joint->SetAngularTwistLimit(ACM_Limited, UpperArmTwistDegrees);
		}
	}
	// A joint's turns, in its own frame: twist about its X, swing1 about its Z, swing2 about its Y (degrees).
	const auto TurnsOf = [](const FConstraintInstance& Joint, const FQuat& ParentToChild)
	{
		const FQuat InJoint = Joint.GetRefFrame(EConstraintFrame::Frame2).GetRotation().Inverse() * ParentToChild * Joint.GetRefFrame(EConstraintFrame::Frame1).GetRotation();
		FQuat Swing;
		FQuat Twist;
		InJoint.ToSwingTwist(FVector::XAxisVector, Swing, Twist);
		const FVector Turn = Swing.ToRotationVector();
		return FVector(FMath::RadiansToDegrees(Twist.GetTwistAngle(FVector::XAxisVector)), FMath::RadiansToDegrees(Turn.Z), FMath::RadiansToDegrees(Turn.Y));
	};
	// The range of each of those turns: a person's for the elbow and the wrist, whose joints in the body let them bend far
	// past it (the elbow backwards and sideways, the wrist round the whole way), the body's own for the rest.
	const auto RangesOf = [&](uint8 Kind, const FConstraintInstance& Joint, FVector2D (&Out)[3])
	{
		const auto Asset = [](EAngularConstraintMotion Motion, float Limit) { return Motion == ACM_Limited && Limit > 1.f ? FVector2D(-Limit, Limit) : FVector2D::ZeroVector; };
		if (Kind == 1)
		{
			Out[0] = ElbowTurnDegreesMinMax;
			Out[1] = ElbowBendDegreesMinMax;
			Out[2] = ElbowSideDegreesMinMax;
		}
		else if (Kind == 2)
		{
			Out[0] = WristTurnDegreesMinMax;
			Out[1] = WristBendDegreesMinMax;
			Out[2] = WristSideDegreesMinMax;
		}
		else
		{
			Out[0] = Asset(Joint.GetAngularTwistMotion(), Joint.GetAngularTwistLimit());
			Out[1] = Asset(Joint.GetAngularSwing1Motion(), Joint.GetAngularSwing1Limit());
			Out[2] = Asset(Joint.GetAngularSwing2Motion(), Joint.GetAngularSwing2Limit());
		}
	};
	// How far a turn is along its way from the middle of its range to the nearer end (1 at the end).
	const auto AlongOf = [](float Angle, const FVector2D& Range)
	{
		const float Half = static_cast<float>(Range.Y - Range.X) * 0.5f;
		return Half > 0.5f ? FMath::Abs(Angle - static_cast<float>(Range.X + Range.Y) * 0.5f) / Half : 0.f;
	};
	// A turn kept inside its range: as asked up to InFrom of the way to the end, eased in to never past InTo.
	const auto KeptOf = [&](float Angle, const FVector2D& Range)
	{
		const float Half = static_cast<float>(Range.Y - Range.X) * 0.5f;
		if (Half <= 0.5f)
		{
			return Angle;
		}
		const float Middle = static_cast<float>(Range.X + Range.Y) * 0.5f;
		const float Off = Angle - Middle;
		return Middle + FMath::Sign(Off) * AedirSoftMostOf(FMath::Abs(Off), Half * InFrom, Half * InTo);
	};
	for (int32 Side = 0; Side < 2; ++Side)
	{
		// The shoulder, the upper arm, the elbow and the wrist: the fingers lie at the ends of theirs whenever the hand is shut.
		const TArray<FName>& Arm = ArmEndControls[Side];
		// A broken or loose arm hangs as its own code sets it.
		if (bBroken[Side] || bArmLoose[Side] || BreakLevel[Side] > 0)
		{
			ArmEnd[Side] = 0.f;
			ArmEndBone[Side] = NAME_None;
			for (const FName& Name : Arm)
			{
				// Broken further out, the joints above the break are put back once as for no joint near its end: left as they
				// were, they kept their last tensed strength, drag and target.
				if (!bBroken[Side] && BreakLevel[Side] > 0 && !BrokenControls[Side].Contains(Name) && AppliedArmEnds.Contains(Name))
				{
					Control->SetControlAngularData(Name, static_cast<float>(ArmEndStiffShareMinMax.X * ArmEndTenseShareMinMax.X), ArmDampingRatio * static_cast<float>(ArmEndTenseDampingShareMinMax.X),
						static_cast<float>(ArmEndDragMinMax.X), static_cast<float>(ArmEndTenseMostShareMinMax.X), true);
					if (!bDead && !bArmHeldForHandover[Side])
					{
						Control->SetControlTargetOrientation(Name, FRotator::ZeroRotator, 0.f, true, false);
					}
					AppliedArmTargets.Remove(Name);
				}
				AppliedArmEnds.Remove(Name);
			}
			continue;
		}
		// Posed, limp or dead the arm is not held by its muscles to the pose, so it is not held at its ends either.
		const bool bHeld = !bLimp && !bDead && !bWholePosed && !bArmPosed[Side];
		// Dead, or held still through a handover, the muscles hold a shape of their own that is not the pose's.
		const bool bOwnTarget = !bDead && !bArmHeldForHandover[Side];
		TArray<float, TInlineAllocator<8>> Ends;
		float Nearest = 0.f;
		ArmEndBone[Side] = NAME_None;
		for (const FName& Name : Arm)
		{
			const TPair<FName, FName>* Bones = MuscleBones.Find(Name);
			const FConstraintInstance* Joint = Bones ? Mesh->FindConstraintInstance(Bones->Value) : nullptr;
			const FBodyInstance* ParentBody = Bones ? Mesh->GetBodyInstance(Bones->Key) : nullptr;
			const FBodyInstance* ChildBody = Bones ? Mesh->GetBodyInstance(Bones->Value) : nullptr;
			float End = 0.f;
			FQuat Offset = FQuat::Identity;
			if (Joint && ParentBody && ChildBody)
			{
				FVector2D Ranges[3];
				const uint8* KindFound = ArmEndJointKind.Find(Name);
				const uint8 Kind = KindFound ? *KindFound : 0;
				RangesOf(Kind, *Joint, Ranges);
				// Near its end now, as the joint really stands.
				const FVector Now = TurnsOf(*Joint, ParentBody->GetUnrealWorldTransform().GetRotation().Inverse() * ChildBody->GetUnrealWorldTransform().GetRotation());
				// The elbow by its whole bend, either way, against the most it bends.
				const bool bWholeBend = (Side == 0 ? bLeftElbowKeptByWholeBend : bRightElbowKeptByWholeBend) && Kind == 1;
				const FVector2D WholeRange(-Ranges[1].Y, Ranges[1].Y);
				const float AlongNow = bWholeBend ? FMath::Max(AlongOf(Now.X, Ranges[0]), AlongOf(static_cast<float>(FVector2D(Now.Y, Now.Z).Size()), WholeRange))
					: FMath::Max3(AlongOf(Now.X, Ranges[0]), AlongOf(Now.Y, Ranges[1]), AlongOf(Now.Z, Ranges[2]));
				// Coming at the end, as near as it will be a moment on.
				const float Time = static_cast<float>(GetWorld()->GetTimeSeconds());
				const FVector3f* Was = ArmEndAlongWas.Find(Name);
				const bool bNewTime = !Was || Time > Was->Y + KINDA_SMALL_NUMBER;
				const float Step = !Was ? 0.f : !bNewTime ? Was->Z : Time - Was->Y < 0.1f ? (AlongNow - Was->X) / (Time - Was->Y) : 0.f;
				if (bNewTime)
				{
					ArmEndAlongWas.Add(Name, FVector3f(AlongNow, Time, Step));
				}
				const float Along = AlongNow + FMath::Max(Step, 0.f) * ArmEndLeadSeconds;
				End = bHeld ? FMath::Pow(FMath::Clamp((Along - From) / (To - From), 0.f, 1.f), Power) : 0.f;
				// Taken on at once, let go of slowly.
				const FVector2f* Held = ArmEndHeld.Find(Name);
				if (bHeld && Held)
				{
					const float Since = FMath::Max(Time - Held->Y, 0.f);
					End = FMath::Max(End, Held->X - Since / FMath::Max(ArmEndLetGoSeconds, KINDA_SMALL_NUMBER));
				}
				ArmEndHeld.Add(Name, FVector2f(End, Time));
				// The pose's turn of the joint kept inside the range, the difference set as the muscle's target on top of the
				// animation.
				if (bHeld && bPoseKnown)
				{
					const FQuat Posed = Control->GetCachedBoneTransform(Mesh, Bones->Key).GetRotation().Inverse() * Control->GetCachedBoneTransform(Mesh, Bones->Value).GetRotation();
					FQuat Asked = Posed;
					// An arm held up is steadied against the trunk under it, as a person's is: what the trunk and the collarbone
					// have swung off the pose the shoulder makes good, so the hand goes where it is sent whatever they do.
					const float SteadyShare = CVarAedirArmSteady.GetValueOnGameThread() >= 0.f ? CVarAedirArmSteady.GetValueOnGameThread() : ArmSteadyShare;
					const float Steady = FMath::Clamp(SteadyShare, 0.f, 1.f) * ArmSteady[Side];
					if (Steady > 0.f && Bones->Value.ToString().StartsWith(TEXT("upperarm")))
					{
						const FQuat Under = ParentBody->GetUnrealWorldTransform().GetRotation().Inverse() * Control->GetCachedBoneTransform(Mesh, Bones->Key).GetRotation();
						FVector UnderAxis;
						double UnderAngle = 0.0;
						Under.GetShortestArcWith(FQuat::Identity).ToAxisAndAngle(UnderAxis, UnderAngle);
						UnderAngle = FMath::UnwindRadians(UnderAngle);
						const double MostUnder = FMath::DegreesToRadians(FMath::Max(static_cast<double>(ArmSteadyMostDegrees), 0.0));
						Asked = (FQuat(UnderAxis, FMath::Clamp(UnderAngle * Steady, -MostUnder, MostUnder)) * Posed).GetNormalized();
						Offset = Posed.Inverse() * Asked;
					}
					const FVector Pose = TurnsOf(*Joint, Asked);
					FVector Kept(KeptOf(Pose.X, Ranges[0]), KeptOf(Pose.Y, Ranges[1]), KeptOf(Pose.Z, Ranges[2]));
					if (bWholeBend)
					{
						// The bend shortened along its own way, the way itself left as the pose has it.
						const FVector2D Bent(Pose.Y, Pose.Z);
						const double Size = Bent.Size();
						const double KeptSize = KeptOf(static_cast<float>(Size), WholeRange);
						const FVector2D KeptBent = Size > KINDA_SMALL_NUMBER ? Bent * (KeptSize / Size) : Bent;
						Kept = FVector(Kept.X, KeptBent.X, KeptBent.Y);
					}
					if (!Kept.Equals(Pose, 0.05f))
					{
						const FQuat Swing = FQuat::MakeFromRotationVector(FVector(0.0, FMath::DegreesToRadians(Kept.Z), FMath::DegreesToRadians(Kept.Y)));
						const FQuat Twist(FVector::XAxisVector, FMath::DegreesToRadians(Kept.X));
						const FQuat Wanted = Joint->GetRefFrame(EConstraintFrame::Frame2).GetRotation() * (Swing * Twist) * Joint->GetRefFrame(EConstraintFrame::Frame1).GetRotation().Inverse();
						Offset = Posed.Inverse() * Wanted;
					}
					if (bLog)
					{
						UE_LOG(LogAedir, Display, TEXT("[ArmEnd] %s now twist %.1f swing1 %.1f swing2 %.1f (body's own reading %.1f %.1f %.1f) pose %.1f %.1f %.1f kept %.1f %.1f %.1f ranges %.0f..%.0f %.0f..%.0f %.0f..%.0f near %.2f held %.2f"),
							*Bones->Value.ToString(), Now.X, Now.Y, Now.Z, FMath::RadiansToDegrees(Joint->GetCurrentTwist()), FMath::RadiansToDegrees(Joint->GetCurrentSwing1()), FMath::RadiansToDegrees(Joint->GetCurrentSwing2()),
							Pose.X, Pose.Y, Pose.Z, Kept.X, Kept.Y, Kept.Z, Ranges[0].X, Ranges[0].Y, Ranges[1].X, Ranges[1].Y, Ranges[2].X, Ranges[2].Y, Along, End);
					}
				}
			}
			// Set only when it changed: most frames it is the same (no turn at all, mostly).
			const FQuat* WasTarget = AppliedArmTargets.Find(Name);
			if (bOwnTarget && (!WasTarget || !WasTarget->Equals(Offset, 1.e-4f)))
			{
				Control->SetControlTargetOrientation(Name, Offset.Rotator(), 0.f, true, false);
				AppliedArmTargets.Add(Name, Offset);
			}
			Ends.Add(End);
			if (End > Nearest)
			{
				Nearest = End;
				ArmEndBone[Side] = Bones->Value;
			}
		}
		// Sent to the end of where it can go, the arm is tensed as for a joint at its end.
		if (bHeld && ArmReachEnd[Side] > Nearest)
		{
			Nearest = ArmReachEnd[Side];
			ArmEndBone[Side] = TEXT("reach");
		}
		// The second hand on a handle held in both goes where the first hand takes the grip: tensed at its ends it pulled the
		// handle against the first.
		if (SecondHand == Side && TwoHandGrip > 0.f)
		{
			const float Second = FMath::Lerp(1.f, FMath::Clamp(ArmEndSecondHandShare, 0.f, 1.f), TwoHandGrip);
			Nearest *= Second;
			for (float& End : Ends)
			{
				End *= Second;
			}
		}
		ArmEnd[Side] = Nearest;
		// Its own end: held harder and dragged; with any joint of the arm near its end the whole arm tensed, damped more and
		// able to hold more.
		const float Tense = FMath::Lerp(static_cast<float>(ArmEndTenseShareMinMax.X), static_cast<float>(ArmEndTenseShareMinMax.Y), Nearest);
		const float TenseDamping = FMath::Lerp(static_cast<float>(ArmEndTenseDampingShareMinMax.X), static_cast<float>(ArmEndTenseDampingShareMinMax.Y), Nearest);
		// With a person's force as the bound, a tensed arm has no more than that either.
		const float TenseMost = bAppliedForceCap ? 1.f : FMath::Lerp(static_cast<float>(ArmEndTenseMostShareMinMax.X), static_cast<float>(ArmEndTenseMostShareMinMax.Y), Nearest);
		for (int32 Index = 0; Index < Arm.Num(); ++Index)
		{
			const FName& Name = Arm[Index];
			const FVector2f Now(Ends[Index], Nearest);
			const FVector2f* Was = AppliedArmEnds.Find(Name);
			if (Was && FMath::Abs(Was->X - Now.X) < 0.02f && FMath::Abs(Was->Y - Now.Y) < 0.02f)
			{
				continue;
			}
			if (!Was && Now.X <= 0.f && Now.Y <= 0.f)
			{
				continue;
			}
			AppliedArmEnds.Add(Name, Now);
			const float Own = FMath::Lerp(static_cast<float>(ArmEndStiffShareMinMax.X), static_cast<float>(ArmEndStiffShareMinMax.Y), Now.X);
			const float Drag = FMath::Max(FMath::Lerp(static_cast<float>(ArmEndDragMinMax.X), static_cast<float>(ArmEndDragMinMax.Y), Now.X),
				FMath::Lerp(static_cast<float>(ArmEndWholeDragMinMax.X), static_cast<float>(ArmEndWholeDragMinMax.Y), FMath::Min(Now.Y, bHeld ? ArmReachEnd[Side] : 0.f)));
			Control->SetControlAngularData(Name, Own * Tense, ArmDampingRatio * TenseDamping, Drag, TenseMost, true);
		}
	}
}

float UAedirBodyControlComponent::GetArmMostAcceleration(int32 Side, bool bWrist) const
{
	// A muscle of a fixed strength: the stronger the body, the more; out of breath, less; what the hand holds is more to
	// move, so the arm is turned up more slowly (its load share is how fast against an empty hand, squared for the speed
	// got in a moment).
	const float Wanted = bWrist ? CVarAedirWristMostAccel.GetValueOnGameThread() : CVarAedirArmMostAccel.GetValueOnGameThread();
	const float Most = Wanted >= 0.f ? Wanted : bWrist ? WristMostAcceleration : ArmMostAcceleration;
	if (Most <= 0.f)
	{
		return 0.f;
	}
	const AAedirCreature* Creature = Cast<AAedirCreature>(GetOwner());
	const UAedirStatsComponent* Stats = Creature ? Creature->Stats.Get() : nullptr;
	const float Strong = Stats ? FMath::Clamp(Stats->Strength / FMath::Max(ArmStrengthRef, 1.f), static_cast<float>(ArmStrengthShareMinMax.X), static_cast<float>(ArmStrengthShareMinMax.Y)) : 1.f;
	const float Breath = FMath::Lerp(FMath::Clamp(ArmTiredShare, 0.f, 1.f), 1.f, Stats ? Stats->GetStaminaFraction() : 1.f);
	const float Load = Side == 0 ? LeftLoadShare : RightLoadShare;
	const float Carry = Wanted >= 0.f ? 1.f : FMath::Lerp(1.f, FMath::Max(ArmCarryAccelerationShare, 1.f), GetArmCarry(Side));
	return Most * Carry * Strong * Breath * Load * Load * GetArmLeft(Side);
}

float UAedirBodyControlComponent::GetArmCarry(int32 Side) const
{
	const int32 Arm = FMath::Clamp(Side, 0, 1);
	const float OneHand = bArmCarryOneHand && bHandArmed[Arm] ? 1.f : 0.f;
	return bLimp || bBroken[Arm] ? 0.f : ArmSteady[Arm] * FMath::Lerp(OneHand, bArmCarryTwoHands ? 1.f : 0.f, TwoHandGrip);
}

void UAedirBodyControlComponent::SetStandHold(float Share)
{
	StandHold = FMath::Clamp(Share, 0.f, 1.f);
	ApplyMultipliers();
}

void UAedirBodyControlComponent::SetWalkShare(float Share)
{
	const float Clamped = FMath::Clamp(Share, 0.f, 1.f);
	if (FMath::Abs(Clamped - WalkShare) > 0.04f || (Clamped != WalkShare && (Clamped == 0.f || Clamped == 1.f)))
	{
		WalkShare = Clamped;
		AppliedKey = -1.f;
		ApplyMultipliers();
	}
}

void UAedirBodyControlComponent::SetWaistHold(float Share)
{
	const float Clamped = FMath::Clamp(Share, 0.f, 1.f);
	if (FMath::Abs(Clamped - WaistHold) > 0.01f || (Clamped != WaistHold && Clamped == 1.f))
	{
		WaistHold = Clamped;
		AppliedKey = -1.f;
		ApplyMultipliers();
	}
}

void UAedirBodyControlComponent::SetNeckHold(float Share)
{
	const float Clamped = FMath::Clamp(Share, 0.f, 1.f);
	if (FMath::Abs(Clamped - NeckHold) > 0.02f || (Clamped != NeckHold && Clamped == 1.f))
	{
		NeckHold = Clamped;
		AppliedKey = -1.f;
		ApplyMultipliers();
	}
}

void UAedirBodyControlComponent::SetArmsFree(float Left, float Right)
{
	const float Shares[2] = { FMath::Clamp(Left, 0.f, 1.f), FMath::Clamp(Right, 0.f, 1.f) };
	bool bChanged = false;
	for (int32 Side = 0; Side < 2; ++Side)
	{
		if (FMath::Abs(Shares[Side] - ArmFree[Side]) > 0.04f || (Shares[Side] != ArmFree[Side] && (Shares[Side] == 0.f || Shares[Side] == 1.f)))
		{
			ArmFree[Side] = Shares[Side];
			bChanged = true;
		}
	}
	// With no softness it makes no difference to any muscle.
	if (bChanged && AppliedSoftness > 0.f)
	{
		AppliedKey = -1.f;
		ApplyMultipliers();
	}
}

void UAedirBodyControlComponent::SetShaken(float Share)
{
	const float Clamped = FMath::Clamp(Share, 0.f, 1.f);
	if (FMath::Abs(Clamped - Shaken) > 0.04f || (Clamped != Shaken && (Clamped == 0.f || Clamped == 1.f)))
	{
		Shaken = Clamped;
		AppliedKey = -1.f;
		ApplyMultipliers();
	}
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

void UAedirBodyControlComponent::SetPartBlowSoftness(const float (&Shares)[6])
{
	bool bChanged = false;
	for (int32 Part = 0; Part < 6; ++Part)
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

void UAedirBodyControlComponent::SetNeckBlowShare(float Share)
{
	const float Clamped = FMath::Clamp(Share, 0.f, 1.f);
	if (Clamped != NeckBlowShare)
	{
		NeckBlowShare = Clamped;
		AppliedKey = -1.f;
		ApplyMultipliers();
	}
}

void UAedirBodyControlComponent::SetRestSoftness(float Share)
{
	const float Clamped = FMath::Clamp(Share, 0.f, 2.f);
	if (Clamped != RestShare)
	{
		RestShare = Clamped;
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

void UAedirBodyControlComponent::SetSecondHand(int32 Side)
{
	if (SecondHand != Side)
	{
		SecondHand = Side;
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

void UAedirBodyControlComponent::SetArmReachEnds(float Left, float Right)
{
	ArmReachEnd[0] = FMath::Clamp(Left, 0.f, 1.f);
	ArmReachEnd[1] = FMath::Clamp(Right, 0.f, 1.f);
}

void UAedirBodyControlComponent::SetArmSteady(float Left, float Right)
{
	ArmSteady[0] = FMath::Clamp(Left, 0.f, 1.f);
	ArmSteady[1] = FMath::Clamp(Right, 0.f, 1.f);
}

void UAedirBodyControlComponent::SetArmPressing(float Left, float Right)
{
	ArmPressing[0] = FMath::Clamp(Left, 0.f, 1.f);
	ArmPressing[1] = FMath::Clamp(Right, 0.f, 1.f);
}

float UAedirBodyControlComponent::GetArmLeft(int32 Side) const
{
	const int32 Asked = CVarAedirArmWeakens.GetValueOnGameThread();
	if (bLimp || !(Asked >= 0 ? Asked != 0 : bArmWeakens))
	{
		return 1.f;
	}
	const int32 Arm = FMath::Clamp(Side, 0, 1);
	const float Left = (Arm == 0 ? LeftArmShare : RightArmShare) * (1.f - PartBlowSoftness[2 + Arm]);
	return FMath::Clamp(Left, static_cast<float>(ArmLeftShareMinMax.X), static_cast<float>(ArmLeftShareMinMax.Y));
}

bool UAedirBodyControlComponent::IsArmForceCapped() const
{
	const int32 Asked = CVarAedirArmForceCap.GetValueOnGameThread();
	return Asked >= 0 ? Asked != 0 : bArmForceCapped;
}

float UAedirBodyControlComponent::GetArmForceShare() const
{
	const AAedirCreature* Creature = Cast<AAedirCreature>(GetOwner());
	const UAedirStatsComponent* Stats = Creature ? Creature->Stats.Get() : nullptr;
	const float Strong = Stats ? FMath::Clamp(Stats->Strength / FMath::Max(ArmStrengthRef, 1.f), static_cast<float>(ArmStrengthShareMinMax.X), static_cast<float>(ArmStrengthShareMinMax.Y)) : 1.f;
	return Strong * FMath::Lerp(FMath::Clamp(ArmTiredShare, 0.f, 1.f), 1.f, Stats ? Stats->GetStaminaFraction() : 1.f);
}

namespace
{
	// One of a joint's two bodies as the physics reckons with it: how readily it moves (1/kg) and turns about its own axes
	// (1/(kg cm2)).
	struct FAedirJointEnd
	{
		double Moves = 0.0;
		FVector Turns = FVector::ZeroVector;
		FTransform Frame = FTransform::Identity;

		double TurnGive(const FVector& Axis) const
		{
			const FVector Own = Frame.GetRotation().UnrotateVector(Axis);
			return Own.X * Own.X * Turns.X + Own.Y * Own.Y * Turns.Y + Own.Z * Own.Z * Turns.Z;
		}
		double PullGive(const FVector& At, const FVector& Way) const
		{
			const FVector Turning = FVector::CrossProduct(At - Frame.GetLocation(), Way);
			return Moves + Turning.SizeSquared() * TurnGive(Turning.GetSafeNormal());
		}
	};

	// The physics does not take a joint's bodies as light as they are: each has more hardness to turn than its shape gives it,
	// the ratio of its axes is kept in bounds, and the one the joint hangs from is never lighter than a share of the other. The
	// torque a bound on the turning comes to is by these, several times what the bare bodies would say.
	void AedirReadJoint(const FBodyInstance* Parent, const FBodyInstance* Child, FAedirJointEnd& OutParent, FAedirJointEnd& OutChild)
	{
		static const IConsoleVariable* LeastShare = IConsoleManager::Get().FindConsoleVariable(TEXT("p.Chaos.Solver.Joint.MinParentMassRatio"));
		static const IConsoleVariable* MostRatio = IConsoleManager::Get().FindConsoleVariable(TEXT("p.Chaos.Solver.Joint.MaxInertiaRatio"));
		const double Least = LeastShare ? LeastShare->GetFloat() : 0.2;
		const double Most = MostRatio ? MostRatio->GetFloat() : 5.0;
		const FBodyInstance* const Bodies[2] = { Parent, Child };
		FAedirJointEnd* const Ends[2] = { &OutParent, &OutChild };
		double Kilos[2] = { 0.0, 0.0 };
		FVector Hard[2] = { FVector::ZeroVector, FVector::ZeroVector };
		for (int32 End = 0; End < 2; ++End)
		{
			const FBodyInstance* Body = Bodies[End];
			if (!Body || !Body->IsValidBodyInstance() || !Body->IsInstanceSimulatingPhysics())
			{
				continue;
			}
			Kilos[End] = FMath::Max(static_cast<double>(Body->GetBodyMass()), 0.01);
			Hard[End] = Body->GetBodyInertiaTensor().ComponentMax(FVector(0.01));
			Ends[End]->Frame = Body->GetMassSpaceToWorldSpace();
			const FPhysicsActorHandle Proxy = Body->GetPhysicsActor();
			const Chaos::FGeometryParticleHandle* Handle = Proxy ? Proxy->GetHandle_LowLevel() : nullptr;
			if (const Chaos::FPBDRigidParticleHandle* Rigid = Handle ? Handle->CastToRigidParticle() : nullptr)
			{
				const FVector Turns(Rigid->ConditionedInvI());
				if (Turns.GetMin() > 0.0)
				{
					Hard[End] = FVector(1.0 / Turns.X, 1.0 / Turns.Y, 1.0 / Turns.Z);
				}
			}
			const double Small = Hard[End].GetMin();
			const double Big = Hard[End].GetMax();
			if (Most > 0.0 && Big / Small > Most)
			{
				const double From = Big / Most;
				for (int32 Axis = 0; Axis < 3; ++Axis)
				{
					Hard[End][Axis] = FMath::Lerp(From, Big, (Hard[End][Axis] - Small) / (Big - Small));
				}
			}
		}
		if (Kilos[0] > 0.0 && Kilos[1] > 0.0 && Least > 0.0)
		{
			Kilos[0] = FMath::Max(Kilos[0], Kilos[1] * Least);
			const double Share = Hard[0].GetMax() / Hard[1].GetMax();
			if (Share < Least)
			{
				Hard[0] *= Least / Share;
			}
		}
		for (int32 End = 0; End < 2; ++End)
		{
			if (Kilos[End] > 0.0)
			{
				Ends[End]->Moves = 1.0 / Kilos[End];
				Ends[End]->Turns = FVector(1.0 / Hard[End].X, 1.0 / Hard[End].Y, 1.0 / Hard[End].Z);
			}
		}
	}
}

double UAedirBodyControlComponent::GetTurnGive(const FBodyInstance* Parent, const FBodyInstance* Child, const FQuat& Axes)
{
	FAedirJointEnd First;
	FAedirJointEnd Second;
	AedirReadJoint(Parent, Child, First, Second);
	double Least = TNumericLimits<double>::Max();
	for (const FVector& Axis : { Axes.GetAxisX(), Axes.GetAxisY(), Axes.GetAxisZ() })
	{
		Least = FMath::Min(Least, First.TurnGive(Axis) + Second.TurnGive(Axis));
	}
	return Least;
}

double UAedirBodyControlComponent::GetPullGive(const FBodyInstance* Parent, const FBodyInstance* Child, const FVector& At, const FQuat& Axes)
{
	FAedirJointEnd First;
	FAedirJointEnd Second;
	AedirReadJoint(Parent, Child, First, Second);
	double Least = TNumericLimits<double>::Max();
	for (const FVector& Axis : { Axes.GetAxisX(), Axes.GetAxisY(), Axes.GetAxisZ() })
	{
		Least = FMath::Min(Least, First.PullGive(At, Axis) + Second.PullGive(At, Axis));
	}
	return Least;
}

float UAedirBodyControlComponent::GetTorqueMost(const FName& Name, double Pressing) const
{
	const TPair<FName, FName>* Bones = MuscleBones.Find(Name);
	const FBodyInstance* Under = Bones && Mesh ? Mesh->GetBodyInstance(Bones->Key) : nullptr;
	const FBodyInstance* Moved = Bones && Mesh ? Mesh->GetBodyInstance(Bones->Value) : nullptr;
	if (!Under || !Moved || !Moved->IsValidBodyInstance() || !Moved->IsInstanceSimulatingPhysics())
	{
		return 0.f;
	}
	const uint8* Kind = ArmEndJointKind.Find(Name);
	const int32 Joint = Kind ? *Kind : 0;
	const FVector Torques = FMath::Lerp(ArmSwingTorqueNm, ArmPressTorqueNm, FMath::Clamp(Pressing, 0.0, 1.0));
	const double Torque = Joint == 2 ? Torques.Z : Joint == 1 ? Torques.Y : Torques.X;
	// The muscles are bounded by how fast they turn a joint, so the torque is turned into that by what the two bodies weigh.
	return static_cast<float>(FMath::Max(Torque, 0.1) * 1.0e4 * GetTurnGive(Under, Moved, Moved->GetUnrealWorldTransform().GetRotation())) * GetArmForceShare() * GetArmLeft(ArmEndControls[0].Contains(Name) ? 0 : 1);
}

FString UAedirBodyControlComponent::DescribeArmForces(int32 Side) const
{
	FString Line;
	for (const FName& Name : ArmEndControls[FMath::Clamp(Side, 0, 1)])
	{
		const TPair<FName, FName>* Bones = MuscleBones.Find(Name);
		const FVector2f* Drive = AppliedArmDrives.Find(Name);
		const FBodyInstance* Under = Bones && Mesh ? Mesh->GetBodyInstance(Bones->Key) : nullptr;
		const FBodyInstance* Moved = Bones && Mesh ? Mesh->GetBodyInstance(Bones->Value) : nullptr;
		if (!Drive || !Under || !Moved || !Moved->IsValidBodyInstance())
		{
			continue;
		}
		const FQuat Now = Under->GetUnrealWorldTransform().GetRotation().Inverse() * Moved->GetUnrealWorldTransform().GetRotation();
		const FQuat Posed = Control->GetCachedBoneTransform(Mesh, Bones->Key).GetRotation().Inverse() * Control->GetCachedBoneTransform(Mesh, Bones->Value).GetRotation();
		const double Off = Now.AngularDistance(Posed);
		const double Give = FMath::Max(GetTurnGive(Under, Moved, Moved->GetUnrealWorldTransform().GetRotation()), 1.e-9);
		const double Asked = FMath::Square(UE_TWO_PI * Drive->X) * Off;
		// Off its pose (degrees), what the spring alone asks and what it may have (N m).
		Line += FString::Printf(TEXT(" %s off %.1f asks %.1f most %.1f"), *Bones->Value.ToString(), FMath::RadiansToDegrees(Off), Asked / Give * 1.0e-4, Drive->Y / Give * 1.0e-4);
	}
	return Line;
}

float UAedirBodyControlComponent::GetPressedMost(const FName& Name, float Most) const
{
	// Pressing on something fixed, a joint pushes with no more than a person's torque there, whatever it carries: reckoned as
	// how fast it may be turned, a wrist holding a sword had the strength to move the sword that fast, many times a wrist's,
	// and drove the blade on into a trunk.
	for (int32 Side = 0; Side < 2; ++Side)
	{
		if (AppliedPressing[Side] <= 0.f || !ArmEndControls[Side].Contains(Name))
		{
			continue;
		}
		const TPair<FName, FName>* Bones = MuscleBones.Find(Name);
		const FBodyInstance* Body = Bones && Mesh ? Mesh->GetBodyInstance(Bones->Value) : nullptr;
		if (!Body || !Body->IsValidBodyInstance())
		{
			return Most;
		}
		const FString Bone = Bones->Value.ToString();
		const FVector& Torques = ArmPressTorqueNm;
		const double Torque = Bone.StartsWith(TEXT("lowerarm")) ? Torques.Y : Bone.StartsWith(TEXT("upperarm")) || Bone.StartsWith(TEXT("clavicle")) ? Torques.X : Torques.Z;
		const AAedirCreature* Creature = Cast<AAedirCreature>(GetOwner());
		const UAedirStatsComponent* Stats = Creature ? Creature->Stats.Get() : nullptr;
		const float Strong = Stats ? FMath::Clamp(Stats->Strength / FMath::Max(ArmStrengthRef, 1.f), static_cast<float>(ArmStrengthShareMinMax.X), static_cast<float>(ArmStrengthShareMinMax.Y)) : 1.f;
		const float Breath = FMath::Lerp(FMath::Clamp(ArmTiredShare, 0.f, 1.f), 1.f, Stats ? Stats->GetStaminaFraction() : 1.f);
		// Newton metres in kg cm2 per s2, over the body's own hardness to turn (kg cm2, the weapon in the hand with it).
		const double Hard = FMath::Max(Body->GetBodyInertiaTensor().GetAbsMax(), 1.0);
		const float Pressed = static_cast<float>(Torque * 1.0e4 / Hard) * Strong * Breath;
		return FMath::Lerp(Most, FMath::Min(Most, Pressed), AppliedPressing[Side]);
	}
	return Most;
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

void UAedirBodyControlComponent::SetDownRest(float LeftArm, float RightArm, float Legs)
{
	const float Wanted[3] = { FMath::Clamp(LeftArm, 0.f, 1.f), FMath::Clamp(RightArm, 0.f, 1.f), FMath::Clamp(Legs, 0.f, 1.f) };
	bool bChanged = false;
	for (int32 Part = 0; Part < 3; ++Part)
	{
		// The ends are always reached, whatever small steps the way there is taken in.
		bChanged |= !FMath::IsNearlyEqual(DownRest[Part], Wanted[Part], 0.02f) || (DownRest[Part] != Wanted[Part] && (Wanted[Part] <= 0.f || Wanted[Part] >= 1.f));
	}
	if (bChanged)
	{
		for (int32 Part = 0; Part < 3; ++Part)
		{
			DownRest[Part] = Wanted[Part];
		}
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
			// A soft body's own shares of the speed are set again over these.
			for (float& Told : AppliedFollow)
			{
				Told = bFollowSpeed ? 1.f : 0.f;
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
	// Targets set here are not the ones the arm-end hold last set: it sets its own again.
	AppliedArmTargets.Reset();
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
	// Targets set here are not the ones the arm-end hold last set: it sets its own again.
	AppliedArmTargets.Reset();
	if (!Control)
	{
		return;
	}
	for (const FName& Name : Names)
	{
		Control->SetControlUseSkeletalAnimation(Name, true);
		Control->SetControlTargetOrientation(Name, FRotator::ZeroRotator, 0.f, true, false);
	}
	// The arms are told all of the pose's speed again.
	for (int32 Slot = 5; Slot < 9; ++Slot)
	{
		AppliedFollow[Slot] = 1.f;
	}
}

void UAedirBodyControlComponent::HangBrokenArm(int32 Side)
{
	// Targets set here are not the ones the arm-end hold last set: it sets its own again.
	AppliedArmTargets.Reset();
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
		Control->SetControlAngularData(Name, 1.f, ArmDampingRatio * BrokenArmDampingShare, BrokenArmDrag, 1.f, true);
	}
}

void UAedirBodyControlComponent::HangBelowBreak(int32 Side)
{
	// Targets set here are not the ones the arm-end hold last set: it sets its own again.
	AppliedArmTargets.Reset();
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
			Control->SetControlAngularData(Name, 1.f, ArmDampingRatio * BrokenArmDampingShare, BrokenArmDrag, 1.f, true);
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
					Control->SetControlAngularData(Name, 1.f, ArmDampingRatio, 0.f, 1.f, true);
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
					Control->SetControlAngularData(Name, 1.f, ArmDampingRatio, 0.f, 1.f, true);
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
		// Getting up starts from the ground with the getting-up strengths whole; up, they ease out (EaseRising).
		RiseShare = bRising ? 1.f : RiseShare;
		ApplyLegContacts();
		AppliedKey = -1.f;
		ApplyMultipliers();
	}
}

void UAedirBodyControlComponent::EaseRising(float DeltaTime)
{
	if (bRising || RiseShare <= 0.f)
	{
		return;
	}
	const float Was = RiseShare;
	RiseShare = FMath::Max(RiseShare - FMath::Max(DeltaTime, 0.f) / FMath::Max(RiseHandOverSeconds, 0.05f), 0.f);
	if (FMath::Abs(Was - RiseShare) > 0.f && (FMath::FloorToInt(Was * 50.f) != FMath::FloorToInt(RiseShare * 50.f) || RiseShare <= 0.f))
	{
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
	return GetPoseTransform(Bone).GetLocation();
}

FTransform UAedirBodyControlComponent::GetPoseTransform(FName Bone) const
{
	if (!Control || !Mesh)
	{
		return FTransform::Identity;
	}
	// Right after the controls' copy of the pose is emptied it holds nothing (read, it says so and gives the world's
	// middle): the body as it lies stands in for the pose until their next step takes it again.
	if (GFrameCounter <= PoseCacheEmptiedFrame + 1)
	{
		return Mesh->GetBoneTransform(Bone);
	}
	return Control->GetCachedBoneTransform(Mesh, Bone);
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
	PoseCacheEmptiedFrame = GFrameCounter;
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
		+ 11.f * CVarAedirHeadPosture.GetValueOnGameThread() + 13.f * CVarAedirBodyHips.GetValueOnGameThread() + 17.f * CVarAedirBodyRise.GetValueOnGameThread() + 19.f * CVarAedirBodySpine.GetValueOnGameThread() + 23.f * CVarAedirCollarDamping.GetValueOnGameThread() + 29.f * CVarAedirUpperArmDamping.GetValueOnGameThread() + 31.f * CVarAedirBodySoftness.GetValueOnGameThread()
		+ 37.f * CVarAedirCollarHz.GetValueOnGameThread() + 41.f * CVarAedirUpperArmHz.GetValueOnGameThread() + 43.f * CVarAedirForearmHz.GetValueOnGameThread() + 47.f * FMath::RoundToFloat(ArmSteady[0] * 8.f) + 53.f * FMath::RoundToFloat(ArmSteady[1] * 8.f) + (bArmCarryOneHand ? 1009.f : 0.f) + (bArmCarryTwoHands ? 2003.f : 0.f);
	// The hold the balance leaves, in steps of a hundredth.
	const float HoldStep = FMath::RoundToFloat(StandHold * 100.f) / 100.f;
	// How far each arm presses on something fixed, in steps of a twentieth.
	const float PressStep[2] = { bLimp ? 0.f : FMath::RoundToFloat(ArmPressing[0] * 20.f) / 20.f, bLimp ? 0.f : FMath::RoundToFloat(ArmPressing[1] * 20.f) / 20.f };
	if (Key == AppliedKey && Tuning == AppliedTuning && HoldStep == AppliedStandHold && PressStep[0] == AppliedPressing[0] && PressStep[1] == AppliedPressing[1])
	{
		return;
	}
	AppliedKey = Key;
	AppliedTuning = Tuning;
	AppliedStandHold = HoldStep;
	AppliedPressing[0] = PressStep[0];
	AppliedPressing[1] = PressStep[1];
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
	const float LegBase = bDead ? DeadNow : FMath::Lerp(FMath::Lerp(FMath::Lerp(LimpShare, 1.f, Awake * DownAwakeLegShare), LimpShare, LegSlack), DownRestLegShare, bLimp ? DownRest[2] : 0.f);
	const float LegLimp = bLimp ? FMath::Lerp(LegBase, FMath::Max(FaintTone, LegBase), FaintLegWeight) : LimpBase;
	const float Hauled = bLimp && !bDead ? Hoist : 0.f;
	// Just hauled up, the muscles come from the strength they lifted with to all of it (HoldEase), taking the body into the
	// standing pose over a moment rather than straightening the legs from kneeling in a step or two.
	const float Standing = FMath::Lerp(0.35f, 1.f, Upright);
	const float Body = bLimp ? FMath::Lerp(Limp, HoistMuscleShare, Hauled) : FMath::Lerp(HoistMuscleShare, Standing, HoldEase);
	// Just hauled up, the legs come from a little of their strength to all of it: started at what lifted the body, they
	// straightened from the crouch it ended in at once and threw the hips up a fifth of a metre in two frames.
	const float LegBody = bLimp ? FMath::Lerp(LegLimp, HoistLegShare, Hauled) : FMath::Lerp(SettleLegStartShare, Standing, HoldEase);
	const auto Apply = [this](const TArray<FName>& Names, float AngularHz, float LinearHz, float MostTurn = 1.f, float DampingShare = 1.f)
	{
		FPhysicsControlMultiplier Multiplier;
		Multiplier.AngularStrengthMultiplier = AngularHz;
		Multiplier.LinearStrengthMultiplier = FVector(LinearHz);
		Multiplier.MaxTorqueMultiplier = MostTurn;
		Multiplier.AngularDampingRatioMultiplier = DampingShare;
		for (const FName& Name : Names)
		{
			const bool bArmJoint = ArmEndJointKind.Contains(Name);
			if (bArmJoint && bAppliedForceCap && !bLimp)
			{
				// A person's torque, and still no faster than the arm is turned at all.
				const float Capped = GetTorqueMost(Name, AppliedPressing[ArmEndControls[0].Contains(Name) ? 0 : 1]);
				Multiplier.MaxTorqueMultiplier = Capped > 0.f ? FMath::Min(MostTurn, Capped) : MostTurn;
			}
			else
			{
				Multiplier.MaxTorqueMultiplier = AppliedPressing[0] > 0.f || AppliedPressing[1] > 0.f ? GetPressedMost(Name, MostTurn) : MostTurn;
			}
			if (bArmJoint)
			{
				AppliedArmDrives.Add(Name, FVector2f(AngularHz, Multiplier.MaxTorqueMultiplier));
			}
			Control->SetControlMultiplier(Name, Multiplier, true);
		}
	};
	// Getting up the trunk, the head and the arms give more.
	// A blow just now slackens the trunk, the head and the arms for a moment, and the trunk and head always give a little.
	const float Blow = bLimp ? 1.f : 1.f - BlowSoftness;
	const float Soft = (bLimp ? 1.f : FMath::Lerp(1.f, RisingMuscleShare, RiseShare)) * Blow;
	const float Trunk = Soft * (bLimp ? 1.f : TrunkMuscleShare);
	// The neck may be spared the whole body's slack and have only its own.
	const float NeckBlow = bLimp ? 1.f : (1.f - BlowSoftness * NeckBlowShare) / FMath::Max(Blow, 0.02f);
	// The part struck goes slacker still for a moment.
	const auto PartSoft = [&](int32 Part) { return bLimp ? 1.f : 1.f - PartBlowSoftness[Part]; };
	// On its feet the body is as soft as asked; down, or getting up, its muscles are as they were.
	const float AskedSoft = FMath::Clamp(CVarAedirBodySoftness.GetValueOnGameThread(), 0.f, 1.f);
	const float Softness = bLimp ? 0.f : FMath::Max(AskedSoft, FMath::Clamp(RestSoftness * RestShare, 0.f, 1.f)) * (1.f - RiseShare);
	AppliedSoftness = Softness;
	const auto SoftHz = [](const FAedirSoftPart& Part, float Share) { return FMath::Pow(FMath::Max(Part.StrengthShare, 0.05f), Share); };
	const auto SoftDamping = [](const FAedirSoftPart& Part, float Share, float Own) { return FMath::Lerp(1.f, Part.DampingRatio / FMath::Max(Own, 0.05f), Share); };
	Apply(SpineControls, SpineHz * Body * Trunk * PartSoft(0) * (bLimp ? 1.f : WaistHold) * SoftHz(SoftSpine, Softness), 0.f, 1.f, SoftDamping(SoftSpine, Softness, DampingRatio));
	Apply(HeadControls, HeadStrength * (bLimp ? FMath::Lerp(Limp, HoistHeadShare, Hauled) : FMath::Lerp(HoistHeadShare, Standing, HoldEase)) * Trunk * NeckBlow * PartSoft(1) * (bLimp ? 1.f : NeckHold) * SoftHz(SoftNeck, Softness), 0.f, 1.f, SoftDamping(SoftNeck, Softness, DampingRatio));
	Apply(LeftLegControls, LegStrength * LegBody * PartSoft(4) * SoftHz(SoftLegs, Softness), 0.f, 1.f, SoftDamping(SoftLegs, Softness, DampingRatio));
	Apply(RightLegControls, LegStrength * LegBody * PartSoft(5) * SoftHz(SoftLegs, Softness), 0.f, 1.f, SoftDamping(SoftLegs, Softness, DampingRatio));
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
	const float LimpArm[2] = { FMath::Lerp(LimpArmOf(0), DownRestArmShare, bDead ? 0.f : DownRest[0]), FMath::Lerp(LimpArmOf(1), DownRestArmShare, bDead ? 0.f : DownRest[1]) };
	const float LeftArmHz = ArmHz * (bLimp ? LimpArm[0] : bBroken[0] ? LimpShare : FMath::Lerp(0.3f, 1.f, LeftArmShare) * LeftLoadShare) * (bArmBoost[0] ? ArmFreeBoost : 1.f) * (PunchArm == 0 && !bLimp ? PunchArmBoost : bLimp ? 1.f : FMath::Lerp(1.f, SwingArmBoost, SwingArm[0]));
	const float RightArmHz = ArmHz * (bLimp ? LimpArm[1] : bBroken[1] ? LimpShare : FMath::Lerp(0.3f, 1.f, RightArmShare) * RightLoadShare) * (bArmBoost[1] ? ArmFreeBoost : 1.f) * (PunchArm == 1 && !bLimp ? PunchArmBoost : bLimp ? 1.f : FMath::Lerp(1.f, SwingArmBoost, SwingArm[1]));
	// The arms keep most of their muscle through a blow.
	const float ArmSoft = (bLimp ? 1.f : FMath::Lerp(1.f, RisingMuscleShare, RiseShare)) * (bLimp ? 1.f : 1.f - BlowSoftness * FMath::Clamp(BlowArmSlackShare, 0.f, 1.f));
	// However stiff, an arm is turned no faster up than its strength can: an unbounded bound is one no body reaches.
	for (int32 Side = 0; Side < 2; ++Side)
	{
		AppliedArmMost[Side] = GetArmMostAcceleration(Side);
		AppliedWristMost[Side] = GetArmMostAcceleration(Side, true);
	}
	// A blade held is part of its hand's body: swept along its way, so that at a swing's speed it meets another blade instead
	// of passing it between two frames.
	const bool bSwept = CVarAedirHandsSwept.GetValueOnGameThread() >= 0 ? CVarAedirHandsSwept.GetValueOnGameThread() != 0 : bHandsSweptAlong;
	if (USkeletalMeshComponent* Swept = Mesh.Get())
	{
		for (const TCHAR* Bone : { TEXT("hand_l"), TEXT("hand_r") })
		{
			if (FBodyInstance* Hand = Swept->GetBodyInstance(FName(Bone)); Hand && Hand->bUseCCD != bSwept)
			{
				Hand->SetUseCCD(bSwept);
			}
		}
	}
	const float ArmMost[2] = { AppliedArmMost[0] > 0.f ? AppliedArmMost[0] : 1.0e9f, AppliedArmMost[1] > 0.f ? AppliedArmMost[1] : 1.0e9f };
	const float WristMost[2] = { AppliedWristMost[0] > 0.f ? AppliedWristMost[0] : 1.0e9f, AppliedWristMost[1] > 0.f ? AppliedWristMost[1] : 1.0e9f };
	// Up in the fight stance the arm pulls for all it carries (ArmCarryHzShares).
	const auto CarryHz = [&](int32 Side, const TAutoConsoleVariable<float>& Dev, double Own)
	{
		const float Asked = Dev.GetValueOnGameThread();
		return bLimp || bBroken[Side] ? 1.f : FMath::Lerp(1.f, FMath::Max(Asked >= 0.f ? Asked : static_cast<float>(Own), 0.1f), Asked >= 0.f ? ArmSteady[Side] : GetArmCarry(Side));
	};
	Apply(LeftArmControls, LeftArmHz * ArmSoft * PartSoft(2) * CarryHz(0, CVarAedirForearmHz, ArmCarryHzShares.Z), 0.f, ArmMost[0]);
	Apply(RightArmControls, RightArmHz * ArmSoft * PartSoft(3) * CarryHz(1, CVarAedirForearmHz, ArmCarryHzShares.Z), 0.f, ArmMost[1]);
	// The hands and the wrists are softer only when aedir.BodySoftness asks for it.
	const float HandLoose[2] = { bBroken[0] || bLimp ? 0.f : AskedSoft * (1.f - RiseShare) * ArmFree[0], bBroken[1] || bLimp ? 0.f : AskedSoft * (1.f - RiseShare) * ArmFree[1] };
	// How far the softness reaches each arm: not at all while it is told to do anything.
	const float ArmLoose[2] = { bBroken[0] ? 0.f : Softness * ArmFree[0], bBroken[1] ? 0.f : Softness * ArmFree[1] };
	for (int32 Side = 0; Side < 2; ++Side)
	{
		if (ArmLoose[Side] > 0.f)
		{
			Apply(Side == 0 ? LeftArmControls : RightArmControls, (Side == 0 ? LeftArmHz * PartSoft(2) : RightArmHz * PartSoft(3)) * ArmSoft * SoftHz(SoftFreeArm, ArmLoose[Side]), 0.f, ArmMost[Side], SoftDamping(SoftFreeArm, ArmLoose[Side], ArmDampingRatio));
		}
	}
	// The collarbone and the upper arm are damped for all they carry, not only for their own weight (ArmCarryDampingShares).
	if (!bLimp)
	{
		const float CollarDamping = CVarAedirCollarDamping.GetValueOnGameThread() >= 0.f ? CVarAedirCollarDamping.GetValueOnGameThread() : static_cast<float>(ArmCarryDampingShares.X);
		const float UpperDamping = CVarAedirUpperArmDamping.GetValueOnGameThread() >= 0.f ? CVarAedirUpperArmDamping.GetValueOnGameThread() : static_cast<float>(ArmCarryDampingShares.Y);
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const float Hz = (Side == 0 ? LeftArmHz * PartSoft(2) : RightArmHz * PartSoft(3)) * ArmSoft;
			if (!CollarControls[Side].IsNone())
			{
				Apply({ CollarControls[Side] }, Hz * CarryHz(Side, CVarAedirCollarHz, ArmCarryHzShares.X) * SoftHz(SoftCollar, ArmLoose[Side]), 0.f, ArmMost[Side], FMath::Max(CollarDamping, 0.1f) * SoftDamping(SoftCollar, ArmLoose[Side], ArmDampingRatio));
			}
			if (!ShoulderControls[Side].IsNone())
			{
				Apply({ ShoulderControls[Side] }, Hz * CarryHz(Side, CVarAedirUpperArmHz, ArmCarryHzShares.Y) * SoftHz(SoftFreeArm, ArmLoose[Side]), 0.f, ArmMost[Side], FMath::Max(UpperDamping, 0.1f) * SoftDamping(SoftFreeArm, ArmLoose[Side], ArmDampingRatio));
			}
		}
	}
	// A broken arm's shoulder still holds it hanging.
	for (int32 Side = 0; Side < 2; ++Side)
	{
		if (bBroken[Side] && !bLimp && !ShoulderControls[Side].IsNone())
		{
			Apply({ ShoulderControls[Side] }, ArmHz * BrokenShoulderShare, 0.f, ArmMost[Side]);
		}
	}
	// The wrists are looser than the arm above them, less so with both hands on one thing.
	// A hand on a weapon braces its wrist.
	const float SecondWrist = CVarAedirSecondWristShare.GetValueOnGameThread() >= 0.f ? CVarAedirSecondWristShare.GetValueOnGameThread() : TwoHandSecondWristShare;
	const float WristOf[2] = { FMath::Lerp(bHandArmed[0] ? ArmedWristShare : WristShare, SecondHand == 0 ? SecondWrist : TwoHandWristShare, TwoHandGrip), FMath::Lerp(bHandArmed[1] ? ArmedWristShare : WristShare, SecondHand == 1 ? SecondWrist : TwoHandWristShare, TwoHandGrip) };
	// Down or dead, the elbows and the wrists go slacker still than the rest of the arm.
	const float LimpForearm = FMath::Lerp(LimpForearmShare, 1.f, ArmAwake);
	const float Slack[2] = { bBroken[0] ? LimpForearmShare : bLimp ? LimpForearm : 1.f, bBroken[1] ? LimpForearmShare : bLimp ? LimpForearm : 1.f };
	// Struck, the wrist goes slack with the arm above it.
	const bool bWeak = CVarAedirArmWeakens.GetValueOnGameThread() >= 0 ? CVarAedirArmWeakens.GetValueOnGameThread() != 0 : bArmWeakens;
	const float WristLeft[2] = { bWeak ? PartSoft(2) : 1.f, bWeak ? PartSoft(3) : 1.f };
	Apply(LeftHandControls, LeftArmHz * WristLeft[0] * WristOf[0] * Slack[0] * SoftHz(SoftFreeArm, HandLoose[0]), 0.f, WristMost[0], SoftDamping(SoftFreeArm, HandLoose[0], ArmDampingRatio));
	Apply(RightHandControls, RightArmHz * WristLeft[1] * WristOf[1] * Slack[1] * SoftHz(SoftFreeArm, HandLoose[1]), 0.f, WristMost[1], SoftDamping(SoftFreeArm, HandLoose[1], ArmDampingRatio));
	// What each part is told of the pose's own speed: told all of it, no muscle lags however soft it is.
	{
		// Just stood up, until the hold is whole, no part is told any (SetHoldEase).
		const float Whole = HoldEase >= 1.f ? 1.f : 0.f;
		const auto Follow = [&](int32 Slot, const TArray<FName>& Names, const FAedirSoftPart& Part, float Share)
		{
			const float Told = Whole * FMath::Lerp(1.f, FMath::Clamp(Part.FollowSpeedShare, 0.f, 1.f), Share);
			if (FMath::Abs(Told - AppliedFollow[Slot]) <= 0.02f && !(Told != AppliedFollow[Slot] && (Told == 0.f || Told == 1.f)))
			{
				return;
			}
			AppliedFollow[Slot] = Told;
			for (const FName& Name : Names)
			{
				FPhysicsControlData Data;
				if (Control->GetControlData(Name, Data) && Data.bUseSkeletalAnimation)
				{
					Control->SetControlUseSkeletalAnimation(Name, true, Told, Told);
				}
			}
		};
		Follow(0, SpineControls, SoftSpine, Softness);
		Follow(1, PostureControls, SoftPosture, Softness);
		Follow(2, HeadControls, SoftNeck, Softness);
		Follow(3, HeadPostureControls, SoftHeadPosture, Softness);
		Follow(4, LegControls, SoftLegs, Softness);
		for (int32 Side = 0; Side < 2; ++Side)
		{
			TArray<FName> Arm = Side == 0 ? LeftArmControls : RightArmControls;
			Arm.Append(Side == 0 ? LeftHandControls : RightHandControls);
			Arm.Remove(CollarControls[Side]);
			Follow(5 + Side * 2, { CollarControls[Side] }, SoftCollar, ArmLoose[Side]);
			Follow(6 + Side * 2, Arm, SoftFreeArm, ArmLoose[Side]);
		}
	}
	for (int32 Side = 0; Side < 2; ++Side)
	{
		if (bLimp || bBroken[Side])
		{
			Apply(ForearmControls[Side], (Side == 0 ? LeftArmHz : RightArmHz) * ArmSoft * Slack[Side], 0.f, ArmMost[Side]);
		}
		// Broken further out, what hangs from the break is as slack as a limp forearm; the rest of the arm keeps its strength.
		else if (BreakLevel[Side] > 0)
		{
			Apply(BrokenControls[Side], ArmHz * LimpShare * LimpForearmShare * ArmSoft, 0.f, ArmMost[Side]);
		}
		// The second hand's forearm turns with the handle the first hand turns, rather than holding the hand to its own.
		else if (SecondHand == Side && TwoHandGrip > 0.f)
		{
			const float SecondForearm = CVarAedirSecondForearmShare.GetValueOnGameThread() >= 0.f ? CVarAedirSecondForearmShare.GetValueOnGameThread() : TwoHandSecondForearmShare;
			Apply(ForearmControls[Side], (Side == 0 ? LeftArmHz * PartSoft(2) : RightArmHz * PartSoft(3)) * ArmSoft * CarryHz(Side, CVarAedirForearmHz, ArmCarryHzShares.Z) * FMath::Lerp(1.f, SecondForearm, TwoHandGrip), 0.f, ArmMost[Side]);
		}
	}
	// Down, the hips are free; carried, the pose places them and the control rests.
	const bool bHold = !bLimp && !bHipsCarried;
	const float Hips = CVarAedirBodyHips.GetValueOnGameThread() >= 0.f ? CVarAedirBodyHips.GetValueOnGameThread() : FMath::Lerp(HipLinearStrength, HipWalkLinearStrength, WalkShare);
	// Rising, the hips are lifted along the moves by the muscles, as hard as the body has it in it, never carried.
	const float Rise = CVarAedirBodyRise.GetValueOnGameThread() >= 0.f ? CVarAedirBodyRise.GetValueOnGameThread() : RiseHipShare;
	const float HipShare = FMath::Lerp(1.f, Rise, RiseShare) * Body * HoldStep;
	const float HipHold = FMath::Lerp(SettleHipStartShare, 1.f, HoldEase);
	Apply({ HipControl }, bHold ? HipAngularStrength * HipShare * HipHold : 0.f, bHold ? Hips * HipShare * HipHold : 0.f);
	Control->SetControlEnabled(HipControl, bHold);

	// The trunk is kept upright as a whole, and standing it carries only part of its weight.
	const float Posture = CVarAedirBodyPosture.GetValueOnGameThread() >= 0.f ? CVarAedirBodyPosture.GetValueOnGameThread() : PostureStrength;
	Apply(PostureControls, bLimp ? 0.f : Posture * Body * Soft * HoldStep * SoftHz(SoftPosture, Softness), 0.f, 1.f, SoftDamping(SoftPosture, Softness, DampingRatio));
	for (const FName& Name : PostureControls)
	{
		Control->SetControlEnabled(Name, !bLimp && Posture > 0.f);
	}
	// The neck and the head get their own share of it.
	const float HeadPosture = Posture * FMath::Max(CVarAedirHeadPosture.GetValueOnGameThread() >= 0.f ? CVarAedirHeadPosture.GetValueOnGameThread() : HeadPostureShare, 0.f)
		* FMath::Lerp(1.f, FMath::Clamp(HeadPostureShakenShare, 0.f, 1.f), FMath::Max(Shaken, BlowSoftness * NeckBlowShare));
	Apply(HeadPostureControls, bLimp ? 0.f : HeadPosture * Body * Soft * NeckBlow * HoldStep * SoftHz(SoftHeadPosture, Softness), 0.f, 1.f, SoftDamping(SoftHeadPosture, Softness, DampingRatio));
	for (const FName& Name : HeadPostureControls)
	{
		Control->SetControlEnabled(Name, !bLimp && HeadPosture > 0.f);
	}
	const float Foot = CVarAedirBodyFoot.GetValueOnGameThread() >= 0.f ? CVarAedirBodyFoot.GetValueOnGameThread() : FootStrength;
	// Hauled up with its feet on the ground, they are held there from the start.
	const float FootHold = FMath::Lerp(SettleFootStartShare, 1.f, HoldEase);
	// The feet's turn in the world goes with the hold: only the ground under a foot holds the weight over it.
	const float FootTurn = FMath::Lerp(FMath::Clamp(StandHoldFootTurnKeepShare, 0.f, 1.f), 1.f, HoldStep);
	Apply(FootControls, bLimp ? 0.f : Foot * Body * FootHold * FootTurn, bLimp ? 0.f : Foot * Body * FootHold);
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
	// Just up, the feet take the weight off as the hold comes in (HoldEase), not all at once.
	const float Carried = FMath::Lerp(1.f, Weight, Upright * HoldEase * (1.f - RisingWeightShare * RiseShare));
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

bool UAedirBodyControlComponent::GetUngroundedHoldMoment(const FVector& GroundPoint, FVector& OutMoment, FVector* OutHipLinearMoment) const
{
	OutMoment = FVector::ZeroVector;
	if (OutHipLinearMoment)
	{
		*OutHipLinearMoment = FVector::ZeroVector;
	}
	const UAedirPhysicsControl* Forces = Cast<UAedirPhysicsControl>(Control.Get());
	if (!Forces || !Mesh)
	{
		return false;
	}
	bool bAny = false;
	const auto Add = [&](FName Name, FName Bone)
	{
		FVector Force;
		FVector Torque;
		if (Name.IsNone() || !Forces->GetControlForce(Name, Force, Torque))
		{
			return;
		}
		const FBodyInstance* Body = Mesh->GetBodyInstance(Bone);
		const FVector At = Body ? Body->GetCOMPosition() : Mesh->GetBoneLocation(Bone);
		// The level part of the force only: what a hold bears up of the weight is not a turn the feet would have to give.
		const FVector Linear = FVector::CrossProduct(At - GroundPoint, FVector(Force.X, Force.Y, 0.0));
		OutMoment += Linear + Torque;
		if (OutHipLinearMoment && Name == HipControl)
		{
			*OutHipLinearMoment += Linear;
		}
		bAny = true;
	};
	Add(HipControl, TEXT("pelvis"));
	for (const FName& Name : PostureControls)
	{
		Add(Name, TEXT("spine_03"));
	}
	for (const FName& Name : HeadPostureControls)
	{
		Add(Name, TEXT("head"));
	}
	return bAny;
}

bool UAedirBodyControlComponent::GetFootHoldTorque(FVector& OutTorque, FVector& OutForce) const
{
	OutTorque = FVector::ZeroVector;
	OutForce = FVector::ZeroVector;
	const UAedirPhysicsControl* Forces = Cast<UAedirPhysicsControl>(Control.Get());
	if (!Forces)
	{
		return false;
	}
	bool bAny = false;
	for (const FName& Name : FootControls)
	{
		FVector Force;
		FVector Torque;
		if (Forces->GetControlForce(Name, Force, Torque))
		{
			OutTorque += Torque;
			OutForce += Force;
			bAny = true;
		}
	}
	return bAny;
}
