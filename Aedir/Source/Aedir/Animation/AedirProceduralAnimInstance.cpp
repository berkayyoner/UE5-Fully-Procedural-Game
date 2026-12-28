#include "Animation/AedirProceduralAnimInstance.h"
#include "Aedir.h"

#include "Items/AedirItemActor.h"
#include "Physics/AedirBodyControlComponent.h"
#include "Fists/AedirFistArms.h"

#include "Animation/AnimNodeBase.h"
#include "BoneContainer.h"
#include "BonePose.h"
#include "Components/SkeletalMeshComponent.h"
#include "Creature/AedirCreature.h"
#include "Creature/AedirStatsComponent.h"
#include "GameFramework/Actor.h"
#include "TwoBoneIK.h"
#include "HAL/IConsoleManager.h"

namespace
{
	// The most of the arms' rest turn in towards the body that balance and running take away.
	constexpr float AedirArmMaxSpreadShare = 0.35f;
	TAutoConsoleVariable<int32> CVarAedirBodyBulk(TEXT("aedir.BodyBulk"), 1, TEXT("Thicken the trunk and thighs of strong bodies by scaling their bones (1) or not (0)."));
	constexpr float AedirObjectPalmShare = 0.55f;
	constexpr float AedirObjectContactDownShare = 0.6f;
	constexpr float AedirObjectPalmClearanceCm = 2.5f;
	constexpr float AedirKneePoleDistance = 100.f;
	// As the grip comes down below the shoulder, from the first to the second of these depths (cm), the left elbow goes over
	// from the right elbow's mirror to hanging down and out at its own side.
	constexpr float AedirKneePoleDropDistance = 30.f;
	constexpr float AedirLegMinReachShare = 0.3f;
	constexpr float AedirLegMaxReachShare = 0.998f;
	constexpr float AedirHeelLiftStartShare = 0.2f;
	constexpr float AedirHeelLiftRangeShare = 0.2f;
	constexpr float AedirHeelRaiseCm = 7.f;
	constexpr float AedirFootLooseGain = 3.f;
	// A loose foot's toes are turned to the planted way only while they reach out this share of the foot at least, level.
	constexpr double AedirLooseFootToesLevelShare = 0.2;
	// At a full run (the run spread at its most, 0.6) the free hand is turned about 20 degrees in.
	constexpr float AedirRunWristInwardDegrees = 34.f;
	// A bent elbow carries the forearm in across the belly, as a runner's does.
	constexpr float AedirForearmInwardShare = 0.6f;
	constexpr float AedirClavicleFollowShare = 0.25f;
	constexpr float AedirReachAlphaThreshold = 0.001f;
	constexpr float AedirElbowOutwardDistance = 60.f;
	constexpr float AedirElbowDropDistance = 40.f;
	constexpr float AedirElbowBackDistance = 90.f;
	constexpr float AedirElbowGuardOutShare = 0.3f;
	constexpr float AedirElbowGuardDropShare = 1.8f;
	constexpr float AedirElbowOutGain = 2.5f;
	// A hand above the shoulder bends its elbow out to the side and a little forward.
	constexpr float AedirElbowRaiseRangeCm = 25.f;
	constexpr float AedirElbowRaisedOutCm = 60.f;
	TAutoConsoleVariable<int32> CVarAedirArmCarried(TEXT("aedir.ArmCarried"), 0, TEXT("A hanging arm turned at the shoulder or the elbow takes its hand round with it (1), or leaves the hand's turn behind for the wrist to take up (0)."));
	TAutoConsoleVariable<int32> CVarAedirElbowGuard(TEXT("aedir.ElbowGuard"), 1, TEXT("Keep every elbow from bending the wrong way (1)."));
	// The elbow may rise over the arm's line only with the hand this far above the shoulder, fully from the second height,
	// and then by at most this share of its way out; it may come in across the chest by at most this share.
	constexpr float AedirElbowUpAllowedFromCm = 15.f;
	constexpr float AedirElbowUpAllowedFullCm = 40.f;
	constexpr double AedirElbowMaxUpShare = 0.5;
	constexpr double AedirElbowMaxInShare = 0.35;
	constexpr double AedirElbowGuardMinPoleCm = 20.0;
	constexpr float AedirElbowRaisedForwardCm = 18.f;
	// The handle crosses the palm, so it never lies closer to the line of the forearm than this.
	constexpr float AedirWristMinBladeDegrees = 28.f;
	// A fist round a handle holds the blade at most this far from the line of the forearm, bent back at the wrist.
	constexpr float AedirWristMaxBladeDegrees = 125.f;
	// A weapon in a fist comes out of it at about this angle to the forearm, a little towards the hand; in a fight it stays
	// there and the arm does the aiming.
	constexpr double AedirBladeForearmDegrees = 80.0;
	constexpr int32 AedirArmLedSteps = 48;
	// How much a far move of the elbow, and an elbow raised over the shoulder or tucked in behind it, count against a pose.
	constexpr double AedirArmLedStayShare = 0.15;
	constexpr double AedirArmLedHighElbowCost = 2.0;
	constexpr double AedirArmLedInsideElbowCost = 1.0;
	constexpr double AedirArmLedBehindElbowCost = 1.5;
	// The wrist gives that angle up to this far either way rather than throw the elbow somewhere no arm goes; every degree of
	// it counts against a pose like this many cm of elbow.
	constexpr double AedirArmLedWristGiveDegrees = 30.0;
	constexpr double AedirArmLedWristGiveCost = 0.12;
	// However the blade and the forearm come to lie, a hand turns no faster than this.
	constexpr float AedirHandMaxTurnDegrees = 1000.f;
	TAutoConsoleVariable<int32> CVarAedirWeaponArmKeep(TEXT("aedir.WeaponArmKeep"), 0, TEXT("The weapon arm keeps to its last forearm where two would do (1), or takes the best alone (0)."));
	TAutoConsoleVariable<float> CVarAedirWristMaxBlade(TEXT("aedir.WristMaxBlade"), 125.f, TEXT("How far back from the forearm a held blade may point, in degrees."));
	TAutoConsoleVariable<float> CVarAedirWristMinScale(TEXT("aedir.WristMinScale"), 1.f, TEXT("Share of the least angle a held blade keeps off the line of the forearm."));
	TAutoConsoleVariable<int32> CVarAedirDirectArm(TEXT("aedir.DirectArm"), 1, TEXT("The weapon arm is placed straight from the hand and blade wanted (1), or led by the older blade-led arm (0)."));
	// The weapon arm's search: how far the blade may lean along the forearm, in how many steps each way, and how finely the
	// circle of forearms about the blade is tried; then what each choice costs.
	constexpr float AedirWeaponArmTiltDegrees = 35.f;
	constexpr int32 AedirWeaponArmTiltSteps = 7;
	constexpr int32 AedirWeaponArmCircleSteps = 120;
	constexpr double AedirWeaponArmMissWeight = 1.0;
	constexpr double AedirWeaponArmTiltWeight = 4.0;
	constexpr double AedirWeaponArmOutWeight = 3.0;
	constexpr double AedirWeaponArmDownWeight = 1.5;
	constexpr double AedirWeaponArmKeepWeight = 6.0;
	// Each joint of the arm turns no faster than this, in degrees a second against its parent (collarbone, shoulder, elbow,
	// wrist): a strong swing reaches about this, the wrist that turns a blade edge on through a cut the most of them, and a
	// pose that jumps further in one frame is followed round over a few.
	constexpr float AedirArmJointGapSeconds = 0.1f;
	TAutoConsoleVariable<int32> CVarAedirArmJointSpeed(TEXT("aedir.ArmJointSpeed"), 1, TEXT("The arm's joints in the pose turn no faster than a living arm's (1), or jump as the pose does (0)."));
	// A second hand on a grip takes it the other way round past this much turn of the forearm, if that saves this much.
	constexpr float AedirGripRegripTwistDegrees = 110.f;
	constexpr float AedirGripRegripMarginDegrees = 40.f;
	constexpr float AedirElbowHintDistanceCm = 50.f;
	// How far a hand on a long shaft may stay from the handle's line, and how close it may come to the other hand when it has to slide nearer.
	constexpr float AedirGripPalmReachCm = 4.f;
	constexpr float AedirGripSlideStepCm = 2.f;
	constexpr float AedirGripMinHandsApartCm = 12.f;
	constexpr float AedirFistAlphaThreshold = 0.001f;
	constexpr int32 AedirFingerCount = 5;
	constexpr int32 AedirFingerJointCount = 3;
	// The chest pitch grows by this factor times the exertion, so a fully exerted breath is three times as deep.
	constexpr float AedirBreathExertionScale = 2.f;
	// The upper spine, spine_03 to spine_05 in the default rig, carries the chest breath and the counter roll.
	constexpr int32 AedirUpperSpineCount = 3;
	// Curl in degrees at a full fist, per finger (thumb first) and joint from the base.
	constexpr int32 AedirPointingFinger = 1;
	constexpr float AedirFistCurlDegrees[AedirFingerCount][AedirFingerJointCount] = {
		{ 35.f, 45.f, 30.f },
		{ 70.f, 90.f, 60.f },
		{ 70.f, 90.f, 60.f },
		{ 70.f, 90.f, 60.f },
		{ 70.f, 90.f, 60.f }
	};

	FCompactPoseBoneIndex ResolveCompactBone(const FBoneContainer& Bones, const FName& BoneName)
	{
		if (BoneName.IsNone())
		{
			return FCompactPoseBoneIndex(INDEX_NONE);
		}

		const int32 MeshBoneIndex = Bones.GetPoseBoneIndexForBoneName(BoneName);
		if (MeshBoneIndex == INDEX_NONE)
		{
			return FCompactPoseBoneIndex(INDEX_NONE);
		}

		return Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshBoneIndex));
	}

	FQuat SafeDeltaRotation(const FVector& From, const FVector& To)
	{
		const FVector FromDirection = From.GetSafeNormal();
		const FVector ToDirection = To.GetSafeNormal();
		if (FromDirection.IsNearlyZero() || ToDirection.IsNearlyZero())
		{
			return FQuat::Identity;
		}

		return FQuat::FindBetweenNormals(FromDirection, ToDirection);
	}

	// The most a foot is turned toes up to keep them out of the ground.
	constexpr float AedirToeLiftMaxDegrees = 60.f;

	void RotateBone(FCSPose<FCompactPose>& CSPose, const FCompactPoseBoneIndex& Bone, const FQuat& MeshSpaceDelta)
	{
		FTransform BoneTransform = CSPose.GetComponentSpaceTransform(Bone);
		BoneTransform.SetRotation(MeshSpaceDelta * BoneTransform.GetRotation());
		CSPose.SetComponentSpaceTransform(Bone, BoneTransform);
	}

	// The same for a bone whose arm has been worked out already: what hangs on it is carried round with it. Turned alone, it
	// left the hand where it was and as it was, and the wrist took up the whole turn.
	void RotateBoneCarrying(FCSPose<FCompactPose>& CSPose, const FCompactPoseBoneIndex& Bone, std::initializer_list<FCompactPoseBoneIndex> Carried, const FQuat& MeshSpaceDelta)
	{
		const FVector Pivot = CSPose.GetComponentSpaceTransform(Bone).GetLocation();
		if (CVarAedirArmCarried.GetValueOnAnyThread() == 0)
		{
			RotateBone(CSPose, Bone, MeshSpaceDelta);
			return;
		}
		for (const FCompactPoseBoneIndex& Under : Carried)
		{
			FTransform Moved = CSPose.GetComponentSpaceTransform(Under);
			Moved.SetLocation(Pivot + MeshSpaceDelta.RotateVector(Moved.GetLocation() - Pivot));
			Moved.SetRotation((MeshSpaceDelta * Moved.GetRotation()).GetNormalized());
			CSPose.SetComponentSpaceTransform(Under, Moved);
		}
		RotateBone(CSPose, Bone, MeshSpaceDelta);
	}

	FTransform BlendBoneTransform(const FTransform& From, const FTransform& To, float Alpha)
	{
		FTransform Result = From;
		Result.SetTranslation(FMath::Lerp(From.GetLocation(), To.GetLocation(), Alpha));
		Result.SetRotation(FQuat::Slerp(From.GetRotation(), To.GetRotation(), Alpha));
		return Result;
	}
}

FAedirProceduralAnimProxy::FAedirProceduralAnimProxy(UAnimInstance* InAnimInstance)
	: FAnimInstanceProxy(InAnimInstance)
{
}

void FAedirProceduralAnimProxy::PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds)
{
	FAnimInstanceProxy::PreUpdate(InAnimInstance, DeltaSeconds);

	const UAedirProceduralAnimInstance* Instance = Cast<UAedirProceduralAnimInstance>(InAnimInstance);
	const UAedirGaitComponent* Gait = Instance ? Instance->GetGaitComponent() : nullptr;
	const USkeletalMeshComponent* Mesh = InAnimInstance ? InAnimInstance->GetSkelMeshComponent() : nullptr;
	const AActor* Owner = InAnimInstance ? InAnimInstance->GetOwningActor() : nullptr;

	if (!Gait || !Mesh || !Owner)
	{
		GaitData = FAedirGaitState();
		return;
	}

	GaitData = Gait->GetGaitState();
	PoseDeltaSeconds = DeltaSeconds;
	Gait->FillBoneNames(BoneNameSet);

	LeftFingerBoneNames = Instance->LeftFingerBoneNames;
	RightFingerBoneNames = Instance->RightFingerBoneNames;
	FistCurlAxis = Instance->FistCurlAxis;
	FistCurlSignLeft = Instance->FistCurlSignLeft;
	FistCurlSignRight = Instance->FistCurlSignRight;
	ForearmTwistMostDegrees = Instance->ForearmTwistMostDegrees;
	ForearmTwistSoftFromShare = Instance->ForearmTwistSoftFromShare;
	ArmedElbowFreeLowDegrees = Instance->ArmedElbowFreeLowDegrees;
	ArmedElbowFreeRiseMinMax = Instance->ArmedElbowFreeRiseMinMax;
	BladeSideLevelShareMinMax = Instance->BladeSideLevelShareMinMax;
	// An arm strong enough for what it carries is let turn faster in the pose too.
	const UAedirBodyControlComponent* Muscles = Owner->FindComponentByClass<UAedirBodyControlComponent>();
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const float Carry = Muscles ? Muscles->GetArmCarry(Side) : 0.f;
		const FVector Most = FMath::Lerp(Instance->ArmJointMostDegreesPerSecond, Instance->ArmJointCarryDegreesPerSecond, static_cast<double>(Carry));
		ArmJointMost[Side][0] = static_cast<float>(Most.X);
		ArmJointMost[Side][1] = static_cast<float>(Most.Y);
		ArmJointMost[Side][2] = static_cast<float>(Most.Z);
		ArmJointMost[Side][3] = FMath::Lerp(Instance->HandJointMostDegreesPerSecond, Instance->HandJointCarryDegreesPerSecond, Carry);
		// 0 stays "at once".
		ForearmTwistPerSecond[Side] = Instance->ForearmTwistDegreesPerSecond > 0.f ? FMath::Lerp(Instance->ForearmTwistDegreesPerSecond, Instance->ForearmTwistCarryDegreesPerSecond, Carry) : 0.f;
	}
	GripRollFreeDegrees = Instance->GripRollFreeDegrees;
	GripRollMostDegrees = Instance->GripRollMostDegrees;
	GripRollHz = Instance->GripRollHz;
	GripElbowHz = Instance->GripElbowHz;
	GripBendFreeDegrees = Instance->GripBendFreeDegrees;
	GripTurnFreeDegrees = Instance->GripTurnFreeDegrees;
	GripForearmTurnMostDegrees = Instance->GripForearmTurnMostDegrees;
	GripWristBendDegreesMinMax = Instance->GripWristBendDegreesMinMax;
	GripElbowNaturalWay = Instance->GripElbowNaturalWay;
	GripElbowNaturalWeight = Instance->GripElbowNaturalWeight;
	GripElbowInWeight = Instance->GripElbowInWeight;
	bGripElbowFullRightAhead = Instance->bGripElbowFullRightAhead;
	GripElbowFullRightWay = Instance->GripElbowFullRightWay;
	GripElbowFullRightWeight = Instance->GripElbowFullRightWeight;
	GripElbowFullRightTrunkDegreesMinMax = Instance->GripElbowFullRightTrunkDegreesMinMax;
	GripKeepWeight = Instance->GripKeepWeight;
	GripShoulderWidthCm = Instance->GripShoulderWidthCm;
	GripTrunkHalfWidthCm = Instance->GripTrunkHalfWidthCm;
	GripTrunkHalfDepthCm = Instance->GripTrunkHalfDepthCm;
	GripArmClearCm = Instance->GripArmClearCm;
	if (const UAedirFistArms* Fists = Owner->FindComponentByClass<UAedirFistArms>())
	{
		BladeSpringHz[0] = Fists->GetBladeSpringHz(EAedirHand::Left);
		BladeSpringHz[1] = Fists->GetBladeSpringHz(EAedirHand::Right);
		BladeSpringMostAccel[0] = Fists->GetBladeSpringMostAccel(EAedirHand::Left);
		BladeSpringMostAccel[1] = Fists->GetBladeSpringMostAccel(EAedirHand::Right);
		BladeSpringDamping = Fists->GetBladeSpringDamping();
		BladeSpringMostTip = Fists->GetBladeSpringMostTipCmPerSec();
	}
	else
	{
		BladeSpringHz[0] = BladeSpringHz[1] = 0.f;
	}

	ArmRestAdductionLeft = Gait->ArmRestAdductionDegrees * Gait->ArmRestSignLeft;
	ArmRestAdductionRight = Gait->ArmRestAdductionDegrees * Gait->ArmRestSignRight;
	ArmRestForwardDegrees = Gait->ArmRestForwardDegrees;
	ElbowRestBendDegrees = Gait->ElbowRestBendDegrees;
	bRestArmByShape = Gait->bRestArmByShape;
	RestElbowShapeDegrees = Gait->RestElbowShapeDegrees;
	RestArmOutDegrees = Gait->RestArmOutDegrees;
	RestForearmTrailShare = Gait->RestForearmTrailShare;
	RunArmSpreadFull = Gait->RunArmSpreadShare;
	if (const UAedirFistArms* Fists = Owner->FindComponentByClass<UAedirFistArms>())
	{
		CarriedBladeRunSwingShare = Fists->CarriedBladeRunSwingShare;
		CarriedBladeRunElbowShare = Fists->CarriedBladeRunElbowShare;
		CarriedBladeRunWristDownDegrees = Fists->CarriedBladeRunWristDownDegrees;
		RestWristThumbwardShare = Fists->RestWristThumbwardShare;
		EmptyHandFist[0] = Fists->GetEmptyHandFist(0);
		EmptyHandFist[1] = Fists->GetEmptyHandFist(1);
		CarriedBladeRunSteadyShare = Fists->CarriedBladeRunSteadyShare;
		CarriedBladeRunSteadySeconds = Fists->CarriedBladeRunSteadySeconds;
	}
	BreathChestDegrees = Gait->BreathChestDegrees;
	BreathClavicleDegrees = Gait->BreathClavicleDegrees;
	BreathNeckCounterDegrees = Gait->BreathNeckCounterDegrees;
	LimpHipBendDegrees = Gait->LimpHipBendDegrees;
	SwingToeClearanceShare = Gait->SwingToeClearanceShare;
	LooseFootFacingShare = Gait->LooseFootFacingShare;
	LegKneePlaneTwistShare = Gait->LegKneePlaneTwistShare;
	LooseFootFacingMaxDegrees = Gait->LooseFootFacingMaxDegrees;
	LimpKneeBendDegrees = Gait->LimpKneeBendDegrees;
	LimpElbowBendDegrees = Gait->LimpElbowBendDegrees;
	LimpBackBowDegrees = Gait->LimpBackBowDegrees;
	LimpNeckBowDegrees = Gait->LimpNeckBowDegrees;

	MeshToWorld = Mesh->GetComponentTransform();
	const FQuat ActorToWorld = Owner->GetActorQuat();
	const AAedirCreature* Creature = Cast<AAedirCreature>(Owner);
	BulkScale = Creature && Creature->Stats ? Creature->Stats->GetBulkScale() * Creature->GetAppearanceBulk() : 1.f;
	// Maps actor-local directions into mesh space: MeshToWorld^-1 * ActorToWorld.
	ActorToMesh = MeshToWorld.GetRotation().Inverse() * ActorToWorld;
}

bool FAedirProceduralAnimProxy::Evaluate(FPoseContext& Output)
{
	Output.ResetToRefPose();

	if (!GaitData.bProceduralActive)
	{
		if (GaitData.bLimpPose)
		{
			FCSPose<FCompactPose> LimpPose;
			LimpPose.InitPose(Output.Pose);
			FCompactPose RefLimpCopy = Output.Pose;
			FCSPose<FCompactPose> RefLimpPose;
			RefLimpPose.InitPose(RefLimpCopy);
			ApplyLimpPose(LimpPose, RefLimpPose, GetRequiredBones());
			ApplyFace(Output, LimpPose);
			FCSPose<FCompactPose>::ConvertComponentPosesToLocalPosesSafe(LimpPose, Output.Pose);
		}
		else
		{
			FCSPose<FCompactPose> StillPose;
			StillPose.InitPose(Output.Pose);
			ApplyFace(Output, StillPose);
		}
		return true;
	}

	const FBoneContainer& Bones = GetRequiredBones();

	FCSPose<FCompactPose> CSPose;
	CSPose.InitPose(Output.Pose);

	// The untouched reference pose gives the orientation of a foot that stands flat, which the feet are rebuilt from.
	FCompactPose RefPoseCopy = Output.Pose;
	FCSPose<FCompactPose> RefCSPose;
	RefCSPose.InitPose(RefPoseCopy);

	// Order matters: every bone is modified only after its parents, and children are read only after their parents are final.
	ApplyPelvis(CSPose, Bones);
	ApplySpine(CSPose, Bones);
	ApplyNeckAndHead(CSPose, Bones);
	// Positive roll lowers the right side, so the left clavicle lifts with a positive roll and the right with a negative one.
	const float ClavicleLift = BreathClavicleDegrees * GetBreathWave();
	ApplyArm(CSPose, Bones, BoneNameSet.LeftClavicle, BoneNameSet.LeftHumerus, BoneNameSet.LeftRadius, BoneNameSet.LeftHand, GaitData.ArmSwingLeft, GaitData.ElbowBend, GaitData.LeftArmReachAlpha, ArmRestAdductionLeft, ClavicleLift);
	ApplyArm(CSPose, Bones, BoneNameSet.RightClavicle, BoneNameSet.RightHumerus, BoneNameSet.RightRadius, BoneNameSet.RightHand, GaitData.ArmSwingRight, GaitData.ElbowBend, GaitData.RightArmReachAlpha, ArmRestAdductionRight, -ClavicleLift);

	// Left is the actor's -Y side (matches the gait foot placement), right is +Y.
	const FVector LeftOutwardMesh = ActorToMesh.RotateVector(-FVector::RightVector);
	const FVector RightOutwardMesh = ActorToMesh.RotateVector(FVector::RightVector);
	const FVector DownMesh = ActorToMesh.RotateVector(-FVector::UpVector);
	const FVector ArmForwardMesh = ActorToMesh.RotateVector(FVector::ForwardVector);
	ApplyArmReach(CSPose, Bones, BoneNameSet.LeftHumerus, BoneNameSet.LeftRadius, BoneNameSet.LeftHand, GaitData.LeftReachTargetWorld, GaitData.LeftArmReachAlpha, LeftOutwardMesh, DownMesh, ArmForwardMesh, GaitData.LeftElbowHint, GaitData.LeftElbowHintAlpha, 0);
	ApplyArmReach(CSPose, Bones, BoneNameSet.RightHumerus, BoneNameSet.RightRadius, BoneNameSet.RightHand, GaitData.RightReachTargetWorld, GaitData.RightArmReachAlpha, RightOutwardMesh, DownMesh, ArmForwardMesh, GaitData.RightElbowHint, GaitData.RightElbowHintAlpha, 1);

	// A weapon in a fight is pointed by the arm: the elbow and shoulder turn the forearm and the blade keeps its angle in the hand.
	const bool bDirect = CVarAedirDirectArm.GetValueOnAnyThread() != 0;
	const FVector LeftBladeWorld = bDirect && GaitData.LeftArmReachAlpha > AedirReachAlphaThreshold
		? ApplyWeaponArm(CSPose, Bones, 0, BoneNameSet.LeftHumerus, BoneNameSet.LeftRadius, BoneNameSet.LeftHand, GaitData.LeftReachTargetWorld, GaitData.LeftWeaponDirWorld, GaitData.LeftArmLedShare * GaitData.LeftWeaponAimAlpha, LeftOutwardMesh, DownMesh, ArmForwardMesh)
		: ApplyArmLedBlade(CSPose, Bones, BoneNameSet.LeftHumerus, BoneNameSet.LeftRadius, BoneNameSet.LeftHand, GaitData.LeftWeaponDirWorld, GaitData.LeftArmLedShare * GaitData.LeftWeaponAimAlpha, GaitData.LeftArmReachAlpha, LeftOutwardMesh, DownMesh, ArmForwardMesh);
	const FVector RightBladeWorld = bDirect && GaitData.RightArmReachAlpha > AedirReachAlphaThreshold
		? ApplyWeaponArm(CSPose, Bones, 1, BoneNameSet.RightHumerus, BoneNameSet.RightRadius, BoneNameSet.RightHand, GaitData.RightReachTargetWorld, GaitData.RightWeaponDirWorld, GaitData.RightArmLedShare * GaitData.RightWeaponAimAlpha, RightOutwardMesh, DownMesh, ArmForwardMesh)
		: ApplyArmLedBlade(CSPose, Bones, BoneNameSet.RightHumerus, BoneNameSet.RightRadius, BoneNameSet.RightHand, GaitData.RightWeaponDirWorld, GaitData.RightArmLedShare * GaitData.RightWeaponAimAlpha, GaitData.RightArmReachAlpha, RightOutwardMesh, DownMesh, ArmForwardMesh);
	DevBladeWorld[0][0] = GaitData.LeftWeaponDirWorld;
	DevBladeWorld[0][1] = GaitData.RightWeaponDirWorld;
	DevBladeWorld[1][0] = LeftBladeWorld;
	DevBladeWorld[1][1] = RightBladeWorld;
	ApplyHandAim(CSPose, RefCSPose, Bones, BoneNameSet.LeftRadius, BoneNameSet.LeftHand, TEXT("_l"), LeftBladeWorld, GaitData.LeftWeaponAimAlpha, GaitData.LeftWristFrontShare, GaitData.LeftWristMinDegrees, GaitData.LeftHangDegrees);
	ApplyHandAim(CSPose, RefCSPose, Bones, BoneNameSet.RightRadius, BoneNameSet.RightHand, TEXT("_r"), RightBladeWorld, GaitData.RightWeaponAimAlpha, GaitData.RightWristFrontShare, GaitData.RightWristMinDegrees, GaitData.RightHangDegrees);

	if (GaitData.ObjectAlpha > AedirReachAlphaThreshold)
	{
		ApplyObjectHand(CSPose, RefCSPose, Bones, true, LeftOutwardMesh, DownMesh, ArmForwardMesh);
		ApplyObjectHand(CSPose, RefCSPose, Bones, false, RightOutwardMesh, DownMesh, ArmForwardMesh);
	}

	const bool bGripLeft = GaitData.GripSecondaryHand == static_cast<int32>(EAedirHand::Left);
	ApplyGripHand(CSPose, RefCSPose, Bones, bGripLeft ? LeftOutwardMesh : RightOutwardMesh, DownMesh, ArmForwardMesh);

	// The rebuilt fists have the last word on the arms they hold up.
	// The right arm first: a left hand on the grip of its blade goes where the right hand has been put.
	ApplyFistArm(CSPose, Bones, BoneNameSet.RightHumerus, BoneNameSet.RightRadius, BoneNameSet.RightHand, GaitData.FistArmHandWorld[1], GaitData.FistArmElbowWorld[1], GaitData.FistArmAlpha[1], GaitData.FistArmTurn[1],
		GaitData.FistArmArmed[1], GaitData.FistArmBladeAhead[1], GaitData.FistArmItemInHand[1], GaitData.FistArmBladeBendDegrees,
		FVector::ZeroVector, GaitData.FistArmBladeAim[1], GaitData.FistArmBladeWristUp[1], MeshToWorld.InverseTransformVectorNoScale(GaitData.FistArmBladeLean[1]),
		MeshToWorld.InverseTransformVectorNoScale(GaitData.FistArmBladeAimWay[1]));
	ApplyFistArm(CSPose, Bones, BoneNameSet.LeftHumerus, BoneNameSet.LeftRadius, BoneNameSet.LeftHand, GaitData.FistArmHandWorld[0], GaitData.FistArmElbowWorld[0], GaitData.FistArmAlpha[0], GaitData.FistArmTurn[0],
		GaitData.FistArmArmed[0], GaitData.FistArmBladeAhead[0], GaitData.FistArmItemInHand[0], GaitData.FistArmBladeBendDegrees,
		FVector::ZeroVector, GaitData.FistArmBladeAim[0], GaitData.FistArmBladeWristUp[0], MeshToWorld.InverseTransformVectorNoScale(GaitData.FistArmBladeLean[0]),
		MeshToWorld.InverseTransformVectorNoScale(GaitData.FistArmBladeAimWay[0]));
	ApplyGripOnBlade(CSPose, RefCSPose, Bones);
	// Arms held up, reaching, or on the grip, never bend backwards at the elbow, however far the hands are sent.
	{
		const bool bSecondLeft = GaitData.GripSecondaryHand == static_cast<int32>(EAedirHand::Left);
		const bool bSecondRight = GaitData.GripSecondaryHand == static_cast<int32>(EAedirHand::Right);
		const float LeftHeld = FMath::Max3(GaitData.FistArmAlpha[0], GaitData.FistArmGripAlpha, FMath::Max(GaitData.LeftArmReachAlpha, bSecondLeft ? GaitData.GripAlpha : 0.f));
		const float RightHeld = FMath::Max3(GaitData.FistArmAlpha[1], GaitData.RightArmReachAlpha, bSecondRight ? GaitData.GripAlpha : 0.f);
		AlignElbow(CSPose, Bones, 0, LeftHeld, GaitData.FistArmElbowFreeDegrees, true);
		AlignElbow(CSPose, Bones, 1, RightHeld, GaitData.FistArmElbowFreeDegrees, true);
	}
	AlignElbow(CSPose, Bones, 0, GaitData.ClutchHandAlpha[0] * 1.5f);
	AlignElbow(CSPose, Bones, 1, GaitData.ClutchHandAlpha[1] * 1.5f);
	ApplyClutchHand(CSPose, RefCSPose, Bones, 0);
	ApplyClutchHand(CSPose, RefCSPose, Bones, 1);

	ApplyForearmTwist(CSPose, RefCSPose, Bones, BoneNameSet.LeftRadius, BoneNameSet.LeftHand, TEXT("_l"));
	ApplyForearmTwist(CSPose, RefCSPose, Bones, BoneNameSet.RightRadius, BoneNameSet.RightHand, TEXT("_r"));

	for (int32 Slot = 0; Slot < 2; ++Slot)
	{
		const FCompactPoseBoneIndex DevHand = ResolveCompactBone(Bones, Slot == 0 ? BoneNameSet.LeftHand : BoneNameSet.RightHand);
		if (DevHand.IsValid())
		{
			DevHandWorld[Slot] = MeshToWorld.GetRotation() * CSPose.GetComponentSpaceTransform(DevHand).GetRotation();
			// Where this pose puts the arm, for the dev checks against where the body's arm is.
			PoseArmWorld[Slot][0] = CSPose.GetComponentSpaceTransform(ResolveCompactBone(Bones, Slot == 0 ? BoneNameSet.LeftHumerus : BoneNameSet.RightHumerus)) * MeshToWorld;
			PoseArmWorld[Slot][1] = CSPose.GetComponentSpaceTransform(ResolveCompactBone(Bones, Slot == 0 ? BoneNameSet.LeftRadius : BoneNameSet.RightRadius)) * MeshToWorld;
			PoseArmWorld[Slot][2] = CSPose.GetComponentSpaceTransform(DevHand) * MeshToWorld;
		}
	}
	// Fingers are children of the final hand pose, so they are curled after the arm IK.
	ApplyFingers(CSPose, Bones, LeftFingerBoneNames, FingerFist(0), FistCurlSignLeft, GaitData.PointAlpha[0]);
	ApplyFingers(CSPose, Bones, RightFingerBoneNames, FingerFist(1), FistCurlSignRight, GaitData.PointAlpha[1]);
	ApplyPointingFinger(CSPose, Bones, 0);
	ApplyPointingFinger(CSPose, Bones, 1);

	const FVector ForwardMesh = ActorToMesh.RotateVector(FVector::ForwardVector);
	ApplyLeg(CSPose, RefCSPose, Bones, BoneNameSet.LeftFemur, BoneNameSet.LeftTibia, BoneNameSet.LeftFoot, BoneNameSet.LeftBall, GaitData.LeftFootWorld, GaitData.LeftGroundZ, GaitData.LeftFootRot, ForwardMesh, GaitData.LeftFootLift, GaitData.KickLeftLeg ? GaitData.KickToePoint : 0.f, GaitData.KickLeftLeg ? GaitData.KickKneeShare : 0.f);
	ApplyLeg(CSPose, RefCSPose, Bones, BoneNameSet.RightFemur, BoneNameSet.RightTibia, BoneNameSet.RightFoot, BoneNameSet.RightBall, GaitData.RightFootWorld, GaitData.RightGroundZ, GaitData.RightFootRot, ForwardMesh, GaitData.RightFootLift, GaitData.KickLeftLeg ? 0.f : GaitData.KickToePoint, GaitData.KickLeftLeg ? 0.f : GaitData.KickKneeShare);

	// Where the pose has each arm, for the body to put an arm back on it that got caught off it.
	for (int32 Slot = 0; Slot < 2; ++Slot)
	{
		const FName* ArmBones[3] = { Slot == 0 ? &BoneNameSet.LeftHumerus : &BoneNameSet.RightHumerus, Slot == 0 ? &BoneNameSet.LeftRadius : &BoneNameSet.RightRadius, Slot == 0 ? &BoneNameSet.LeftHand : &BoneNameSet.RightHand };
		for (int32 Part = 0; Part < 3; ++Part)
		{
			const FCompactPoseBoneIndex Bone = ResolveCompactBone(Bones, *ArmBones[Part]);
			if (Bone.IsValid())
			{
				PoseArmWorld[Slot][Part] = CSPose.GetComponentSpaceTransform(Bone) * MeshToWorld;
			}
		}
	}
	ApplyFace(Output, CSPose);
	FCSPose<FCompactPose>::ConvertComponentPosesToLocalPosesSafe(CSPose, Output.Pose);
	Output.Pose.NormalizeRotations();
	LimitArmJointSpeed(Output.Pose, Bones);
	ApplyBulk(Output.Pose, Bones);

	return true;
}

float FAedirProceduralAnimProxy::FingerFist(int32 Slot) const
{
	const int32 Hand = Slot & 1;
	const float Gait = Hand == 0 ? GaitData.FistAlphaLeft : GaitData.FistAlphaRight;
	// Reaching for something, held to a hurt place or on a big thing in both hands, the empty hand opens for it.
	const float Busy = FMath::Clamp(FMath::Max3(GaitData.HandJobAlpha[Hand], GaitData.ClutchHandAlpha[Hand], GaitData.ObjectAlpha), 0.f, 1.f);
	return FMath::Max(Gait, EmptyHandFist[Hand] * (1.f - Busy));
}

void FAedirProceduralAnimProxy::LimitArmJointSpeed(FCompactPose& Pose, const FBoneContainer& Bones) const
{
	const float DeltaSeconds = GetDeltaSeconds();
	const bool bOn = CVarAedirArmJointSpeed.GetValueOnAnyThread() != 0;
	for (int32 Slot = 0; Slot < 2; ++Slot)
	{
		const FName Joints[4] = { Slot == 0 ? FName(TEXT("clavicle_l")) : FName(TEXT("clavicle_r")), Slot == 0 ? BoneNameSet.LeftHumerus : BoneNameSet.RightHumerus,
			Slot == 0 ? BoneNameSet.LeftRadius : BoneNameSet.RightRadius, Slot == 0 ? BoneNameSet.LeftHand : BoneNameSet.RightHand };
		for (int32 Part = 0; Part < 4; ++Part)
		{
			const FCompactPoseBoneIndex Bone = ResolveCompactBone(Bones, Joints[Part]);
			if (!Bone.IsValid())
			{
				continue;
			}
			FTransform& Local = Pose[Bone];
			FQuat Turn = Local.GetRotation();
			// After a pause (loading, a teleport, the pose switched off) the pose is taken as it is.
			if (bOn && bLastArmJointValid[Slot][Part] && DeltaSeconds > 0.f && DeltaSeconds < AedirArmJointGapSeconds)
			{
				const float Step = static_cast<float>(LastArmJoint[Slot][Part].AngularDistance(Turn));
				const float MaxStep = FMath::DegreesToRadians(FMath::Max(ArmJointMost[Slot][Part], 1.f)) * DeltaSeconds;
				if (Step > MaxStep)
				{
					Turn = FQuat::Slerp(LastArmJoint[Slot][Part], Turn, MaxStep / Step).GetNormalized();
					Local.SetRotation(Turn);
				}
			}
			LastArmJoint[Slot][Part] = Turn;
			bLastArmJointValid[Slot][Part] = true;
		}
	}
}

FQuat FAedirProceduralAnimProxy::ActorRotationToMesh(const FQuat& ActorLocalRotation) const
{
	return ActorToMesh * ActorLocalRotation * ActorToMesh.Inverse();
}

FQuat FAedirProceduralAnimProxy::WorldRotationToMesh(const FQuat& WorldRotation) const
{
	const FQuat MeshRotation = MeshToWorld.GetRotation();
	return MeshRotation.Inverse() * WorldRotation * MeshRotation;
}

void FAedirProceduralAnimProxy::ApplyPelvis(FCSPose<FCompactPose>& CSPose, const FBoneContainer& Bones) const
{
	const FCompactPoseBoneIndex Pelvis = ResolveCompactBone(Bones, BoneNameSet.Pelvis);
	if (!Pelvis.IsValid())
	{
		return;
	}

	const FVector UpMesh = ActorToMesh.RotateVector(FVector::UpVector);
	const FVector RightMesh = ActorToMesh.RotateVector(FVector::RightVector);
	FTransform PelvisTransform = CSPose.GetComponentSpaceTransform(Pelvis);
	const FVector ForwardMeshDirection = ActorToMesh.RotateVector(FVector::ForwardVector);
	// The gait's offsets are in the world's cm; the pose is in the mesh's own, which the body's size scales up or down again.
	const double MeshScale = FMath::Max(FMath::Abs(MeshToWorld.GetScale3D().Z), UE_KINDA_SMALL_NUMBER);
	PelvisTransform.AddToTranslation((UpMesh * GaitData.HipOffsetZ + RightMesh * GaitData.HipLateralOffset + ForwardMeshDirection * GaitData.HipForwardOffset) / MeshScale);

	FRotator PelvisRotation = GaitData.PelvisRotation;
	PelvisRotation.Roll += GaitData.PelvisRollDegrees;
	PelvisTransform.SetRotation(ActorRotationToMesh(PelvisRotation.Quaternion()) * PelvisTransform.GetRotation());
	CSPose.SetComponentSpaceTransform(Pelvis, PelvisTransform);
}

void FAedirProceduralAnimProxy::ApplySpine(FCSPose<FCompactPose>& CSPose, const FBoneContainer& Bones) const
{
	TArray<FCompactPoseBoneIndex> SpineBones;
	SpineBones.Reserve(BoneNameSet.Spine.Num());
	for (const FName& SpineName : BoneNameSet.Spine)
	{
		const FCompactPoseBoneIndex Bone = ResolveCompactBone(Bones, SpineName);
		if (Bone.IsValid())
		{
			SpineBones.Add(Bone);
		}
	}

	if (SpineBones.IsEmpty())
	{
		return;
	}

	// Lean, twist and inertia roll are shared evenly over the chain, low to high, so each bone inherits the accumulated rotation of its parents.
	const int32 BoneTotal = SpineBones.Num();
	const float BoneCount = static_cast<float>(BoneTotal);
	const int32 UpperFirst = FMath::Max(BoneTotal - AedirUpperSpineCount, 0);
	const float UpperCount = static_cast<float>(BoneTotal - UpperFirst);

	// The chest breath and the counter roll act on the upper spine only.
	const float Breath = GetBreathWave();
	const float ChestPitch = Breath * BreathChestDegrees * (1.f + AedirBreathExertionScale * GaitData.BreathExertion);

	// A blow's bend is taken low, in the belly and the lower chest.
	const int32 HitBones = FMath::Clamp(GaitData.HitLeanSpineBones, 1, BoneTotal);
	for (int32 BoneIndex = 0; BoneIndex < BoneTotal; ++BoneIndex)
	{
		const bool bHitBone = BoneIndex < HitBones;
		float PitchDegrees = GaitData.SpineLeanPitch / BoneCount + (bHitBone ? GaitData.HitLean.Pitch / HitBones : 0.f);
		float RollDegrees = GaitData.SpineLeanRoll / BoneCount + (bHitBone ? GaitData.HitLean.Roll / HitBones : 0.f);
		const float YawDegrees = GaitData.SpineTwistYaw / BoneCount + (bHitBone ? GaitData.HitLean.Yaw / HitBones : 0.f);
		if (BoneIndex >= UpperFirst)
		{
			PitchDegrees += ChestPitch - GaitData.SpineCurlDegrees / UpperCount;
		}

		// The pelvis roll is cancelled at the lowest spine bone, so the motion stays in the hips and the upper body does not sway.
		if (BoneIndex == 0)
		{
			RollDegrees += GaitData.SpineCounterRollDegrees;
		}

		RotateBone(CSPose, SpineBones[BoneIndex], ActorRotationToMesh(FRotator(PitchDegrees, YawDegrees, RollDegrees).Quaternion()));
	}
}

void FAedirProceduralAnimProxy::ApplyNeckAndHead(FCSPose<FCompactPose>& CSPose, const FBoneContainer& Bones) const
{
	const FCompactPoseBoneIndex Neck = ResolveCompactBone(Bones, BoneNameSet.Neck);
	if (Neck.IsValid())
	{
		// The neck leans against the chest breath so the head stays steady.
		FRotator NeckRotation = GaitData.NeckLookRotation;
		NeckRotation.Pitch += GaitData.SpineCurlDegrees * 0.5f - BreathNeckCounterDegrees * GetBreathWave();
		RotateBone(CSPose, Neck, ActorRotationToMesh(NeckRotation.Quaternion()));
	}

	const FCompactPoseBoneIndex Head = ResolveCompactBone(Bones, BoneNameSet.Head);
	if (Head.IsValid())
	{
		FRotator HeadRotation = GaitData.HeadLookRotation + GaitData.HeadHitSway;
		HeadRotation.Pitch += GaitData.SpineCurlDegrees * 0.5f;
		HeadRotation.Roll += GaitData.HeadStabilizeRollDegrees;
		RotateBone(CSPose, Head, ActorRotationToMesh(HeadRotation.Quaternion()));
	}
}

void FAedirProceduralAnimProxy::ApplyFace(FPoseContext& Output, FCSPose<FCompactPose>& CSPose) const
{
	const auto Set = [&Output](const FName& Name, float Value)
	{
		Output.Curve.Set(Name, FMath::Clamp(Value, 0.f, 1.f));
	};
	// Each look as a few of the face rig's controls, on both sides alike.
	const auto Both = [&Set](const TCHAR* Control, float Value)
	{
		Set(FName(FString::Printf(TEXT("CTRL_expressions_%sL"), Control)), Value);
		Set(FName(FString::Printf(TEXT("CTRL_expressions_%sR"), Control)), Value);
	};
	const float Pain = GaitData.FacePain;
	const float Effort = GaitData.FaceEffort;
	const float Sad = GaitData.FaceSad * (1.f - 0.5f * Pain);
	const float Fight = GaitData.FaceFight * (1.f - 0.5f * FMath::Max(Pain, Effort)) * (1.f - GaitData.FaceSad);
	const float Slack = GaitData.FaceSlack;
	Both(TEXT("browDown"), 0.8f * Pain + 0.65f * Effort + 0.7f * Fight);
	Both(TEXT("browRaiseIn"), 0.9f * Pain + 0.95f * Sad);
	Both(TEXT("browLateral"), 0.5f * Pain + 0.5f * Fight + 0.3f * Effort + 0.45f * Sad);
	Both(TEXT("eyeSquintInner"), 0.9f * Pain + 0.7f * Effort + 0.5f * Fight + 0.25f * Sad);
	Both(TEXT("eyeCheekRaise"), 0.8f * Pain + 0.5f * Effort);
	Both(TEXT("noseWrinkle"), 0.7f * Pain + 0.45f * Effort);
	Both(TEXT("mouthUpperLipRaise"), 0.6f * Pain + 0.3f * Effort);
	Both(TEXT("mouthStretch"), 0.7f * Pain + 0.55f * Effort);
	Both(TEXT("mouthCornerDepress"), 0.45f * Pain + 0.25f * Fight + 0.9f * Sad);
	Both(TEXT("jawChinRaiseD"), 0.55f * Sad);
	Both(TEXT("jawChinRaiseU"), 0.3f * Sad);
	Both(TEXT("mouthLipsPress"), 0.5f * Effort * (1.f - Pain) + 0.45f * Fight);
	Both(TEXT("jawClench"), 0.7f * Effort + 0.4f * Fight);
	Both(TEXT("eyeBlink"), FMath::Max3(GaitData.FaceBlink, FMath::Max(0.3f * Pain, 0.22f * Sad), 0.75f * Slack));
	Set(FName(TEXT("CTRL_expressions_jawOpen")), 0.25f * Pain + 0.28f * Slack);

	// The eyes, turned in the head towards the place, as far as they go; past that they look straight on.
	const FCompactPoseBoneIndex Head = ResolveCompactBone(GetRequiredBones(), BoneNameSet.Head);
	if (!Head.IsValid() || GaitData.EyeTargetAlpha <= 0.01f)
	{
		return;
	}
	FCompactPose RefCopy = Output.Pose;
	RefCopy.ResetToRefPose();
	FCSPose<FCompactPose> RefCSPose;
	RefCSPose.InitPose(RefCopy);
	const FTransform HeadNow = CSPose.GetComponentSpaceTransform(Head);
	const FQuat Turn = HeadNow.GetRotation() * RefCSPose.GetComponentSpaceTransform(Head).GetRotation().Inverse();
	const FVector Forward = Turn.RotateVector(ActorToMesh.RotateVector(FVector::ForwardVector));
	const FVector Up = Turn.RotateVector(ActorToMesh.RotateVector(FVector::UpVector));
	const FVector Left = Turn.RotateVector(ActorToMesh.RotateVector(-FVector::RightVector));
	// Taken about the head as it really is, not about the one of this pose: lying, the two are far apart.
	const FVector Dir = HeadNow.GetRotation().RotateVector(GaitData.EyeDirInHead).GetSafeNormal();
	if (Dir.IsNearlyZero())
	{
		return;
	}
	const float Side = FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(Dir, Left), FVector::DotProduct(Dir, Forward)));
	const float Rise = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(FVector::DotProduct(Dir, Up), -1.0, 1.0)));
	const bool bBeyond = FMath::Abs(Side) > GaitData.EyeMaxSideDegrees * 1.5f || Rise > GaitData.EyeMaxUpDegrees * 1.5f || -Rise > GaitData.EyeMaxDownDegrees * 1.5f;
	const float Full = FMath::Max(GaitData.EyeFullDegrees, 1.f);
	const float Alpha = bBeyond ? 0.f : GaitData.EyeTargetAlpha;
	const float SideTurn = FMath::Clamp(Side, -GaitData.EyeMaxSideDegrees, GaitData.EyeMaxSideDegrees) * Alpha / Full;
	const float RiseTurn = FMath::Clamp(Rise, -GaitData.EyeMaxDownDegrees, GaitData.EyeMaxUpDegrees) * Alpha / Full;
	Both(TEXT("eyeLookLeft"), SideTurn);
	Both(TEXT("eyeLookRight"), -SideTurn);
	Both(TEXT("eyeLookUp"), RiseTurn);
	Both(TEXT("eyeLookDown"), -RiseTurn);
}

void FAedirProceduralAnimProxy::ApplyPointingFinger(FCSPose<FCompactPose>& CSPose, const FBoneContainer& Bones, int32 Slot) const
{
	const float Alpha = FMath::Clamp(GaitData.PointAlpha[Slot], 0.f, 1.f);
	const FVector Way = MeshToWorld.InverseTransformVectorNoScale(GaitData.ClutchFingersWorld[Slot]).GetSafeNormal();
	if (Alpha <= 0.01f || Way.IsNearlyZero())
	{
		return;
	}
	// The first finger straight out along the way pointed, each joint as far as a joint goes.
	const TCHAR* Side = Slot == 0 ? TEXT("_l") : TEXT("_r");
	const TCHAR* const Joints[] = { TEXT("index_01"), TEXT("index_02"), TEXT("index_03") };
	FCompactPoseBoneIndex Chain[3] = { FCompactPoseBoneIndex(INDEX_NONE), FCompactPoseBoneIndex(INDEX_NONE), FCompactPoseBoneIndex(INDEX_NONE) };
	FTransform Placed[3];
	for (int32 Joint = 0; Joint < 3; ++Joint)
	{
		Chain[Joint] = ResolveCompactBone(Bones, FName(FString(Joints[Joint]) + Side));
		if (!Chain[Joint].IsValid())
		{
			return;
		}
		Placed[Joint] = CSPose.GetComponentSpaceTransform(Chain[Joint]);
	}
	// Each carried on the one before it: they stand where they were put otherwise.
	const FTransform InBefore[2] = { Placed[1].GetRelativeTransform(Placed[0]), Placed[2].GetRelativeTransform(Placed[1]) };
	for (int32 Joint = 0; Joint < 3; ++Joint)
	{
		if (Joint > 0)
		{
			Placed[Joint] = InBefore[Joint - 1] * Placed[Joint - 1];
		}
		// The last joint has nothing after it and lies straight on from the one before.
		const FVector Now = Placed[Joint].GetRotation().RotateVector(InBefore[FMath::Min(Joint, 1)].GetLocation()).GetSafeNormal();
		if (!Now.IsNearlyZero())
		{
			FVector Axis;
			double Angle = 0.0;
			FQuat::FindBetweenNormals(Now, Way).ToAxisAndAngle(Axis, Angle);
			Placed[Joint].SetRotation((FQuat(Axis, FMath::Min(Angle, UE_DOUBLE_PI * 0.25) * Alpha) * Placed[Joint].GetRotation()).GetNormalized());
		}
		CSPose.SetComponentSpaceTransform(Chain[Joint], Placed[Joint]);
	}
}

void FAedirProceduralAnimProxy::AlignElbow(FCSPose<FCompactPose>& CSPose, const FBoneContainer& Bones, int32 Slot, float Weight, float FreeDegrees, bool bKeepHand) const
{
	// An elbow bends one way only: the upper arm is turned about its length until the forearm bends that way from it, and the
	// forearm and the hand with it. Solved for where the hand goes alone, the arm bent sideways off its own elbow.
	// With FreeDegrees it is let bend that far round either side and turned only by what is beyond; with bKeepHand the hand
	// keeps its turn (a weapon in it keeps its way) and only the forearm rolls under it.
	const FCompactPoseBoneIndex Humerus = ResolveCompactBone(Bones, Slot == 0 ? BoneNameSet.LeftHumerus : BoneNameSet.RightHumerus);
	const FCompactPoseBoneIndex Radius = ResolveCompactBone(Bones, Slot == 0 ? BoneNameSet.LeftRadius : BoneNameSet.RightRadius);
	const FCompactPoseBoneIndex Hand = ResolveCompactBone(Bones, Slot == 0 ? BoneNameSet.LeftHand : BoneNameSet.RightHand);
	if (Weight <= AedirReachAlphaThreshold || !Humerus.IsValid() || !Radius.IsValid() || !Hand.IsValid())
	{
		return;
	}
	FTransform Upper = CSPose.GetComponentSpaceTransform(Humerus);
	FTransform Lower = CSPose.GetComponentSpaceTransform(Radius);
	FTransform Palm = CSPose.GetComponentSpaceTransform(Hand);
	const FVector Along = (Lower.GetLocation() - Upper.GetLocation()).GetSafeNormal();
	const FVector Fore = (Palm.GetLocation() - Lower.GetLocation()).GetSafeNormal();
	const FVector Bend = FVector::VectorPlaneProject(Fore, Along);
	const FVector Own = FVector::VectorPlaneProject(Upper.GetRotation().GetAxisY() * (Slot == 0 ? 1.0 : -1.0), Along).GetSafeNormal();
	// Hardly bent, there is no side to it.
	const float Bent = FMath::SmoothStep(0.15f, 0.45f, static_cast<float>(Bend.Size()));
	if (Along.IsNearlyZero() || Fore.IsNearlyZero() || Own.IsNearlyZero() || Bent <= 0.f)
	{
		return;
	}
	const FVector Wanted = Bend.GetSafeNormal();
	const double Angle = FMath::Atan2(FVector::DotProduct(FVector::CrossProduct(Own, Wanted), Along), FVector::DotProduct(Own, Wanted));
	const double Free = FMath::DegreesToRadians(FMath::Clamp(static_cast<double>(FreeDegrees), 0.0, 179.0));
	const double Beyond = FMath::Sign(Angle) * FMath::Max(FMath::Abs(Angle) - Free, 0.0);
	const double Most = Free > 0.0 ? UE_DOUBLE_PI : UE_DOUBLE_HALF_PI;
	const double Limited = FMath::Clamp(Beyond, -Most, Most) * FMath::Clamp(Weight, 0.f, 1.f) * Bent;
	static IConsoleVariable* HingeLogVar = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitLog"));
	UE_CLOG(FreeDegrees > 0.f && !FMath::IsNearlyZero(Limited) && HingeLogVar && HingeLogVar->GetInt() != 0 && GFrameCounter % 6 == 0, LogAedir, Display, TEXT("[Hinge] %s elbow %.0f deg round from its fold, weight %.2f, bent %.2f: turned %.0f"),
		Slot == 0 ? TEXT("left") : TEXT("right"), FMath::RadiansToDegrees(Angle), Weight, Bent, FMath::RadiansToDegrees(Limited));
	if (FMath::IsNearlyZero(Limited))
	{
		return;
	}
	Upper.SetRotation((FQuat(Along, Limited) * Upper.GetRotation()).GetNormalized());
	const FQuat Roll(Fore, Limited);
	Lower.SetRotation((Roll * Lower.GetRotation()).GetNormalized());
	if (!bKeepHand)
	{
		Palm.SetRotation((Roll * Palm.GetRotation()).GetNormalized());
	}
	CSPose.SetComponentSpaceTransform(Humerus, Upper);
	CSPose.SetComponentSpaceTransform(Radius, Lower);
	CSPose.SetComponentSpaceTransform(Hand, Palm);
}

void FAedirProceduralAnimProxy::ApplyClutchHand(FCSPose<FCompactPose>& CSPose, FCSPose<FCompactPose>& RefCSPose, const FBoneContainer& Bones, int32 Slot) const
{
	const float Alpha = FMath::Clamp(GaitData.ClutchHandAlpha[Slot], 0.f, 1.f);
	if (Alpha <= 0.01f)
	{
		ClutchTwistKept[Slot] = 0.f;
		return;
	}
	const TCHAR* Side = Slot == 0 ? TEXT("_l") : TEXT("_r");
	const FCompactPoseBoneIndex Hand = ResolveCompactBone(Bones, Slot == 0 ? BoneNameSet.LeftHand : BoneNameSet.RightHand);
	const FCompactPoseBoneIndex Middle = ResolveCompactBone(Bones, FName(FString(TEXT("middle_01")) + Side));
	const FCompactPoseBoneIndex Index = ResolveCompactBone(Bones, FName(FString(TEXT("index_01")) + Side));
	const FCompactPoseBoneIndex Pinky = ResolveCompactBone(Bones, FName(FString(TEXT("pinky_01")) + Side));
	if (!Hand.IsValid() || !Middle.IsValid() || !Index.IsValid() || !Pinky.IsValid())
	{
		return;
	}
	// The hand's own frame, along the fingers and out of the palm, is read once from the rest pose, whose palms face down,
	// and carried on the hand's turn: reading the fingers of the pose itself would fix them where they are, so that they
	// stayed behind when the hand turned.
	const FVector RestAt = RefCSPose.GetComponentSpaceTransform(Hand).GetLocation();
	const FVector RestFingers = (RefCSPose.GetComponentSpaceTransform(Middle).GetLocation() - RestAt).GetSafeNormal();
	const FVector RestAcross = (RefCSPose.GetComponentSpaceTransform(Index).GetLocation() - RefCSPose.GetComponentSpaceTransform(Pinky).GetLocation()).GetSafeNormal();
	const float PalmSign = FVector::DotProduct(FVector::CrossProduct(RestFingers, RestAcross), -FVector::UpVector) >= 0.f ? 1.f : -1.f;
	const FVector RestPalm = (FVector::CrossProduct(RestFingers, RestAcross) * PalmSign).GetSafeNormal();
	const FVector WantFingers = MeshToWorld.InverseTransformVectorNoScale(GaitData.ClutchFingersWorld[Slot]).GetSafeNormal();
	const FVector WantPalm = MeshToWorld.InverseTransformVectorNoScale(GaitData.ClutchPalmWorld[Slot]).GetSafeNormal();
	if (RestFingers.IsNearlyZero() || RestPalm.IsNearlyZero() || WantFingers.IsNearlyZero() || WantPalm.IsNearlyZero())
	{
		return;
	}
	const FQuat FrameInHand = RefCSPose.GetComponentSpaceTransform(Hand).GetRotation().Inverse() * FRotationMatrix::MakeFromXZ(RestFingers, RestPalm).ToQuat();
	const FQuat Now = CSPose.GetComponentSpaceTransform(Hand).GetRotation() * FrameInHand;
	const FQuat Want = FRotationMatrix::MakeFromXZ(WantFingers, WantPalm).ToQuat();
	FQuat Turn = FQuat::Slerp(FQuat::Identity, (Want * Now.Inverse()).GetNormalized(), Alpha);
	// The wrist bends sideways no further than it does at rest: the fingers keep in line with the forearm in the palm's plane.
	const FCompactPoseBoneIndex Radius = ResolveCompactBone(Bones, Slot == 0 ? BoneNameSet.LeftRadius : BoneNameSet.RightRadius);
	const float SideKeep = FMath::Clamp(GaitData.ClutchWristSideShare, 0.f, 1.f);
	if (Radius.IsValid() && SideKeep < 1.f)
	{
		const auto SideAngle = [](const FVector& Fingers, const FVector& Palm, const FVector& Forearm)
		{
			const FVector Line = FVector::VectorPlaneProject(Forearm, Palm).GetSafeNormal();
			return Line.IsNearlyZero() ? 0.0 : FMath::Atan2(FVector::DotProduct(FVector::CrossProduct(Line, Fingers), Palm), FVector::DotProduct(Line, Fingers));
		};
		const double RestSide = SideAngle(RestFingers, RestPalm, (RestAt - RefCSPose.GetComponentSpaceTransform(Radius).GetLocation()).GetSafeNormal());
		const FQuat Turned = Turn * Now;
		const FVector TurnedPalm = Turned.GetAxisZ();
		const FVector Forearm = (CSPose.GetComponentSpaceTransform(Hand).GetLocation() - CSPose.GetComponentSpaceTransform(Radius).GetLocation()).GetSafeNormal();
		const double SideNow = SideAngle(Turned.GetAxisX(), TurnedPalm, Forearm);
		Turn = (FQuat(TurnedPalm, -(SideNow - RestSide) * (1.0 - SideKeep)) * Turn).GetNormalized();
	}
	// On the forearm the hand turns and bends only as far as a wrist and a forearm go. The turn keeps to the side it is on
	// and changes only so fast: near half a turn the shorter way flips from one side to the other, and the hand spun.
	if (Radius.IsValid())
	{
		const FTransform RadiusNow = CSPose.GetComponentSpaceTransform(Radius);
		const FVector Axis = (CSPose.GetComponentSpaceTransform(Hand).GetLocation() - RadiusNow.GetLocation()).GetSafeNormal();
		const FQuat RestInForearm = RefCSPose.GetComponentSpaceTransform(Radius).GetRotation().Inverse() * RefCSPose.GetComponentSpaceTransform(Hand).GetRotation();
		const FQuat RestNow = RadiusNow.GetRotation() * RestInForearm;
		const FQuat OnForearm = (Turn * CSPose.GetComponentSpaceTransform(Hand).GetRotation() * RestNow.Inverse()).GetNormalized();
		if (!Axis.IsNearlyZero())
		{
			FQuat Swing;
			FQuat Twist;
			OnForearm.ToSwingTwist(Axis, Swing, Twist);
			const double TwistWanted = FMath::RadiansToDegrees(FMath::UnwindRadians(2.0 * FMath::Atan2(FVector::DotProduct(FVector(Twist.X, Twist.Y, Twist.Z), Axis), Twist.W)));
			float& Kept = ClutchTwistKept[Slot];
			// The one of its equals a turn apart nearest to where it is.
			double Wanted = TwistWanted;
			while (Wanted - Kept > 180.0)
			{
				Wanted -= 360.0;
			}
			while (Wanted - Kept < -180.0)
			{
				Wanted += 360.0;
			}
			const float Most = FMath::Max(GaitData.ClutchWristTwistDegrees, 1.f);
			Kept = FMath::FInterpConstantTo(Kept, FMath::Clamp(static_cast<float>(Wanted), -Most, Most), PoseDeltaSeconds, GaitData.ClutchWristTwistSpeed);
			FVector BendAxis;
			double BendAngle = 0.0;
			Swing.GetNormalized().ToAxisAndAngle(BendAxis, BendAngle);
			BendAngle = FMath::UnwindRadians(BendAngle);
			BendAngle = FMath::Clamp(BendAngle, -FMath::DegreesToRadians(static_cast<double>(GaitData.ClutchWristBendDegrees)), FMath::DegreesToRadians(static_cast<double>(GaitData.ClutchWristBendDegrees)));
			const FQuat Limited = FQuat(BendAxis, BendAngle) * FQuat(Axis, FMath::DegreesToRadians(Kept)) * RestNow;
			FTransform HandLimited = CSPose.GetComponentSpaceTransform(Hand);
			HandLimited.SetRotation(FQuat::Slerp(HandLimited.GetRotation(), Limited, FMath::Min(Alpha * 2.f, 1.f)).GetNormalized());
			CSPose.SetComponentSpaceTransform(Hand, HandLimited);
			return;
		}
	}
	RotateBone(CSPose, Hand, Turn);
}

float FAedirProceduralAnimProxy::GetBreathWave() const
{
	return FMath::Sin(2.f * UE_PI * GaitData.BreathPhase) * GaitData.MotionAlpha;
}

void FAedirProceduralAnimProxy::ApplyBulk(FCompactPose& Pose, const FBoneContainer& Bones) const
{
	if (CVarAedirBodyBulk.GetValueOnAnyThread() == 0 || FMath::IsNearlyEqual(BulkScale, 1.f, 0.005f))
	{
		return;
	}
	// The bones run along their own X: thickening the trunk and limbs scales their other two axes. The parts hung on them,
	// the head, the hands and the feet, keep their own size; the shoulders, set out to the sides of the chest, sit wider.
	const FVector Thick(1.f, BulkScale, BulkScale);
	const FVector Kept(1.f, 1.f / BulkScale, 1.f / BulkScale);
	const auto Scale = [&Pose, &Bones](const TCHAR* Name, const FVector& By)
	{
		const int32 MeshIndex = Bones.GetPoseBoneIndexForBoneName(FName(Name));
		if (MeshIndex == INDEX_NONE)
		{
			return;
		}
		const FCompactPoseBoneIndex Index = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshIndex));
		if (Index != INDEX_NONE)
		{
			Pose[Index].SetScale3D(Pose[Index].GetScale3D() * By);
		}
	};
	Scale(TEXT("spine_01"), Thick);
	Scale(TEXT("neck_01"), Kept);
	for (const TCHAR* Side : { TEXT("_l"), TEXT("_r") })
	{
		Scale(*(FString(TEXT("thigh")) + Side), Thick);
		Scale(*(FString(TEXT("foot")) + Side), Kept);
		Scale(*(FString(TEXT("hand")) + Side), Kept);
	}
}

void FAedirProceduralAnimProxy::ApplyArm(FCSPose<FCompactPose>& CSPose, const FBoneContainer& Bones, const FName& ClavicleName, const FName& HumerusName, const FName& RadiusName, const FName& HandName, float ArmSwingDegrees, float ElbowDegrees, float ReachAlpha, float RestRollDegrees, float ClavicleRollDegrees) const
{
	// A blade carried at a run swings less and bends its elbow less, and its wrist turns the point down and forward.
	const int32 ArmSlot = ClavicleName == BoneNameSet.LeftClavicle ? 0 : 1;
	const float Run = RunArmSpreadFull > KINDA_SMALL_NUMBER ? FMath::Clamp(GaitData.ArmRunSpread / RunArmSpreadFull, 0.f, 1.f) : 0.f;
	const float Carried = GaitData.FistArmArmed[ArmSlot] ? Run * (1.f - FMath::Clamp(GaitData.FistArmAlpha[ArmSlot], 0.f, 1.f)) : 0.f;
	ArmSwingDegrees *= FMath::Lerp(1.f, CarriedBladeRunSwingShare, Carried);
	ElbowDegrees *= FMath::Lerp(1.f, CarriedBladeRunElbowShare, Carried);
	// The rest pose fades out as reach, swing or guard targets take the arm, and is off while dead.
	const float RestAlpha = FMath::Clamp(1.f - ReachAlpha, 0.f, 1.f) * GaitData.MotionAlpha;
	const float RestElbowDegrees = ElbowDegrees + ElbowRestBendDegrees * RestAlpha;

	// Positive pitch swings the hanging arm forward, so the same sign drives shoulder, elbow and wrist.
	const FCompactPoseBoneIndex Clavicle = ResolveCompactBone(Bones, ClavicleName);
	if (Clavicle.IsValid())
	{
		// A hand reaching across the body draws its shoulder blade forward round the chest: the left collarbone turns its
		// outer end forward with a positive yaw, the right one with a negative.
		const float ForwardYaw = GaitData.ClavicleForwardDegrees[ArmSlot] * (ArmSlot == 0 ? 1.f : -1.f);
		RotateBone(CSPose, Clavicle, ActorRotationToMesh(FRotator(ArmSwingDegrees * AedirClavicleFollowShare, ForwardYaw, ClavicleRollDegrees).Quaternion()));
	}

	const FCompactPoseBoneIndex Humerus = ResolveCompactBone(Bones, HumerusName);
	if (Humerus.IsValid())
	{
		// Off balance or running the arms come away from the body a little, never out to the sides like a scarecrow's.
		const float Spread = FMath::Min(3.f * GaitData.ArmBalanceSpread + GaitData.ArmRunSpread, AedirArmMaxSpreadShare);
		RotateBone(CSPose, Humerus, ActorRotationToMesh(FRotator(ArmSwingDegrees + ArmRestForwardDegrees * RestAlpha, 0.f, RestRollDegrees * RestAlpha * (1.f - Spread)).Quaternion()));
	}

	const FCompactPoseBoneIndex Radius = ResolveCompactBone(Bones, RadiusName);
	if (Radius.IsValid())
	{
		// The left arm hangs on the actor's -Y side, so in is towards +Y, a positive yaw.
		const float InwardSign = ClavicleName == BoneNameSet.LeftClavicle ? 1.f : -1.f;
		const float InwardDegrees = InwardSign * ElbowDegrees * AedirForearmInwardShare * FMath::Clamp(1.f - ReachAlpha, 0.f, 1.f);
		RotateBone(CSPose, Radius, ActorRotationToMesh(FRotator(RestElbowDegrees, InwardDegrees, 0.f).Quaternion()));
	}

	const FCompactPoseBoneIndex Hand = ResolveCompactBone(Bones, HandName);
	if (Hand.IsValid())
	{
		// Running, a free hand turns in towards the body at the wrist, as a runner's does.
		const float InwardSign = ClavicleName == BoneNameSet.LeftClavicle ? 1.f : -1.f;
		const float RunWristDegrees = InwardSign * AedirRunWristInwardDegrees * GaitData.ArmRunSpread * RestAlpha;
		RotateBone(CSPose, Hand, ActorRotationToMesh(FRotator(RestElbowDegrees * RestWristThumbwardShare - CarriedBladeRunWristDownDegrees * Carried, RunWristDegrees, 0.f).Quaternion()));
	}

	// The relaxed arm by its real shape: the elbow opened or closed to the bend asked for between upper arm and forearm, then
	// the whole arm turned at the shoulder so it hangs the way asked, swung by the walk like a pendulum from the shoulder.
	// Only the free hanging arm: never in the fight stance or while the arm holds or reaches for anything (those poses are
	// the stance's and the reach's own).
	const float Taken = FMath::Max(FMath::Max(GaitData.StanceAlpha, GaitData.FistArmAlpha[ArmSlot]), FMath::Max(GaitData.FistArmGripAlpha, ArmSlot == 0 ? GaitData.FistAlphaLeft : GaitData.FistAlphaRight));
	const float ShapeAlpha = RestAlpha * (1.f - FMath::SmoothStep(0.f, 0.2f, FMath::Max(Taken, ReachAlpha)));
	if (bRestArmByShape && ShapeAlpha > KINDA_SMALL_NUMBER && Humerus.IsValid() && Radius.IsValid() && Hand.IsValid())
	{
		const FVector S = CSPose.GetComponentSpaceTransform(Humerus).GetLocation();
		const FVector E = CSPose.GetComponentSpaceTransform(Radius).GetLocation();
		const FVector W = CSPose.GetComponentSpaceTransform(Hand).GetLocation();
		const FVector Upper = S - E;
		const FVector Fore = W - E;
		const FVector Hinge = FVector::CrossProduct(Upper, Fore).GetSafeNormal();
		if (!Hinge.IsNearlyZero() && Upper.SizeSquared() > 1.0 && Fore.SizeSquared() > 1.0)
		{
			const float Bend = 180.f - FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FVector::DotProduct(Upper.GetSafeNormal(), Fore.GetSafeNormal())), -1.f, 1.f)));
			// The walk's and the run's own bend comes on top, and the forearm trails the swing forward.
			const float Want = RestElbowShapeDegrees + ElbowDegrees + RestForearmTrailShare * FMath::Max(ArmSwingDegrees, 0.f);
			// Turning the forearm about the hinge by a positive angle opens the elbow.
			RotateBoneCarrying(CSPose, Radius, { Hand }, FQuat(Hinge, FMath::DegreesToRadians((Bend - Want) * ShapeAlpha)));
		}
		// Then the whole arm is turned out from the trunk at the shoulder, about the body's forward line.
		const FVector Out = ActorToMesh.RotateVector(ArmSlot == 0 ? -FVector::RightVector : FVector::RightVector);
		const FVector Down = ActorToMesh.RotateVector(-FVector::UpVector);
		const FVector Abduct = FVector::CrossProduct(Down, Out).GetSafeNormal();
		if (!Abduct.IsNearlyZero())
		{
			RotateBoneCarrying(CSPose, Humerus, { Radius, Hand }, FQuat(Abduct, FMath::DegreesToRadians(RestArmOutDegrees * ShapeAlpha)));
		}
		// Running, the upper arm turns outward about its own length: the bent forearm and hand swing past outside the hip.
		const FVector TwistAxis = (CSPose.GetComponentSpaceTransform(Radius).GetLocation() - CSPose.GetComponentSpaceTransform(Humerus).GetLocation()).GetSafeNormal();
		const FVector TwistFore = CSPose.GetComponentSpaceTransform(Hand).GetLocation() - CSPose.GetComponentSpaceTransform(Radius).GetLocation();
		const float OutwardSign = FVector::DotProduct(FVector::CrossProduct(TwistAxis, TwistFore), Out) >= 0.0 ? 1.f : -1.f;
		const float RunTwist = ArmSlot == 0 ? GaitData.RunArmTwistLeft : GaitData.RunArmTwistRight;
		if (!TwistAxis.IsNearlyZero() && RunTwist > KINDA_SMALL_NUMBER)
		{
			RotateBoneCarrying(CSPose, Humerus, { Radius, Hand }, FQuat(TwistAxis, OutwardSign * FMath::DegreesToRadians(RunTwist * ShapeAlpha)));
		}
	}

	// The carried blade's hand is steadied against the trunk's bob and turn: the upper arm turns it part way back towards
	// where it has been of late.
	if (Humerus.IsValid() && Radius.IsValid() && Hand.IsValid())
	{
		const FVector Shoulder = CSPose.GetComponentSpaceTransform(Humerus).GetLocation();
		const FVector HandNow = CSPose.GetComponentSpaceTransform(Hand).GetLocation();
		const float Follow = 1.f - FMath::Exp(-PoseDeltaSeconds / FMath::Max(CarriedBladeRunSteadySeconds, 0.01f));
		FVector& Kept = CarriedHandKept[ArmSlot];
		Kept = bCarriedHandKept[ArmSlot] ? FMath::Lerp(Kept, HandNow, Follow) : HandNow;
		bCarriedHandKept[ArmSlot] = true;
		const float Steady = CarriedBladeRunSteadyShare * Carried;
		if (Steady > KINDA_SMALL_NUMBER)
		{
			const FVector Want = FMath::Lerp(HandNow, Kept, Steady);
			RotateBoneCarrying(CSPose, Humerus, { Radius, Hand }, FQuat::FindBetweenVectors(HandNow - Shoulder, Want - Shoulder));
		}
	}
}

void FAedirProceduralAnimProxy::ApplyArmReach(FCSPose<FCompactPose>& CSPose, const FBoneContainer& Bones, const FName& HumerusName, const FName& RadiusName, const FName& HandName, const FVector& HandWorld, float ReachAlpha, const FVector& OutwardMesh, const FVector& DownMesh, const FVector& ForwardMesh, const FVector& ElbowHint, float ElbowHintAlpha, int32 PoleSlot) const
{
	if (ReachAlpha <= AedirReachAlphaThreshold)
	{
		return;
	}

	const FCompactPoseBoneIndex Humerus = ResolveCompactBone(Bones, HumerusName);
	const FCompactPoseBoneIndex Radius = ResolveCompactBone(Bones, RadiusName);
	const FCompactPoseBoneIndex Hand = ResolveCompactBone(Bones, HandName);
	if (!Humerus.IsValid() || !Radius.IsValid() || !Hand.IsValid())
	{
		return;
	}

	const FTransform HumerusTransform = CSPose.GetComponentSpaceTransform(Humerus);
	const FTransform RadiusTransform = CSPose.GetComponentSpaceTransform(Radius);
	const FTransform HandTransform = CSPose.GetComponentSpaceTransform(Hand);

	const FVector RootPosition = HumerusTransform.GetLocation();
	const FVector JointPosition = RadiusTransform.GetLocation();
	const FVector EndPosition = HandTransform.GetLocation();

	const FVector Effector = MeshToWorld.InverseTransformPosition(HandWorld);
	// Elbow pole outward from the body and slightly down so the elbow stays out of the torso.
	// A hand pulled out to the side takes the elbow back with it, like a hook or a drawn bow.
	const float Sideways = FMath::Clamp(static_cast<float>(FVector::DotProduct((Effector - RootPosition).GetSafeNormal(), OutwardMesh)), 0.f, 1.f);
	// A hand held in front of the body (the guard) keeps its elbow close to the ribs, pointing down; the further out the hand
	// goes, the further out the elbow is allowed.
	const float ElbowOutShare = FMath::Lerp(AedirElbowGuardOutShare, 1.f, FMath::Clamp(Sideways * AedirElbowOutGain, 0.f, 1.f));
	const float ElbowDropShare = FMath::Lerp(AedirElbowGuardDropShare, 1.f, FMath::Clamp(Sideways * AedirElbowOutGain, 0.f, 1.f));
	const FVector LowJointTarget = Effector + OutwardMesh * (AedirElbowOutwardDistance * ElbowOutShare) + DownMesh * (AedirElbowDropDistance * ElbowDropShare) - ForwardMesh * (AedirElbowBackDistance * Sideways);
	// Over the shoulder a pole below the hand would lie on the line of the arm and flip the elbow, so the raised elbow has its own.
	const float RaisedShare = FMath::SmoothStep(0.f, 1.f, static_cast<float>(-FVector::DotProduct(Effector - RootPosition, DownMesh)) / AedirElbowRaiseRangeCm);
	const FVector RaisedJointTarget = (RootPosition + Effector) * 0.5 + OutwardMesh * AedirElbowRaisedOutCm + ForwardMesh * AedirElbowRaisedForwardCm;
	// In a weapon stance the pose says where the elbow goes.
	const FVector HintJointTarget = (RootPosition + Effector) * 0.5 + ActorToMesh.RotateVector(ElbowHint) * AedirElbowHintDistanceCm;
	FVector JointTarget = FMath::Lerp(FMath::Lerp(LowJointTarget, RaisedJointTarget, RaisedShare), HintJointTarget, FMath::Clamp(ElbowHintAlpha, 0.f, 1.f));
	// An elbow never stands up over the line from shoulder to hand unless the hand itself is up over the head, and never
	// folds in across the chest with it: that is an arm bent the wrong way. Whatever the hints ask, the side of the line the
	// elbow goes to is kept down and out.
	if (CVarAedirElbowGuard.GetValueOnAnyThread() != 0)
	{
		const FVector Line = (Effector - RootPosition).GetSafeNormal();
		const FVector Mid = (RootPosition + Effector) * 0.5;
		FVector Pole = FVector::VectorPlaneProject(JointTarget - Mid, Line);
		const FVector UpOff = FVector::VectorPlaneProject(-DownMesh, Line).GetSafeNormal();
		const FVector OutOff = FVector::VectorPlaneProject(OutwardMesh, Line).GetSafeNormal();
		const double PoleSize = FMath::Max(Pole.Size(), static_cast<double>(AedirElbowGuardMinPoleCm));
		// How far above the shoulder the hand is: up there the elbow may rise, out to the side.
		const float HandHigh = FMath::SmoothStep(AedirElbowUpAllowedFromCm, AedirElbowUpAllowedFullCm, static_cast<float>(-FVector::DotProduct(Effector - RootPosition, DownMesh)));
		const double Up = FVector::DotProduct(Pole, UpOff);
		const double AllowedUp = PoleSize * AedirElbowMaxUpShare * HandHigh;
		if (!UpOff.IsNearlyZero() && Up > AllowedUp)
		{
			Pole -= UpOff * (Up - AllowedUp);
		}
		if (!OutOff.IsNearlyZero() && FVector::DotProduct(Pole, OutOff) < -PoleSize * AedirElbowMaxInShare)
		{
			Pole -= OutOff * (FVector::DotProduct(Pole, OutOff) + PoleSize * AedirElbowMaxInShare);
		}
		if (Pole.Size() < AedirElbowGuardMinPoleCm)
		{
			// Nothing left to go by: down, a little out.
			Pole = (-UpOff * 0.8 + OutOff * 0.6).GetSafeNormal() * AedirElbowGuardMinPoleCm;
		}
		JointTarget = Mid + Pole.GetSafeNormal() * PoleSize;
	}
	// The way the elbow is led turns round the arm only so fast: near the line from shoulder to hand the way worked out
	// above can swap sides from one frame to the next, and the elbow would jump over and back.
	if (PoleSlot >= 0 && PoleSlot < 2)
	{
		const FVector Line = (Effector - RootPosition).GetSafeNormal();
		const FVector Mid = (RootPosition + Effector) * 0.5;
		const FVector Pole = FVector::VectorPlaneProject(JointTarget - Mid, Line);
		const FVector Was = FVector::VectorPlaneProject(ReachPole[PoleSlot], Line).GetSafeNormal();
		FVector Way = Pole.GetSafeNormal();
		if (ReachAlpha <= KINDA_SMALL_NUMBER || Way.IsNearlyZero())
		{
			ReachPole[PoleSlot] = FVector::ZeroVector;
		}
		else
		{
			// Only an arm held to a hurt place is held back so; a swing's or a reach's elbow goes where it is led.
			if (!Was.IsNearlyZero() && GaitData.ClutchHandAlpha[PoleSlot] > 0.01f)
			{
				const double Angle = FMath::Acos(FMath::Clamp(FVector::DotProduct(Was, Way), -1.0, 1.0));
				const double Most = FMath::DegreesToRadians(static_cast<double>(GaitData.ElbowPoleTurnSpeed) * PoseDeltaSeconds);
				if (Angle > Most && Angle > KINDA_SMALL_NUMBER)
				{
					// Round the near way; straight across, round the bottom.
					FVector Axis = FVector::CrossProduct(Was, Way).GetSafeNormal();
					if (Axis.IsNearlyZero())
					{
						Axis = FVector::DotProduct(FVector::CrossProduct(Was, DownMesh), Line) >= 0.0 ? Line : -Line;
					}
					Way = FQuat(Axis, Most).RotateVector(Was).GetSafeNormal();
				}
			}
			ReachPole[PoleSlot] = Way;
			JointTarget = Mid + Way * FMath::Max(Pole.Size(), static_cast<double>(AedirElbowGuardMinPoleCm));
		}
	}

	// Part of the way there, the hand is put part of the way there and the arm solved through it, so it keeps its length: the
	// solved arm and the one it came from mixed bone by bone draw the elbow and the wrist each along a straight line between
	// the two, the forearm comes up short between them and the hand stands off the end of it, as if broken at the wrist.
	const float Alpha = FMath::Clamp(ReachAlpha, 0.f, 1.f);
	const FVector PartEffector = FMath::Lerp(EndPosition, Effector, static_cast<double>(Alpha));
	const FVector PartJointTarget = FMath::Lerp(JointPosition, JointTarget, static_cast<double>(Alpha));
	FVector SolvedJointPosition;
	FVector SolvedEndPosition;
	AnimationCore::SolveTwoBoneIK(RootPosition, JointPosition, EndPosition, PartJointTarget, PartEffector, SolvedJointPosition, SolvedEndPosition, false, 1.0, 1.0);

	const FQuat HumerusDelta = SafeDeltaRotation(JointPosition - RootPosition, SolvedJointPosition - RootPosition);
	const FQuat RadiusDelta = SafeDeltaRotation(HumerusDelta.RotateVector(EndPosition - JointPosition), SolvedEndPosition - SolvedJointPosition);

	FTransform SolvedHumerus = HumerusTransform;
	SolvedHumerus.SetRotation(HumerusDelta * HumerusTransform.GetRotation());

	FTransform SolvedRadius = RadiusTransform;
	SolvedRadius.SetTranslation(SolvedJointPosition);
	SolvedRadius.SetRotation(RadiusDelta * HumerusDelta * RadiusTransform.GetRotation());

	FTransform SolvedHand = HandTransform;
	SolvedHand.SetTranslation(SolvedEndPosition);
	SolvedHand.SetRotation(RadiusDelta * HumerusDelta * HandTransform.GetRotation());

	CSPose.SetComponentSpaceTransform(Humerus, SolvedHumerus);
	CSPose.SetComponentSpaceTransform(Radius, SolvedRadius);
	CSPose.SetComponentSpaceTransform(Hand, SolvedHand);
}

void FAedirProceduralAnimProxy::ApplyFingers(FCSPose<FCompactPose>& CSPose, const FBoneContainer& Bones, const TArray<FName>& FingerBoneNames, float FistAlpha, float CurlSign, float PointAlpha) const
{
	const float Alpha = FMath::Clamp(FistAlpha, 0.f, 1.f);
	if (Alpha <= AedirFistAlphaThreshold || FingerBoneNames.IsEmpty() || FistCurlAxis.IsNearlyZero())
	{
		return;
	}

	const FVector CurlAxis = FistCurlAxis.GetSafeNormal();
	// Bones are listed base to tip per finger, so each joint is curled after its parent joint.
	for (int32 BoneIndex = 0; BoneIndex < FingerBoneNames.Num(); ++BoneIndex)
	{
		const FCompactPoseBoneIndex Bone = ResolveCompactBone(Bones, FingerBoneNames[BoneIndex]);
		if (!Bone.IsValid())
		{
			continue;
		}

		const int32 Finger = FMath::Min(BoneIndex / AedirFingerJointCount, AedirFingerCount - 1);
		const int32 Joint = BoneIndex % AedirFingerJointCount;
		const FQuat LocalCurl(CurlAxis, FMath::DegreesToRadians(AedirFistCurlDegrees[Finger][Joint] * Alpha * CurlSign * (Finger == AedirPointingFinger ? 1.f - FMath::Clamp(PointAlpha, 0.f, 1.f) : 1.f)));

		// Post-multiplying applies the curl in the bone's own frame on top of its component space rotation.
		FTransform BoneTransform = CSPose.GetComponentSpaceTransform(Bone);
		BoneTransform.SetRotation(BoneTransform.GetRotation() * LocalCurl);
		CSPose.SetComponentSpaceTransform(Bone, BoneTransform);
	}
}

void FAedirProceduralAnimProxy::ApplyHandAim(FCSPose<FCompactPose>& CSPose, FCSPose<FCompactPose>& RefCSPose, const FBoneContainer& Bones, const FName& RadiusName, const FName& HandName, const TCHAR* Suffix, const FVector& DirectionWorld, float Alpha, float FrontShare, float MinBladeDegrees, float HangDegrees) const
{
	const int32 HandSlot = HandName == BoneNameSet.LeftHand ? 0 : 1;
	if (Alpha <= AedirReachAlphaThreshold)
	{
		bLastHandValid[HandSlot] = false;
		return;
	}

	const FCompactPoseBoneIndex Radius = ResolveCompactBone(Bones, RadiusName);
	const FCompactPoseBoneIndex Hand = ResolveCompactBone(Bones, HandName);
	const FCompactPoseBoneIndex Index = ResolveCompactBone(Bones, FName(*FString::Printf(TEXT("index_01%s"), Suffix)));
	const FCompactPoseBoneIndex Pinky = ResolveCompactBone(Bones, FName(*FString::Printf(TEXT("pinky_01%s"), Suffix)));
	const FCompactPoseBoneIndex Middle = ResolveCompactBone(Bones, FName(*FString::Printf(TEXT("middle_01%s"), Suffix)));
	if (!Radius.IsValid() || !Hand.IsValid() || !Index.IsValid() || !Pinky.IsValid() || !Middle.IsValid())
	{
		return;
	}

	const FTransform RefHand = RefCSPose.GetComponentSpaceTransform(Hand);
	const FQuat RefHandInverse = RefHand.GetRotation().Inverse();
	const FVector RefKnuckles = RefCSPose.GetComponentSpaceTransform(Index).GetLocation() - RefCSPose.GetComponentSpaceTransform(Pinky).GetLocation();
	const FVector RefToMiddle = RefCSPose.GetComponentSpaceTransform(Middle).GetLocation() - RefHand.GetLocation();
	const FQuat ClosedHandInverse = FRotationMatrix::MakeFromXY(RefHandInverse.RotateVector(RefKnuckles), RefHandInverse.RotateVector(RefToMiddle)).ToQuat().Inverse();

	FTransform HandTransform = CSPose.GetComponentSpaceTransform(Hand);
	const FVector Forearm = (HandTransform.GetLocation() - CSPose.GetComponentSpaceTransform(Radius).GetLocation()).GetSafeNormal();
	FVector Blade = MeshToWorld.InverseTransformVectorNoScale(DirectionWorld).GetSafeNormal();

	// A weapon that is only carried hangs the way it is carried, down and a little forward of the hand, however the elbow
	// is bent to hold it.
	(void)FrontShare;
	(void)HangDegrees;

	// The handle crosses the palm: the wrist bends only so far, and a blade pointing along the forearm stops short of its line.
	const double Along = FVector::DotProduct(Blade, Forearm);
	// The wrist's reach, tunable to see what the stance needs of it.
	MinBladeDegrees *= CVarAedirWristMinScale.GetValueOnAnyThread();
	const float WristMaxBlade = CVarAedirWristMaxBlade.GetValueOnAnyThread();
	{
		const float WantedDegrees = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FVector::DotProduct(Blade, Forearm)), -1.f, 1.f)));
		DevWristWanted[HandSlot] = WantedDegrees;
		DevWristClamped[HandSlot] = WantedDegrees < MinBladeDegrees ? -1 : (WantedDegrees > WristMaxBlade ? 1 : 0);
	}
	const double LimitCos = FMath::Cos(FMath::DegreesToRadians(MinBladeDegrees));
	if (FMath::Abs(Along) > LimitCos)
	{
		// Close to that line the front of the body decides the side, or the hand would turn over as the blade crosses it.
		const double Depth = (FMath::Abs(Along) - LimitCos) / (1.0 - LimitCos);
		FVector Across = FVector::VectorPlaneProject(Blade, Forearm) + FVector::VectorPlaneProject(ActorToMesh.RotateVector(FVector::ForwardVector), Forearm) * Depth;
		if (Across.IsNearlyZero(0.01))
		{
			Across = FVector::VectorPlaneProject(ActorToMesh.RotateVector(FVector::UpVector), Forearm);
		}
		Blade = Forearm * (Along > 0.0 ? LimitCos : -LimitCos) + Across.GetSafeNormal() * FMath::Sin(FMath::DegreesToRadians(MinBladeDegrees));
	}
	// Nor does it bend back far enough to point the blade behind the forearm: past this the blade follows the arm round.
	const double BackCos = FMath::Cos(FMath::DegreesToRadians(WristMaxBlade));
	if (FVector::DotProduct(Blade, Forearm) < BackCos)
	{
		FVector Across = FVector::VectorPlaneProject(Blade, Forearm);
		if (Across.IsNearlyZero(0.01))
		{
			Across = FVector::VectorPlaneProject(ActorToMesh.RotateVector(FVector::UpVector), Forearm);
		}
		Blade = Forearm * BackCos + Across.GetSafeNormal() * FMath::Sin(FMath::DegreesToRadians(WristMaxBlade));
	}

	DevBladeWorld[2][HandSlot] = MeshToWorld.TransformVectorNoScale(Blade);
	// The blade runs across the knuckles and the fingers run on from the forearm, so a change of direction comes from the arm.
	FQuat HandRotation = FRotationMatrix::MakeFromXY(Blade, FVector::VectorPlaneProject(Forearm, Blade)).ToQuat() * ClosedHandInverse;
	if (bLastHandValid[HandSlot])
	{
		const float Turn = static_cast<float>(LastHandRotation[HandSlot].AngularDistance(HandRotation));
		const float MaxTurn = FMath::DegreesToRadians(AedirHandMaxTurnDegrees) * GetDeltaSeconds();
		if (Turn > MaxTurn && MaxTurn > 0.f)
		{
			HandRotation = FQuat::Slerp(LastHandRotation[HandSlot], HandRotation, MaxTurn / Turn).GetNormalized();
		}
	}
	LastHandRotation[HandSlot] = HandRotation;
	bLastHandValid[HandSlot] = true;
	HandTransform.SetRotation(FQuat::Slerp(HandTransform.GetRotation(), HandRotation, FMath::Clamp(Alpha, 0.f, 1.f)).GetNormalized());
	CSPose.SetComponentSpaceTransform(Hand, HandTransform);
}

void FAedirProceduralAnimProxy::ApplyGripOnBlade(FCSPose<FCompactPose>& CSPose, FCSPose<FCompactPose>& RefCSPose, const FBoneContainer& Bones) const
{
	const float Alpha = GaitData.FistArmGripAlpha;
	const FCompactPoseBoneIndex RightHand = ResolveCompactBone(Bones, BoneNameSet.RightHand);
	const FCompactPoseBoneIndex LeftHand = ResolveCompactBone(Bones, BoneNameSet.LeftHand);
	const FCompactPoseBoneIndex LeftHumerus = ResolveCompactBone(Bones, BoneNameSet.LeftHumerus);
	const FCompactPoseBoneIndex Middle = ResolveCompactBone(Bones, TEXT("middle_01_r"));
	const FCompactPoseBoneIndex First = ResolveCompactBone(Bones, TEXT("index_01_r"));
	const FCompactPoseBoneIndex Little = ResolveCompactBone(Bones, TEXT("pinky_01_r"));
	if (Alpha <= 0.f || !RightHand.IsValid() || !LeftHand.IsValid() || !LeftHumerus.IsValid() || !Middle.IsValid() || !First.IsValid() || !Little.IsValid())
	{
		bGripRollKnown = false;
		return;
	}
	// The blade as the right hand has it now: its grip, and the way it runs.
	const FTransform Right = CSPose.GetComponentSpaceTransform(RightHand);
	const FQuat RightRotation = Right.GetRotation();
	const FVector Blade = (RightRotation * GaitData.FistArmItemInHand[1]).GetAxisX();
	const FVector Grip = Right.TransformPosition(GaitData.FistArmItemPlace[1]);
	// The palm of the right hand faces this way, from the knuckles' places in the hand's own frame (built up from the
	// local pose, as the hand has just been turned).
	const auto InHand = [&CSPose, &RightHand](FCompactPoseBoneIndex Bone)
	{
		FTransform Place = CSPose.GetPose()[Bone];
		for (FCompactPoseBoneIndex Parent = CSPose.GetPose().GetParentBoneIndex(Bone); Parent.IsValid() && Parent != RightHand; Parent = CSPose.GetPose().GetParentBoneIndex(Parent))
		{
			Place = Place * CSPose.GetPose()[Parent];
		}
		return Place.GetLocation();
	};
	const FVector Palm = RightRotation.RotateVector(FVector::CrossProduct(InHand(Middle), InHand(First) - InHand(Little))).GetSafeNormal();
	// The left hand closes on the grip as the right hand's mirror: the palms facing each other across the grip, both thumbs on
	// towards the point, both wrists on the same side of it as the arms come from the body. It is the right hand mirrored in
	// the plane along the blade through the grip that the palm faces across, and moved a hand's width down the grip,
	// towards the pommel.
	const FVector Mirror = (Palm - Blade * FVector::DotProduct(Palm, Blade)).GetSafeNormal();
	if (Mirror.IsNearlyZero())
	{
		return;
	}
	const auto Reflect = [&Mirror](const FVector& V) { return V - Mirror * (2.0 * FVector::DotProduct(V, Mirror)); };
	const FVector Wrist = Grip + Reflect(Right.GetLocation() - Grip) - Blade * GaitData.FistArmGripGapCm;
	// The left hand's bones are the right's mirrored across the body: from the two hands at rest, how the left hand's own
	// frame lies in the right's mirrored one.
	const FVector Across = ActorToMesh.RotateVector(FVector::RightVector);
	const auto Sideways = [&Across](const FVector& V) { return V - Across * (2.0 * FVector::DotProduct(V, Across)); };
	const FQuat RightRest = RefCSPose.GetComponentSpaceTransform(RightHand).GetRotation();
	const FQuat LeftRest = RefCSPose.GetComponentSpaceTransform(LeftHand).GetRotation();
	const auto LeftAxis = [&](const FVector& Axis) { return Reflect(RightRotation.RotateVector(RightRest.Inverse().RotateVector(Sideways(LeftRest.RotateVector(Axis))))); };
	const FQuat LeftRotation = FMatrix(LeftAxis(FVector::XAxisVector), LeftAxis(FVector::YAxisVector), LeftAxis(FVector::ZAxisVector), FVector::ZeroVector).ToQuat().GetNormalized();
	const FCompactPoseBoneIndex LeftRadius = ResolveCompactBone(Bones, BoneNameSet.LeftRadius);
	const FCompactPoseBoneIndex RightHumerus = ResolveCompactBone(Bones, BoneNameSet.RightHumerus);
	const FCompactPoseBoneIndex RightRadius = ResolveCompactBone(Bones, BoneNameSet.RightRadius);
	const FCompactPoseBoneIndex Pelvis = ResolveCompactBone(Bones, TEXT("pelvis"));
	const FCompactPoseBoneIndex LeftMiddle = ResolveCompactBone(Bones, TEXT("middle_01_l"));
	const FCompactPoseBoneIndex LeftFirst = ResolveCompactBone(Bones, TEXT("index_01_l"));
	const FCompactPoseBoneIndex LeftLittle = ResolveCompactBone(Bones, TEXT("pinky_01_l"));
	if (!LeftRadius.IsValid() || !RightHumerus.IsValid() || !RightRadius.IsValid() || !Pelvis.IsValid() || !LeftMiddle.IsValid() || !LeftFirst.IsValid() || !LeftLittle.IsValid())
	{
		return;
	}
	// With its hand on the grip the second arm still has two ways to give: the elbow round the line from the shoulder to the
	// wrist, and the hand round the grip. Both are chosen together, for the arm a person would have there: the wrist bent
	// little, the forearm turned no further than it goes, the elbow and the forearm clear of the trunk, the head, the blade
	// and the first arm, and the elbow hanging down and out where nothing else asks it away. Each goes to its choice on a
	// spring, so neither ever jumps.
	const FVector Shoulder = CSPose.GetComponentSpaceTransform(LeftHumerus).GetLocation();
	const FVector OtherShoulder = CSPose.GetComponentSpaceTransform(RightHumerus).GetLocation();
	const FVector ChestMiddle = (Shoulder + OtherShoulder) * 0.5;
	const FVector TrunkDown = (CSPose.GetComponentSpaceTransform(Pelvis).GetLocation() - ChestMiddle).GetSafeNormal();
	const FVector TrunkOut = FVector::VectorPlaneProject(Shoulder - OtherShoulder, TrunkDown).GetSafeNormal();
	const FVector TrunkAhead = FVector::CrossProduct(TrunkOut, TrunkDown).GetSafeNormal();
	if (TrunkDown.IsNearlyZero() || TrunkOut.IsNearlyZero() || TrunkAhead.IsNearlyZero())
	{
		return;
	}
	// The body's own size, against the one the lengths are given for.
	const double Size = FMath::Max(FVector::Dist(Shoulder, OtherShoulder) / FMath::Max(static_cast<double>(GripShoulderWidthCm), 1.0), 0.1);
	const double UpperLength = FVector::Dist(Shoulder, CSPose.GetComponentSpaceTransform(LeftRadius).GetLocation());
	const double LowerLength = FVector::Dist(CSPose.GetComponentSpaceTransform(LeftRadius).GetLocation(), CSPose.GetComponentSpaceTransform(LeftHand).GetLocation());
	const FVector RightElbowAt = CSPose.GetComponentSpaceTransform(RightRadius).GetLocation();
	const FVector RightWristAt = Right.GetLocation();
	const auto InLeft = [&CSPose, &LeftHand](FCompactPoseBoneIndex Bone)
	{
		FTransform Place = CSPose.GetPose()[Bone];
		for (FCompactPoseBoneIndex Parent = CSPose.GetPose().GetParentBoneIndex(Bone); Parent.IsValid() && Parent != LeftHand; Parent = CSPose.GetPose().GetParentBoneIndex(Parent))
		{
			Place = Place * CSPose.GetPose()[Parent];
		}
		return Place.GetLocation();
	};
	// The hand's own line (from the wrist to the middle knuckle) and its palm's side, in its own frame.
	const FVector HandLine = InLeft(LeftMiddle).GetSafeNormal();
	const FVector HandPalm = FVector::CrossProduct(InLeft(LeftMiddle), InLeft(LeftFirst) - InLeft(LeftLittle)).GetSafeNormal();
	FVector Natural = (TrunkDown * GripElbowNaturalWay.Z + TrunkOut * GripElbowNaturalWay.Y + TrunkAhead * GripElbowNaturalWay.X).GetSafeNormal();
	double NaturalWeight = GripElbowNaturalWeight;
	if (bGripElbowFullRightAhead)
	{
		// Drawn round to the right in the fight stance, it goes over to facing ahead as the trunk turns that way.
		const FVector BodyAhead = ActorToMesh.RotateVector(FVector::ForwardVector);
		const float TrunkRound = FMath::RadiansToDegrees(static_cast<float>(FMath::Atan2(FVector::DotProduct(TrunkAhead, Across), FVector::DotProduct(TrunkAhead, BodyAhead))));
		const float RoundFrom = static_cast<float>(GripElbowFullRightTrunkDegreesMinMax.X);
		const float RoundShare = FMath::Clamp(GaitData.FistArmAlpha[1], 0.f, 1.f) * FMath::SmoothStep(RoundFrom, FMath::Max(static_cast<float>(GripElbowFullRightTrunkDegreesMinMax.Y), RoundFrom + 1.f), TrunkRound);
		const FVector FacingAhead = (BodyAhead * GripElbowFullRightWay.X - Across * GripElbowFullRightWay.Y + ActorToMesh.RotateVector(FVector::DownVector) * GripElbowFullRightWay.Z).GetSafeNormal();
		const FVector Between = FMath::Lerp(Natural, FacingAhead, static_cast<double>(RoundShare)).GetSafeNormal();
		Natural = Between.IsNearlyZero() ? Natural : Between;
		NaturalWeight = FMath::Lerp(static_cast<double>(GripElbowNaturalWeight), static_cast<double>(GripElbowFullRightWeight), static_cast<double>(RoundShare));
	}
	struct FSecondArm
	{
		FVector Wrist = FVector::ZeroVector;
		FVector Elbow = FVector::ZeroVector;
		FVector Axis = FVector::ZeroVector;
		FQuat Hand = FQuat::Identity;
		double Bend = 0.0;
		double Turn = 0.0;
		double Cost = 0.0;
	};
	const auto ToBlade = [](const FVector& Point, const FVector& From, const FVector& To) { return FMath::PointDistToSegment(Point, From, To); };
	const auto Past = [](double Value, double Free, double Unit) { const double Over = FMath::Max(Value - Free, 0.0) / FMath::Max(Unit, 0.01); return Over * Over; };
	// The arm with its elbow lying this way off the line to the wrist and its hand this far round the grip, and what it costs.
	const auto ArmFor = [&](const FVector& PoleWay, double RollDegrees)
	{
		FSecondArm Arm;
		const FQuat Round(Blade, FMath::DegreesToRadians(RollDegrees));
		Arm.Hand = (Round * LeftRotation).GetNormalized();
		Arm.Wrist = Grip + Round.RotateVector(Wrist - Grip);
		const FVector Reach = Arm.Wrist - Shoulder;
		const double Far = FMath::Max(Reach.Size(), 1.0);
		const double Whole = (UpperLength + LowerLength) * 0.995;
		const double Taken = FMath::Min(Far, Whole);
		Arm.Axis = Reach / Far;
		const double Cos = FMath::Clamp((UpperLength * UpperLength + Taken * Taken - LowerLength * LowerLength) / FMath::Max(2.0 * UpperLength * Taken, 0.01), -1.0, 1.0);
		const FVector Pole = FVector::VectorPlaneProject(PoleWay, Arm.Axis).GetSafeNormal();
		Arm.Elbow = Shoulder + Arm.Axis * (UpperLength * Cos) + Pole * (UpperLength * FMath::Sqrt(FMath::Max(1.0 - Cos * Cos, 0.0)));
		const FVector Along = (Arm.Elbow - Shoulder).GetSafeNormal();
		const FVector Fore = (Arm.Wrist - Arm.Elbow).GetSafeNormal();
		Arm.Bend = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Fore, Arm.Hand.RotateVector(HandLine)), -1.0, 1.0)));
		// The forearm's turn about itself, from the hand held thumb up with the elbow folded.
		const FVector Hinge = FVector::CrossProduct(Along, Fore);
		const FVector PalmSide = FVector::VectorPlaneProject(Arm.Hand.RotateVector(HandPalm), Fore).GetSafeNormal();
		Arm.Turn = Hinge.IsNearlyZero() || PalmSide.IsNearlyZero() ? 0.0 : FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(FVector::CrossProduct(Hinge.GetSafeNormal(), PalmSide), Fore), FVector::DotProduct(Hinge.GetSafeNormal(), PalmSide)));
		Arm.Cost = Past(Arm.Bend, GripBendFreeDegrees, 25.0) + Past(FMath::Abs(Arm.Turn), GripTurnFreeDegrees, 25.0) * FMath::Min(Hinge.Size() * 2.0, 1.0)
			+ Past(FMath::Abs(RollDegrees), GripRollFreeDegrees, 60.0) + Past(Far - Whole, 0.0, 3.0 * Size);
		const FVector ForeMiddle = FMath::Lerp(Arm.Elbow, Arm.Wrist, 0.4);
		const FVector ForeFar = FMath::Lerp(Arm.Elbow, Arm.Wrist, 0.75);
		// Clear of the trunk, an upright oval under the shoulders, and of the head.
		const FVector Head = ChestMiddle - TrunkDown * (24.0 * Size) + TrunkAhead * (4.0 * Size);
		const double Thick[3] = { 6.0, 5.0, 4.0 };
		const FVector Spots[3] = { Arm.Elbow, ForeMiddle, ForeFar };
		for (int32 Spot = 0; Spot < 3; ++Spot)
		{
			const FVector From = Spots[Spot] - ChestMiddle;
			const double Deep = (GripTrunkHalfDepthCm + Thick[Spot]) * Size;
			const double Wide = (GripTrunkHalfWidthCm + Thick[Spot]) * Size;
			const double Ahead = FVector::DotProduct(From, TrunkAhead) / Deep;
			const double Aside = FVector::DotProduct(From, TrunkOut) / Wide;
			const double Below = FMath::Clamp(1.0 + FVector::DotProduct(From, TrunkDown) / (12.0 * Size), 0.0, 1.0);
			Arm.Cost += Past((1.0 - FMath::Sqrt(Ahead * Ahead + Aside * Aside)) * Deep * Below, 0.0, 3.0 * Size);
			Arm.Cost += Past((12.0 + Thick[Spot]) * Size - FVector::Dist(Spots[Spot], Head), 0.0, 3.0 * Size);
		}
		// Clear of the blade beyond the hands, and of the first forearm.
		const FVector BladeFrom = Grip + Blade * (8.0 * Size);
		const FVector BladeTo = Grip + Blade * 95.0;
		const double Clear = GripArmClearCm * Size;
		for (const FVector& Spot : { Arm.Elbow, FMath::Lerp(Shoulder, Arm.Elbow, 0.6), ForeMiddle })
		{
			Arm.Cost += Past(Clear - ToBlade(Spot, BladeFrom, BladeTo), 0.0, 3.0 * Size);
		}
		for (const FVector& Spot : { Arm.Elbow, ForeMiddle, ForeFar })
		{
			Arm.Cost += Past(Clear - ToBlade(Spot, RightElbowAt, RightWristAt), 0.0, 3.0 * Size);
		}
		// The elbow where it hangs, and the upper arm not drawn in across the chest.
		const double Off = 1.0 - FVector::DotProduct(Pole, Natural);
		Arm.Cost += NaturalWeight * Off * Off + FMath::Max(-FVector::DotProduct(Along, TrunkOut), 0.0) * GripElbowInWeight;
		return Arm;
	};
	const auto ToTrunk = [&](const FVector& V) { return FVector(FVector::DotProduct(V, TrunkAhead), FVector::DotProduct(V, TrunkOut), FVector::DotProduct(V, TrunkDown)); };
	const auto FromTrunk = [&](const FVector& V) { return TrunkAhead * V.X + TrunkOut * V.Y + TrunkDown * V.Z; };
	const double RollMost = FMath::Clamp(static_cast<double>(GripRollMostDegrees), 0.0, 180.0);
	if (!bGripRollKnown)
	{
		GripPoleNow = ToTrunk(Natural);
		GripRollNow = 0.0;
		GripPoleSpeed = GripRollSpeed = 0.0;
	}
	// Turned about the line to the wrist from where the elbow is now.
	FVector PoleNow = FromTrunk(GripPoleNow);
	{
		const FVector Axis = ArmFor(PoleNow, GripRollNow).Axis;
		const FVector Flat = FVector::VectorPlaneProject(PoleNow, Axis);
		PoleNow = (Flat.Size() > 0.05 ? Flat : FVector::VectorPlaneProject(Natural + TrunkAhead * 0.1, Axis)).GetSafeNormal();
	}
	const auto CostAt = [&](double PoleDegrees, double RollDegrees)
	{
		// The elbow turns about the wrist's line for the hold being tried. A choice far from the present one must be clearly better, so between two near
		// alike the arm does not waver.
		const FVector Axis = (Grip + FQuat(Blade, FMath::DegreesToRadians(RollDegrees)).RotateVector(Wrist - Grip) - Shoulder).GetSafeNormal();
		const double Away = PoleDegrees / 90.0;
		const double RollAway = (RollDegrees - GripRollNow) / 90.0;
		return ArmFor(FQuat(Axis, FMath::DegreesToRadians(PoleDegrees)).RotateVector(PoleNow), RollDegrees).Cost + (bGripRollKnown ? GripKeepWeight * (Away * Away + RollAway * RollAway) : 0.0);
	};
	double BestPole = 0.0;
	double BestRoll = FMath::Clamp(GripRollNow, -RollMost, RollMost);
	double BestCost = CostAt(BestPole, BestRoll);
	for (double RollTry = -RollMost; RollTry <= RollMost + 0.1; RollTry += 20.0)
	{
		for (double PoleTry = -165.0; PoleTry <= 180.0; PoleTry += 15.0)
		{
			const double Cost = CostAt(PoleTry, RollTry);
			if (Cost < BestCost)
			{
				BestCost = Cost;
				BestPole = PoleTry;
				BestRoll = RollTry;
			}
		}
		if (RollMost < 1.0)
		{
			break;
		}
	}
	for (double Step = 10.0; Step > 0.2; Step *= 0.5)
	{
		for (int32 Again = 0; Again < 2; ++Again)
		{
			const double PoleTries[4] = { BestPole + Step, BestPole - Step, BestPole, BestPole };
			const double RollTries[4] = { BestRoll, BestRoll, FMath::Min(BestRoll + Step, RollMost), FMath::Max(BestRoll - Step, -RollMost) };
			for (int32 Try = 0; Try < 4; ++Try)
			{
				const double Cost = CostAt(PoleTries[Try], RollTries[Try]);
				if (Cost < BestCost)
				{
					BestCost = Cost;
					BestPole = PoleTries[Try];
					BestRoll = RollTries[Try];
				}
			}
		}
	}
	double PoleTurn = BestPole;
	if (bGripRollKnown)
	{
		// Critically damped, solved exactly over the frame, so it goes alike at any frame rate.
		const double Seconds = FMath::Clamp(static_cast<double>(PoseDeltaSeconds), 0.0, 0.25);
		const auto Spring = [Seconds](double Off, double& Speed, double Hz)
		{
			const double W = UE_DOUBLE_TWO_PI * FMath::Max(Hz, 0.1);
			const double Fade = FMath::Exp(-W * Seconds);
			const double B = Speed + W * Off;
			const double Left = (Off + B * Seconds) * Fade;
			Speed = (B - W * (Off + B * Seconds)) * Fade;
			return Left;
		};
		PoleTurn = BestPole + Spring(-BestPole, GripPoleSpeed, GripElbowHz);
		GripRollNow = BestRoll + Spring(GripRollNow - BestRoll, GripRollSpeed, GripRollHz);
	}
	else
	{
		GripRollNow = BestRoll;
	}
	bGripRollKnown = true;
	const FVector NewAxis = (Grip + FQuat(Blade, FMath::DegreesToRadians(GripRollNow)).RotateVector(Wrist - Grip) - Shoulder).GetSafeNormal();
	const FVector PoleWay = FVector::VectorPlaneProject(FQuat(NewAxis, FMath::DegreesToRadians(PoleTurn)).RotateVector(PoleNow), NewAxis).GetSafeNormal();
	GripPoleNow = ToTrunk(PoleWay);
	const FSecondArm Arm = ArmFor(PoleWay, GripRollNow);
	ApplyFistArm(CSPose, Bones, BoneNameSet.LeftHumerus, BoneNameSet.LeftRadius, BoneNameSet.LeftHand, MeshToWorld.TransformPosition(Arm.Wrist), MeshToWorld.TransformPosition(Arm.Elbow + PoleWay * 20.0), Alpha, 0.f, false, 0.f, FQuat::Identity, 0.f, Blade);
	const float Share = FMath::Clamp(Alpha, 0.f, 1.f);
	FTransform Upper = CSPose.GetComponentSpaceTransform(LeftHumerus);
	FTransform Lower = CSPose.GetComponentSpaceTransform(LeftRadius);
	FTransform Left = CSPose.GetComponentSpaceTransform(LeftHand);
	const FVector Along = (Lower.GetLocation() - Upper.GetLocation()).GetSafeNormal();
	const FVector Fore = (Left.GetLocation() - Lower.GetLocation()).GetSafeNormal();
	// The wrist bends to the hold only as far as a wrist goes, eased in short of it; past that the hand lies aslant on the grip.
	FQuat HandWanted = Arm.Hand;
	{
		const FVector Line = HandWanted.RotateVector(HandLine);
		const double Bend = FMath::Acos(FMath::Clamp(FVector::DotProduct(Line, Fore), -1.0, 1.0));
		const FVector Axis = FVector::CrossProduct(Line, Fore).GetSafeNormal();
		const double From = FMath::DegreesToRadians(FMath::Max(GripWristBendDegreesMinMax.X, 0.0));
		const double Most = FMath::Max(FMath::DegreesToRadians(GripWristBendDegreesMinMax.Y), From + 0.01);
		if (Bend > From && !Axis.IsNearlyZero())
		{
			const double Kept = From + (Most - From) * (1.0 - FMath::Exp(-(Bend - From) / (Most - From)));
			HandWanted = (FQuat(Axis, Bend - Kept) * HandWanted).GetNormalized();
		}
	}
	// The shoulder turns the upper arm about its length until the elbow folds its own way, and the forearm turns about itself
	// for the hand, no further than one goes, so the wrist is left only its bend: left to the wrist, the turn stood far past
	// its end, and the hand was held there and shook.
	{
		const FVector Fold = FVector::VectorPlaneProject(Fore, Along);
		const FVector Own = FVector::VectorPlaneProject(Upper.GetRotation().GetAxisY(), Along).GetSafeNormal();
		const double Folded = FMath::SmoothStep(0.15, 0.45, Fold.Size());
		if (!Own.IsNearlyZero() && Folded > 0.0)
		{
			const FVector Wanted = Fold.GetSafeNormal();
			const double Round = FMath::Atan2(FVector::DotProduct(FVector::CrossProduct(Own, Wanted), Along), FVector::DotProduct(Own, Wanted)) * Folded * Share;
			Upper.SetRotation((FQuat(Along, Round) * Upper.GetRotation()).GetNormalized());
			Lower.SetRotation((FQuat(Fore, Round) * Lower.GetRotation()).GetNormalized());
		}
		const FQuat RestOnForearm = RefCSPose.GetComponentSpaceTransform(LeftRadius).GetRotation().Inverse() * RefCSPose.GetComponentSpaceTransform(LeftHand).GetRotation();
		FQuat Swing;
		FQuat Twist;
		(HandWanted * (Lower.GetRotation() * RestOnForearm).Inverse()).GetNormalized().ToSwingTwist(Fore, Swing, Twist);
		double Turn = Twist.GetTwistAngle(Fore);
		// The same turn a whole one round either way: the one nearest the turn it has.
		if (bForearmTwistKnown[0])
		{
			Turn += UE_DOUBLE_TWO_PI * FMath::RoundToDouble((ForearmTwistWas[0] - Turn) / UE_DOUBLE_TWO_PI);
		}
		const double Most = FMath::DegreesToRadians(static_cast<double>(FMath::Max(GripForearmTurnMostDegrees, 1.f)));
		if (FMath::Abs(Turn) > UE_DOUBLE_PI + Most * 0.25)
		{
			Turn = FMath::UnwindRadians(Turn);
		}
		ForearmTwistWas[0] = Turn;
		bForearmTwistKnown[0] = true;
		const double From = Most * 0.75;
		const double Kept = FMath::Abs(Turn) <= From ? Turn : FMath::Sign(Turn) * (From + (Most - From) * (1.0 - FMath::Exp(-(FMath::Abs(Turn) - From) / (Most - From))));
		Lower.SetRotation((FQuat(Fore, Kept * Share) * Lower.GetRotation()).GetNormalized());
	}
	Left.SetRotation(FQuat::Slerp(Left.GetRotation(), HandWanted, Share).GetNormalized());
	CSPose.SetComponentSpaceTransform(LeftHumerus, Upper);
	CSPose.SetComponentSpaceTransform(LeftRadius, Lower);
	CSPose.SetComponentSpaceTransform(LeftHand, Left);
	static IConsoleVariable* GripLogVar = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.GripLog"));
	if (GripLogVar && GripLogVar->GetInt() != 0 && (GripLogVar->GetInt() > 1 || GFrameCounter % 6 == 0))
	{
		UE_LOG(LogAedir, Display, TEXT("[GripArm] round the grip %.0f (to %.0f), elbow to go %.0f, wrist bent %.0f, forearm turned %.0f (from its own %.0f), cost %.2f, elbow ahead %.1f out %.1f below %.1f"), GripRollNow, BestRoll, BestPole, Arm.Bend, Arm.Turn, FMath::RadiansToDegrees(ForearmTwistWas[0]), Arm.Cost,
			FVector::DotProduct(Arm.Elbow - ChestMiddle, TrunkAhead), FVector::DotProduct(Arm.Elbow - ChestMiddle, TrunkOut), FVector::DotProduct(Arm.Elbow - ChestMiddle, TrunkDown));
	}
}

void FAedirProceduralAnimProxy::ApplyFistArm(FCSPose<FCompactPose>& CSPose, const FBoneContainer& Bones, const FName& HumerusName, const FName& RadiusName, const FName& HandName, const FVector& FistWorld, const FVector& ElbowWorld, float Alpha, float TurnDegrees,
	bool bArmed, float BladeAhead, const FQuat& ItemInHand, float BladeBendDegrees, const FVector& RowMesh,
	float BladeAim, float WristUpDegrees, const FVector& BladeLeanMesh, const FVector& AimWayMesh) const
{
	const FCompactPoseBoneIndex Humerus = ResolveCompactBone(Bones, HumerusName);
	const FCompactPoseBoneIndex Radius = ResolveCompactBone(Bones, RadiusName);
	const FCompactPoseBoneIndex Hand = ResolveCompactBone(Bones, HandName);
	if (Alpha <= 0.f || !Humerus.IsValid() || !Radius.IsValid() || !Hand.IsValid())
	{
		return;
	}
	const FTransform HumerusTransform = CSPose.GetComponentSpaceTransform(Humerus);
	const FTransform RadiusTransform = CSPose.GetComponentSpaceTransform(Radius);
	const FTransform HandTransform = CSPose.GetComponentSpaceTransform(Hand);
	const FVector Shoulder = HumerusTransform.GetLocation();
	const FVector Elbow = RadiusTransform.GetLocation();
	const FVector Wrist = HandTransform.GetLocation();
	// Part of the way there the fist is put part of the way and the arm solved through it, so the forearm keeps its length
	// (mixed bone by bone with the arm it came from, it would come up short and the hand stand off its end).
	const float Share = FMath::Clamp(Alpha, 0.f, 1.f);
	FVector SolvedElbow;
	FVector SolvedWrist;
	AnimationCore::SolveTwoBoneIK(Shoulder, Elbow, Wrist, FMath::Lerp(Elbow, MeshToWorld.InverseTransformPosition(ElbowWorld), static_cast<double>(Share)),
		FMath::Lerp(Wrist, MeshToWorld.InverseTransformPosition(FistWorld), static_cast<double>(Share)), SolvedElbow, SolvedWrist, false, 1.0, 1.0);
	const FQuat HumerusDelta = SafeDeltaRotation(Elbow - Shoulder, SolvedElbow - Shoulder);
	const FQuat RadiusDelta = SafeDeltaRotation(HumerusDelta.RotateVector(Wrist - Elbow), SolvedWrist - SolvedElbow);
	FTransform SolvedHumerus = HumerusTransform;
	SolvedHumerus.SetRotation(HumerusDelta * HumerusTransform.GetRotation());
	FTransform SolvedRadius = RadiusTransform;
	SolvedRadius.SetTranslation(SolvedElbow);
	SolvedRadius.SetRotation(RadiusDelta * HumerusDelta * RadiusTransform.GetRotation());
	FQuat ArmRoll = FQuat::Identity;
	// Held up with a weapon, the shoulder turns the upper arm about its length until the elbow folds its own way, and the
	// forearm with it, here rather than after the hand is set: turned after, the forearm was rolled under a hand that kept
	// its turn, and the wrist was asked round far past its end.
	if (bArmed)
	{
		const FVector Along = (SolvedElbow - Shoulder).GetSafeNormal();
		const FVector Fore = (SolvedWrist - SolvedElbow).GetSafeNormal();
		const FVector Bend = FVector::VectorPlaneProject(Fore, Along);
		// The way the elbow folds, as the upper arm carries it: the side of its own axis the forearm lies to in the pose the
		// arm came in with, where that elbow is bent at all; the mirrored skeleton's sides otherwise.
		const bool bLeftArm = HandName.ToString().EndsWith(TEXT("_l"));
		const FVector CameAlong = (Elbow - Shoulder).GetSafeNormal();
		const FVector CameFold = FVector::VectorPlaneProject((Wrist - Elbow).GetSafeNormal(), CameAlong);
		const double CameSide = FVector::DotProduct(HumerusTransform.GetRotation().GetAxisY(), CameFold);
		const double FoldSide = CameFold.Size() > 0.15 && FMath::Abs(CameSide) > 0.05 ? FMath::Sign(CameSide) : (bLeftArm ? 1.0 : -1.0);
		const FVector Own = FVector::VectorPlaneProject(SolvedHumerus.GetRotation().GetAxisY() * FoldSide, Along).GetSafeNormal();
		static const IConsoleVariable* FoldLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.SwingLog"));
		const float Folded = FMath::SmoothStep(0.15f, 0.45f, static_cast<float>(Bend.Size()));
		// How far round from its own fold side the solved elbow bends, about the upper arm (degrees, for the log).
		const double SeenRound = Own.IsNearlyZero() || Bend.IsNearlyZero() ? 0.0 : FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(FVector::CrossProduct(Own, Bend.GetSafeNormal()), Along), FVector::DotProduct(Own, Bend.GetSafeNormal())));
		// Low, the elbow keeps close to its own fold (ArmedElbowFreeLowDegrees); raised, it is let lie as far round as the fists'.
		const float Rise = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(static_cast<float>(FVector::DotProduct(Along, ActorToMesh.RotateVector(FVector::UpVector))), -1.f, 1.f)));
		const float RiseShare = FMath::SmoothStep(static_cast<float>(ArmedElbowFreeRiseMinMax.X), FMath::Max(static_cast<float>(ArmedElbowFreeRiseMinMax.Y), static_cast<float>(ArmedElbowFreeRiseMinMax.X) + 1.f), Rise);
		const float FreeDegrees = FMath::Lerp(FMath::Min(ArmedElbowFreeLowDegrees, GaitData.FistArmElbowFreeDegrees), GaitData.FistArmElbowFreeDegrees, RiseShare);
		UE_CLOG(FoldLog && FoldLog->GetInt() != 0 && GFrameCounter % 30 == 0, LogAedir, Display, TEXT("[ElbowFold] %s folds to %+.0f of the upper arm's Y (came bent %.2f, side %.2f; the mirrored guess %+.0f); solved bent %.2f, %+.0f deg round from that side, folded %.2f; upper arm %+.0f deg over level, let lie %.0f round"),
			*HandName.ToString(), FoldSide, CameFold.Size(), CameSide, bLeftArm ? 1.0 : -1.0, Bend.Size(), SeenRound, Folded, Rise, FreeDegrees);
		if (!Along.IsNearlyZero() && !Fore.IsNearlyZero() && !Own.IsNearlyZero() && Folded > 0.f)
		{
			const FVector Wanted = Bend.GetSafeNormal();
			// Only as far as the elbow's fold is past where it is let lie either side, as the later turn of the elbow has it:
			// turned all the way round to it the upper arm was wrung about itself far past a shoulder's turn over the head.
			const double Round = FMath::Atan2(FVector::DotProduct(FVector::CrossProduct(Own, Wanted), Along), FVector::DotProduct(Own, Wanted));
			const double Free = FMath::DegreesToRadians(FMath::Clamp(static_cast<double>(FreeDegrees), 0.0, 179.0));
			const double Angle = FMath::Sign(Round) * FMath::Max(FMath::Abs(Round) - Free, 0.0) * Folded;
			SolvedHumerus.SetRotation((FQuat(Along, Angle) * SolvedHumerus.GetRotation()).GetNormalized());
			ArmRoll = FQuat(Fore, Angle);
			SolvedRadius.SetRotation((ArmRoll * SolvedRadius.GetRotation()).GetNormalized());
		}
	}
	FTransform SolvedHand = HandTransform;
	SolvedHand.SetTranslation(SolvedWrist);
	SolvedHand.SetRotation(ArmRoll * RadiusDelta * HumerusDelta * HandTransform.GetRotation());
	// The hand as it would be carried on the forearm with the wrist as the pose had it.
	const FQuat OnForearm = SolvedHand.GetRotation();
	// A fist keeps its wrist straight: the back of the hand runs on along the forearm, and the hand is turned about it so
	// the palm faces in, the row of knuckles from the little finger to the first leaning up and back (thumb side towards the face in the guard, on top in a straight blow).
	const FString Suffix = HandName.ToString().Right(2);
	const FCompactPoseBoneIndex Middle = ResolveCompactBone(Bones, FName(*(TEXT("middle_01") + Suffix)));
	const FCompactPoseBoneIndex First = ResolveCompactBone(Bones, FName(*(TEXT("index_01") + Suffix)));
	const FCompactPoseBoneIndex Little = ResolveCompactBone(Bones, FName(*(TEXT("pinky_01") + Suffix)));
	const FVector Forearm = (SolvedWrist - SolvedElbow).GetSafeNormal();
	if (Middle.IsValid() && First.IsValid() && Little.IsValid() && !Forearm.IsNearlyZero())
	{
		// The knuckles' places in the hand's own frame, put together from the local pose up through the bones of the palm:
		// asking for them in the component would keep those old places once the hand turns, and pull the skin out.
		const auto InHand = [&CSPose, &Hand](FCompactPoseBoneIndex Bone)
		{
			FTransform Place = CSPose.GetPose()[Bone];
			for (FCompactPoseBoneIndex Parent = CSPose.GetPose().GetParentBoneIndex(Bone); Parent.IsValid() && Parent != Hand; Parent = CSPose.GetPose().GetParentBoneIndex(Parent))
			{
				Place = Place * CSPose.GetPose()[Parent];
			}
			return Place.GetLocation();
		};
		const FVector BackOfHand = InHand(Middle);
		const FVector KnuckleRow = InHand(First) - InHand(Little);
		// A blade's knuckles, and so the blade, stand up (thumb on top) rather than lean back the more its point is to look
		// ahead, and the wrist bends it on forward from there; a hand closing on a grip lays them along it.
		const FVector Ahead = ActorToMesh.RotateVector(FVector::ForwardVector);
		FVector Lean = ActorToMesh.RotateVector(FVector::UpVector - FVector::ForwardVector).GetSafeNormal();
		if (bArmed)
		{
			Lean = FMath::Lerp(Lean, ActorToMesh.RotateVector(FVector::UpVector), FMath::Clamp(BladeAhead, 0.f, 1.f)).GetSafeNormal();
			// Turned up or down round the chest with the arm, so the hand is not turned about the forearm as it goes.
			if (!BladeLeanMesh.IsNearlyZero())
			{
				Lean = BladeLeanMesh.GetSafeNormal();
			}
		}
		if (!RowMesh.IsNearlyZero())
		{
			Lean = RowMesh.GetSafeNormal();
		}
		FVector RowWanted = FVector::VectorPlaneProject(Lean, Forearm);
		static IConsoleVariable* GripLogVar = IConsoleManager::Get().RegisterConsoleVariable(TEXT("aedir.GripLog"), 0, TEXT("Dev: log how a hand closing on a grip finds the way its knuckles lie."));
		if (GripLogVar->GetInt() != 0 && !RowMesh.IsNearlyZero() && GFrameCounter % 6 == 0)
		{
			UE_LOG(LogAedir, Display, TEXT("[GripLog] %s: the blade off the forearm %.2f, knuckles %s"), *HandName.ToString(), RowWanted.Size(), *RowWanted.GetSafeNormal().ToCompactString());
		}
		if (RowWanted.IsNearlyZero(0.01))
		{
			RowWanted = FVector::VectorPlaneProject(ActorToMesh.RotateVector(FVector::UpVector), Forearm);
		}
		const FQuat HandFrame = FRotationMatrix::MakeFromXY(BackOfHand, KnuckleRow).ToQuat();
		// Turned over about the forearm as the fists ask, drawn out to the side.
		const int32 FlatSlot = Suffix == TEXT("_l") ? 0 : 1;
		if (bArmed && BladeAim > 0.f && PoseDeltaSeconds > KINDA_SMALL_NUMBER && (GaitData.FistArmBladeFlat[FlatSlot] > 0.f || FMath::Abs(FlatRollNow[FlatSlot]) > 0.1))
		{
			// Cutting flat, the blade is laid into the plane of the cut by the forearm as much as by the wrist: the wrist alone
			// bends only so far, and what it was short of stood the point up over the plane near either end. Of the turns within
			// reach, the one that brings the point to its height, then nearest the way it goes, then the least turn.
			double BestRoll = 0.0;
			if (GaitData.FistArmBladeFlat[FlatSlot] > 0.f && !AimWayMesh.IsNearlyZero())
			{
				const FVector Upright = ActorToMesh.RotateVector(FVector::UpVector);
				const FVector Way = AimWayMesh.GetSafeNormal();
				const FVector Row = RowWanted.GetSafeNormal();
				const double Bend = FMath::DegreesToRadians(static_cast<double>(BladeBendDegrees));
				const double WayUp = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(FVector::DotProduct(Way, Upright), -1.0, 1.0)));
				const double Most = FMath::Clamp(static_cast<double>(GaitData.FistArmFlatRollMostDegrees), 0.0, 180.0);
				const auto CostOf = [&](double Roll)
				{
					const FVector Turned = FQuat(Forearm, FMath::DegreesToRadians(TurnDegrees + Roll)).RotateVector(Row);
					const FVector Blade = (FRotationMatrix::MakeFromXY(Forearm, Turned).ToQuat() * HandFrame.Inverse() * ItemInHand).GetAxisX();
					FVector Axis;
					double Angle = 0.0;
					FQuat::FindBetweenNormals(Blade, Way).ToAxisAndAngle(Axis, Angle);
					// As the hand will really lie, with the wrist's own bend up or down on top.
					const FQuat HandLaid = FQuat(Axis, FMath::Min(Angle, Bend)) * FRotationMatrix::MakeFromXY(Forearm, Turned).ToQuat() * HandFrame.Inverse();
					const FVector PalmWay = FVector::CrossProduct(HandLaid.RotateVector(BackOfHand), HandLaid.RotateVector(KnuckleRow)).GetSafeNormal();
					const FVector Laid = (FQuat(PalmWay, FMath::DegreesToRadians(static_cast<double>(WristUpDegrees))) * HandLaid * ItemInHand).GetAxisX();
					const double UpOff = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(FVector::DotProduct(Laid, Upright), -1.0, 1.0))) - WayUp;
					const double WayOff = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Laid, Way), -1.0, 1.0)));
					return FMath::Square(UpOff / 10.0) + FMath::Square(WayOff / 40.0) + 0.3 * FMath::Square(Roll / 60.0) + 0.3 * FMath::Square((Roll - FlatRollNow[FlatSlot]) / 60.0);
				};
				double BestCost = CostOf(0.0);
				const auto TryRoll = [&](double Roll)
				{
					Roll = FMath::Clamp(Roll, -Most, Most);
					const double Cost = CostOf(Roll);
					if (Cost < BestCost)
					{
						BestCost = Cost;
						BestRoll = Roll;
					}
				};
				for (double Roll = -Most; Roll <= Most + 0.1; Roll += 15.0)
				{
					TryRoll(Roll);
				}
				// Down to a hundredth of a degree: stopped at a whole one, the turn hopped from frame to frame and the wrist shook.
				for (double Finer = 7.5; Finer > 0.01; Finer *= 0.5)
				{
					const double BestSoFar = BestRoll;
					TryRoll(BestSoFar - Finer);
					TryRoll(BestSoFar + Finer);
				}
				BestRoll *= FMath::Clamp(static_cast<double>(GaitData.FistArmBladeFlat[FlatSlot]), 0.0, 1.0);
			}
			// Critically damped, solved exactly over the frame, so it goes alike at any frame rate.
			const double Seconds = FMath::Min(static_cast<double>(PoseDeltaSeconds), 0.25);
			const double W = UE_DOUBLE_TWO_PI * FMath::Max(static_cast<double>(GaitData.FistArmFlatRollHz), 0.5);
			const double Off = FlatRollNow[FlatSlot] - BestRoll;
			const double Fade = FMath::Exp(-W * Seconds);
			const double Gain = FlatRollSpeed[FlatSlot] + W * Off;
			FlatRollNow[FlatSlot] = BestRoll + (Off + Gain * Seconds) * Fade;
			FlatRollSpeed[FlatSlot] = (Gain - W * (Off + Gain * Seconds)) * Fade;
		}
		else
		{
			FlatRollNow[FlatSlot] = FlatRollSpeed[FlatSlot] = 0.0;
		}
		RowWanted = FQuat(Forearm, FMath::DegreesToRadians(TurnDegrees + FlatRollNow[FlatSlot])).RotateVector(RowWanted.GetSafeNormal());
		const FQuat WantedFrame = FRotationMatrix::MakeFromXY(Forearm, RowWanted).ToQuat();
		FQuat HandRotation = WantedFrame * HandFrame.Inverse();
		// The rest of the way ahead is the wrist's, bent no further than a wrist goes.
		if (bArmed && BladeAim > 0.f)
		{
			const FVector Blade = (HandRotation * ItemInHand).GetAxisX();
			const FVector AimWay = AimWayMesh.IsNearlyZero() ? (Ahead + ActorToMesh.RotateVector(FVector::UpVector) * GaitData.FistArmBladeUpShare).GetSafeNormal() : AimWayMesh.GetSafeNormal();
			const FQuat Bend = FQuat::FindBetweenNormals(Blade, AimWay);
			FVector Axis;
			float Angle = 0.f;
			Bend.ToAxisAndAngle(Axis, Angle);
			Angle = FMath::Min(Angle, FMath::DegreesToRadians(BladeBendDegrees)) * FMath::Clamp(BladeAim, 0.f, 1.f);
			if (!Axis.IsNearlyZero() && Angle > 0.f)
			{
				HandRotation = FQuat(Axis.GetSafeNormal(), Angle) * HandRotation;
			}
			// Held before a body turned aside, the wrist gives in or out as well, so the point is on the foe ahead and not
			// off to a side; it lets go of that as the blade is drawn round.
			const FVector Upright = ActorToMesh.RotateVector(FVector::UpVector);
			const FVector Pointing = FVector::VectorPlaneProject((HandRotation * ItemInHand).GetAxisX(), Upright);
			const FVector Wanted = FVector::VectorPlaneProject(AimWay, Upright);
			// Stood up near upright the point has no side to be off to: it is let go of evenly on the way there, never all in one
			// frame as the blade passes a height, which snapped the wrist round on the way up from the middle.
			const float LevelFrom = static_cast<float>(BladeSideLevelShareMinMax.X);
			const float Level = FMath::SmoothStep(LevelFrom, FMath::Max(static_cast<float>(BladeSideLevelShareMinMax.Y), LevelFrom + 0.01f), static_cast<float>(FMath::Min(Pointing.Size(), Wanted.Size())));
			if (Level > 0.f)
			{
				const double Most = FMath::DegreesToRadians(static_cast<double>(GaitData.FistArmBladeSideDegrees));
				const double Side = FMath::Atan2(FVector::DotProduct(FVector::CrossProduct(Pointing, Wanted), Upright), FVector::DotProduct(Pointing, Wanted));
				static IConsoleVariable* AimLogVar = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.GripLog"));
				UE_CLOG(AimLogVar && AimLogVar->GetInt() != 0 && GFrameCounter % 30 == 0, LogAedir, Display, TEXT("[GripLog] the point %.0f deg aside of where it aims, aimed %.2f, ahead %.2f, the weight %.2f"), FMath::RadiansToDegrees(Side), BladeAim, BladeAhead, Alpha);
				HandRotation = FQuat(Upright, FMath::Clamp(Side, -Most, Most) * Level * FMath::Clamp(BladeAim, 0.f, 1.f) * FMath::Clamp(BladeAhead, 0.f, 1.f)) * HandRotation;
			}
		}
		// Then the wrist bends in its own way, about the palm's normal, without turning the hand about the forearm: up
		// towards the thumb, the point going back over the forearm, down towards the little finger, on along it.
		if (bArmed && !FMath::IsNearlyZero(WristUpDegrees))
		{
			const FVector Back = HandRotation.RotateVector(BackOfHand).GetSafeNormal();
			const FVector Row = HandRotation.RotateVector(KnuckleRow).GetSafeNormal();
			const FVector PalmAxis = FVector::CrossProduct(Back, Row).GetSafeNormal();
			if (!PalmAxis.IsNearlyZero())
			{
				HandRotation = FQuat(PalmAxis, FMath::DegreesToRadians(WristUpDegrees)) * HandRotation;
			}
		}
		// A swung two-edged blade is turned about its own length so an edge goes first along the way its middle goes in this
		// pose: the middle's going is read off the pose before this turn (which leaves the blade's line where it is), so the
		// turn never chases what it did itself, and goes to the nearer face of the two, as far as the wrist turns it.
		const int32 Slot = Suffix == TEXT("_l") ? 0 : 1;
		const FVector Flat = GaitData.FistArmItemFlat[Slot];
		if (bArmed && !Flat.IsNearlyZero() && GaitData.FistArmEdgeLeadMaxDegrees > 0.f && PoseDeltaSeconds > KINDA_SMALL_NUMBER)
		{
			const FQuat ItemRotation = HandRotation * ItemInHand;
			const FVector Blade = ItemRotation.GetAxisX();
			const FVector BladeMiddle = SolvedHand.GetLocation() + HandRotation.RotateVector(GaitData.FistArmBladeMiddleInHand[Slot]);
			const FVector Going = bEdgeMiddleKnown[Slot] ? FVector::VectorPlaneProject((BladeMiddle - EdgeMiddleWas[Slot]) / PoseDeltaSeconds, Blade) : FVector::ZeroVector;
			EdgeMiddleWas[Slot] = BladeMiddle;
			bEdgeMiddleKnown[Slot] = true;
			const FVector2D Speeds = GaitData.FistArmEdgeLeadSpeedMinMax;
			const float Weight = FMath::SmoothStep(static_cast<float>(Speeds.X), static_cast<float>(FMath::Max(Speeds.Y, Speeds.X + 1.0)), static_cast<float>(Going.Size()));
			float Wanted = 0.f;
			const FVector FaceNow = FVector::VectorPlaneProject(ItemRotation.RotateVector(Flat), Blade).GetSafeNormal();
			const FVector FaceWanted = FVector::CrossProduct(Blade, Going).GetSafeNormal();
			const float Most = FMath::Clamp(GaitData.FistArmEdgeLeadMaxDegrees, 0.f, 180.f);
			// One edge only, an axe's bit: turned to lead along the way the middle goes, not whichever face is nearer.
			const FVector Bit = GaitData.FistArmItemBit[Slot];
			const FVector BitNow = Bit.IsNearlyZero() ? FVector::ZeroVector : FVector::VectorPlaneProject(ItemRotation.RotateVector(Bit), Blade).GetSafeNormal();
			const FVector GoingWay = Going.GetSafeNormal();
			if (Weight > 0.f && !BitNow.IsNearlyZero() && !GoingWay.IsNearlyZero())
			{
				const float BitOff = FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(FVector::DotProduct(FVector::CrossProduct(BitNow, GoingWay), Blade)), static_cast<float>(FVector::DotProduct(BitNow, GoingWay))));
				// Too far round from where it is turned now, the back leads: the nearer way round to that.
				const float Off = FMath::Abs(BitOff - EdgeRollNow[Slot]) <= GaitData.FistArmBitFirstMostDegrees ? BitOff : BitOff > 0.f ? BitOff - 180.f : BitOff + 180.f;
				Wanted = FMath::Clamp(Off, -Most, Most) * Weight;
			}
			else if (Weight > 0.f && !FaceNow.IsNearlyZero() && !FaceWanted.IsNearlyZero())
			{
				const float Off = FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(FVector::DotProduct(FVector::CrossProduct(FaceNow, FaceWanted), Blade)), static_cast<float>(FVector::DotProduct(FaceNow, FaceWanted))));
				// Either face will do: of the two, the one nearer the turn it has now, within what the wrist turns.
				const float Faces[3] = { Off, Off - 180.f, Off + 180.f };
				float Best = Off;
				for (const float Face : Faces)
				{
					if (FMath::Abs(Face) <= 180.f && FMath::Abs(Face - EdgeRollNow[Slot]) < FMath::Abs(Best - EdgeRollNow[Slot]))
					{
						Best = Face;
					}
				}
				Wanted = FMath::Clamp(Best, -Most, Most) * Weight;
			}
			const float Step = (Wanted - EdgeRollNow[Slot]) * (1.f - FMath::Exp(-FMath::Max(GaitData.FistArmEdgeLeadRate, 0.f) * PoseDeltaSeconds));
			const float MostStep = GaitData.FistArmEdgeLeadMaxDegreesPerSecond * PoseDeltaSeconds;
			EdgeRollNow[Slot] += FMath::Clamp(Step, -MostStep, MostStep);
			HandRotation = FQuat(Blade, FMath::DegreesToRadians(EdgeRollNow[Slot])) * HandRotation;
			static const IConsoleVariable* SwingLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.SwingLog"));
			UE_CLOG(SwingLog && SwingLog->GetInt() != 0 && Weight > 0.f, LogAedir, Display, TEXT("[EdgeLead] slot %d middle %.0f cm/s, wanted %.1f, turned %.1f, flat first after %.2f"), Slot, Going.Size(), Wanted, EdgeRollNow[Slot],
				FMath::Abs(static_cast<float>(FVector::DotProduct((HandRotation * ItemInHand).RotateVector(Flat), Going.GetSafeNormal()))));
		}
		else
		{
			bEdgeMiddleKnown[Slot] = false;
			EdgeRollNow[Slot] = 0.f;
		}
		// The blade's own way goes after the turn the hand asks for as a weight on a spring of its own, in the world so the body
		// turning under it is not felt as a pull: the faster the mouse, the harder it pulls, never harder than the arm can turn
		// the weapon. Caught fast in something, or let go, it is where the hand has it.
		if (bArmed && BladeSpringHz[Slot] > 0.f && !GaitData.FistArmCaught[Slot] && PoseDeltaSeconds > KINDA_SMALL_NUMBER)
		{
			const FQuat Wanted = (MeshToWorld.GetRotation() * HandRotation).GetNormalized();
			if (!bBladeTurnKnown[Slot])
			{
				BladeTurnNow[Slot] = Wanted;
				BladeSpin[Slot] = FVector::ZeroVector;
				bBladeTurnKnown[Slot] = true;
				BladeTipWas[Slot] = FVector::ZeroVector;
			}
			const FQuat TurnWas = BladeTurnNow[Slot];
			const float W = UE_TWO_PI * BladeSpringHz[Slot];
			// The whole frame in steps short enough to stay damped as asked at any frame rate (a stall's frame taken as 0.1 s).
			const float Seconds = FMath::Min(PoseDeltaSeconds, 0.1f);
			const int32 Steps = FMath::Clamp(FMath::CeilToInt(Seconds * W / 0.2f), 1, 64);
			const float Step = Seconds / Steps;
			for (int32 Index = 0; Index < Steps; ++Index)
			{
				FVector Axis;
				float Angle;
				(Wanted * BladeTurnNow[Slot].Inverse()).GetNormalized().ToAxisAndAngle(Axis, Angle);
				if (Angle > UE_PI)
				{
					Angle -= UE_TWO_PI;
				}
				FVector Accel = Axis * (Angle * W * W) - BladeSpin[Slot] * (2.f * BladeSpringDamping * W);
				if (BladeSpringMostAccel[Slot] > 0.f)
				{
					Accel = Accel.GetClampedToMaxSize(BladeSpringMostAccel[Slot]);
				}
				BladeSpin[Slot] += Accel * Step;
				const float Spun = static_cast<float>(BladeSpin[Slot].Size()) * Step;
				if (Spun > KINDA_SMALL_NUMBER)
				{
					BladeTurnNow[Slot] = (FQuat(BladeSpin[Slot].GetSafeNormal(), Spun) * BladeTurnNow[Slot]).GetNormalized();
				}
			}
			// The point (taken from the blade's middle, 0.6 of the way out from the grip) never faster than a real sword's: the
			// turn this frame is cut short where it would carry it past that, and the spin with it.
			const FVector TipInHand = GaitData.FistArmBladeMiddleInHand[Slot] / 0.6f;
			const FVector HandAt = MeshToWorld.TransformPosition(SolvedHand.GetLocation());
			auto TipFor = [&](const FQuat& Turn) { return HandAt + Turn.RotateVector(TipInHand); };
			float TipSpeed = 0.f;
			if (!BladeTipWas[Slot].IsZero() && BladeSpringMostTip > 0.f && !TipInHand.IsNearlyZero())
			{
				const float Reach = BladeSpringMostTip * Seconds;
				if (FVector::Dist(TipFor(BladeTurnNow[Slot]), BladeTipWas[Slot]) > Reach)
				{
					// The share of this frame's turn that keeps the point within reach, found by halving.
					float Low = 0.f;
					float High = 1.f;
					for (int32 Halving = 0; Halving < 8; ++Halving)
					{
						const float Mid = 0.5f * (Low + High);
						(FVector::Dist(TipFor(FQuat::Slerp(TurnWas, BladeTurnNow[Slot], Mid)), BladeTipWas[Slot]) > Reach ? High : Low) = Mid;
					}
					BladeTurnNow[Slot] = FQuat::Slerp(TurnWas, BladeTurnNow[Slot], Low).GetNormalized();
					BladeSpin[Slot] *= Low;
				}
				TipSpeed = static_cast<float>(FVector::Dist(TipFor(BladeTurnNow[Slot]), BladeTipWas[Slot])) / FMath::Max(Seconds, KINDA_SMALL_NUMBER);
			}
			BladeTipWas[Slot] = TipFor(BladeTurnNow[Slot]);
			HandRotation = (MeshToWorld.GetRotation().Inverse() * BladeTurnNow[Slot]).GetNormalized();
			static const IConsoleVariable* SpringLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.SwingLog"));
			UE_CLOG(SpringLog && SpringLog->GetInt() != 0, LogAedir, Display, TEXT("[BladeSpring] slot %d at %.1f Hz, most %.0f rad/s2: %.1f deg behind, turning %.0f deg/s, point %.0f cm/s"), Slot, BladeSpringHz[Slot], BladeSpringMostAccel[Slot],
				FMath::RadiansToDegrees(static_cast<float>(Wanted.AngularDistance(BladeTurnNow[Slot]))), FMath::RadiansToDegrees(static_cast<float>(BladeSpin[Slot].Size())), TipSpeed);
		}
		else
		{
			bBladeTurnKnown[Slot] = false;
		}
		// All the bends together kept to what a wrist goes, off the hand straight on along the forearm: added up they had asked
		// a blade's wrist round past its end, and the arm, held at the end, was whipped on round after it. The turn about
		// the forearm is the forearm's, and stays.
		if (bArmed && GaitData.FistArmEdgeLeadMaxDegrees > 0.f)
		{
			const FQuat Straight = WantedFrame * HandFrame.Inverse();
			const FQuat Bent = (Straight.Inverse() * HandRotation).GetNormalized();
			FQuat BentSwing;
			FQuat BentTwist;
			Bent.ToSwingTwist(BackOfHand.GetSafeNormal(), BentSwing, BentTwist);
			// A pole's guard bends its wrist further on purpose, and keeps that.
			const float Most = FMath::DegreesToRadians(FMath::Clamp(FMath::Max(GaitData.FistArmEdgeLeadMaxDegrees, BladeBendDegrees), 1.f, 180.f));
			const float SwingAngle = static_cast<float>(BentSwing.GetAngle());
			if (SwingAngle > Most)
			{
				const FQuat Kept = FQuat::Slerp(FQuat::Identity, BentSwing, Most / SwingAngle).GetNormalized();
				HandRotation = (Straight * Kept * BentTwist).GetNormalized();
			}
			static const IConsoleVariable* BendLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.SwingLog"));
			UE_CLOG(BendLog && BendLog->GetInt() != 0, LogAedir, Display, TEXT("[WristBend] slot %d bent %.0f deg off the forearm, most %.0f, turned about it %.0f; the hand off the forearm's line %.0f deg"), Slot,
				FMath::RadiansToDegrees(SwingAngle), FMath::RadiansToDegrees(Most), FMath::RadiansToDegrees(static_cast<float>(BentTwist.GetAngle())),
				FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FVector::DotProduct(HandRotation.RotateVector(BackOfHand.GetSafeNormal()), Forearm)), -1.f, 1.f))));
		}
		// The hand's turn about the forearm is the forearm's to make, as a person's is: the forearm is rolled with it, so the
		// wrist is left only its bend.
		if (bArmed)
		{
			FQuat RollSwing;
			FQuat RollTwist;
			(HandRotation * OnForearm.Inverse()).GetNormalized().ToSwingTwist(Forearm, RollSwing, RollTwist);
			SolvedRadius.SetRotation((FQuat::Slerp(FQuat::Identity, RollTwist, Share) * SolvedRadius.GetRotation()).GetNormalized());
			// But a forearm turns about itself only so far from the way it lies at rest on the upper arm, and goes from one
			// side to the other the way round it came, never across the back: rolled with the hand all the way, it was wrung
			// far past its end at either side and swung right round over the middle as the hand's shortest turn flipped. What
			// it cannot turn, the hand does not either.
			if (ForearmTwistMostDegrees > 0.f)
			{
				const auto TwistOf = [](const FQuat& Upper, const FQuat& Lower)
				{
					FQuat Swing;
					FQuat Twist;
					(Upper.Inverse() * Lower).GetNormalized().ToSwingTwist(FVector::XAxisVector, Swing, Twist);
					return static_cast<double>(Twist.GetTwistAngle(FVector::XAxisVector));
				};
				const double Rest = TwistOf(HumerusTransform.GetRotation(), RadiusTransform.GetRotation());
				const double Now = FMath::UnwindRadians(TwistOf(SolvedHumerus.GetRotation(), SolvedRadius.GetRotation()) - Rest);
				const double Most = FMath::DegreesToRadians(static_cast<double>(ForearmTwistMostDegrees));
				const double From = Most * FMath::Clamp(static_cast<double>(ForearmTwistSoftFromShare), 0.0, 0.99);
				const auto Kept = [&](double Turn)
				{
					const double Size = FMath::Abs(Turn);
					return Size <= From ? Turn : FMath::Sign(Turn) * (From + (Most - From) * (1.0 - FMath::Exp(-(Size - From) / FMath::Max(Most - From, 0.01))));
				};
				// The turn is the same a whole turn round either way: the one taken is the one the forearm can best reach, and
				// of two near alike, the one on the side it is on now.
				const double Was = bForearmTwistKnown[Slot] ? ForearmTwistWas[Slot] : 0.0;
				double Turn = Now;
				double BestPast = TNumericLimits<double>::Max();
				for (const double Round : { 0.0, UE_DOUBLE_TWO_PI, -UE_DOUBLE_TWO_PI })
				{
					const double Try = Now + Round;
					const double Past = FMath::Max(FMath::Abs(Try) - Most, 0.0) + FMath::Abs(Try - Was) * 0.25;
					if (Past < BestPast)
					{
						BestPast = Past;
						Turn = Try;
					}
				}
				// And it turns about itself no faster than a forearm can (a frame long after a stall counted as a short one).
				const double Step = FMath::DegreesToRadians(static_cast<double>(ForearmTwistPerSecond[Slot])) * FMath::Min(static_cast<double>(PoseDeltaSeconds), 0.1);
				const double Taken = bForearmTwistKnown[Slot] && ForearmTwistPerSecond[Slot] > 0.f ? Was + FMath::Clamp(Kept(Turn) - Was, -Step, Step) : Kept(Turn);
				const double Off = Taken - Turn;
				ForearmTwistWas[Slot] = Taken;
				bForearmTwistKnown[Slot] = true;
				if (!FMath::IsNearlyZero(Off))
				{
					const FQuat Back(SolvedRadius.GetRotation().GetAxisX(), Off + (Turn - Now));
					SolvedRadius.SetRotation((Back * SolvedRadius.GetRotation()).GetNormalized());
					HandRotation = (Back * HandRotation).GetNormalized();
				}
				static const IConsoleVariable* TwistLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.SwingLog"));
				UE_CLOG(TwistLog && TwistLog->GetInt() != 0 && GFrameCounter % 3 == 0, LogAedir, Display, TEXT("[ForearmTwist] slot %d asked %.0f deg about itself from rest, taken as %.0f, kept %.0f"), Slot,
					FMath::RadiansToDegrees(Now), FMath::RadiansToDegrees(Turn), FMath::RadiansToDegrees(Taken));
			}
		}
		// The hand turns the share of the way to the fist's own turn, from where the arm's turn has carried it.
		SolvedHand.SetRotation(FQuat::Slerp(SolvedHand.GetRotation(), HandRotation, Share).GetNormalized());
		// A blade caught fast in something fixed is held by its hand as it was when it bit: the wrist does not go on turning it.
		// Let go, the hand eases from that turn back to its own as the hold goes, instead of jumping there.
		const float WristHold = bArmed ? FMath::Clamp(GaitData.FistArmCaughtWristHold[Slot], 0.f, 1.f) : 0.f;
		if (WristHold > 0.f)
		{
			SolvedHand.SetRotation(FQuat::Slerp(SolvedHand.GetRotation(), FistHandTurnWas[Slot], WristHold).GetNormalized());
		}
		else
		{
			FistHandTurnWas[Slot] = SolvedHand.GetRotation();
		}
		static const IConsoleVariable* WristLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.SwingLog"));
		UE_CLOG(WristLog && WristLog->GetInt() != 0 && bArmed, LogAedir, Display, TEXT("[WristStep] slot %d turned %.1f deg this frame, caught %d, hold %.2f"), Slot,
			FMath::RadiansToDegrees(static_cast<float>(SolvedHand.GetRotation().AngularDistance(ArmedHandTurnLast[Slot]))), GaitData.FistArmCaught[Slot] ? 1 : 0, WristHold);
		ArmedHandTurnLast[Slot] = SolvedHand.GetRotation();
	}
	CSPose.SetComponentSpaceTransform(Humerus, SolvedHumerus);
	CSPose.SetComponentSpaceTransform(Radius, SolvedRadius);
	CSPose.SetComponentSpaceTransform(Hand, SolvedHand);
}

FVector FAedirProceduralAnimProxy::ApplyWeaponArm(FCSPose<FCompactPose>& CSPose, const FBoneContainer& Bones, int32 Slot, const FName& HumerusName, const FName& RadiusName, const FName& HandName, const FVector& HandWorld, const FVector& DirectionWorld, float Share, const FVector& OutwardMesh, const FVector& DownMesh, const FVector& ForwardMesh) const
{
	const FCompactPoseBoneIndex Humerus = ResolveCompactBone(Bones, HumerusName);
	const FCompactPoseBoneIndex Radius = ResolveCompactBone(Bones, RadiusName);
	const FCompactPoseBoneIndex Hand = ResolveCompactBone(Bones, HandName);
	if (Share <= AedirReachAlphaThreshold || !Humerus.IsValid() || !Radius.IsValid() || !Hand.IsValid() || DirectionWorld.IsNearlyZero())
	{
		LastWeaponForearm[Slot] = FVector::ZeroVector;
		return DirectionWorld;
	}
	const FTransform HumerusTransform = CSPose.GetComponentSpaceTransform(Humerus);
	const FTransform RadiusTransform = CSPose.GetComponentSpaceTransform(Radius);
	const FTransform HandTransform = CSPose.GetComponentSpaceTransform(Hand);
	const FVector Shoulder = HumerusTransform.GetLocation();
	const FVector Elbow = RadiusTransform.GetLocation();
	const FVector Wrist = HandTransform.GetLocation();
	const double UpperCm = (Elbow - Shoulder).Size();
	const double ForeCm = (Wrist - Elbow).Size();
	const FVector Target = MeshToWorld.InverseTransformPosition(HandWorld);
	const FVector Blade = MeshToWorld.InverseTransformVectorNoScale(DirectionWorld).GetSafeNormal();

	// The forearms that hold the blade across the fist make a circle about it; the wrist lets the blade lean along the
	// forearm a little either way, which widens the circle to a band. Of these, the one whose elbow the upper arm reaches,
	// the elbow out to its side and not across the chest, and close to the last one so it does not jump between two.
	FVector Across = FVector::CrossProduct(Blade, DownMesh);
	if (!Across.Normalize())
	{
		Across = FVector::CrossProduct(Blade, ForwardMesh).GetSafeNormal();
	}
	const FVector Around = FVector::CrossProduct(Blade, Across);
	FVector Best = FVector::ZeroVector;
	double BestScore = TNumericLimits<double>::Max();
	for (int32 TiltStep = -AedirWeaponArmTiltSteps; TiltStep <= AedirWeaponArmTiltSteps; ++TiltStep)
	{
		const double Tilt = FMath::DegreesToRadians(AedirWeaponArmTiltDegrees * TiltStep / AedirWeaponArmTiltSteps);
		for (int32 Step = 0; Step < AedirWeaponArmCircleSteps; ++Step)
		{
			const double Turn = UE_TWO_PI * Step / AedirWeaponArmCircleSteps;
			const FVector Forearm = (Across * FMath::Cos(Turn) + Around * FMath::Sin(Turn)) * FMath::Cos(Tilt) + Blade * FMath::Sin(Tilt);
			const FVector UpperDir = (Target - Forearm * ForeCm - Shoulder).GetSafeNormal();
			const double Miss = FMath::Abs((Target - Forearm * ForeCm - Shoulder).Size() - UpperCm);
			double Score = Miss * AedirWeaponArmMissWeight + FMath::Abs(Tilt) * AedirWeaponArmTiltWeight
				- FVector::DotProduct(UpperDir, OutwardMesh) * AedirWeaponArmOutWeight - FVector::DotProduct(UpperDir, DownMesh) * AedirWeaponArmDownWeight;
			if (!LastWeaponForearm[Slot].IsNearlyZero() && CVarAedirWeaponArmKeep.GetValueOnAnyThread() != 0)
			{
				Score += (1.0 - FVector::DotProduct(Forearm, LastWeaponForearm[Slot])) * AedirWeaponArmKeepWeight;
			}
			if (Score < BestScore)
			{
				BestScore = Score;
				Best = Forearm;
			}
		}
	}
	LastWeaponForearm[Slot] = Best;

	// The elbow goes on the shoulder's reach towards where that forearm puts it; the two-bone solve then lays the arm through it.
	const FVector ElbowWanted = Shoulder + (Target - Best * ForeCm - Shoulder).GetSafeNormal() * UpperCm;
	FVector SolvedElbow;
	FVector SolvedWrist;
	AnimationCore::SolveTwoBoneIK(Shoulder, Elbow, Wrist, ElbowWanted, Target, SolvedElbow, SolvedWrist, false, 1.0, 1.0);
	const FQuat HumerusDelta = SafeDeltaRotation(Elbow - Shoulder, SolvedElbow - Shoulder);
	const FQuat RadiusDelta = SafeDeltaRotation(HumerusDelta.RotateVector(Wrist - Elbow), SolvedWrist - SolvedElbow);
	FTransform SolvedHumerus = HumerusTransform;
	SolvedHumerus.SetRotation(HumerusDelta * HumerusTransform.GetRotation());
	FTransform SolvedRadius = RadiusTransform;
	SolvedRadius.SetTranslation(SolvedElbow);
	SolvedRadius.SetRotation(RadiusDelta * HumerusDelta * RadiusTransform.GetRotation());
	FTransform SolvedHand = HandTransform;
	SolvedHand.SetTranslation(SolvedWrist);
	SolvedHand.SetRotation(RadiusDelta * HumerusDelta * HandTransform.GetRotation());
	const float Alpha = FMath::Clamp(Share, 0.f, 1.f);
	CSPose.SetComponentSpaceTransform(Humerus, BlendBoneTransform(HumerusTransform, SolvedHumerus, Alpha));
	CSPose.SetComponentSpaceTransform(Radius, BlendBoneTransform(RadiusTransform, SolvedRadius, Alpha));
	CSPose.SetComponentSpaceTransform(Hand, BlendBoneTransform(HandTransform, SolvedHand, Alpha));
	return DirectionWorld;
}

FVector FAedirProceduralAnimProxy::ApplyArmLedBlade(FCSPose<FCompactPose>& CSPose, const FBoneContainer& Bones, const FName& HumerusName, const FName& RadiusName, const FName& HandName, const FVector& DirectionWorld, float Share, float ReachAlpha, const FVector& OutwardMesh, const FVector& DownMesh, const FVector& ForwardMesh) const
{
	const FCompactPoseBoneIndex Humerus = ResolveCompactBone(Bones, HumerusName);
	const FCompactPoseBoneIndex Radius = ResolveCompactBone(Bones, RadiusName);
	const FCompactPoseBoneIndex Hand = ResolveCompactBone(Bones, HandName);
	if (Share <= AedirReachAlphaThreshold || ReachAlpha <= AedirReachAlphaThreshold || !Humerus.IsValid() || !Radius.IsValid() || !Hand.IsValid() || DirectionWorld.IsNearlyZero())
	{
		return DirectionWorld;
	}

	const FVector Shoulder = CSPose.GetComponentSpaceTransform(Humerus).GetLocation();
	const FVector Elbow = CSPose.GetComponentSpaceTransform(Radius).GetLocation();
	const FVector Wrist = CSPose.GetComponentSpaceTransform(Hand).GetLocation();
	const double UpperCm = (Elbow - Shoulder).Size();
	const double ForeCm = (Wrist - Elbow).Size();
	const FVector Blade = MeshToWorld.InverseTransformVectorNoScale(DirectionWorld).GetSafeNormal();
	const double Fixed = FMath::DegreesToRadians(AedirBladeForearmDegrees);

	// The forearms that hold the blade at that angle make a cone around it. Of those, the one whose elbow the upper arm can
	// reach, nearest to where the elbow is now so the arm does not flip from one side to the other.
	FVector Across = FVector::VectorPlaneProject(Wrist - Elbow, Blade).GetSafeNormal();
	if (Across.IsNearlyZero())
	{
		Across = FVector::VectorPlaneProject(-DownMesh, Blade).GetSafeNormal();
	}
	const FVector Third = FVector::CrossProduct(Blade, Across);
	FVector BestElbow = Elbow;
	double BestError = UE_BIG_NUMBER;
	double BestAngle = Fixed;
	for (const double Give : { 0.0, -0.5, 0.5, -1.0, 1.0 })
	{
		const double Angle = Fixed + FMath::DegreesToRadians(Give * AedirArmLedWristGiveDegrees);
		for (int32 Step = 0; Step < AedirArmLedSteps; ++Step)
		{
			const double Turn = UE_TWO_PI * Step / AedirArmLedSteps;
			const FVector Forearm = Blade * FMath::Cos(Angle) + (Across * FMath::Cos(Turn) + Third * FMath::Sin(Turn)) * FMath::Sin(Angle);
			const FVector Candidate = Wrist - Forearm * ForeCm;
			// An elbow up above the shoulder, tucked in across the chest or thrown back behind the body is not how anyone swings.
			const double Awkward = FMath::Max(FVector::DotProduct(Candidate - Shoulder, -DownMesh), 0.0) * AedirArmLedHighElbowCost
				+ FMath::Max(FVector::DotProduct(Candidate - Shoulder, -OutwardMesh), 0.0) * AedirArmLedInsideElbowCost
				+ FMath::Max(FVector::DotProduct(Candidate - Shoulder, -ForwardMesh) - ForeCm * 0.5, 0.0) * AedirArmLedBehindElbowCost;
			const double Error = FMath::Abs((Candidate - Shoulder).Size() - UpperCm) + (Candidate - Elbow).Size() * AedirArmLedStayShare + Awkward
				+ FMath::Abs(Give) * AedirArmLedWristGiveDegrees * AedirArmLedWristGiveCost;
			if (Error < BestError)
			{
				BestError = Error;
				BestElbow = Candidate;
				BestAngle = Angle;
			}
		}
	}

	// The arm is solved again with its elbow drawn to that place; the hand stays where it was.
	const FVector Middle = (Shoulder + Wrist) * 0.5;
	const FVector HintLocal = ActorToMesh.Inverse().RotateVector((BestElbow - Middle).GetSafeNormal());
	ApplyArmReach(CSPose, Bones, HumerusName, RadiusName, HandName, MeshToWorld.TransformPosition(Wrist), ReachAlpha, OutwardMesh, DownMesh, ForwardMesh, HintLocal, Share);

	// Wherever the arm could bring the forearm, the blade comes out of the hand at the same angle: what the arm cannot reach,
	// the blade does not point at.
	const FVector Forearm = (CSPose.GetComponentSpaceTransform(Hand).GetLocation() - CSPose.GetComponentSpaceTransform(Radius).GetLocation()).GetSafeNormal();
	FVector Out = FVector::VectorPlaneProject(Blade, Forearm).GetSafeNormal();
	if (Out.IsNearlyZero())
	{
		return DirectionWorld;
	}
	const FVector Held = Forearm * FMath::Cos(BestAngle) + Out * FMath::Sin(BestAngle);
	return MeshToWorld.TransformVectorNoScale(FMath::Lerp(Blade, Held, static_cast<double>(FMath::Clamp(Share, 0.f, 1.f))).GetSafeNormal());
}

void FAedirProceduralAnimProxy::ApplyForearmTwist(FCSPose<FCompactPose>& CSPose, FCSPose<FCompactPose>& RefCSPose, const FBoneContainer& Bones, const FName& RadiusName, const FName& HandName, const TCHAR* Suffix) const
{
	const FCompactPoseBoneIndex Radius = ResolveCompactBone(Bones, RadiusName);
	const FCompactPoseBoneIndex Hand = ResolveCompactBone(Bones, HandName);
	if (!Radius.IsValid() || !Hand.IsValid())
	{
		return;
	}

	// A forearm turns along its whole length, not at the wrist. The twist bones take the turn of the hand, more of it the nearer they are to the hand.
	const FTransform RadiusTransform = CSPose.GetComponentSpaceTransform(Radius);
	const FVector ToHand = CSPose.GetComponentSpaceTransform(Hand).GetLocation() - RadiusTransform.GetLocation();
	const double Length = ToHand.Size();
	if (Length < 1.0)
	{
		return;
	}

	const FVector Axis = ToHand / Length;
	const FQuat RestHandInForearm = RefCSPose.GetComponentSpaceTransform(Radius).GetRotation().Inverse() * RefCSPose.GetComponentSpaceTransform(Hand).GetRotation();
	const FQuat HandTurn = CSPose.GetComponentSpaceTransform(Hand).GetRotation() * (RadiusTransform.GetRotation() * RestHandInForearm).Inverse();
	FQuat Swing;
	FQuat Twist;
	HandTurn.ToSwingTwist(Axis, Swing, Twist);
	if (Twist.W < 0.0)
	{
		Twist = -Twist;
	}

	const TCHAR* const TwistNames[] = { TEXT("lowerarm_twist_01"), TEXT("lowerarm_twist_02") };
	for (const TCHAR* TwistName : TwistNames)
	{
		const FCompactPoseBoneIndex TwistBone = ResolveCompactBone(Bones, FName(*FString::Printf(TEXT("%s%s"), TwistName, Suffix)));
		if (TwistBone.IsValid())
		{
			FTransform TwistTransform = CSPose.GetComponentSpaceTransform(TwistBone);
			const float Share = FMath::Clamp(static_cast<float>(FVector::DotProduct(TwistTransform.GetLocation() - RadiusTransform.GetLocation(), Axis) / Length), 0.f, 1.f);
			TwistTransform.SetRotation((FQuat::Slerp(FQuat::Identity, Twist, Share) * TwistTransform.GetRotation()).GetNormalized());
			CSPose.SetComponentSpaceTransform(TwistBone, TwistTransform);
		}
	}
}

void FAedirProceduralAnimProxy::ApplyObjectHand(FCSPose<FCompactPose>& CSPose, FCSPose<FCompactPose>& RefCSPose, const FBoneContainer& Bones, bool bLeft, const FVector& OutwardMesh, const FVector& DownMesh, const FVector& ForwardMesh) const
{
	const TCHAR* Suffix = bLeft ? TEXT("_l") : TEXT("_r");
	const FName& HandName = bLeft ? BoneNameSet.LeftHand : BoneNameSet.RightHand;
	const FName& HumerusName = bLeft ? BoneNameSet.LeftHumerus : BoneNameSet.RightHumerus;
	const FName& RadiusName = bLeft ? BoneNameSet.LeftRadius : BoneNameSet.RightRadius;
	const FCompactPoseBoneIndex Hand = ResolveCompactBone(Bones, HandName);
	const FCompactPoseBoneIndex Radius = ResolveCompactBone(Bones, RadiusName);
	const FCompactPoseBoneIndex Middle = ResolveCompactBone(Bones, FName(*FString::Printf(TEXT("middle_01%s"), Suffix)));
	const FCompactPoseBoneIndex Index = ResolveCompactBone(Bones, FName(*FString::Printf(TEXT("index_01%s"), Suffix)));
	const FCompactPoseBoneIndex Pinky = ResolveCompactBone(Bones, FName(*FString::Printf(TEXT("pinky_01%s"), Suffix)));
	const FCompactPoseBoneIndex Thumb = ResolveCompactBone(Bones, FName(*FString::Printf(TEXT("thumb_01%s"), Suffix)));
	if (!Hand.IsValid() || !Radius.IsValid() || !Middle.IsValid() || !Index.IsValid() || !Pinky.IsValid() || !Thumb.IsValid())
	{
		return;
	}

	const FTransform RefHand = RefCSPose.GetComponentSpaceTransform(Hand);
	const FQuat RefHandInverse = RefHand.GetRotation().Inverse();
	const FVector RefToMiddle = RefCSPose.GetComponentSpaceTransform(Middle).GetLocation() - RefHand.GetLocation();
	const FVector RefKnuckles = RefCSPose.GetComponentSpaceTransform(Index).GetLocation() - RefCSPose.GetComponentSpaceTransform(Pinky).GetLocation();
	FVector RefPalmNormal = FVector::CrossProduct(RefKnuckles, RefToMiddle).GetSafeNormal();
	if (FVector::DotProduct(RefPalmNormal, RefCSPose.GetComponentSpaceTransform(Thumb).GetLocation() - RefHand.GetLocation()) < 0.0)
	{
		RefPalmNormal = -RefPalmNormal;
	}
	const FVector PalmInHand = RefHandInverse.RotateVector(RefToMiddle * AedirObjectPalmShare);
	const FQuat OpenHandInverse = FRotationMatrix::MakeFromXZ(RefHandInverse.RotateVector(RefToMiddle), RefHandInverse.RotateVector(RefPalmNormal)).ToQuat().Inverse();

	// The palm lies on the side of the object, a little below its middle where it carries the weight, and the fingers run on from the forearm.
	const FVector CenterMesh = MeshToWorld.InverseTransformPosition(GaitData.ObjectCenterWorld);
	const FVector Contact = (OutwardMesh + DownMesh * AedirObjectContactDownShare).GetSafeNormal();
	const FVector ContactMesh = CenterMesh + Contact * (GaitData.ObjectRadiusCm + AedirObjectPalmClearanceCm);

	FQuat HandRotation = CSPose.GetComponentSpaceTransform(Hand).GetRotation();
	for (int32 Pass = 0; Pass < 2; ++Pass)
	{
		FVector Fingers = FVector::VectorPlaneProject(ContactMesh - CSPose.GetComponentSpaceTransform(Radius).GetLocation(), Contact);
		if (Fingers.IsNearlyZero(1.f))
		{
			Fingers = ForwardMesh;
		}
		HandRotation = FRotationMatrix::MakeFromXZ(Fingers, -Contact).ToQuat() * OpenHandInverse;
		const FVector Wrist = ContactMesh - HandRotation.RotateVector(PalmInHand);
		ApplyArmReach(CSPose, Bones, HumerusName, RadiusName, HandName, MeshToWorld.TransformPosition(Wrist), GaitData.ObjectAlpha, OutwardMesh, DownMesh, ForwardMesh);
	}

	FTransform HandTransform = CSPose.GetComponentSpaceTransform(Hand);
	HandTransform.SetRotation(FQuat::Slerp(HandTransform.GetRotation(), HandRotation, FMath::Clamp(GaitData.ObjectAlpha, 0.f, 1.f)).GetNormalized());
	CSPose.SetComponentSpaceTransform(Hand, HandTransform);
}

void FAedirProceduralAnimProxy::ApplyGripHand(FCSPose<FCompactPose>& CSPose, FCSPose<FCompactPose>& RefCSPose, const FBoneContainer& Bones, const FVector& OutwardMesh, const FVector& DownMesh, const FVector& ForwardMesh) const
{
	if (GaitData.GripSecondaryHand < 0 || GaitData.GripAlpha <= AedirReachAlphaThreshold)
	{
		return;
	}

	const bool bLeft = GaitData.GripSecondaryHand == static_cast<int32>(EAedirHand::Left);
	const TCHAR* Suffix = bLeft ? TEXT("_l") : TEXT("_r");
	const FName& HandName = bLeft ? BoneNameSet.LeftHand : BoneNameSet.RightHand;
	const FName& HumerusName = bLeft ? BoneNameSet.LeftHumerus : BoneNameSet.RightHumerus;
	const FName& RadiusName = bLeft ? BoneNameSet.LeftRadius : BoneNameSet.RightRadius;
	const FCompactPoseBoneIndex PrimaryHand = ResolveCompactBone(Bones, bLeft ? BoneNameSet.RightHand : BoneNameSet.LeftHand);
	const FCompactPoseBoneIndex Hand = ResolveCompactBone(Bones, HandName);
	const FCompactPoseBoneIndex Radius = ResolveCompactBone(Bones, RadiusName);
	const FCompactPoseBoneIndex Index = ResolveCompactBone(Bones, FName(*FString::Printf(TEXT("index_01%s"), Suffix)));
	const FCompactPoseBoneIndex Pinky = ResolveCompactBone(Bones, FName(*FString::Printf(TEXT("pinky_01%s"), Suffix)));
	const FCompactPoseBoneIndex Middle = ResolveCompactBone(Bones, FName(*FString::Printf(TEXT("middle_01%s"), Suffix)));
	const FCompactPoseBoneIndex Thumb = ResolveCompactBone(Bones, FName(*FString::Printf(TEXT("thumb_01%s"), Suffix)));
	if (!PrimaryHand.IsValid() || !Hand.IsValid() || !Radius.IsValid() || !Index.IsValid() || !Pinky.IsValid() || !Middle.IsValid() || !Thumb.IsValid())
	{
		return;
	}

	// The closed hand as the item grip sees it, read from the reference pose in the space of the hand.
	const FTransform RefHand = RefCSPose.GetComponentSpaceTransform(Hand);
	const FVector RefToMiddle = RefCSPose.GetComponentSpaceTransform(Middle).GetLocation() - RefHand.GetLocation();
	const FVector RefKnuckles = (RefCSPose.GetComponentSpaceTransform(Index).GetLocation() - RefCSPose.GetComponentSpaceTransform(Pinky).GetLocation()).GetSafeNormal();
	FVector RefPalmNormal = FVector::CrossProduct(RefKnuckles, RefToMiddle.GetSafeNormal()).GetSafeNormal();
	if (FVector::DotProduct(RefPalmNormal, RefCSPose.GetComponentSpaceTransform(Thumb).GetLocation() - RefHand.GetLocation()) < 0.0)
	{
		RefPalmNormal = -RefPalmNormal;
	}
	const FQuat RefHandInverse = RefHand.GetRotation().Inverse();
	const FVector PalmInHand = RefHandInverse.RotateVector(RefToMiddle * AAedirItemActor::HandGripPalmShare + RefPalmNormal * AAedirItemActor::HandGripPalmDepthCm);
	const FQuat ClosedHandInverse = FRotationMatrix::MakeFromXY(RefHandInverse.RotateVector(RefKnuckles), RefHandInverse.RotateVector(RefToMiddle)).ToQuat().Inverse();

	// The point on the weapon comes from the final pose of the carrying hand, so the two hands cannot drift apart.
	const FTransform PrimaryTransform = CSPose.GetComponentSpaceTransform(PrimaryHand);
	// The carrying hand's fingers, the way they wrap the handle: the second hand closes on it the same way round, as one grip
	// of two hands, and keeps to it however the arms move, instead of turning about the handle with its own elbow.
	const TCHAR* PrimarySuffix = bLeft ? TEXT("_r") : TEXT("_l");
	const FCompactPoseBoneIndex PrimaryMiddle = ResolveCompactBone(Bones, FName(*FString::Printf(TEXT("middle_01%s"), PrimarySuffix)));
	FVector PrimaryFingers = FVector::ZeroVector;
	if (PrimaryMiddle.IsValid())
	{
		const FTransform RefPrimary = RefCSPose.GetComponentSpaceTransform(PrimaryHand);
		const FVector RefPrimaryFingers = RefPrimary.GetRotation().Inverse().RotateVector(RefCSPose.GetComponentSpaceTransform(PrimaryMiddle).GetLocation() - RefPrimary.GetLocation());
		PrimaryFingers = PrimaryTransform.GetRotation().RotateVector(RefPrimaryFingers);
	}
	FVector HandleMesh = PrimaryTransform.TransformPositionNoScale(GaitData.GripPointInPrimaryHand);
	const FVector BladeMesh = PrimaryTransform.GetRotation().RotateVector(GaitData.GripBladeInPrimaryHand).GetSafeNormal();

	// A hand cannot close on a point its arm does not reach, so on a long shaft it takes hold nearer the carrying hand.
	const FCompactPoseBoneIndex Humerus = ResolveCompactBone(Bones, HumerusName);
	if (Humerus.IsValid())
	{
		const FVector Shoulder = CSPose.GetComponentSpaceTransform(Humerus).GetLocation();
		const FVector Elbow = CSPose.GetComponentSpaceTransform(Radius).GetLocation();
		const double ArmCm = (Elbow - Shoulder).Size() + (CSPose.GetComponentSpaceTransform(Hand).GetLocation() - Elbow).Size() + AedirGripPalmReachCm;
		double Slide = FVector::DotProduct(HandleMesh - PrimaryTransform.GetLocation(), BladeMesh) - AedirGripMinHandsApartCm;
		while (Slide > 0.0 && (HandleMesh - Shoulder).Size() > ArmCm)
		{
			HandleMesh -= BladeMesh * AedirGripSlideStepCm;
			Slide -= AedirGripSlideStepCm;
		}
	}

	// The blade runs across the knuckles, the fingers point away from the elbow, and the palm goes on the handle. The elbow
	// moves with the solve and the wrist with the elbow, so a second pass settles both.
	FQuat HandRotation = CSPose.GetComponentSpaceTransform(Hand).GetRotation();
	for (int32 Pass = 0; Pass < 2; ++Pass)
	{
		const FVector FromElbow = HandleMesh - CSPose.GetComponentSpaceTransform(Radius).GetLocation();
		static const IConsoleVariable* GripHoldVar = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.GripHold"));
		const bool bHoldAsPrimary = (!GripHoldVar || GripHoldVar->GetInt() == 1) && GaitData.GripOverhand <= 0.f && !PrimaryFingers.IsNearlyZero();
		FVector Fingers = FVector::VectorPlaneProject(bHoldAsPrimary ? PrimaryFingers : FromElbow, BladeMesh);
		if (Fingers.IsNearlyZero(1.f))
		{
			Fingers = HandRotation.RotateVector(RefHandInverse.RotateVector(RefToMiddle));
		}
		// In the half-sword the hand lies on top of the blade, so it turns over around its fingers, through thumb up, and its thumb points back along the weapon.
		FVector Knuckles = BladeMesh;
		if (GaitData.GripOverhand > 0.f && !Fingers.IsNearlyZero(1.f))
		{
			const FVector FingerAxis = Fingers.GetSafeNormal();
			const float ThumbUpSign = FVector::DotProduct(FVector::CrossProduct(FingerAxis, BladeMesh), -DownMesh) >= 0.0 ? 1.f : -1.f;
			Knuckles = FQuat(FingerAxis, ThumbUpSign * UE_PI * GaitData.GripOverhand).RotateVector(BladeMesh);
		}
		// The hand may close on the handle either way round. It keeps the way it holds, unless the forearm would have to turn
		// much further for it than for the other way: then it takes the handle the other way round, as a hand on a long shaft
		// does when the weapon comes round.
		static IConsoleVariable* RegripVar = IConsoleManager::Get().RegisterConsoleVariable(TEXT("aedir.Regrip"), 0, TEXT("The second hand may take its grip the other way round (1) or never (0)."));
		if (RegripVar->GetInt() == 0)
		{
			bGripReversed[bLeft ? 0 : 1] = false;
		}
		if (RegripVar->GetInt() != 0 && GaitData.GripOverhand <= 0.f && !Fingers.IsNearlyZero(1.f))
		{
			const FTransform RadiusNow = CSPose.GetComponentSpaceTransform(Radius);
			const FVector ForearmAxis = (CSPose.GetComponentSpaceTransform(Hand).GetLocation() - RadiusNow.GetLocation()).GetSafeNormal();
			const FQuat RestHandInForearm = RefCSPose.GetComponentSpaceTransform(Radius).GetRotation().Inverse() * RefHand.GetRotation();
			const auto TwistDegrees = [&](const FQuat& Rotation)
			{
				FQuat Swing;
				FQuat Twist;
				(Rotation * (RadiusNow.GetRotation() * RestHandInForearm).Inverse()).ToSwingTwist(ForearmAxis, Swing, Twist);
				return FMath::RadiansToDegrees(static_cast<float>(Twist.GetAngle()));
			};
			const float Kept = TwistDegrees(FRotationMatrix::MakeFromXY(bGripReversed[bLeft ? 0 : 1] ? -Knuckles : Knuckles, Fingers).ToQuat() * ClosedHandInverse);
			const float Other = TwistDegrees(FRotationMatrix::MakeFromXY(bGripReversed[bLeft ? 0 : 1] ? Knuckles : -Knuckles, Fingers).ToQuat() * ClosedHandInverse);
			if (Kept > AedirGripRegripTwistDegrees && Other < Kept - AedirGripRegripMarginDegrees)
			{
				bGripReversed[bLeft ? 0 : 1] = !bGripReversed[bLeft ? 0 : 1];
			}
			if (bGripReversed[bLeft ? 0 : 1])
			{
				Knuckles = -Knuckles;
			}
		}
		HandRotation = FRotationMatrix::MakeFromXY(Knuckles, Fingers).ToQuat() * ClosedHandInverse;
		const FVector Wrist = HandleMesh - HandRotation.RotateVector(PalmInHand);
		ApplyArmReach(CSPose, Bones, HumerusName, RadiusName, HandName, MeshToWorld.TransformPosition(Wrist), GaitData.GripAlpha, OutwardMesh, DownMesh, ForwardMesh, bLeft ? GaitData.LeftElbowHint : GaitData.RightElbowHint, bLeft ? GaitData.LeftElbowHintAlpha : GaitData.RightElbowHintAlpha);
	}

	FTransform HandTransform = CSPose.GetComponentSpaceTransform(Hand);
	HandTransform.SetRotation(FQuat::Slerp(HandTransform.GetRotation(), HandRotation, FMath::Clamp(GaitData.GripAlpha, 0.f, 1.f)).GetNormalized());
	CSPose.SetComponentSpaceTransform(Hand, HandTransform);
}

void FAedirProceduralAnimProxy::ApplyLeg(FCSPose<FCompactPose>& CSPose, FCSPose<FCompactPose>& RefCSPose, const FBoneContainer& Bones, const FName& FemurName, const FName& TibiaName, const FName& FootName, const FName& BallName, const FVector& FootWorld, float GroundZ, const FRotator& FootTiltWorld, const FVector& ForwardMesh, float FootLift, float KickToePoint, float KickKnee) const
{
	const FCompactPoseBoneIndex Femur = ResolveCompactBone(Bones, FemurName);
	const FCompactPoseBoneIndex Tibia = ResolveCompactBone(Bones, TibiaName);
	const FCompactPoseBoneIndex Foot = ResolveCompactBone(Bones, FootName);
	if (!Femur.IsValid() || !Tibia.IsValid() || !Foot.IsValid())
	{
		return;
	}

	const FTransform FemurTransform = CSPose.GetComponentSpaceTransform(Femur);
	const FTransform TibiaTransform = CSPose.GetComponentSpaceTransform(Tibia);
	const FTransform FootTransform = CSPose.GetComponentSpaceTransform(Foot);

	const FVector RootPosition = FemurTransform.GetLocation();
	const FVector JointPosition = TibiaTransform.GetLocation();
	const FVector EndPosition = FootTransform.GetLocation();

	// The foot target stays inside the reach of the leg: never stretched past straight, never folded tighter than the knee can bend.
	const float LegLength = static_cast<float>((JointPosition - RootPosition).Size() + (EndPosition - JointPosition).Size());
	FVector Effector = MeshToWorld.InverseTransformPosition(FootWorld);

	// A foot trailing behind the hip peels off the ground: the heel rises and the toes stay down, as at the end of a real step.
	const FVector UpMeshDirection = ActorToMesh.RotateVector(FVector::UpVector);
	const float BehindShare = static_cast<float>(-FVector::DotProduct(Effector - RootPosition, ForwardMesh)) / FMath::Max(LegLength, 1.f);
	const float HeelAlpha = FMath::Clamp((BehindShare - AedirHeelLiftStartShare) / AedirHeelLiftRangeShare, 0.f, 1.f);
	// Standing, the heel stays down, unless the leg cannot reach the ground with it down: then it rises only as far as the
	// leg must, the toes on the ground.
	const FVector FromHip = Effector - RootPosition;
	const float Below = static_cast<float>(-FVector::DotProduct(FromHip, UpMeshDirection));
	const float Across = FMath::Sqrt(FMath::Max(static_cast<float>(FromHip.SizeSquared()) - Below * Below, 0.f));
	const float HeelReach = LegLength * AedirLegMaxReachShare * 0.985f;
	const float MustRise = Below > 0.f && Across < HeelReach ? FMath::Max(Below - FMath::Sqrt(HeelReach * HeelReach - Across * Across), 0.f) : 0.f;
	const float Peel = AedirHeelRaiseCm * HeelAlpha;
	Effector += UpMeshDirection * FMath::Lerp(FMath::Min(MustRise, FMath::Max(Peel, MustRise)), FMath::Max(Peel, MustRise), FMath::Clamp(GaitData.HeelPeelShare, 0.f, 1.f));

	const FVector ToEffector = Effector - RootPosition;
	const float EffectorDistance = static_cast<float>(ToEffector.Size());
	if (EffectorDistance > KINDA_SMALL_NUMBER)
	{
		const float ClampedDistance = FMath::Clamp(EffectorDistance, LegLength * AedirLegMinReachShare, LegLength * AedirLegMaxReachShare);
		Effector = RootPosition + ToEffector * (ClampedDistance / EffectorDistance);
	}

	// Knee pole in front of the creature so the knee bends forward.
	// The pole sits beside the middle of the leg, in front of it and slightly down. A foot flicked up behind the body keeps a
	// well defined bending plane this way, where a pole beyond the foot would flip the knee.
	const FVector DownMeshDirection = ActorToMesh.RotateVector(-FVector::UpVector);
	const FVector ForwardJointTarget = (RootPosition + Effector) * 0.5 + ForwardMesh * AedirKneePoleDistance + DownMeshDirection * AedirKneePoleDropDistance;
	// Sat on the ground with the feet drawn in, the hip and the foot are level and the knees point up.
	const FVector UpJointTarget = (RootPosition + Effector) * 0.5 + UpMeshDirection * AedirKneePoleDistance + ForwardMesh * AedirKneePoleDropDistance;
	FVector JointTarget = FMath::Lerp(ForwardJointTarget, UpJointTarget, FMath::Clamp(GaitData.KneeUpShare, 0.f, 1.f));
	// Kicking, the knee stays to the front of the leg as the leg goes up, over it once it is level: a place fixed before the
	// body is under a leg raised past it, and the knee went through to the wrong side.
	if (KickKnee > 0.f)
	{
		const FVector KickMesh = MeshToWorld.InverseTransformVectorNoScale(GaitData.KickDirectionWorld).GetSafeNormal();
		const FVector Front = FVector::CrossProduct((Effector - RootPosition).GetSafeNormal(), FVector::CrossProduct(UpMeshDirection, KickMesh)).GetSafeNormal();
		if (!Front.IsNearlyZero())
		{
			const FVector Middle = (RootPosition + Effector) * 0.5;
			const FVector Kept = JointTarget - Middle;
			JointTarget = Middle + FMath::Lerp(Kept.GetSafeNormal(), Front, FMath::Clamp(KickKnee, 0.f, 1.f)) * AedirKneePoleDistance;
		}
	}

	FVector SolvedJointPosition;
	FVector SolvedEndPosition;
	AnimationCore::SolveTwoBoneIK(RootPosition, JointPosition, EndPosition, JointTarget, Effector, SolvedJointPosition, SolvedEndPosition, false, 1.0, 1.0);

	const FQuat FemurDelta = SafeDeltaRotation(JointPosition - RootPosition, SolvedJointPosition - RootPosition);
	const FQuat TibiaDelta = SafeDeltaRotation(FemurDelta.RotateVector(EndPosition - JointPosition), SolvedEndPosition - SolvedJointPosition);
	const FQuat FootTiltMesh = WorldRotationToMesh(FootTiltWorld.Quaternion());

	// Swung the shortest way to their new lines, the thigh and the shin keep whatever twist they came in with (the hips'
	// turn in a fight stance, the pitch of a crouch), and a foot hanging off the shin points off with it. Each is turned
	// about its own line so its knee hinge lies across the plane the knee bends in, as it lies across the legs' plane, the
	// knee to the front, in the rest pose; the positions stay as solved.
	const auto KneePlaneTwist = [&](const FCompactPoseBoneIndex Bone, const FQuat& Rotation, const FVector& Line)
	{
		const FVector RefLine = RefCSPose.GetComponentSpaceTransform(Foot).GetLocation() - RefCSPose.GetComponentSpaceTransform(Femur).GetLocation();
		const FVector RefHinge = FVector::CrossProduct(RefLine, ForwardMesh);
		const FVector Plane = FVector::CrossProduct(Effector - RootPosition, JointTarget - RootPosition);
		const FVector Axis = Line.GetSafeNormal();
		const FVector Hinge = FVector::VectorPlaneProject(Rotation.RotateVector(RefCSPose.GetComponentSpaceTransform(Bone).GetRotation().UnrotateVector(RefHinge)), Axis).GetSafeNormal();
		const FVector Wanted = FVector::VectorPlaneProject(Plane, Axis).GetSafeNormal();
		if (Axis.IsNearlyZero() || Hinge.IsNearlyZero() || Wanted.IsNearlyZero() || LegKneePlaneTwistShare <= 0.f)
		{
			return FQuat::Identity;
		}
		const double Angle = FMath::Atan2(FVector::DotProduct(FVector::CrossProduct(Hinge, Wanted), Axis), FVector::DotProduct(Hinge, Wanted));
		return FQuat(Axis, Angle * FMath::Clamp(LegKneePlaneTwistShare, 0.f, 1.f));
	};
	const FQuat FemurTwist = KneePlaneTwist(Femur, FemurDelta * FemurTransform.GetRotation(), SolvedJointPosition - RootPosition);
	const FQuat TibiaTwist = KneePlaneTwist(Tibia, TibiaDelta * FemurDelta * TibiaTransform.GetRotation(), SolvedEndPosition - SolvedJointPosition);

	FTransform NewFemur = FemurTransform;
	NewFemur.SetRotation(FemurTwist * FemurDelta * FemurTransform.GetRotation());
	CSPose.SetComponentSpaceTransform(Femur, NewFemur);

	FTransform NewTibia = TibiaTransform;
	NewTibia.SetTranslation(SolvedJointPosition);
	NewTibia.SetRotation(TibiaTwist * TibiaDelta * FemurDelta * TibiaTransform.GetRotation());
	CSPose.SetComponentSpaceTransform(Tibia, NewTibia);

	FTransform NewFoot = FootTransform;
	NewFoot.SetTranslation(SolvedEndPosition);
	// A foot on the ground lies flat on it: the flat reference orientation tilted to the ground normal.
	// A foot in the air knows nothing of the ground and keeps its rest angle to the shin, as does a heel peeling off behind the body.
	const FQuat FlatFootRotation = FootTiltMesh * RefCSPose.GetComponentSpaceTransform(Foot).GetRotation();
	const FQuat ShinFootRotation = TibiaTwist * TibiaDelta * FemurDelta * FootTransform.GetRotation();
	// Off the ground in a jump the foot goes loose as fast as the gait eases it, not at once; just down again it lies flat
	// as that eases back.
	const float LiftLoose = FMath::Clamp(FootLift * AedirFootLooseGain, 0.f, 1.f);
	const float AirLoose = FMath::Clamp(GaitData.AirFootLoose, 0.f, 1.f);
	const float LooseAlpha = FMath::Max(GaitData.bFeetInAir ? FMath::Min(LiftLoose, AirLoose) : FMath::Max(LiftLoose, AirLoose), HeelAlpha);
	FQuat FootRotation = FQuat::Slerp(FlatFootRotation, ShinFootRotation, LooseAlpha);
	const FCompactPoseBoneIndex Ball = ResolveCompactBone(Bones, BallName);
	// The shin carries the hips' turn down to a loose foot: in a fight stance, with the hips turned aside, a foot in the air
	// or stepping would point off with them. It keeps the way a planted foot points, so it lands as it will stand. The foot
	// is turned about the shin's own line, by the angle that brings its toes over the planted way: a turn about the upright
	// instead tipped a hanging foot sideways against a slanted shin, the sole rolled over at the ankle.
	if (Ball.IsValid() && LooseAlpha > 0.f && LooseFootFacingShare > 0.f)
	{
		const FVector BallInFoot = CSPose.GetLocalSpaceTransform(Ball).GetLocation();
		const FVector FlatToes = FVector::VectorPlaneProject(FlatFootRotation.RotateVector(BallInFoot), UpMeshDirection);
		const FVector Toes = FootRotation.RotateVector(BallInFoot);
		const FVector LooseToes = FVector::VectorPlaneProject(Toes, UpMeshDirection);
		const FVector ShinLine = (SolvedEndPosition - SolvedJointPosition).GetSafeNormal();
		const double Least = BallInFoot.Size() * AedirLooseFootToesLevelShare;
		if (FlatToes.Size() > Least && LooseToes.Size() > Least && !ShinLine.IsNearlyZero())
		{
			// Turned by Angle about the shin the toes are ToesAlong + ToesAcross cos + Round sin; they lie over the planted way where
			// that has nothing off to the side of it: a + b cos + c sin = 0, the root nearer no turn with the toes still ahead.
			const FVector Way = FlatToes.GetSafeNormal();
			const FVector SideOfWay = FVector::CrossProduct(UpMeshDirection, Way);
			const FVector ToesAlong = ShinLine * FVector::DotProduct(Toes, ShinLine);
			const FVector ToesAcross = Toes - ToesAlong;
			const FVector Round = FVector::CrossProduct(ShinLine, ToesAcross);
			const double A = FVector::DotProduct(ToesAlong, SideOfWay);
			const double B = FVector::DotProduct(ToesAcross, SideOfWay);
			const double C = FVector::DotProduct(Round, SideOfWay);
			const double Size = FMath::Sqrt(B * B + C * C);
			if (Size > KINDA_SMALL_NUMBER)
			{
				const double Phase = FMath::Atan2(C, B);
				const double Spread = FMath::Acos(FMath::Clamp(-A / Size, -1.0, 1.0));
				double Best = 0.0;
				double BestSize = UE_BIG_NUMBER;
				for (const double Root : { Phase + Spread, Phase - Spread })
				{
					const double Angle = FMath::UnwindRadians(Root);
					const FVector Turned = ToesAlong + ToesAcross * FMath::Cos(Angle) + Round * FMath::Sin(Angle);
					if (FVector::DotProduct(Turned, Way) > 0.0 && FMath::Abs(Angle) < BestSize)
					{
						Best = Angle;
						BestSize = FMath::Abs(Angle);
					}
				}
				const double Most = FMath::DegreesToRadians(static_cast<double>(LooseFootFacingMaxDegrees));
				FootRotation = FQuat(ShinLine, FMath::Clamp(Best * FMath::Clamp(LooseFootFacingShare, 0.f, 1.f), -Most, Most)) * FootRotation;
			}
		}
	}
	// A kick lands with the instep and the shin: the foot is stretched, its toes pointed on along the shin.
	if (KickToePoint > AedirReachAlphaThreshold)
	{
		const FVector ShinDirection = (SolvedEndPosition - SolvedJointPosition).GetSafeNormal();
		const FQuat PointedRotation = SafeDeltaRotation(ForwardMesh, ShinDirection) * RefCSPose.GetComponentSpaceTransform(Foot).GetRotation();
		FootRotation = FQuat::Slerp(FootRotation, PointedRotation, FMath::Clamp(KickToePoint, 0.f, 1.f));
	}
	// The toes never go into the ground: a heel peeling up behind the body, or a foot swung through low, turns its toes up
	// about the ankle just enough to keep the ball of the foot as high off the ground as it stands flat.
	if (Ball.IsValid() && GroundZ > -UE_BIG_NUMBER * 0.5f)
	{
		const FVector BallInFoot = CSPose.GetLocalSpaceTransform(Ball).GetLocation();
		const FVector ToBall = FootRotation.RotateVector(BallInFoot);
		const FVector GroundMesh = MeshToWorld.InverseTransformPosition(FVector(FootWorld.X, FootWorld.Y, GroundZ));
		const float BallRest = FMath::Max(static_cast<float>(FVector::DotProduct(RefCSPose.GetComponentSpaceTransform(Ball).GetLocation(), UpMeshDirection)), 0.f);
		const float BallHeight = static_cast<float>(FVector::DotProduct(SolvedEndPosition + ToBall - GroundMesh, UpMeshDirection));
		// A foot stepping through keeps its toes up with it: they rise this share of what the ankle has risen.
		const float AnkleRest = static_cast<float>(FVector::DotProduct(RefCSPose.GetComponentSpaceTransform(Foot).GetLocation(), UpMeshDirection));
		const float AnkleRise = FMath::Max(static_cast<float>(FVector::DotProduct(SolvedEndPosition - GroundMesh, UpMeshDirection)) - AnkleRest, 0.f);
		const float BallLowest = FMath::Max(BallRest, 0.f) + AnkleRise * SwingToeClearanceShare;
		const float Reach = static_cast<float>(ToBall.Size());
		const FVector Axis = FVector::CrossProduct(ToBall, UpMeshDirection).GetSafeNormal();
		if (BallHeight < BallLowest && Reach > KINDA_SMALL_NUMBER && !Axis.IsNearlyZero())
		{
			const float Up = static_cast<float>(FVector::DotProduct(ToBall, UpMeshDirection)) / Reach;
			const float Wanted = FMath::Clamp(Up + (BallLowest - BallHeight) / Reach, -1.f, 1.f);
			const float Angle = FMath::Min(FMath::Asin(Wanted) - FMath::Asin(FMath::Clamp(Up, -1.f, 1.f)), FMath::DegreesToRadians(AedirToeLiftMaxDegrees));
			FootRotation = FQuat(Axis, Angle) * FootRotation;
		}
	}
	NewFoot.SetRotation(FootRotation.GetNormalized());
	CSPose.SetComponentSpaceTransform(Foot, NewFoot);
}

void FAedirProceduralAnimProxy::ApplyLimpPose(FCSPose<FCompactPose>& CSPose, FCSPose<FCompactPose>& RefCSPose, const FBoneContainer& Bones)
{
	// Every turn is in the body's own frame, forward bends a positive pitch for the limbs hanging down and a negative one for
	// the back; each bone is turned after its parent, on top of what it inherited.
	const auto Turn = [&](const FName& Name, const FRotator& Rotation)
	{
		const FCompactPoseBoneIndex Bone = ResolveCompactBone(Bones, Name);
		if (Bone.IsValid())
		{
			RotateBone(CSPose, Bone, ActorRotationToMesh(Rotation.Quaternion()));
		}
	};
	// Hauled up by the hips, the muscles bend the body the way the step of getting up has it instead of hanging slack.
	const float Step = FMath::Clamp(GaitData.HoistPoseShare, 0.f, 1.f);
	const float BackPerBone = BoneNameSet.Spine.Num() > 0 ? FMath::Lerp(LimpBackBowDegrees * GaitData.LimpBendShare, GaitData.HoistBackBow, Step) / BoneNameSet.Spine.Num() : 0.f;
	for (const FName& Spine : BoneNameSet.Spine)
	{
		Turn(Spine, FRotator(-BackPerBone, 0.f, 0.f));
	}
	Turn(BoneNameSet.Neck, FRotator(-LimpNeckBowDegrees * (1.f - Step), 0.f, 0.f));
	const float ArmRaise = GaitData.HoistArmRaise * Step;
	Turn(BoneNameSet.LeftHumerus, FRotator(ArmRaise, 0.f, ArmRestAdductionLeft));
	Turn(BoneNameSet.RightHumerus, FRotator(ArmRaise, 0.f, ArmRestAdductionRight));
	const float Elbow = FMath::Lerp(LimpElbowBendDegrees * GaitData.LimpBendShare, GaitData.HoistElbowBend, Step);
	Turn(BoneNameSet.LeftRadius, FRotator(Elbow, 0.f, 0.f));
	Turn(BoneNameSet.RightRadius, FRotator(Elbow, 0.f, 0.f));
	// The leg put forward bends as its own (in a step with none forward, as the other).
	const float Hip = FMath::Lerp(LimpHipBendDegrees * GaitData.LimpBendShare, GaitData.HoistHipBend, Step);
	const float LeadHip = FMath::Lerp(LimpHipBendDegrees * GaitData.LimpBendShare, GaitData.HoistLeadHipBend, Step);
	const bool bLeftLeads = GaitData.HoistLeadSide == 0;
	Turn(BoneNameSet.LeftFemur, FRotator(bLeftLeads ? LeadHip : Hip, 0.f, 0.f));
	Turn(BoneNameSet.RightFemur, FRotator(bLeftLeads ? Hip : LeadHip, 0.f, 0.f));
	const float Knee = FMath::Lerp(LimpKneeBendDegrees * GaitData.LimpBendShare, GaitData.HoistKneeBend, Step);
	const float LeadKnee = FMath::Lerp(LimpKneeBendDegrees * GaitData.LimpBendShare, GaitData.HoistLeadKneeBend, Step);
	Turn(BoneNameSet.LeftTibia, FRotator(-(bLeftLeads ? LeadKnee : Knee), 0.f, 0.f));
	Turn(BoneNameSet.RightTibia, FRotator(-(bLeftLeads ? Knee : LeadKnee), 0.f, 0.f));
	if (!GaitData.bDownAwakePose)
	{
		// Senseless or dead, a hand still closed round what it holds stays closed on it.
		ApplyFingers(CSPose, Bones, LeftFingerBoneNames, FingerFist(0), FistCurlSignLeft, 0.f);
		ApplyFingers(CSPose, Bones, RightFingerBoneNames, FingerFist(1), FistCurlSignRight, 0.f);
		return;
	}
	// Lying awake: the waist, the neck and the head turn to where it looks, and the fists are held up and thrown as standing,
	// all about the chest as it lies (the gait has put their places about a standing chest).
	const float TwistPerBone = BoneNameSet.Spine.Num() > 0 ? GaitData.SpineTwistYaw / BoneNameSet.Spine.Num() : 0.f;
	for (const FName& Spine : BoneNameSet.Spine)
	{
		Turn(Spine, FRotator(0.f, TwistPerBone, 0.f));
	}
	Turn(BoneNameSet.Neck, GaitData.NeckLookRotation);
	Turn(BoneNameSet.Head, GaitData.HeadLookRotation);
	// A hand held to a hurt place, carried from the chest as it lies onto the chest of this pose.
	const FCompactPoseBoneIndex Chest = ResolveCompactBone(Bones, TEXT("spine_05"));
	const FTransform ChestPose = Chest.IsValid() ? CSPose.GetComponentSpaceTransform(Chest) : FTransform::Identity;
	for (int32 Slot = 0; Slot < 2 && Chest.IsValid(); ++Slot)
	{
		const FVector OutwardMesh = ActorToMesh.RotateVector(Slot == 0 ? -FVector::RightVector : FVector::RightVector);
		const FVector HandWorld = MeshToWorld.TransformPosition(ChestPose.TransformPosition(GaitData.ClutchChestLocal[Slot]));
		GaitData.ClutchPalmWorld[Slot] = MeshToWorld.TransformVectorNoScale(ChestPose.TransformVectorNoScale(GaitData.ClutchPalmChest[Slot]));
		GaitData.ClutchFingersWorld[Slot] = MeshToWorld.TransformVectorNoScale(ChestPose.TransformVectorNoScale(GaitData.ClutchFingersChest[Slot]));
		ApplyArmReach(CSPose, Bones, Slot == 0 ? BoneNameSet.LeftHumerus : BoneNameSet.RightHumerus, Slot == 0 ? BoneNameSet.LeftRadius : BoneNameSet.RightRadius, Slot == 0 ? BoneNameSet.LeftHand : BoneNameSet.RightHand,
			HandWorld, GaitData.ClutchDownAlpha[Slot], OutwardMesh, ActorToMesh.RotateVector(-FVector::UpVector), ActorToMesh.RotateVector(FVector::ForwardVector),
			Slot == 0 ? GaitData.LeftElbowHint : GaitData.RightElbowHint, Slot == 0 ? GaitData.LeftElbowHintAlpha : GaitData.RightElbowHintAlpha);
	}
	ApplyFistArm(CSPose, Bones, BoneNameSet.RightHumerus, BoneNameSet.RightRadius, BoneNameSet.RightHand, GaitData.FistArmHandWorld[1], GaitData.FistArmElbowWorld[1], GaitData.FistArmAlpha[1], GaitData.FistArmTurn[1],
		GaitData.FistArmArmed[1], GaitData.FistArmBladeAhead[1], GaitData.FistArmItemInHand[1], GaitData.FistArmBladeBendDegrees,
		FVector::ZeroVector, GaitData.FistArmBladeAim[1], GaitData.FistArmBladeWristUp[1], MeshToWorld.InverseTransformVectorNoScale(GaitData.FistArmBladeLean[1]),
		MeshToWorld.InverseTransformVectorNoScale(GaitData.FistArmBladeAimWay[1]));
	ApplyFistArm(CSPose, Bones, BoneNameSet.LeftHumerus, BoneNameSet.LeftRadius, BoneNameSet.LeftHand, GaitData.FistArmHandWorld[0], GaitData.FistArmElbowWorld[0], GaitData.FistArmAlpha[0], GaitData.FistArmTurn[0],
		GaitData.FistArmArmed[0], GaitData.FistArmBladeAhead[0], GaitData.FistArmItemInHand[0], GaitData.FistArmBladeBendDegrees,
		FVector::ZeroVector, GaitData.FistArmBladeAim[0], GaitData.FistArmBladeWristUp[0], MeshToWorld.InverseTransformVectorNoScale(GaitData.FistArmBladeLean[0]),
		MeshToWorld.InverseTransformVectorNoScale(GaitData.FistArmBladeAimWay[0]));
	AlignElbow(CSPose, Bones, 0, GaitData.ClutchHandAlpha[0] * 1.5f);
	AlignElbow(CSPose, Bones, 1, GaitData.ClutchHandAlpha[1] * 1.5f);
	ApplyClutchHand(CSPose, RefCSPose, Bones, 0);
	ApplyClutchHand(CSPose, RefCSPose, Bones, 1);
	ApplyForearmTwist(CSPose, RefCSPose, Bones, BoneNameSet.LeftRadius, BoneNameSet.LeftHand, TEXT("_l"));
	ApplyForearmTwist(CSPose, RefCSPose, Bones, BoneNameSet.RightRadius, BoneNameSet.RightHand, TEXT("_r"));
	// Where this pose has the hands on its chest, for the dev watch.
	for (int32 Slot = 0; Slot < 2 && Chest.IsValid(); ++Slot)
	{
		const FCompactPoseBoneIndex HandBone = ResolveCompactBone(Bones, Slot == 0 ? BoneNameSet.LeftHand : BoneNameSet.RightHand);
		if (HandBone.IsValid())
		{
			PoseHandOnChest[Slot] = CSPose.GetComponentSpaceTransform(Chest).InverseTransformPosition(CSPose.GetComponentSpaceTransform(HandBone).GetLocation());
			PoseArmWorld[Slot][0] = CSPose.GetComponentSpaceTransform(ResolveCompactBone(Bones, Slot == 0 ? BoneNameSet.LeftHumerus : BoneNameSet.RightHumerus)) * MeshToWorld;
			PoseArmWorld[Slot][1] = CSPose.GetComponentSpaceTransform(ResolveCompactBone(Bones, Slot == 0 ? BoneNameSet.LeftRadius : BoneNameSet.RightRadius)) * MeshToWorld;
			PoseArmWorld[Slot][2] = CSPose.GetComponentSpaceTransform(HandBone) * MeshToWorld;
		}
	}
	ApplyFingers(CSPose, Bones, LeftFingerBoneNames, FingerFist(0), FistCurlSignLeft, GaitData.PointAlpha[0]);
	ApplyFingers(CSPose, Bones, RightFingerBoneNames, FingerFist(1), FistCurlSignRight, GaitData.PointAlpha[1]);
	ApplyPointingFinger(CSPose, Bones, 0);
	ApplyPointingFinger(CSPose, Bones, 1);
}

UAedirGaitComponent* UAedirProceduralAnimInstance::GetGaitComponent() const
{
	return GaitComponent;
}

FVector UAedirProceduralAnimInstance::DevGetPoseBlade(int32 Stage, int32 HandSlot)
{
	return GetProxyOnGameThread<FAedirProceduralAnimProxy>().DevBladeWorld[FMath::Clamp(Stage, 0, 2)][FMath::Clamp(HandSlot, 0, 1)];
}

FVector UAedirProceduralAnimInstance::GetPoseHandOnChest(int32 HandSlot)
{
	return GetProxyOnGameThread<FAedirProceduralAnimProxy>().PoseHandOnChest[FMath::Clamp(HandSlot, 0, 1)];
}

FTransform UAedirProceduralAnimInstance::GetPoseArmWorld(int32 HandSlot, int32 Part)
{
	return GetProxyOnGameThread<FAedirProceduralAnimProxy>().PoseArmWorld[FMath::Clamp(HandSlot, 0, 1)][FMath::Clamp(Part, 0, 2)];
}

FString UAedirProceduralAnimInstance::DevWrists()
{
	const FAedirProceduralAnimProxy& Proxy = GetProxyOnGameThread<FAedirProceduralAnimProxy>();
	return FString::Printf(TEXT("wrist L wanted %.0f clamp %d, R wanted %.0f clamp %d"), Proxy.DevWristWanted[0], Proxy.DevWristClamped[0], Proxy.DevWristWanted[1], Proxy.DevWristClamped[1]);
}

FQuat UAedirProceduralAnimInstance::DevGetPoseHand(int32 HandSlot)
{
	return GetProxyOnGameThread<FAedirProceduralAnimProxy>().DevHandWorld[FMath::Clamp(HandSlot, 0, 1)];
}

void UAedirProceduralAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();

	RefreshGaitComponent();
}

void UAedirProceduralAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	if (!GaitComponent)
	{
		RefreshGaitComponent();
	}
}

FAnimInstanceProxy* UAedirProceduralAnimInstance::CreateAnimInstanceProxy()
{
	return new FAedirProceduralAnimProxy(this);
}

void UAedirProceduralAnimInstance::RefreshGaitComponent()
{
	const AAedirCreature* Creature = Cast<AAedirCreature>(GetOwningActor());
	GaitComponent = Creature ? Creature->Gait.Get() : nullptr;
}
