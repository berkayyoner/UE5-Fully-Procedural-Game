#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "AedirGaitComponent.generated.h"

enum class EAedirWoundType : uint8;

class AAedirCreature;
class UAedirBalanceComponent;
class UAedirCharacterMovementComponent;
class UAedirCombatComponent;
class UAedirInteractionComponent;
class USkeletalMeshComponent;
enum class EAedirHand : uint8;

USTRUCT(BlueprintType)
struct AEDIR_API FAedirGaitState
{
	GENERATED_BODY()

	// False while ragdolled or before the gait has been initialised; the procedural pose is skipped then.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	bool bProceduralActive = false;

	// A body down and loose: its weak muscles pull it to a slack, half-bent shape, not to the stiff reference pose.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	bool bLimpPose = false;
	// Lying awake: the limp pose also looks about and holds up the fists.
	bool bDownAwakePose = false;
	// A hand held to a hurt place: how much it lies flat on it, the way the palm faces (into the body) and the fingers point.
	float ClutchHandAlpha[2] = { 0.f, 0.f };
	FVector ClutchPalmWorld[2] = { FVector::ZeroVector, FVector::ZeroVector };
	FVector ClutchFingersWorld[2] = { FVector::ZeroVector, FVector::ZeroVector };
	// How much of its own sideways bend a holding hand's wrist keeps (0: none, the hand in line with the forearm that way).
	float ClutchWristSideShare = 0.f;
	// And how far its wrist bends and turns on the forearm at most (degrees), and how fast it may turn (degrees a second).
	float ClutchWristBendDegrees = 55.f;
	float ClutchWristTwistDegrees = 75.f;
	float ElbowPoleTurnSpeed = 360.f;
	float ClutchWristTwistSpeed = 360.f;
	// Lying, the same hold in the chest's own frame, for a pose worked out about a standing chest.
	float ClutchDownAlpha[2] = { 0.f, 0.f };
	FVector ClutchChestLocal[2] = { FVector::ZeroVector, FVector::ZeroVector };
	FVector ClutchPalmChest[2] = { FVector::ZeroVector, FVector::ZeroVector };
	FVector ClutchFingersChest[2] = { FVector::ZeroVector, FVector::ZeroVector };
	// A hand reaching across the body: how far its shoulder blade is drawn forward round the chest (degrees, left, right).
	float ClavicleForwardDegrees[2] = { 0.f, 0.f };

	// The face, each 0 to 1: hurting, straining, set for a fight, slack (out cold or dead), the lids shut in a blink.
	float FacePain = 0.f;
	float FaceEffort = 0.f;
	float FaceFight = 0.f;
	float FaceSlack = 0.f;
	float FaceBlink = 0.f;
	// Where the eyes look and how much (0: straight ahead), and how far they turn at most each way (degrees), and the turn the
	// face rig takes at full.
	FVector EyeTargetWorld = FVector::ZeroVector;
	// The way there in the head bone's own frame, as the head really is.
	FVector EyeDirInHead = FVector::ZeroVector;
	float EyeTargetAlpha = 0.f;
	float EyeMaxSideDegrees = 30.f;
	float EyeMaxUpDegrees = 20.f;
	float EyeMaxDownDegrees = 25.f;
	float EyeFullDegrees = 35.f;

	// Hauled up off the ground by the hips: how far the slack shape gives way to the bends of the step of getting up the
	// body is at, 0 to 1, and those bends in degrees (hips and knees forward, the back bowed forward, the arms raised
	// forward, the elbows bent).
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float HoistPoseShare = 0.f;
	// How much of the slack pose's bends a body down keeps (less once it stretches out to rest).
	float LimpBendShare = 1.f;

	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float HoistHipBend = 0.f;

	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float HoistKneeBend = 0.f;

	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float HoistBackBow = 0.f;

	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float HoistArmRaise = 0.f;

	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float HoistElbowBend = 0.f;

	// The leg put forward getting up (0 the left, 1 the right), how far (0 to 1) and its own hip and knee bends.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	int32 HoistLeadSide = 0;

	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float HoistLead = 0.f;

	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float HoistLeadHipBend = 0.f;

	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float HoistLeadKneeBend = 0.f;

	// Hip offset in cm along the creature up axis, negative = lowered.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float HipOffsetZ = 0.f;

	// Pelvis rotation in actor space: balance lean plus the hip yaw sway of the gait.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	FRotator PelvisRotation = FRotator::ZeroRotator;

	// Ankle targets in world space (ground contact plus ankle height).
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	FVector LeftFootWorld = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	FVector RightFootWorld = FVector::ZeroVector;

	// The height of the ground under each foot, world Z; the toes are never put below it. Far below while there is none to keep
	// to (in the air, kicking, down).
	float LeftGroundZ = -UE_BIG_NUMBER;
	float RightGroundZ = -UE_BIG_NUMBER;

	// World-space sole tilt that aligns the foot with the ground normal. Applied on top of the rest foot pose.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	FRotator LeftFootRot = FRotator::ZeroRotator;

	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	FRotator RightFootRot = FRotator::ZeroRotator;

	// 0 = planted, 1 = at the top of the swing arc.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float LeftFootLift = 0.f;

	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float RightFootLift = 0.f;

	// Off the ground (a jump, a fall) the feet hang loose off the shins, this share of the way (0..1), eased in on take-off
	// and out again on landing so they do not snap between hanging and lying flat.
	float AirFootLoose = 0.f;
	bool bFeetInAir = false;

	// Swing knee flexion in degrees, driven by the lift of the swinging foot.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float KneeBend = 0.f;

	// Arm pitch in degrees, positive swings the arm forward.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float ArmSwingLeft = 0.f;

	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float ArmSwingRight = 0.f;

	// 0..1, rises as balance is lost: the arms spread out to help the body catch itself.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float ArmBalanceSpread = 0.f;

	// 0..1, how much of the arms' rest inward turn is given up while running.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float ArmRunSpread = 0.f;

	// Degrees each upper arm is turned outward about its own length while running, full where the hand passes the waist.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float RunArmTwistLeft = 0.f;

	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float RunArmTwistRight = 0.f;

	// Direction of the blade in each hand and how far the hand turns to it. Zero alpha when no weapon is up.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	FVector LeftWeaponDirWorld = FVector::ForwardVector;

	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	FVector RightWeaponDirWorld = FVector::ForwardVector;

	// The second hand of a two-hand grip closes on the weapon at a point fixed to the hand that carries it. -1 when there is none.
	int32 GripSecondaryHand = -1;
	FVector GripPointInPrimaryHand = FVector::ZeroVector;
	FVector GripBladeInPrimaryHand = FVector::ForwardVector;
	float GripAlpha = 0.f;

	// How far a hanging weapon is kept on the front side of the forearm, for each hand.
	float LeftWristFrontShare = 0.f;
	float RightWristFrontShare = 0.f;

	// How far the blade may go towards the line of the forearm. Which way the elbow points, in the frame of the body.
	float LeftWristMinDegrees = 28.f;
	float RightWristMinDegrees = 28.f;
	float LeftHangDegrees = 30.f;
	float RightHangDegrees = 30.f;
	FVector LeftElbowHint = FVector::ZeroVector;
	FVector RightElbowHint = FVector::ZeroVector;
	float LeftElbowHintAlpha = 0.f;
	float RightElbowHintAlpha = 0.f;

	// How far the arm, not the wrist, points the weapon: the blade keeps one angle to the forearm and the elbow and shoulder
	// turn the forearm to aim it.
	float LeftArmLedShare = 0.f;
	float RightArmLedShare = 0.f;

	// How far the second hand has turned over to lie on top of the weapon, for half-swording.
	float GripOverhand = 0.f;

	// A big object in both hands: both palms lie on its sides.
	FVector ObjectCenterWorld = FVector::ZeroVector;
	float ObjectRadiusCm = 0.f;
	float ObjectAlpha = 0.f;

	// How far a kicking foot is stretched, its toes pointed on along the shin.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float KickToePoint = 0.f;

	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	bool KickLeftLeg = false;

	// Which way the kick goes, and how far the kicking leg's knee keeps to the front of the leg however high it is.
	FVector KickDirectionWorld = FVector::ForwardVector;
	float KickKneeShare = 0.f;

	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float LeftWeaponAimAlpha = 0.f;

	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float RightWeaponAimAlpha = 0.f;

	// Elbow flexion in degrees.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float ElbowBend = 0.f;

	// Reach blend per arm, 0 = free swinging, 1 = fully reaching for the target.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float LeftArmReachAlpha = 0.f;

	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float RightArmReachAlpha = 0.f;

	// How much of each hand's reach (left, right) is for something to do with it, a thing to take, a hurt place, the ground:
	// the hand opens for that. An empty hand only held ready beside a blade is not at anything.
	float HandJobAlpha[2] = { 0.f, 0.f };

	// Hand reach targets in world space, valid while the matching reach alpha is above zero.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	FVector LeftReachTargetWorld = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	FVector RightReachTargetWorld = FVector::ZeroVector;

	// Fist blend per hand, 0 = open, 1 = fully curled. Only rises while the hand is empty and guarding.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float FistAlphaLeft = 0.f;

	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float FistAlphaRight = 0.f;

	// How far each hand points with its first finger, and how sad the face is.
	float PointAlpha[2] = { 0.f, 0.f };
	float FaceSad = 0.f;

	// The rebuilt fists (UAedirFistArms): how far each arm is in their guard, and where they put its fist and its elbow.
	float FistArmAlpha[2] = { 0.f, 0.f };
	FVector FistArmHandWorld[2] = { FVector::ZeroVector, FVector::ZeroVector };
	FVector FistArmElbowWorld[2] = { FVector::ZeroVector, FVector::ZeroVector };
	float FistArmTurn[2] = { 0.f, 0.f };
	// A blade held in an arm the fists move: how far its point is brought round ahead, and how it lies in the hand.
	bool FistArmArmed[2] = { false, false };
	float FistArmBladeAhead[2] = { 0.f, 0.f };
	// How far the wrist brings a blade's point round ahead (0..1), and bends it up (degrees, down negative).
	float FistArmBladeAim[2] = { 0.f, 0.f };
	float FistArmBladeWristUp[2] = { 0.f, 0.f };
	// Which way (world) a blade's knuckle row leans.
	FVector FistArmBladeLean[2] = { FVector::UpVector, FVector::UpVector };
	FVector FistArmBladeAimWay[2] = { FVector::ForwardVector, FVector::ForwardVector };
	// How far each blade is cutting in one flat turn, and how far and how fast the forearm rolls to lay it flat.
	float FistArmBladeFlat[2] = { 0.f, 0.f };
	float FistArmFlatRollMostDegrees = 90.f;
	float FistArmFlatRollHz = 8.f;
	FQuat FistArmItemInHand[2] = { FQuat::Identity, FQuat::Identity };
	// Where the held blade's grip is in the hand's frame (its root, the blade running on along its X).
	FVector FistArmItemPlace[2] = { FVector::ZeroVector, FVector::ZeroVector };
	// The left hand on the grip of the blade in the right hand, and how far below the right hand it closes.
	float FistArmGripAlpha = 0.f;
	float FistArmGripGapCm = 9.f;
	// How far up the point of a blade held up looks (share of up to ahead), and how far its wrist bends to bring it there.
	float FistArmBladeUpShare = 0.7f;
	float FistArmBladeBendDegrees = 45.f;
	float FistArmBladeSideDegrees = 35.f;
	float FistArmElbowFreeDegrees = 60.f;
	// Degrees the upper back is rounded forward in a fight stance, the neck and head held up against it.
	float SpineCurlDegrees = 0.f;
	// The way across a held two-edged blade its flat faces, in the item's own frame (zero when it is not one).
	FVector FistArmItemFlat[2] = { FVector::ZeroVector, FVector::ZeroVector };
	// The way across a held axe's or halberd's haft its bit points, in the item's own frame (zero for a blade with two edges):
	// the edge lead turns that one edge first, not either.
	FVector FistArmItemBit[2] = { FVector::ZeroVector, FVector::ZeroVector };
	// Where the held blade's middle is in its hand's frame, and UAedirFistArms' edge lead: the most the wrist turns the
	// blade about its length, the middle's speeds (cm/s) from none to all of it, and how fast it follows (a second).
	FVector FistArmBladeMiddleInHand[2] = { FVector::ZeroVector, FVector::ZeroVector };
	float FistArmEdgeLeadMaxDegrees = 0.f;
	FVector2D FistArmEdgeLeadSpeedMinMax = FVector2D(150.f, 400.f);
	float FistArmEdgeLeadRate = 60.f;
	float FistArmEdgeLeadMaxDegreesPerSecond = 1200.f;
	// An axe's bit is turned to lead only when it is no further round than this (degrees); further, its back leads instead.
	float FistArmBitFirstMostDegrees = 110.f;
	// A blade caught fast in something fixed: its hand keeps the turn it had as it bit.
	bool FistArmCaught[2] = { false, false };
	// ...all of that turn while caught, easing to none once the wood lets go, so the wrist does not jump.
	float FistArmCaughtWristHold[2] = { 0.f, 0.f };

	// Fighting stance blend, 0 = relaxed, 1 = fully in stance.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float StanceAlpha = 0.f;

	// Total forward (negative) or backward (positive) torso pitch in degrees, FRotator convention.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float SpineLeanPitch = 0.f;

	// Total torso yaw in degrees, distributed evenly over the spine chain.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float SpineTwistYaw = 0.f;

	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	FRotator HeadLookRotation = FRotator::ZeroRotator;

	// How far blows have knocked the head on its neck, on top of where it looks.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	FRotator HeadHitSway = FRotator::ZeroRotator;

	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	FRotator NeckLookRotation = FRotator::ZeroRotator;

	// Gait cycle in [0, 1). Left foot is at Phase, right foot at Phase + 0.5.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float Phase = 0.f;

	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	bool bStepping = false;

	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	bool bTurningInPlace = false;

	// Breathing cycle in [0, 1). Advances faster while exerted.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float BreathPhase = 0.f;

	// Breathing exertion in [0, 1], from low stamina and running.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float BreathExertion = 0.f;

	// 1 while alive, 0 while dead. Scales the idle, breathing, rest and inertia terms.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float MotionAlpha = 1.f;

	// How far a foot left behind the hip peels its heel off the ground: fully while walking or running, as at the end of a
	// step; standing still (in the stance too) not at all, both feet flat.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float HeelPeelShare = 0.f;

	// Lateral pelvis offset in cm along the character right axis, from idle weight shift and gait sway.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float HipLateralOffset = 0.f;

	// Forward shift of the pelvis in cm while reaching for something low, so the shoulder gets over the item.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float HipForwardOffset = 0.f;

	// Pelvis roll in degrees from idle sway and the gait weight shift. Added to PelvisRotation.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float PelvisRollDegrees = 0.f;

	// Upper spine roll in degrees that counters the pelvis roll.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float SpineCounterRollDegrees = 0.f;

	// Head roll in degrees that keeps the look direction against the pelvis roll.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float HeadStabilizeRollDegrees = 0.f;

	// Torso roll in degrees from acceleration and turn rate, distributed over the spine chain. Positive leans right.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float SpineLeanRoll = 0.f;

	// The bend of a blow on the trunk (pitch forward negative, roll, twist; degrees), taken in the lowest HitLeanSpineBones of
	// the spine only, so the body gives at the belly and the lower chest and the chest and shoulders ride on it unbent.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	FRotator HitLean = FRotator::ZeroRotator;

	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	int32 HitLeanSpineBones = 3;

	// How far the knees point up instead of forward, for feet drawn in towards hips sat on the ground.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Gait")
	float KneeUpShare = 0.f;
};

// Plain bone name copy consumed by the animation proxy on the worker thread.
struct FAedirGaitBoneNames
{
	FName Pelvis;
	TArray<FName> Spine;
	FName Neck;
	FName Head;
	FName LeftClavicle;
	FName LeftHumerus;
	FName LeftRadius;
	FName LeftHand;
	FName LeftFemur;
	FName LeftTibia;
	FName LeftFoot;
	FName LeftBall;
	FName RightClavicle;
	FName RightHumerus;
	FName RightRadius;
	FName RightHand;
	FName RightFemur;
	FName RightTibia;
	FName RightFoot;
	FName RightBall;
};

UCLASS(ClassGroup=(Aedir), meta=(BlueprintSpawnableComponent))
class AEDIR_API UAedirGaitComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	// Moved at once somewhere else: the feet are set down anew under the body, not left planted where it was.
	void ResetFooting();

	UAedirGaitComponent();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	const FAedirGaitState& GetGaitState() const;
	// A foot is in the air on a step (setting the feet, walking, or catching the weight).
	bool IsPlacingFoot() const { return bSwinging[0] || bSwinging[1]; }

private:
	// Thickness (cm) of what is worn over the hips and waist, for the running arms' clearance.
	float WaistWornThicknessCm() const;
public:
	void FillBoneNames(FAedirGaitBoneNames& OutNames) const;
	// How far a hand holds onto a hurt place (0 to 1) and where that place is in the world.
	float GetClutchHold(int32 Slot, FVector& OutPlace) const { OutPlace = ClutchPlace[Slot & 1]; return ClutchAlpha[Slot & 1]; }

	UFUNCTION(BlueprintPure, Category="Aedir|Gait")
	FAedirGaitState GetGaitStateBP() const;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Gait|Bones")
	FName PelvisBoneName = FName(TEXT("pelvis"));

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Gait|Bones")
	TArray<FName> SpineBoneNames = { FName(TEXT("spine_01")), FName(TEXT("spine_02")), FName(TEXT("spine_03")), FName(TEXT("spine_04")), FName(TEXT("spine_05")) };

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Gait|Bones")
	FName NeckBoneName = FName(TEXT("neck_01"));

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Gait|Bones")
	FName HeadBoneName = FName(TEXT("head"));

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Gait|Bones")
	FName LeftClavicleBoneName = FName(TEXT("clavicle_l"));

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Gait|Bones")
	FName LeftHumerusBoneName = FName(TEXT("upperarm_l"));

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Gait|Bones")
	FName LeftRadiusBoneName = FName(TEXT("lowerarm_l"));

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Gait|Bones")
	FName LeftHandBoneName = FName(TEXT("hand_l"));

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Gait|Bones")
	FName LeftFemurBoneName = FName(TEXT("thigh_l"));

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Gait|Bones")
	FName LeftTibiaBoneName = FName(TEXT("calf_l"));

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Gait|Bones")
	FName LeftFootBoneName = FName(TEXT("foot_l"));

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Gait|Bones")
	FName LeftBallBoneName = FName(TEXT("ball_l"));

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Gait|Bones")
	FName RightClavicleBoneName = FName(TEXT("clavicle_r"));

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Gait|Bones")
	FName RightHumerusBoneName = FName(TEXT("upperarm_r"));

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Gait|Bones")
	FName RightRadiusBoneName = FName(TEXT("lowerarm_r"));

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Gait|Bones")
	FName RightHandBoneName = FName(TEXT("hand_r"));

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Gait|Bones")
	FName RightFemurBoneName = FName(TEXT("thigh_r"));

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Gait|Bones")
	FName RightTibiaBoneName = FName(TEXT("calf_r"));

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Gait|Bones")
	FName RightFootBoneName = FName(TEXT("foot_r"));

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Gait|Bones")
	FName RightBallBoneName = FName(TEXT("ball_r"));

	// On a broken leg the body limps: while that leg takes the weight the hips sink this far and roll towards it, the trunk
	// leans the other way to spare it, and the broken foot is lifted only this share as high and set down short.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Limp")
	float LimpDipCm = 7.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Limp")
	float LimpRollDegrees = 7.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Limp")
	float LimpTrunkRollDegrees = 9.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Limp")
	float LimpLiftShare = 0.45f;

	// Standing still, this much of the weight is kept off the broken leg: the hips stand over the sound one.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Limp")
	float LimpStandSideCm = 5.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float StrideWalkCm = 105.f;

	// A full run's stride; shorter means quicker steps at the same speed. Walking keeps StrideWalkCm.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float StrideRunCm = 200.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float SideStrideScale = 0.85f;

	// Running sideways (and on the diagonal, by how sideways it is) the stride is shortened further by this share, and only
	// this share of the side-stepping foot widening is kept, so the legs do not open wide. Forward and back runs are untouched.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait", meta=(ClampMin="0.2", ClampMax="1"))
	float SideRunStrideScale = 0.7f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait", meta=(ClampMin="0", ClampMax="1"))
	float SideRunWidenKeepShare = 0.4f;

	// Running backward the stride is shortened further by this share (on top of BackStrideScale): shorter, quicker steps at
	// the same speed. Walking backward is untouched.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait", meta=(ClampMin="0.2", ClampMax="1"))
	float BackRunStrideScale = 0.65f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float BackStrideScale = 0.85f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float AthleticsStrideDivisor = 400.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float MovingSpeedThreshold = 25.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float TurnStepCyclesPerSecond = 1.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float SwingFractionWalk = 0.47f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float SwingFractionRun = 0.46f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float BaseStepHeightCm = 8.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float StepHeightSpeedBonusCm = 6.f;

	// Extra foot lift at a full run, so the stride arcs high like a real run.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float RunStepHeightBonusCm = 20.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float MaxStepHeightCm = 45.f;

	// A stepping foot's toes are kept off the ground by at least this share of how high its ankle has been lifted, so a foot
	// swung through from behind does not drag them along with the foot hanging toes down.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait", meta=(ClampMin="0", ClampMax="1"))
	float SwingToeClearanceShare = 0.6f;

	// A foot off the ground (in the air, stepping, peeling up behind) points its toes this share of the way a planted foot
	// does, the way the body faces, and not round with the hips the shin carries: 0 lets it turn with the hips, as in a fight
	// stance's turned hips, where it pointed sideways in a jump.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait", meta=(ClampMin="0", ClampMax="1"))
	float LooseFootFacingShare = 1.f;

	// That turn of a loose foot is about the shin's own line and goes no further than this (degrees): with the knee's
	// hinge across its plane the toes are already near the planted way, and a foot flicked up behind, toes down, is left be.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait", meta=(ClampMin="0", ClampMax="180"))
	float LooseFootFacingMaxDegrees = 40.f;

	// The share (0..1) of the way the thigh and the shin are each turned about their own line so the knee's hinge lies
	// across the plane the knee bends in. 0 leaves them the twist the hips' turn or a crouch's pitch gave them, which a
	// foot hanging off the shin points off with (sideways in a fight stance's step, backwards in a crouched step).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait", meta=(ClampMin="0", ClampMax="1"))
	float LegKneePlaneTwistShare = 1.f;

	// How fast (1/s) the feet go loose off the shins on leaving the ground in a jump or fall, and flat again on landing,
	// where the ground itself already lays them down.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait", meta=(ClampMin="0.1"))
	float AirFootLooseInterpSpeed = 8.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait", meta=(ClampMin="0.1"))
	float AirFootLandInterpSpeed = 20.f;

	// How early in a step the foot is highest: 1 halfway, less sooner (0.7 at about 37% of the step).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait", meta=(ClampMin="0.3", ClampMax="1"))
	float StepLiftEarlyExponent = 0.7f;

	// Crouched, the feet are lifted this much higher (cm, all of it fully down), so they clear the ground under bent knees
	// instead of shuffling along it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float CrouchStepHeightBonusCm = 9.f;

	// Crouched, the strides are at least this share of a walking one, slow as it goes, so it steps rather than shuffles.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait", meta=(ClampMin="0", ClampMax="1"))
	float CrouchStrideShare = 0.7f;

	// Faster than walking, the next foot may leave the ground before the other is down, both off it for a moment, once the
	// body has carried it RunFlightTriggerShare of its usual step away (at a full run; more than that just past walking).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float RunFlightTriggerShare = 0.9f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float StairProbeDistanceCm = 35.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float StairHeightForShorteningCm = 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float StairStrideMultiplier = 0.7f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float StairFactorInterpSpeed = 6.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float HipHalfWidthCm = 8.5f;

	// A step comes down no nearer than this to any part of somebody getting up (cm).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait", meta=(ClampMin="0"))
	float RiserRoomCm = 24.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float AnkleHeightCm = 8.f;

	// The ground's surface stands a little over its collision on average (its pebbles and clods): the feet are set down
	// this much higher, so they stand on it rather than in it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float FootGroundLiftCm = 0.3f;

	// The heel of a foot left behind comes down this fast (shares a second) once the body stops, and peels up as fast again.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float HeelPeelInterpSpeed = 6.f;

	// A foot is set only where it can stand (aedir.FootOffWalls): on ground no steeper than FootMostSlopeDegrees, no higher
	// over the body's ground than FootMostRiseCm (a knee), and, raised more than FootRoomFromRiseCm, wide enough for the foot
	// (FootHalfLengthCm to one side at least) with FootHeadroomCm free over it; and never past a wall, but at least
	// FootWallRoomCm short of it. Elsewhere it comes down nearer the body.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Footing", meta=(ClampMin="20", ClampMax="85", Units="deg"))
	float FootMostSlopeDegrees = 50.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Footing", meta=(ClampMin="5", Units="cm"))
	float FootMostRiseCm = 50.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Footing", meta=(ClampMin="0", Units="cm"))
	float FootRoomFromRiseCm = 12.f;

	// A place too steep to stand on is the side of a stone: its top is looked for up to this much further on (aedir.StepOver).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Footing", meta=(ClampMin="0", Units="cm"))
	float FootFurtherMostCm = 36.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Footing", meta=(ClampMin="0", Units="cm"))
	float FootHalfLengthCm = 9.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Footing", meta=(ClampMin="0", Units="cm"))
	float FootHeadroomCm = 40.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Footing", meta=(ClampMin="0", Units="cm"))
	float FootWallRoomCm = 14.f;

	// Only a cut this deep (share of the way to the bone) bends the body over it: not at all up to X, in full from Y on. A cut
	// just through the skin into the muscle is 0.25 deep.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Pain")
	FVector2D PainWoundDeepMinMax = FVector2D(0.35, 0.5);

	// Things no higher than this over the ground (a knee; for a body of size 1) are walked onto and over (aedir.StepOver).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Footing", meta=(ClampMin="5", Units="cm"))
	float StepOntoCm = 52.f;

	// With one foot more than this over the other, it is on a step, and the hips go with the foot that carries (aedir.StepOver).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Footing", meta=(ClampMin="1", Units="cm"))
	float HipStepFromCm = 8.f;

	// Stepping down, the hips go this share of the way down over the carrying leg's bending knee before the foot is on the
	// ground, so the leg reaches it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Footing", meta=(ClampMin="0", ClampMax="1"))
	float StepDownHipShare = 0.65f;

	// On a step the hips rise and sink no faster than this, X standing to Y at a full run.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Footing", meta=(Units="cm/s"))
	FVector2D StepHipSpeedMinMax = FVector2D(140.0, 340.0);

	// The capsule goes up or down a step in one frame: more than this off the slope it walks on, and the body stays where it
	// was and follows as the legs carry it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Footing", meta=(ClampMin="0.5", Units="cm"))
	float StepJumpCm = 2.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float GroundTraceUpCm = 60.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float GroundTraceDownCm = 120.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float FootAlignInterpSpeed = 14.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float MaxFootTiltDegrees = 35.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float HipRunLoweringCm = 6.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float HipBounceCm = 2.f;

	// Factor on the pelvis bounce at a full run.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float HipBounceRunScale = 2.f;

	// Going sideways or back the strides are shorter and harder, so the pelvis bounces less: the bounce is scaled by the
	// way's share of the top speed raised to this power (0 = the same bounce every way, 2 = a sideways run at 0.63 of the
	// speed bounces 0.4 as much).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait", meta=(ClampMin="0"))
	float HipBounceWayShareExponent = 2.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float HipDynamicMinCm = -40.f;

	// How much of the way to the lower foot the pelvis sinks when the feet stand at different heights.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float HipLowerFootShare = 0.85f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float HipDynamicMaxCm = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float HipOffsetInterpSpeed = 10.f;

	// Pelvis drop in cm that counts as a full reach-down; scales the knee bend and torso lean.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float ReachLowerMaxCm = 60.f;

	// Extra foot spacing at a full crouch, and again at a full low reach, as a share of the normal hip width.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float CrouchFootWidenShare = 0.3f;

	// Crouched in a fight stance, or with the fists up, this share of the stance's own widening of the feet is kept: at 0 the
	// feet stand as wide as a crouch alone sets them, the stance's step forward and back kept.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Crouch", meta=(ClampMin="0", ClampMax="1"))
	float CrouchStanceWidthShare = 0.f;

	// Forward bend of the spine at a full crouch.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float CrouchSpineLeanDegrees = 62.f;

	// Crouched, the neck and the head are lifted back by this much in all (degrees), the neck taking this share of it, so
	// the face still looks on ahead over the bent back.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Crouch")
	float CrouchHeadLiftDegrees = 38.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Crouch", meta=(ClampMin="0", ClampMax="1"))
	float CrouchHeadLiftNeckShare = 0.45f;

	// On one leg for a kick the body cannot keep moving at its full pace: its top speed is brought down to this share of it, the
	// planted foot braking the body, so a kick on the move carries it on a little and slows rather than throwing it past its foot.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Kick", meta=(ClampMin="0", ClampMax="1"))
	float KickMoveSpeedShare = 0.4f;

	// Crouched and not in a fight stance, the elbows are kept bent this much, the arms drawn in to the body as one creeping.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Crouch", meta=(ClampMin="0"))
	float CrouchElbowBendDegrees = 55.f;

	// Speed of the fighting stance blend in and out.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Stance")
	float StanceInterpSpeed = 8.f;

	// Pelvis drop in cm at a full fighting stance.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Stance")
	float StanceHipLowerCm = 20.f;

	// Extra knee flexion in degrees at a full fighting stance.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Stance")
	float StanceKneeBendDegrees = 34.f;

	// Multiplier on the foot home half-width at a full fighting stance.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Stance")
	float StanceFootWidthMultiplier = 2.55f;

	// Forward shift in cm of the lead foot's home location at a full fighting stance. The rear foot moves back by half of it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Stance")
	float StanceLeadFootForwardCm = 38.f;

	// With the fists (or a blade swung as one) up, the feet take this share of the stance's lead and rear foot offsets, and the
	// hips and knees this share of its drop and bend; the feet do not go wider.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Stance", meta=(ClampMin="0", ClampMax="1"))
	float FistStanceFootShare = 0.95f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Stance", meta=(ClampMin="0", ClampMax="1"))
	float FistStanceBendShare = 0.4f;

	// In a fight stance, with fists or a weapon, the upper back is rounded forward this many degrees (negative arches it
	// back), the head staying up on the foe.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Stance")
	float StanceBackCurlDegrees = 16.f;

	// A weapon's swing turns the hips by this share of the trunk's turn, up to so many degrees.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Stance", meta=(ClampMin="0", ClampMax="1"))
	float SwingHipsShare = 0.65f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Stance")
	float SwingHipsMaxDegrees = 45.f;

	// How far back the rear foot of the stance stands, as a share of how far forward the lead foot goes.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Stance", meta=(ClampMin="0"))
	float StanceRearFootBackShare = 0.8f;

	// Standing in the stance, the rear foot may be this many times further behind its place than any other foot may be off
	// its own before it steps back up to it: it stays where it is, up on its toes.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Stance", meta=(ClampMin="1"))
	float StanceRearToeSlack = 2.5f;

	// Moving, a foot still on the ground this far behind the hips (cm, along the way the body goes) is stepped through at
	// once, out of turn and off the running beat: no leg is left reaching back to where it was put down.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Stepping", meta=(ClampMin="0", Units="cm"))
	float TrailStepBehindCm = 55.f;

	// The trailing-foot check: a foot more than TrailCheckBehindCm behind the hips for longer than TrailCheckSeconds while the
	// body moves counts as a fault (GetTrailFaults; logged with aedir.TrailCheck 1). The test runs fail on any.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Stepping", meta=(ClampMin="0", Units="cm"))
	float TrailCheckBehindCm = 70.f;

	// The fastest a foot swings through (cm/s, a sprinter's about 1000): a trailing foot that would need to go faster to land
	// in its step loses the body its balance, all of it when it falls TrailFallShortCm short.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Stepping", meta=(ClampMin="1", Units="cm/s"))
	float TrailStepFootSpeed = 1000.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Stepping", meta=(ClampMin="1", Units="cm"))
	float TrailFallShortCm = 60.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Stepping", meta=(ClampMin="0", Units="s"))
	float TrailCheckSeconds = 0.35f;

	// Trailing-foot faults counted since play began (see TrailCheckBehindCm).
	int32 GetTrailFaults() const { return TrailFaults; }

	// The feet spread this much wider with the fists' guard fully up.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Stance", meta=(ClampMin="1"))
	float FistStanceWidthMultiplier = 3.1f;

	// Moving in the stance (or with the fists up), this share of its widening of the feet is kept at a walk, and this at a full
	// run: a fighter closing in or running brings the feet in under the body rather than running with the legs spread.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Stance", meta=(ClampMin="0", ClampMax="1"))
	float StanceWalkWidthShare = 0.55f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Stance", meta=(ClampMin="0", ClampMax="1"))
	float StanceRunWidthShare = 0.1f;

	// Walking stride multiplier at a full fighting stance. Running is not affected.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Stance")
	float StanceWalkStrideMultiplier = 0.95f;

	// Forward torso lean in degrees at a full fighting stance.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Stance")
	float StanceSpineLeanDegrees = 9.f;

	// Guard hand position in cm relative to the actor: forward, right, up. Scaled by the actor transform.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Stance")
	FVector GuardHandOffsetLeft = FVector(30.f, -16.f, 50.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Stance")
	FVector GuardHandOffsetRight = FVector(30.f, 16.f, 50.f);

	// In the fight stance an empty hand that is not on guard itself is held ready in front of the chest, the right offset mirrored for the left.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Stance")
	FVector ReadyHandOffsetRight = FVector(22.f, 12.f, 40.f);

	// How far the ready hand goes to that point (0 = left to hang, 1 = held right there).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Stance", meta=(ClampMin="0", ClampMax="1"))
	float ReadyHandShare = 0.8f;

	// With a blade up in one hand, the other, empty hand is held ready this far from its own shoulder in the chest's frame
	// (forward, out to its own side, down; cm for a body of size 1): at the belly, a little out before the body, the elbow
	// bent and the wrist in line with the forearm, rather than hanging near straight. FreeHandBladeShare of the way there.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Stance")
	FVector FreeHandBladeOffset = FVector(26.f, 3.f, 30.f);

	// What each hand's reach is for this frame, worked out as the reach is put together (GaitState.HandJobAlpha).
	mutable float HandJobNow[2] = { 0.f, 0.f };

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Stance", meta=(ClampMin="0", ClampMax="1"))
	float FreeHandBladeShare = 1.f;

	// Tipping over past the feet (the balance's topple), a free arm swings out against the way the body goes: this share of
	// the way at ToppleFallOutsideCm past the edge, less nearer. The hand goes ToppleArmReachCm from its shoulder, against the
	// fall and this much forward, out to its own side and down (ToppleArmWay), so an arm on the near side passes before the
	// body and does not reach through it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Balance", meta=(ClampMin="0", ClampMax="1"))
	float ToppleArmOutShare = 0.7f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Balance", meta=(Units="cm"))
	float ToppleArmReachCm = 50.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Balance")
	FVector ToppleArmWay = FVector(0.3f, 0.5f, 0.6f);

	// A body hurt badly on the head, the neck, the chest, the belly, a side, the groin, a shoulder, an arm or a thigh flinches:
	// the hand that goes there comes out of the fight for ClutchFlinchMinSeconds to ClutchFlinchMaxSeconds, the longer the
	// worse, and is held to the place as far as ClutchBlowShare, while the other hand goes on. A hard blow shows on the face
	// from ClutchBlowMinPush, at its worst at ClutchBlowFullPush, and brings no hand; a bleeding wound counts once it is open skin of at least
	// ClutchFlinchWoundSeverity. The head is held by the hand on its own side; the neck, a shoulder, an arm and the middle of
	// the trunk by the other one, so no hand holds its own arm or shoulder; a side of the low trunk, past ClutchFlankDegrees
	// round from the front, by the one on that side. The back, the back of the neck and of the head, more than
	// ClutchBackCm behind the bone, are left alone; and never a hand holding something. A blow on an arm, as one that is
	// blocked, makes nobody flinch; a wound or a break there does.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	float ClutchBlowMinPush = 180.f;

	// A hurt forearm or hand held by the other hand is brought to it, held up before the body as a hurt hand is: its wrist to
	// this far before the belly (X), out to its own side (Y) and up towards the chest (Z), in cm from the belly bone for a
	// body of size 1.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	FVector OwnArmCradle = FVector(30.f, 4.f, 18.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="0", ClampMax="1"))
	float ClutchFlinchWoundSeverity = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	float ClutchBackCm = 3.f;

	// A place on the head is held at least this far in front of the head's middle: by the ear or behind it, the hand goes to
	// the temple instead of reaching round.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	float ClutchHeadFrontCm = 5.f;

	// The sides of the trunk held by their own hand start this far below the shoulders; above that, up by the shoulder, the
	// other hand comes across.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	float ClutchArmpitBelowCm = 18.f;

	// On its way to the place the hand comes round this far out in front of the body, halfway (cm).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	float ClutchArcCm = 25.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	float ClutchBlowFullPush = 400.f;

	// A hand comes to a grave wound only this long after it was made (s, at random between the two): the shock first.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	FVector2D ClutchAfterSecondsMinMax = FVector2D(0.8f, 1.5f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	float ClutchFlinchMinSeconds = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	float ClutchFlinchMaxSeconds = 2.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="0", ClampMax="1"))
	float ClutchBlowShare = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	float ClutchFlankDegrees = 45.f;

	// Hurt in two places at once, each hand goes to one of them; a new hurt within ClutchSamePlaceCm of a place a hand
	// already holds on the same bone is that hand's to hold, not the other's.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	float ClutchSamePlaceCm = 10.f;

	// Out of the fight stance and not reaching for anything, a hand holds a wound still bleeding (from ClutchWoundMinSeverity
	// up), the stump of a lost arm or thigh, or a broken limb, the worst of them, as far as ClutchWoundShare.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="0", ClampMax="1"))
	float ClutchWoundMinSeverity = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="0", ClampMax="1"))
	float ClutchWoundShare = 1.f;

	// A deep wound in the neck still bleeding (a cut or a stab of ThroatBothHandsSeverity up) makes the body let go of what it
	// holds and press both hands to it, in the fight or not: the first on the wound, the second over it, ThroatSecondHandCm
	// further out and towards its own side.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="0", ClampMax="1"))
	float ThroatBothHandsSeverity = 0.45f;

	// A hand goes only to a grave wound (UAedirWoundComponent::IsGraveWound: deep, deadly), to a stump, or to a broken limb with
	// such a wound on it. A small cut is not held though it bleeds, nor a punch, a blunt hit, a bruise or a closed break: they
	// only show on the face and in the trunk.

	// The only places both hands press: a deep wound on one of BothHandsBones (the neck and the belly). The groin lies on the
	// belly's bones too: within BothHandsGroinCm of a hip joint a place is the leg's, and one hand holds it as it holds the
	// rest of the leg, the other one staying free.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	TArray<FName> BothHandsBones = { TEXT("neck_01"), TEXT("neck_02"), TEXT("spine_01"), TEXT("spine_02"), TEXT("spine_03"), TEXT("pelvis") };

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="0", Units="cm"))
	float BothHandsGroinCm = 14.f;

	// Whether both hands press a deep wound on this bone, HipCm from the nearer hip joint.
	static bool TakesBothHands(FName Bone, float HipCm, const TArray<FName>& Bones, float GroinCm);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="0", Units="cm"))
	float ThroatSecondHandCm = 4.f;

	// A mortal wound (see the balance's MortalWoundBones) is pressed by both hands the same way: off the neck the second
	// hand lies MortalSecondHandCm beside the first, toward its own side; where it cannot get to that, over the first hand,
	// MortalHandStackCm out from it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|MortalWound", meta=(ClampMin="0", Units="cm"))
	float MortalSecondHandCm = 7.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|MortalWound", meta=(ClampMin="0", Units="cm"))
	float MortalHandStackCm = 3.f;

	// The stages of bleeding out from it. Staggering, the hips weave MortalSwayCm side to side at MortalSwayHz. Bent over
	// it, the waist bends MortalBendDegrees forward and the hips go MortalBendHipBackCm back. On its knees the hips stand
	// MortalKneelHipHeightMinMax.Y high on one knee, .X on both (cm, for a body whose hips stand 95 cm high); a kneeling
	// leg's foot lies MortalKneelFoot behind (forward, out, up), the other one's MortalFrontFoot ahead; a foot going there
	// is lifted MortalFootArcCm at the middle of its way. The pose comes in at MortalPoseInSpeed (a share a second).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|MortalWound", meta=(ClampMin="0", Units="cm"))
	float MortalSwayCm = 4.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|MortalWound", meta=(ClampMin="0.01"))
	float MortalSwayHz = 0.45f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|MortalWound", meta=(ClampMin="0", ClampMax="80", Units="deg"))
	float MortalBendDegrees = 25.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|MortalWound", meta=(ClampMin="0", Units="cm"))
	float MortalBendHipBackCm = 6.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|MortalWound")
	FVector2D MortalKneelHipHeightMinMax = FVector2D(52.f, 56.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|MortalWound")
	FVector MortalKneelFoot = FVector(-40.f, 14.f, 6.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|MortalWound")
	FVector MortalFrontFoot = FVector(32.f, 16.f, 8.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|MortalWound", meta=(ClampMin="0", Units="cm"))
	float MortalFootArcCm = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|MortalWound", meta=(ClampMin="0.01"))
	float MortalPoseInSpeed = 0.7f;

	// Going down on its side: the trunk leans this far away from the wound, and out of the bend, at this pace (a share a second).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|MortalWound", meta=(ClampMin="0", ClampMax="60", Units="deg"))
	float MortalSideLeanDegrees = 35.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|MortalWound", meta=(ClampMin="0.01"))
	float MortalSideLeanSpeed = 1.5f;

	// Sagging down from both knees instead (aedir.MortalSag): as the hold eases out the trunk hangs this much further forward
	// and sways this far to either side, this often.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|MortalWound", meta=(ClampMin="0", ClampMax="60", Units="deg"))
	float MortalSagBendDegrees = 20.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|MortalWound", meta=(ClampMin="0", ClampMax="30", Units="deg"))
	float MortalSagSwayDegrees = 7.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|MortalWound", meta=(ClampMin="0.01"))
	float MortalSagSwayHz = 0.35f;

	// How much the hands press the wound of that number now: each hand on it counts from 0 (off it, NearCmMinMax.Y away or
	// more) to 1 (within NearCmMinMax.X, all the way there), so 0 to 2.
	float GetWoundPressHands(int32 WoundId, const FVector2D& NearCmMinMax) const;
	// That hand (0 left, 1 right) lies on a wound now, or is more than half way there.
	bool IsPressingWound(int32 Slot) const { return PressWoundId[Slot] != INDEX_NONE && ClutchAlpha[Slot] > 0.5f; }
	// Dev: each hand's wound, how far it is in and how far off its place, for aedir.MortalLog.
	FString DescribePress() const;

	// Where a foot in the air is going to land, a step of the walk or one out to catch the weight. False when both are down.
	bool GetSwingLanding(FVector& OutLandingWorld) const;

	// A wound held already counts this many times as bad as it is, so the hand stays on it rather than going over to
	// another nearly as bad.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="1"))
	float ClutchKeepBonus = 1.5f;

	// In the fight stance both arms are in use, on guard or with what they hold: a hurt hand, forearm, upper arm or shoulder is
	// not held by the other hand there, and a hand already going to one comes back to the fight. False: held as anywhere.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	bool bClutchArmsInFight = false;

	// How fast the hand goes to a blow just taken, to a wound that goes on hurting, and comes away again, in shares a second.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	float ClutchInSpeed = 5.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	float ClutchWoundInSpeed = 3.f;


	// Just up off the ground, the hands go to a wound only once the body has found its feet.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	bool bClutchWaitsForFeet = true;

	// Holding, the hand goes from one place over to another, or after a place that moves, no faster than this over the body
	// (cm/s), and turns no faster than this (degrees a second).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	float ClutchMoveSpeedCm = 220.f;

	// Walking or running, a hand held to a hurt place follows the place only this quickly (per second, fully at
	// ClutchMovingFullSpeedCm), so it rests over a swinging leg or arm instead of swinging along with every stride; standing
	// it follows at ClutchStillFollowHz.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="0.1"))
	float ClutchMovingFollowHz = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="0.1"))
	float ClutchStillFollowHz = 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="1", Units="cm/s"))
	float ClutchMovingFullSpeedCm = 150.f;

	// An arm the other hand holds on to (its place this near the arm's bones) does not swing as the body walks, nor the arm
	// holding.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="0", Units="cm"))
	float ClutchHeldArmNearCm = 12.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	float ClutchTurnSpeed = 260.f;

	// A place further round the trunk, the neck or a thigh from the front than the first of these is held at that far round;
	// past the second it is not held at all (nobody reaches round behind). Round an arm the front is where the other hand
	// comes from, and a place behind is held from the side (degrees).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	float ClutchRoundHoldDegrees = 75.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	float ClutchRoundGiveUpDegrees = 115.f;

	// A holding arm reaches out to this share of its length; a place up to this much further is held as near as it gets to it,
	// one further off is not (cm).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="0.5", ClampMax="1"))
	float ClutchReachShare = 0.96f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	float ClutchReachSlackCm = 12.f;

	// A holding wrist is never further back than this behind the line of the shoulders, nor further across than this past
	// the other shoulder (cm).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	float ClutchWristBehindMaxCm = 6.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	float ClutchWristAcrossMaxCm = 30.f;

	// A hand holds a place on the trunk or a thigh only where it lands on it and gets there comfortably: its wrist brought
	// in by the reach no further than this from where it should be (cm, for a body of size 1), and its elbow folded no
	// further than this to get there (degrees, 0 straight). Else the other hand goes, if it is free and can; else none.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="0", Units="cm"))
	float ClutchLandMaxCm = 8.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="0", ClampMax="180"))
	float ClutchElbowFoldMaxDegrees = 125.f;

	// Nor a place round the far side of the body, which the arm would have to wrap round the trunk to get to and does not
	// land on: the place's way out turned towards the body's other side no more than this (0 straight ahead, 1 fully aside).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="0", ClampMax="1"))
	float ClutchFarSideMost = 1.f;

	// A hand reaching across to the other side of the trunk holds it no further round than this from the front (degrees):
	// the palm on the front of the far flank, the fingers round its side, the forearm along the belly.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="0", ClampMax="90"))
	float ClutchFarRoundHoldDegrees = 85.f;

	// Nor a place the hand would be held off from: the place it holds no further from the cut than this (cm, for a body of
	// size 1), when the place is brought round to the front.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="0", Units="cm"))
	float ClutchHeldOffCutMaxCm = 8.f;

	// Nor a place round the far side the arm gets to only held out near straight (its elbow folded less than this, degrees,
	// for a place turned at least half way to the far side): its forearm would lie along the belly, and cannot come round it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="0", ClampMax="90", Units="deg"))
	float ClutchFarElbowFoldMinDegrees = 30.f;

	// A hand reaching across to the far side of the body draws its shoulder blade forward round the chest by up to this
	// (degrees; a person's goes some 20 to 30) and turns the chest that way, its own shoulder forward, by up to this
	// (degrees; the chest turns some 30 to 35 on the hips). Both grow as the place turns to the far side.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="0", ClampMax="30", Units="deg"))
	float ClutchShoulderForwardDegrees = 20.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="0", ClampMax="35", Units="deg"))
	float ClutchTrunkTurnDegrees = 15.f;

	// How fast the shoulder blade and the chest come to that and go back (share of the whole a second).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="0.1"))
	float ClutchFarReachSpeed = 2.5f;

	// Where the wrist of a hurt forearm is held before the belly for the other hand to hold it: ahead of the middle of the
	// shoulders, out to its own side and up (cm).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	FVector ClutchCradle = FVector(24.f, -4.f, -26.f);

	// An arm whose hand was cut off at the wrist holds the stump in close: the wrist this share of the way up from the belly
	// (spine_03) to the chest (spine_05), and from there this far ahead, out to its own side and up (cm).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="0", ClampMax="1"))
	float SeveredWristHoldUpShare = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	FVector SeveredWristHold = FVector(16.f, 6.f, 0.f);

	// A hand whose own upper arm is held by the other comes this share of the way there to meet it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="0", ClampMax="1"))
	float ClutchCradleUpperShare = 0.6f;

	// Running, the feet keep an even beat: a foot steps no sooner than RunBeatEarliestShare of the late gap between steps after
	// the other set off, and from RunBeatDueShare of it it goes once it is RunBeatDueTriggerShare of the way to its trigger,
	// so the run does not limp one foot short and one foot long.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Run", meta=(ClampMin="0", ClampMax="1"))
	float RunBeatEarliestShare = 0.88f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Run", meta=(ClampMin="1"))
	float RunBeatDueShare = 1.05f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Run", meta=(ClampMin="0", ClampMax="1"))
	float RunBeatDueTriggerShare = 0.7f;

	// The beat holds a foot back only until it lags RunBeatHoldMostShare of its trigger behind: speeding up, the steps come
	// quicker than the last ones did, and a foot held to the old beat would trail far behind the body.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Run", meta=(ClampMin="1"))
	float RunBeatHoldMostShare = 1.1f;

	// A hurt arm is brought in to be held only for a wound at least this bad (0 to 1) or a broken bone: a scratch or a small
	// cut on the hand is held where it is, the arm used as before.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="0", ClampMax="1"))
	float ClutchCradleLeastSeverity = 0.55f;

	// Lying, a place facing down by at least this much (1 straight down) is under the body, and not held.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="0", ClampMax="1"))
	float ClutchUnderShare = 0.45f;

	// The same for a mortal wound: curled on its side the hands are pressed to it with the place turned this far down.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|MortalWound", meta=(ClampMin="0", ClampMax="1"))
	float MortalUnderShare = 0.95f;

	// Before the chest (from this far above the line of the shoulders to this far below it) a holding wrist is at least this
	// far ahead of that line (cm).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	float ClutchChestAheadCm = 19.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	float ClutchChestTopCm = 6.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	float ClutchChestBottomCm = 35.f;

	// A holding hand bends at the wrist and turns on the forearm no further than this (degrees), the turn no faster than this.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	float ClutchWristBendDegrees = 55.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	float ClutchWristTwistDegrees = 75.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	float ClutchWristTwistSpeed = 360.f;

	// A reaching or holding arm's elbow turns round the arm no faster than this (degrees/s).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="30"))
	float ElbowPoleTurnSpeed = 300.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	float ClutchOutSpeed = 2.5f;

	// Both hands holding places more than this far over the middle of the chest on the other's side would cross the arms:
	// one of them lets go.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="0", Units="cm"))
	float ClutchCrossMarginCm = 3.f;

	// The wrist sits this far off the skin and this far back towards the hand's own side, so the palm lies on the place.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	float ClutchSkinCm = 2.f;

	// Held on a wound this much (0-1), a hand is not driven off it by the body's other arm or weapon: they pass each other.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Gait|Clutch", meta=(ClampMin="0.0", ClampMax="1.0"))
	float ClutchArmPassAlpha = 0.2f;

	// Standing, a holding hand driven this far (cm) off its place, or this far behind the chest, lets go and takes hold anew.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Gait|Clutch")
	float ClutchForcedOffCm = 35.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Gait|Clutch")
	float ClutchBehindCm = 10.f;

	// Lying, an arm whose elbow is off its bend by more than this (degrees) for this long (s) lets go of the place for so long (s).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="0"))
	float ClutchJamDegrees = 45.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="0"))
	float ClutchJamLetGoSeconds = 0.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="0"))
	float ClutchJamRestSeconds = 3.f;

	// How fully a hand held to a hurt place is turned to lie flat on it, the palm onto the skin.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="0", ClampMax="1"))
	float ClutchHandLieShare = 1.f;

	// How much of the sideways bend at the wrist, towards the thumb or the little finger, a holding hand may take on to lie on
	// the place; it still turns and bends up and down at the wrist as it needs.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="0", ClampMax="1"))
	float ClutchWristSideShare = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	float ClutchPalmCm = 7.f;

	// How much of the drop from the shoulder down to a place below it the hand's line keeps: little, so the forearm comes
	// across the trunk and the fingers lie over it sideways, not hanging down from a wrist held up by the shoulder.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="0", ClampMax="1"))
	float ClutchFingersDropShare = 0.3f;

	// Where a holding hand's elbow is led, in the capsule's frame for the left arm (the right one mirrored): out to its own
	// side and a little down, so the forearm lies across the body.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	FVector ClutchElbowHint = FVector(-0.25f, -1.f, -0.45f);

	// How strongly that leads the elbow while the hand holds (across the body, fully).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="0", ClampMax="1"))
	float ClutchElbowHintShare = 0.85f;

	// It leads the elbow not at all for a place this far above the shoulder, and fully from this much below that (cm).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	float ClutchElbowHintAboveCm = 11.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	float ClutchElbowHintFullBelowCm = 6.f;

	// Up at the neck or the face the elbow is led down instead, so it hangs under the hand rather than rising beside it or
	// turning over: from a place this far below the shoulder (cm), fully from this much higher; for a place across the body
	// (the other side of the neck) the elbow comes in before the chest.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	float ClutchElbowHighFromCm = 4.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="1"))
	float ClutchElbowHighFullCm = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	FVector ClutchElbowHighHint = FVector(0.45f, -0.35f, -1.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	FVector ClutchElbowAcrossHint = FVector(0.6f, 0.1f, -1.f);

	// Low on the other side of the body (the far flank, the other lower ribs) the elbow is led forward, out before the belly,
	// and a little down, so the forearm comes round the front of the trunk to the place, not through it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch")
	FVector ClutchElbowFarLowHint = FVector(1.f, 0.f, -0.1f);

	// A place this far past the middle of the body to the other side counts fully as across it (cm).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="1"))
	float ClutchElbowAcrossCm = 8.f;

	// The eyes go to the creature or thing nearest the way the body looks (the view, for the player) within this cone
	// (degrees) and this distance (cm), searched for this often (seconds); with none there they look straight on.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Face")
	float EyeConeDegrees = 20.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Face")
	float EyeSearchRadiusCm = 1500.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Face")
	float EyeSearchSeconds = 0.25f;

	// How far the eyes turn in the head at most: to the side, up and down (degrees); past half as far again they give the
	// place up and look straight on. And the turn the face's rig gives at a full look (degrees).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Face")
	float EyeMaxSideDegrees = 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Face")
	float EyeMaxUpDegrees = 20.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Face")
	float EyeMaxDownDegrees = 25.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Face")
	float EyeFullDegrees = 35.f;

	// Blinks: one every so often at random (seconds), each this long (seconds).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Face")
	float BlinkIntervalMinSeconds = 2.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Face")
	float BlinkIntervalMaxSeconds = 6.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Face")
	float BlinkSeconds = 0.16f;

	// A blow's pain on the face: this much for each whole of the health it takes, fading by this much a second; and the
	// lasting pain of the health already lost, at most this much.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Face")
	float FacePainPerHealth = 5.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Face")
	float FacePainFadePerSecond = 0.45f;

	// A new wound or a hard blow screws the face up at least this much, fully for the worst.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Face", meta=(ClampMin="0", ClampMax="1"))
	float FacePainHurtMin = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Face")
	float FaceLastingPainMax = 0.45f;

	// A wound that still bleeds, or a broken limb, keeps the face in pain: this much for the worst; and lying on the ground
	// awake it is never easier than this.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Face", meta=(ClampMin="0", ClampMax="1"))
	float FaceWoundPainMax = 0.75f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Face", meta=(ClampMin="0", ClampMax="1"))
	float FaceDownPain = 0.35f;

	// Who nobody plays looks about: every so often (seconds, about 3 on average) at another creature, thing or part of what
	// lies before them, within this far to either side of the way the body faces (degrees) and this far off (cm), without
	// turning the body; with the eyes first, then the head, then the waist.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Attention")
	float AttentionMinSeconds = 2.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Attention")
	float AttentionMaxSeconds = 4.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Attention")
	float AttentionFieldDegrees = 100.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Attention")
	float AttentionRadiusCm = 1500.f;

	// How much a creature, a thing and the land about draw the eyes, against each other.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Attention")
	float AttentionCreatureWeight = 3.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Attention")
	float AttentionThingWeight = 1.f;

	// The dead and the senseless draw them this share of what the living do.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Attention", meta=(ClampMin="0"))
	float AttentionStillShare = 0.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Attention")
	float AttentionLandWeight = 2.5f;

	// Someone going by at least this fast (cm/s) within this far (cm) draws the eyes at once, not again within this long of
	// the last time (seconds).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Attention")
	float AttentionMoverSpeedCm = 60.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Attention")
	float AttentionMoverRadiusCm = 900.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Attention")
	float AttentionMoverAgainSeconds = 5.f;

	// How far the head and waist together turn to it at most (degrees), and how quickly they come round.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Attention")
	float AttentionTurnMaxDegrees = 80.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Attention")
	float AttentionTurnInterpSpeed = 4.5f;

	// The player's glance at the item they target (the outlined one): on top of the head turn the view leads, the head and
	// neck turn this share of the way from the view to the item, and the eyes go to it. Each pair is (only targeted, reaching
	// for it): the share, and the most the glance turns to the side, down and up (degrees); the neck takes this share of it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|ItemGlance")
	bool bItemGlance = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|ItemGlance")
	FVector2D ItemGlanceShareMinMax = FVector2D(0.3f, 0.6f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|ItemGlance")
	FVector2D ItemGlanceYawDegreesMinMax = FVector2D(5.f, 9.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|ItemGlance")
	FVector2D ItemGlanceDownDegreesMinMax = FVector2D(7.f, 16.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|ItemGlance")
	FVector2D ItemGlanceUpDegreesMinMax = FVector2D(3.f, 5.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|ItemGlance", meta=(ClampMin="0", ClampMax="1"))
	float ItemGlanceNeckShare = 0.35f;

	// An item more than this far off the view (degrees) is not glanced at; how quickly the glance comes and goes (per second).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|ItemGlance")
	float ItemGlanceGiveUpDegrees = 70.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|ItemGlance")
	float ItemGlanceInterpSpeed = 3.5f;

	// How quickly the face goes over from one look to the next (per second).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Face")
	float FaceInterpSpeed = 5.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float MaxArmSwingWalkDegrees = 9.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float MaxArmSwingRunDegrees = 30.f;

	// Share of the arms' rest inward turn given up at a full run: running, the arms swing a little further from the body.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float RunArmSpreadShare = 0.1f;

	// Running, the upper arm turns outward about its own length (an outward roll at the shoulder, not lifting the arm) so the
	// bent forearm and hand swing past outside the hip: full at the bottom of the swing, where the hand passes the waist,
	// and gone again as the arm swings up. Degrees at the bottom, plus so many per cm of clearance wanted at the hip and of
	// clothing or armour worn there.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Run Arms", meta=(ClampMin="0", Units="deg"))
	float RunArmTwistDegrees = 16.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Run Arms", meta=(ClampMin="0", Units="cm"))
	float RunArmClearanceCm = 4.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Run Arms", meta=(ClampMin="0"))
	float RunArmTwistDegreesPerCm = 1.5f;

	// The arm's swing angle off hanging (either way) over which the turn fades: full up to Min, none from Max.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Run Arms", meta=(Units="deg"))
	FVector2D RunArmTwistFadeSwingDegreesMinMax = FVector2D(15.0, 30.0);

	// How thick each worn piece at the waist counts for the clearance: soft clothing and hard armour (plate, mail).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Run Arms", meta=(ClampMin="0", Units="cm"))
	float RunArmSoftWornCm = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Run Arms", meta=(ClampMin="0", Units="cm"))
	float RunArmHardWornCm = 2.f;

	// Share of the forward run's trunk lean kept running backward (1 = the same lean back as forward).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait", meta=(ClampMin="0", ClampMax="1"))
	float BackRunLeanShare = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float ArmSideScale = 0.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float ArmBackScale = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float ArmBlendInterpSpeed = 2.8f;

	// Fraction of a stride cycle the arm swing trails the legs by.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float ArmPhaseLag = 0.08f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float ElbowBendWalkDegrees = 5.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float ElbowBendRunDegrees = 65.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float KneeBendMaxDegrees = 40.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float MaxRunForwardLeanDegrees = 26.f;

	// Going over off balance the hips tip that way and carry the trunk with them; the spine bends this share of it again
	// on top, so the body goes over as one instead of folding at the waist.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait", meta=(ClampMin="0", ClampMax="1"))
	float BalanceLeanSpineShare = 0.25f;

	// Running, the trunk rocks forward with each push off the ground and back as the body flies, this many degrees each way.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float RunStridePitchDegrees = 2.5f;

	// Roll of the torso towards the side the body is travelling to, scaled by speed.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float MoveDirectionLeanRollDegrees = 7.f;

	// Share of the stride the landing point lies ahead of the hip, in a walk and at a full run.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float StepLandingShareWalk = 0.27f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float StepLandingShareRun = 0.24f;

	// How much the walk and run speeds the legs measure by follow the slower top speed to the side and back (0 = the
	// straight-ahead speeds everywhere, 1 = a sideways run at its own top speed steps as a full run).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait", meta=(ClampMin="0", ClampMax="1"))
	float DirectionalGaitSpeedShare = 1.f;

	// The landing point lies at most this many seconds of travel ahead of the hip.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float LandingReachSeconds = 0.28f;

	// While side-stepping the crossing foot is placed this far in front and the leading foot this far behind.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float StrafeFootStaggerCm = 14.f;

	// Extra foot spacing while side-stepping, as a share of the normal hip width.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float StrafeFootWidenShare = 0.5f;

	// A planted foot further than this share of the stride from under its hip takes an early step. A normal step drifts about 0.35.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float MaxPlantedDriftStrideFraction = 0.5f;

	// Catch steps grow with how badly the balance is lost (the urgency, 0 a little past the feet, 1 far past them): from X,
	// one calm step, to Y, quick hurried steps one after another. The pause before the next catch step.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Recovery", meta=(Units="s"))
	FVector2D CatchStepPauseSecondsMinMax = FVector2D(0.45, 0.0);

	// How far the pelvis sinks in the wind-up of a jump.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Jump")
	float JumpWindupDipCm = 24.f;

	// Pelvis sink at a 900 cm/s landing for an untrained body.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Jump")
	float LandingDipMaxCm = 52.f;

	// Landing spring: share of the landing speed that becomes pelvis sink speed, spring stiffness and damping.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Jump")
	float LandingDipKick = 1.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Jump")
	float LandingDipStiffness = 85.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Jump")
	float LandingDipDamping = 12.f;

	// The landing dip's spring is worked out in steps no longer than this (seconds), so it sinks and comes back the same at
	// any frame rate.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Jump", meta=(ClampMin="0.001"))
	float LandingDipStepSeconds = 1.f / 120.f;

	// A ground look under or ahead of a foot is used again while its spot moves less than this (cm) ...
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Ground", meta=(ClampMin="0"))
	float GroundReuseMoveCm = 1.f;

	// ... and for at most this long (seconds), so ground that moves (a body lying there) is seen soon. 0 looks every frame.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Ground", meta=(ClampMin="0"))
	float GroundReuseSeconds = 0.15f;

	// For each cm the hips sink landing, the trunk bends this many degrees forward at the hips and the seat goes this many
	// cm back; a body with no upright strength left gives LandingWeakKickScale times as far.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Jump", meta=(ClampMin="0"))
	float LandingLeanDegreesPerCm = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Jump", meta=(ClampMin="0"))
	float LandingHipBackPerCm = 0.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Jump", meta=(ClampMin="1"))
	float LandingWeakKickScale = 1.6f;

	// 0 standing, 1 fully crouched. Lags the instant capsule change so the pelvis and camera lower gradually.
	float GetCrouchAlpha() const { return CrouchAlpha; }

	// The hips turn with the stride, the hip of the leg going forward with it, and the chest turns back against them with the
	// arms: a little in a walk, more in a run. Degrees each way.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Spine")
	float WalkPelvisTurnDegrees = 6.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Spine")
	float RunPelvisTurnDegrees = 15.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Spine")
	float WalkChestTurnDegrees = 5.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Spine")
	float RunChestTurnDegrees = 15.f;

	// Share of the stride turn left with the fists' guard or a weapon stance fully up: a fighter keeps the trunk square.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Spine", meta=(ClampMin="0", ClampMax="1"))
	float StanceStrideTurnShare = 0.3f;

	// Share of the stride's turn of the chest the neck and head take back at once, so the head stays on the way the body runs.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Spine", meta=(ClampMin="0", ClampMax="1.5"))
	float StrideHeadCounterShare = 1.f;

	// How showily the body walks: scales the stride turn of the hips and chest and the swing of the arms. 1 is the plain walk;
	// a swaggering, cocky one is more, a timid one less.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Spine", meta=(ClampMin="0"))
	float GaitSwagger = 1.f;

	// Shares of the look's yaw taken by the head, the neck and the spine (the chest and back) before their limits; they add
	// up to 1, so the eyes reach the look with the body still, and the back takes a good part of it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float HeadYawScale = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float NeckYawScale = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float SpineTwistScale = 0.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float HeadYawLimitDegrees = 70.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float NeckYawLimitDegrees = 45.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float SpineTwistLimitDegrees = 40.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float HeadPitchShare = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float NeckPitchShare = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float SpinePitchShare = 0.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float MaxLookPitchDegrees = 60.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	float LookInterpSpeed = 12.f;

	// Free look (V held, the camera taken round the body): the head and eyes follow the camera's way, never the trunk. The
	// head, neck and the trunk's share of the look together turn at most FreeLookHeadYawMaxDegrees from the body's facing and
	// FreeLookPitchMaxDegrees up or down. With the camera further round, the head holds at its limit for
	// FreeLookHoldSeconds, straining to see, while the eyes slide FreeLookEyeOvershootDegrees past their usual reach towards
	// the camera; then the head eases back to the front over FreeLookEaseSeconds. The camera come round past the back, the
	// head turns to that side. The head follows all this at FreeLookTurnSpeed (a second, eased), never faster than
	// FreeLookMaxDegreesPerSecond.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|FreeLook", meta=(ClampMin="0", ClampMax="120", Units="Degrees"))
	float FreeLookHeadYawMaxDegrees = 80.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|FreeLook", meta=(ClampMin="0", ClampMax="80", Units="Degrees"))
	float FreeLookPitchMaxDegrees = 40.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|FreeLook", meta=(ClampMin="0", Units="s"))
	float FreeLookHoldSeconds = 1.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|FreeLook", meta=(ClampMin="0", ClampMax="20", Units="Degrees"))
	float FreeLookEyeOvershootDegrees = 5.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|FreeLook", meta=(ClampMin="0.05", Units="s"))
	float FreeLookEaseSeconds = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|FreeLook", meta=(ClampMin="0.5"))
	float FreeLookTurnSpeed = 5.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|FreeLook", meta=(ClampMin="1"))
	float FreeLookMaxDegreesPerSecond = 180.f;

	// Of the free look's turn added to the head, the share the neck takes (the head the rest).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|FreeLook", meta=(ClampMin="0", ClampMax="1"))
	float FreeLookNeckShare = 0.4f;

	// Arm rest pose: the arms fall from the A-pose towards the body while no reach, swing or guard target drives them.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Rest")
	float ArmRestAdductionDegrees = 24.f;

	// Sign of the adduction roll on each side. Flip a sign if that arm moves away from the body.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Rest")
	float ArmRestSignLeft = -1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Rest")
	float ArmRestSignRight = 1.f;

	// Forward rotation of the upper arm in degrees at a full rest pose.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Rest")
	float ArmRestForwardDegrees = 6.f;

	// Natural elbow flexion in degrees at a full rest pose.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Rest")
	float ElbowRestBendDegrees = 2.f;

	// The relaxed arm's elbow set by its real shape rather than by turns from the skeleton's own pose (which has it already
	// bent some 30 degrees): bent this much between upper arm and forearm (10-20 in a relaxed stand). The upper arm hangs
	// where the pose has it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Rest")
	bool bRestArmByShape = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Rest", meta=(ClampMin="0", ClampMax="90"))
	float RestElbowShapeDegrees = 14.f;

	// Swinging loose from the shoulder in a walk, the forearm trails: on the swing forward the elbow bends this share of the
	// arm's swing more (and opens again behind).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Rest", meta=(ClampMin="0", ClampMax="2"))
	float RestForearmTrailShare = 0.5f;

	// The relaxed hanging arm is turned out from the trunk at the shoulder this much more than the pose has it, so the upper
	// arm hangs with a little gap from the body (the pose hangs it about 13 degrees out).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Rest", meta=(ClampMin="-20", ClampMax="40"))
	float RestArmOutDegrees = 2.5f;

	// Breathing rate in cycles per second at rest and at full exertion.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Breathing")
	float BreathRateMinHz = 0.22f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Breathing")
	float BreathRateMaxHz = 0.65f;

	// Chest pitch in degrees per upper spine bone at a full breath, before the exertion scale.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Breathing")
	float BreathChestDegrees = 0.9f;

	// Clavicle lift in degrees at a full breath.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Breathing")
	float BreathClavicleDegrees = 0.8f;

	// Neck pitch in degrees that counters the chest at a full breath.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Breathing")
	float BreathNeckCounterDegrees = 0.5f;

	// Idle sway of the pelvis while standing still. Two incommensurate sines per axis.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Idle")
	float IdleSwayLateralCm = 1.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Idle")
	float IdleSwayRollDegrees = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Idle")
	float IdleSwayFrequencyA = 0.11f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Idle")
	float IdleSwayFrequencyB = 0.07f;

	// Seconds between weight shifts from one leg to the other.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Idle")
	float WeightShiftIntervalSeconds = 5.f;

	// Lateral pelvis shift in cm towards the loaded leg while standing.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Idle")
	float WeightShiftLateralCm = 3.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Idle")
	float IdleBlendInterpSpeed = 4.f;

	// Lateral pelvis shift in cm towards the stance foot while walking or running, at full speed.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Idle")
	float WalkWeightShiftLateralCm = 3.5f;

	// Stepping without walking on (turning on the spot, a side step, a catch step), how far the hips go over the foot left
	// standing while the other is up, for a body of size 1.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Idle", meta=(ClampMin="0"))
	float StepWeightShiftLateralCm = 5.f;

	// Stepping on the spot, the hips go over the foot that stays for this long before the other is lifted.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Idle", meta=(ClampMin="0", Units="s"))
	float StepPreShiftSeconds = 0.18f;

	// Work out the gait and the body's pose before physics each frame (after the capsule has moved), so the muscles pull
	// to this frame's pose and not the one from the frame before. Off, the gait runs after physics.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait")
	bool bGaitBeforePhysics = false;

	// How far the pelvis drops on the side of the foot in the air while walking or running, at full speed, in degrees.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Idle")
	float WalkWeightShiftRollDegrees = 6.f;

	// Share of the pelvis roll that the upper spine counter-rotates.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Idle")
	float SpineCounterRollShare = 1.f;

	// Share of the pelvis roll that the head counter-rotates to keep its look direction.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Idle")
	float HeadStabilizeRollShare = 0.f;

	// Inertia: smoothing of the planar acceleration and turn rate.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Inertia")
	float InertiaSmoothingSpeed = 12.f;

	// Planar acceleration in cm/s^2 that counts as a full lean.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Inertia")
	float InertiaAccelerationScaleCm = 380.f;

	// Forward lean in degrees under full forward acceleration, and backward lean under full braking.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Inertia")
	float InertiaLeanPitchDegrees = 0.f;

	// Roll lean in degrees under full lateral acceleration.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Inertia")
	float InertiaLeanRollDegrees = 2.f;

	// Extra roll lean in degrees at a full turn rate.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Inertia")
	float YawRateLeanDegrees = 4.f;

	// Turn rate in degrees per second that counts as a full turn lean.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Inertia")
	float YawRateScaleDegreesPerSecond = 180.f;

	// Limit in degrees on each inertia lean component.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Inertia")
	float InertiaLeanLimitDegrees = 18.f;

	// How long a catch step's swing takes, calm (X) to hurried (Y).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Recovery", meta=(Units="s"))
	FVector2D CatchStepSecondsMinMax = FVector2D(0.42, 0.17);

	// How far past the point the weight is falling to (the capture point) the catching foot lands, so the weight ends over
	// the feet and not on their edge; calm (X) to hurried (Y), for a body of size 1.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Recovery", meta=(Units="cm"))
	FVector2D CatchStepPastCmMinMax = FVector2D(4.0, 16.0);

	// The longest catch step from where the foot stood, calm (X) to hurried (Y), for a body of size 1.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Recovery", meta=(Units="cm"))
	FVector2D CatchStepMostCmMinMax = FVector2D(32.0, 72.0);

	// Just up off the ground or off its knees, each foot is set down where it is unless further than this from where the
	// stance has it (then this far from there, toward where it is), for a body of size 1.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Stepping", meta=(ClampMin="0", Units="cm"))
	float JustUpFootLeashCm = 80.f;

	// Having stood still this long, a foot further from its place than this steps back to it: left up to 14 cm off, both feet
	// wide, the hips stood sunk for the legs to reach them, for as long as the body stood (aedir.StandGather 0 for that).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Stepping", meta=(ClampMin="0", Units="s"))
	float StandGatherSeconds = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Stepping", meta=(ClampMin="1", Units="cm"))
	float StandGatherCm = 5.f;

	// A hand never presses a place this close to its own shoulder (nor its own arm anywhere), for a body of size 1: the
	// other hand does, or none.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="0", Units="cm"))
	float ClutchOwnShoulderCm = 14.f;

	// Lying down on purpose (the jump key held), the pose lowers the hips this far and leans the trunk this far forward
	// at the end of it, for a body of size 1, while the balance lets the hold go.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|LieDown", meta=(ClampMin="0", Units="cm"))
	float LieDownHipDropCm = 60.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|LieDown", meta=(Units="Degrees"))
	float LieDownTrunkLeanDegrees = 30.f;

	// A catch step taken within this long of the last one is taken by the other foot, so hurried steps run on foot after foot.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Recovery", meta=(ClampMin="0", Units="s"))
	float CatchStepChainSeconds = 0.6f;

	// The point the weight falls to runs on away from the standing foot while a catching foot swings (a fast sideways stop
	// outran a step aimed where it was). A hurried catch step is aimed where it will be when the foot comes down, at most
	// this share further out than where it is now; a calm one where it is. aedir.CatchLead 0 aims where it is.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Recovery", meta=(ClampMin="0"))
	float CatchStepLeadMostShare = 0.6f;

	// From this urgency a foot already swinging in an ordinary step is turned to catch the weight at once, rather than the
	// catch waiting for it to come down (aedir.CatchRedirect 0 waits).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Recovery", meta=(ClampMin="0", ClampMax="1"))
	float CatchRedirectFromUrgency = 0.4f;

	// Only a foot less than this share through its swing is turned to the catch; later it comes down where it was going.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Recovery", meta=(ClampMin="0", ClampMax="0.9"))
	float CatchRedirectBeforeShare = 0.6f;

	// Lateral distance in cm of each hand from the protective ground target.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Reflex")
	float ProtectiveArmSpreadCm = 18.f;

	// Forward torso pitch in degrees at a full protective reflex.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Reflex")
	float ProtectiveSpineLeanDegrees = 10.f;

	// On its feet with a wound in the chest, the belly or the hips still bleeding, from TrunkWoundBendFromSeverity up, the
	// waist bends forward over it, up to TrunkWoundBendDegrees at the worst, coming in at TrunkWoundBendInSpeed and the hips
	// drawn back TrunkWoundHipBackCm with it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Wounds", meta=(ClampMin="0", ClampMax="1"))
	float TrunkWoundBendFromSeverity = 0.45f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Wounds", meta=(ClampMin="0", ClampMax="60", Units="deg"))
	float TrunkWoundBendDegrees = 24.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Wounds", meta=(ClampMin="0"))
	float TrunkWoundBendInSpeed = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Wounds", meta=(ClampMin="0", Units="cm"))
	float TrunkWoundHipBackCm = 4.f;

	// A broken limb bends the waist over as a trunk wound this bad would (0..1, 0.67 and up is all of the bend): from a broken
	// hand or foot to a broken upper arm or thigh; and one with a limb cut off, this much.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Wounds")
	FVector2D LimbHurtBendMinMax = FVector2D(0.35f, 0.6f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Wounds", meta=(ClampMin="0", ClampMax="1"))
	float LimbLostBend = 0.67f;

	// The pain bend (aedir.PainBend): the waist folds over a limb just cut off, or a grave wound of the trunk, and eases out
	// of it slowly. For each lost limb, by where it came off, the degrees forward: Y in the first pain, X once it has eased;
	// and the lean over to that side likewise. The worst place of a limb counts, not every piece of it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Pain")
	FVector2D PainLostHandDegreesMinMax = FVector2D(22.0, 60.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Pain")
	FVector2D PainLostForearmDegreesMinMax = FVector2D(26.0, 68.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Pain")
	FVector2D PainLostArmDegreesMinMax = FVector2D(30.0, 75.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Pain")
	FVector2D PainLostFootDegreesMinMax = FVector2D(20.0, 55.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Pain")
	FVector2D PainLostLegDegreesMinMax = FVector2D(25.0, 65.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Pain")
	FVector2D PainLostSideDegreesMinMax = FVector2D(3.0, 10.0);

	// A grave wound of the trunk (UAedirWoundComponent::IsGraveWound, the hand's own rule; any other bends nothing): by how
	// deep it goes, X just grave to Y through to the bone, this far forward over it and, for one on the flank, over to its
	// side; one on the front leans to its side by as much as it lies there. One on the back arches the body back over it by
	// PainBackArchShare of that instead. Eased, PainWoundRestShare of it stays while the wound is grave.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Pain")
	FVector2D PainWoundDegreesMinMax = FVector2D(22.0, 45.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Pain")
	FVector2D PainWoundSideDegreesMinMax = FVector2D(8.0, 18.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Pain", meta=(ClampMin="0", ClampMax="1"))
	float PainBackArchShare = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Pain", meta=(ClampMin="0", ClampMax="1"))
	float PainWoundRestShare = 0.45f;

	// The pain stays at its worst for PainWorstSeconds and then eases over PainEaseSeconds.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Pain", meta=(ClampMin="0", Units="s"))
	float PainWorstSeconds = 4.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Pain", meta=(ClampMin="0.1", Units="s"))
	float PainEaseSeconds = 30.f;

	// Several pains add up, each less the nearer the bend is to the most the back is asked for: this far forward (X) and
	// to a side (Y).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Pain")
	FVector2D PainMostDegrees = FVector2D(85.0, 25.0);

	// The spring that takes the waist there, without overshoot: about this long to most of the way in, and back out.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Pain", meta=(ClampMin="0.05", Units="s"))
	float PainInSeconds = 0.7f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Pain", meta=(ClampMin="0.05", Units="s"))
	float PainOutSeconds = 2.5f;

	// The bend is made by the hips this share and by the back the rest; the head looks down towards the wound, bent
	// PainNeckDegreesMinMax further forward than the chest, X for a slight bend to Y at the most forward. At the most the hips go PainHipBackCm back, which keeps the weight over the feet, and the knees give by
	// PainKneeGiveCm.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Pain", meta=(ClampMin="0", ClampMax="1"))
	float PainHipHingeShare = 0.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Pain")
	FVector2D PainNeckDegreesMinMax = FVector2D(8.0, 16.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Pain", meta=(ClampMin="0", Units="cm"))
	float PainHipBackCm = 16.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Pain", meta=(ClampMin="0", Units="cm"))
	float PainKneeGiveCm = 10.f;

	// The pain bend now: degrees forward (X) and to the right (Y).
	FVector2D GetPainBend() const { return PainBend; }

	// A fist or a blade stopped against something is pressed on it, not driven through it: once the hand stands still
	// (slower than the lower speed, cm/s, fully; not at all from the upper one) its place is kept no further than this ahead
	// of it, the arm pushing as hard as that much way gives, drawn back so this quickly (a share a second). Only while the
	// arm is against something, or what it holds touched something within FistPressTouchSeconds: a hand moving slowly
	// through the air is left to its own way.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Fists", meta=(ClampMin="0", Units="cm"))
	float FistPressAheadCm = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Fists")
	FVector2D FistPressStillCmPerSecMinMax = FVector2D(40.0, 150.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Fists", meta=(ClampMin="0.1"))
	float FistPressRate = 12.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Fists", meta=(ClampMin="0", Units="s"))
	float FistPressTouchSeconds = 0.25f;

	// A blow on the trunk or a shoulder is not held by a hand: the muscles there draw tight against it for a moment instead.
	// On the trunk below the shoulders (TrunkFlinchShoulderBelowCm), struck in front or behind, the upper body bends forward
	// over it as over a cut; struck on a side, it bends down to that side. From ClutchBlowMinPush up to TrunkFlinchDegreesMinMax.Y at ClutchBlowFullPush, drawn in over TrunkFlinchInSeconds,
	// held TrunkFlinchHoldSeconds and let go over TrunkFlinchOutSeconds.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Wounds", meta=(ClampMin="0", ClampMax="60", Units="deg"))
	FVector2D TrunkFlinchDegreesMinMax = FVector2D(15.0, 38.0);

	// A blow's bend of the trunk (the flinch above and the sway of the push) is taken in this many of the lowest spine bones
	// (from spine_01): the belly and the lower chest give, not the shoulders.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Clutch", meta=(ClampMin="1", ClampMax="5"))
	int32 HitLeanSpineBones = 3;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Wounds", meta=(ClampMin="0.01", Units="s"))
	float TrunkFlinchInSeconds = 0.12f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Wounds", meta=(ClampMin="0", Units="s"))
	float TrunkFlinchHoldSeconds = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Wounds", meta=(ClampMin="0.01", Units="s"))
	float TrunkFlinchOutSeconds = 0.6f;

	// Only a blow on the trunk landing more than this far below the shoulders (the lower of the two shoulder joints) bends it
	// toward the hurt side; one on a shoulder, an arm, the neck or the head, or on the trunk higher up, only shows on the face.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Wounds", meta=(ClampMin="0", Units="cm"))
	float TrunkFlinchShoulderBelowCm = 10.f;

	// The slack shape the weak muscles of a body that is down pull it to (falling, knocked down, out cold): the hips and the
	// knees a little bent, the arms down at the sides with the elbows bent, the back and the neck bowed forward. Degrees.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Limp")
	float LimpHipBendDegrees = 25.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Limp")
	float LimpKneeBendDegrees = 40.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Limp")
	float LimpElbowBendDegrees = 20.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Limp")
	float LimpBackBowDegrees = 15.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Limp")
	float LimpNeckBowDegrees = 10.f;

	// Getting up, the trunk leans this many degrees the way the hips go over for each cm they go.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|GetUp")
	float GetUpLeanDegreesPerCm = 0.8f;

	// Backward torso lean in degrees at a full kick pose.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Kick")
	float KickSpineLeanDegrees = 6.f;

	// The hips let down on the standing leg at a full kick pose, the knee giving under them, as a kicker sinks into a kick;
	// and further by this share of what the standing leg loses in height reaching back to its foot when the body has gone on
	// from it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Kick")
	float KickHipDropCm = 6.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Kick", meta=(ClampMin="0"))
	float KickHipReachShare = 1.f;

	// The standing foot of a kick stays where it was put down up to this far from under its hip; only further is it dragged.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Kick")
	float KickStanceLeashCm = 70.f;

	// How far the body has gone on from the foot it kicks standing on, and the way it went.
	float GetKickStanceLagCm() const { return KickStanceLagCm; }
	FVector GetKickStanceLagWay() const { return KickStanceLagWay; }

	// A body starts to get up off the ground: the hands and feet set out from where they lie, and the pose of this moment is
	// worked out at once, outside the tick, so the body never shows, or is pulled towards, the pose it had while limp.
	void BeginGetUpPose();

private:
	float KickStanceLagCm = 0.f;
	FVector KickStanceLagWay = FVector::ZeroVector;
	bool SampleGround(const FVector& WorldXY, float BottomZ, FVector& OutLocation, FVector& OutNormal) const;
	// The ground straight under a spot, whatever it is like. OutFault: why no foot can stand there, or null where one can.
	bool LookDown(const FVector& WorldXY, float BottomZ, FVector& OutLocation, FVector& OutNormal, const TCHAR*& OutFault) const;
	// A wall on the way from the body to a spot at a step's height: how far along it a foot may go short of it.
	bool FindWallBefore(const FVector& WorldXY, float BottomZ, FVector& OutSpot) const;
	// How high the ground under the body's weight is, with one foot up on a step: that of the foot it stands on, and with both
	// down, going from the lower to the higher as the hips pass from over the one to over the other.
	float GetWeightGroundZ(const FVector (&Contact)[2], const FVector& Hips) const;
	// Lets the capsule onto knee-high things, and gives back how far it went up (or down) a step in this frame.
	float TakeCapsuleStep(UAedirCharacterMovementComponent* Movement, float BottomZ, bool bAirborne, float ActorScale);
	FVector CapsuleWas = FVector::ZeroVector;
	bool bCapsuleKnown = false;
	float CapsuleStepBefore = -1.f;
	// The hips are still on their way up or down a step.
	bool bHipsOnStep = false;
	// Dev (aedir.FootCheck): a foot just set down where none can stand is logged.
	void CheckFooting(int32 Foot, float BottomZ) const;
	// The every-frame ground looks (each foot's landing, the ground ahead of it, the ground under it) are kept and reused
	// while the spot moves less than GroundReuseMoveCm and for at most GroundReuseSeconds: standing still they were the
	// same traces over and over.
	enum EGroundLook : int32 { GroundLanding = 0, GroundAhead = 2, GroundPlanted = 4, GroundLookCount = 6 };
	struct FGroundLook
	{
		FVector Spot = FVector::ZeroVector;
		float BottomZ = 0.f;
		double Time = -1.0;
		FVector Location = FVector::ZeroVector;
		FVector Normal = FVector::UpVector;
		bool bHit = false;
	};
	mutable FGroundLook GroundLooks[GroundLookCount];
	bool SampleGroundReused(int32 Look, const FVector& WorldXY, float BottomZ, FVector& OutLocation, FVector& OutNormal) const;
	void ResetForRagdoll();
	// Where a foot would come down, out of whoever is getting up there: to the side the body comes from.
	FVector KeepOffRisers(const FVector& Landing, const FVector& Home, float ActorScale) const;
	// Getting up off the ground: the hips, trunk, hands and feet go through the moves for the way the body lay, and hand over
	// to the standing pose at the end.
	void PoseGetUp(const FTransform& ActorTransform, float BottomZ, float ActorScale);
	// Where the feet (left, right) and hands lay when getting up started.
	FVector GetUpStartFoot[2];
	FVector GetUpStartHand[2];
	void AdvancePhase(float DeltaTime, bool bMoving, bool bTurning, float Speed2D, float StrideLength);
	FRotator ComputeFootTilt(const FVector& GroundNormal, const FVector& ActorUp, const FRotator& CurrentTilt, float DeltaTime) const;
	double NextElbowLog = 0.0;
	// The hands a gesture asks for: pointing, or held up in surrender.
	void UpdateGesture(float DeltaTime, const FTransform& ChestNow, bool bLying, const UAedirInteractionComponent* Interaction);
	void ApplyGestureToState();
	bool bGestureHand[2] = { false, false };
	// Kept while the arm comes down from it.
	float GestureHold[2] = { 0.f, 0.f };
	float GestureSad = 0.f;
	bool bGestureFollows[2] = { false, false };
	float GestureWanted[2] = { 0.f, 0.f };
	FVector GestureGoal[2] = { FVector::ZeroVector, FVector::ZeroVector };
	FVector GesturePalm[2] = { FVector::ZeroVector, FVector::ZeroVector };
	FVector GestureFingers[2] = { FVector::ZeroVector, FVector::ZeroVector };
	FVector GestureElbow[2] = { FVector::ZeroVector, FVector::ZeroVector };
	float GestureElbowShare[2] = { 0.f, 0.f };
	float GesturePoint[2] = { 0.f, 0.f };
	int32 PointSlot = INDEX_NONE;
	bool IsElbowOffHinge(int32 Slot) const;

	float ClutchJamSeconds[2] = { 0.f, 0.f };
	float ClutchJamRest[2] = { 0.f, 0.f };
	void WatchGetUpJumps(float DeltaTime);

	// Puts the gait, the mesh pose and the muscles in order before or after physics, as bGaitBeforePhysics asks.
	void UpdateTickOrder();
	int32 TickOrderApplied = -1;

	// Dev: the player's shown feet, hips and head logged at the end of the frame (aedir.PlantLog 1).
	void LogPlant() const;
	FDelegateHandle PlantLogHandle;
	TWeakObjectPtr<UActorComponent> OrderedMuscles;
	TArray<FVector> JumpLast;
	TArray<FVector> JumpStep;
	double JumpWatchUntil = 0.0;
	bool bJumpWatched = false;
	bool bJumpWasDown = false;
	int32 JumpStandFrames = 0;
	void WatchSkate(float Speed2D, float DeltaTime);
	float SkateSeconds[2] = { 0.f, 0.f };
	float SkateSpeed[2] = { 0.f, 0.f };
	float SkatePlace[2] = { 0.f, 0.f };
	float SkateBall[2] = { 0.f, 0.f };
	float SkateAlong[2] = { 0.f, 0.f };
	float SkateAnkle[2] = { 0.f, 0.f };
	float SkateAnkleAlong[2] = { 0.f, 0.f };
	float SkateTurn[2] = { 0.f, 0.f };
	float SkateFootTurn[2] = { 0.f, 0.f };
	float SkateHeld[2] = { 0.f, 0.f };
	int32 SkateChanges[2] = { 0, 0 };
	bool bSkateHeld[2] = { false, false };
	float SkateLastYaw = 0.f;
	FVector SkateLastAnkle[2] = { FVector::ZeroVector, FVector::ZeroVector };
	FVector SkateFirstAnkle[2] = { FVector::ZeroVector, FVector::ZeroVector };
	FVector SkateWay[2] = { FVector::ZeroVector, FVector::ZeroVector };
	FVector SkateLastPlace[2] = { FVector::ZeroVector, FVector::ZeroVector };
	FVector SkateLastBall[2] = { FVector::ZeroVector, FVector::ZeroVector };
	void LogStep(int32 Foot, const FVector& Landing, float Trigger) const;
	void BeginStep(int32 Foot, float Seconds);
	// Where the point the weight falls to will be after Seconds of a catching swing by Foot (see CatchStepLeadMostShare).
	FVector LeadCapturePoint(int32 Foot, float Seconds, float Urgency) const;
	void BeginRecoverySwing(int32 Foot, const FVector& CatchWorld, float MaxStepCm, float Urgency, float BottomZ);
	void CacheLegGeometry();
	void ResolveArmReach(EAedirHand Hand, const UAedirCombatComponent* Combat, const UAedirInteractionComponent* Interaction, const FTransform& ActorTransform, const FVector& ProtectiveTargetWorld, float ProtectiveAlpha, FVector& OutTargetWorld, float& OutAlpha) const;

	// Where each hand holds a hurt place and how far it is there (left, right).
	FVector ClutchTarget[2] = { FVector::ZeroVector, FVector::ZeroVector };
	// The place each hand holds and the way out of the body there.
	FVector ClutchPlace[2] = { FVector::ZeroVector, FVector::ZeroVector };
	FVector ClutchOutward[2] = { FVector::ZeroVector, FVector::ZeroVector };
	float ClutchAlpha[2] = { 0.f, 0.f };
	// How far each hand reaches across the body now (0 to 1), and the chest's turn for it (degrees).
	float ClutchFarShare[2] = { 0.f, 0.f };
	float ClutchTrunkTurnNow = 0.f;
	// The wound a hand holds on to, and which hand.
	int32 HeldWoundId = INDEX_NONE;
	// The wound each hand presses now, and the place on it.
	int32 PressWoundId[2] = { INDEX_NONE, INDEX_NONE };
	FVector PressPlace[2] = { FVector::ZeroVector, FVector::ZeroVector };
	// The mortal wound's pose: each leg's kneel (0 to 1), the bend over the wound, the weave's phase, and whether the feet
	// were taken off their steps for it.
	float MortalKneel[2] = { 0.f, 0.f };
	float MortalBend = 0.f;
	float MortalSideLean = 0.f;
	float MortalSway = 0.f;
	float MortalSwayPhase = 0.f;
	float MortalSagPhase = 0.f;
	// The pain bend (degrees forward and right), how fast it goes, and when each part that can come off was first seen gone.
	FVector2D PainBend = FVector2D::ZeroVector;
	FVector2D PainBendSpeed = FVector2D::ZeroVector;
	// How far the pain bent the neck last frame: taken off again before the look is eased, or it would add up.
	float PainNeckPitch = 0.f;
	double PainLostTime[12] = {};
	uint16 PainLostKnown = 0;
	bool bPainLooked = false;
	bool bMortalPosed = false;
	void PoseMortal(const FTransform& ActorTransform, float BottomZ, float ActorScale, float DeltaTime);
	// The waist folding over a limb lost or a grave wound of the trunk.
	void PosePain(float ActorScale, float DeltaTime);
	int32 HeldWoundSlot = INDEX_NONE;
	double NextClutchLogTime = 0.0;
	// Whether the hand's hold is a flinch, over the swing and the fists' guard too.
	bool bClutchFlinch[2] = { false, false };
	// When (world time) each wound, by its number, is first reached for.
	TMap<uint8, double> WoundFeltAt;
	// The flinch each hand has going (left, right): where on which bone, how bad, and how long it still lasts.
	struct FAedirHandFlinch
	{
		FName Bone;
		FVector Local = FVector::ZeroVector;
		float Left = 0.f;
		float Seconds = 0.f;
		float Severity = 0.f;
		TOptional<FVector> ElbowLast;
		float ElbowJump = 0.f;
	};
	FAedirHandFlinch HandFlinch[2];
	double FlinchBlowSeen = -1.0;
	TSet<uint8> FlinchWoundsSeen;
	bool bFlinchWoundsKnown = false;
	void LogWrists() const;
	// Dev: where each foot and knee stands against the body, how long each leg is, and how far each foot wanders (aedir.LegLog).
	void LogLegs();
	void CheckTrailingFeet(float DeltaTime, bool bMoving, const FVector& MoveDirection);
	// Dev: the feet apart along and across the body, the turn of the hips, the chest and the head against the body's facing,
	// the hips' height, the trunk's lean and the hands ahead of the hips, every frame (aedir.MotionLog 1 the player, 2 everybody).
	void LogMotion() const;
	FVector LegLogLast[2] = { FVector::ZeroVector, FVector::ZeroVector };
	float LegLogPath[2] = { 0.f, 0.f };
	FVector LegLogStart[2] = { FVector::ZeroVector, FVector::ZeroVector };
	int32 LegLogFrames = -1;
	// Each knee and foot over the last two frames, and how much their movement changed from frame to frame (a shake).
	FVector LegLogKnee[2][2];
	FVector LegLogFoot[2][2];
	float LegLogShake[4] = { 0.f, 0.f, 0.f, 0.f };
	FVector LegLogBall[2] = { FVector::ZeroVector, FVector::ZeroVector };
	float LegLogBallLow[2] = { 0.f, 0.f };
	float LegLogScrape[2] = { 0.f, 0.f };
	FVector LegLogLag[2][2];
	float LegLogJitter[2] = { 0.f, 0.f };
	float LegLogLagSize[2] = { 0.f, 0.f };
	// How many times the ground under a foot was looked for past someone standing on it.
	mutable int32 LegLogLookedPast = 0;
	// Of the scrape, how much was while the foot was stepping; and how far each foot was dragged after the body by the leash.
	float LegLogScrapeSwinging[2] = { 0.f, 0.f };
	float LegLogLeash[2] = { 0.f, 0.f };
	float LegLogSwingLowPose[2] = { 99.f, 99.f };
	float LegLogSwingLowBody[2] = { 99.f, 99.f };
	float LegLogChestMin = 0.f;
	float LegLogChestMax = 0.f;
	float LegLogChestLast = 0.f;
	float LegLogChestSpeed = 0.f;
	float LegLogLeanMin = 0.f;
	float LegLogLeanMax = 0.f;
	void UpdateClutch(float DeltaTime, const UAedirCombatComponent* Combat, const UAedirInteractionComponent* Interaction, const FTransform& BodyFrame);
	// A hand holding the other arm's hand or forearm passes through it instead of being held off it by their bodies, which
	// left a gap the muscles strained at and the hands shook in.
	void UpdateOwnArmHold();
	// The arm whose hand and forearm are let through the other hand now (0 left, 1 right, -1 none).
	int32 OwnArmHeldSide = -1;
	// The chest's frame, X the way the chest faces, Z up it, whether it stands or lies.
	FTransform ChestFrame() const;
	// The way a holding hand's fingers run over the skin at a place: from its shoulder on, with most of the drop to a place
	// below the shoulder (down the body, Up being up it) taken out.
	FVector ClutchLineFrom(const FVector& Shoulder, const FVector& PointWorld, const FVector& OutwardWorld, const FVector& Up) const;
	// How far round to the far side of the body from that hand a place faces (0 ahead or its own side, 1 fully aside).
	float ClutchFarShareOf(int32 Slot, const FVector& OutwardWorld, const FTransform& ActorTransform) const;
	// Where each hand holds, the place it holds and the way out of the body there, in the chest's frame: they go with the body.
	FVector ClutchTargetIn[2] = { FVector::ZeroVector, FVector::ZeroVector };
	// Where the hurt place is, in the body's frame, eased as the body moves.
	FVector ClutchGoalEasedIn[2] = { FVector::ZeroVector, FVector::ZeroVector };
	FVector ClutchPlaceIn[2] = { FVector::ZeroVector, FVector::ZeroVector };
	FVector ClutchOutwardIn[2] = { FVector::ZeroVector, FVector::ZeroVector };
	FVector ClutchUp = FVector::UpVector;
	// Where a holding hand leads its elbow (the capsule's frame, mirrored for the right arm) and how strongly, by how far
	// below the shoulder its place is and how far across the body.
	float ReadClutchElbowHint(int32 Slot, float Below, FVector& OutHint) const;
	// Dev: the worst each holding hand does (aedir.ClutchWatch).
	void WatchClutch(float DeltaTime, const FTransform& BodyFrame);
	struct FAedirClutchWatch
	{
		FVector LastHand = FVector::ZeroVector;
		FVector LastElbow = FVector::ZeroVector;
		FQuat LastTurn = FQuat::Identity;
		bool bValid = false;
		int32 Frames = 0;
		int32 Behind = 0;
		int32 Fast = 0;
		int32 Spin = 0;
		int32 Bent = 0;
		// Frames the hand's or the forearm's middle was inside the trunk, and the deepest it went (cm under the trunk's skin).
		int32 Inside = 0;
		float MostInside = 0.f;
		float MostBehind = -1000.f;
		float Fastest = 0.f;
		float MostSpin = 0.f;
		float MostBent = 0.f;
		double OffSum = 0.0;
		double PoseOffSum = 0.0;
		// Elbow reversal: the angle (deg) between the way the forearm leaves the upper arm's line and the way an elbow flexes,
		// in the upper arm's own frame; frames past 90 with the elbow bent, the most, and the same for the pose before physics.
		int32 Reversed = 0;
		float MostReversed = 0.f;
		float ReversedSum = 0.f;
		int32 ReversedFrames = 0;
		int32 PoseReversed = 0;
		float MostPoseReversed = 0.f;
		float MostReversedBent = 0.f;
		float MostReversedHintAlpha = 0.f;
		FVector MostReversedHint = FVector::ZeroVector;
		FVector MostReversedHand = FVector::ZeroVector;
		// The elbow's way off the line from the shoulder to the hand against the way the clutch hint leads it (deg), in the
		// body: frames past 90 (the elbow pointing to the other side, in at the belly or forward) and the most.
		int32 PoleAgainstHint = 0;
		float MostPoleOffHint = 0.f;
		FVector MostPoleOffHintPole = FVector::ZeroVector;
	};
	FAedirClutchWatch ClutchWatch[2];
	double NextClutchWatchLog = 0.0;

	UPROPERTY(Transient)
	TObjectPtr<AAedirCreature> CreatureOwner;

	UPROPERTY(Transient)
	TObjectPtr<UAedirCharacterMovementComponent> MovementComponent;

	UPROPERTY(Transient)
	TObjectPtr<UAedirBalanceComponent> BalanceComponent;

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> BodyMesh;

	FAedirGaitState GaitState;

	FVector PlantedContact[2] = { FVector::ZeroVector, FVector::ZeroVector };
	FVector PlantedNormal[2] = { FVector::UpVector, FVector::UpVector };
	FVector SwingStartContact[2] = { FVector::ZeroVector, FVector::ZeroVector };
	bool bSwinging[2] = { false, false };
	float SwingElapsed[2] = { 0.f, 0.f };
	float SwingDuration[2] = { 0.f, 0.f };
	float PlantedSeconds[2] = { 0.f, 0.f };
	// A stumble step lands on a fixed point instead of following the body.
	bool bSwingFixedTarget[2] = { false, false };
	// Where each foot of the walk is to land next, as worked out last.
	FVector WalkLanding[2] = { FVector::ZeroVector, FVector::ZeroVector };
	// The foot the hips are going off before it lifts on the spot, how far they are over the other, and whether that step is done.
	int32 PreShiftFoot = INDEX_NONE;
	float PreShiftShare = 0.f;
	bool bPreShiftDone = false;
	// Whether a step still waited on the shift this frame; a shift nobody waits on any more lets go.
	bool bPreShiftAsked = false;
	FVector FixedLandingWorld[2] = { FVector::ZeroVector, FVector::ZeroVector };
	FVector FixedLandingNormal[2] = { FVector::UpVector, FVector::UpVector };
	int32 NextStepFoot = 0;
	// How long each foot has been past TrailCheckBehindCm behind the hips, and the faults counted.
	float TrailSeconds[2] = { 0.f, 0.f };
	int32 TrailFaults = 0;
	// When each foot last set off, and the time between one foot's step and the other's as it has gone lately, for the
	// even beat of a run.
	double StepStartTime[2] = { -1.0, -1.0 };
	float StepGapSeconds = 0.f;
	float PhaseError = 0.f;

	float CrouchAlpha = 0.f;
	float RecoveryCooldownRemaining = 0.f;
	// The foot that took the last catch step and how long ago.
	int32 LastCatchFoot = INDEX_NONE;
	float SinceCatchStep = 100.f;
	float AirFallSpeed = 0.f;
	float LandingDipCm = 0.f;
	float LandingDipVelocity = 0.f;

	// Leg measurements from the reference pose, in unscaled mesh space. Left is index 0.
	FVector ThighRefLocation[2] = { FVector::ZeroVector, FVector::ZeroVector };
	float LegLengthCm[2] = { 0.f, 0.f };
	float AnkleRefHeightCm = 0.f;
	float FootReachDropCm = 0.f;
	// How long the body has stood still on its feet (neither going, catching itself nor off the ground).
	float StoodStillSeconds = 0.f;
	// Dev (aedir.LowHipsLog): how long the hips have stood low with the body standing still, and when the next line is due.
	float LowHipsSeconds = 0.f;
	double NextLowHipsLogTime = 0.0;

	float Phase = 0.45f;
	float StairFactor = 1.f;
	float RunBlend = 0.f;
	float ArmBlend = 0.f;
	float DynamicHipOffset = 0.f;
	float SmoothedSpineTwist = 0.f;
	// How far the fists' guard is up, eased: the feet stagger and the knees bend with it.
	float FistStanceAlpha = 0.f;
	float SmoothedSwingTwist = 0.f;
	// The share of the stride's chest turn the head and neck took back last frame, outside the look's easing (degrees).
	float HeadStrideCounter = 0.f;
	float NeckStrideCounter = 0.f;
	float SmoothedSwingBend = 0.f;
	float SmoothedWoundBend = 0.f;
	// The trunk's flinch from the last blow on it: how far forward and to which side (degrees, + to the right), and since when.
	float TrunkFlinchPitch = 0.f;
	float TrunkFlinchRoll = 0.f;
	float TrunkFlinchAge = 1000.f;
	float TrunkFlinchDrawn = 0.f;
	// How far each fist's place is drawn back towards its hand, held still against something (world, cm).
	FVector FistHeldBack[2] = { FVector::ZeroVector, FVector::ZeroVector };
	// The neck wound the hands were last let go for, so what they held is dropped only once for it.
	int32 ThroatDroppedFor = INDEX_NONE;
	float SmoothedPunchLean = 0.f;
	bool bFeetInitialized = false;
	// The feet are set down where the ankles are when they are next taken up (after getting up or off the knees).
	bool bFeetFromAnkles = false;

	// The trunk carried by its own weight: a damped spring pushed by the body's change of speed, in degrees forward (X) and
	// to the side (Y), so it lags into a start, pitches on over a stop and swings out of a sudden turn, and settles with a wobble.
	FVector2D TrunkInertia = FVector2D::ZeroVector;
	FVector2D TrunkInertiaRate = FVector2D::ZeroVector;
	FVector2D SmoothedAccel = FVector2D::ZeroVector;
	FVector PreviousVelocity = FVector::ZeroVector;
	bool bHasPreviousVelocity = false;

	void UpdateTrunkInertia(float DeltaTime, const FTransform& ActorTransform);

	// Degrees the trunk leans away from a load held in one hand, to keep its weight over the feet.
	float LoadRoll = 0.f;

	// Seconds of motion time that drive the idle sway and the weight shift.
	float MotionClock = 0.f;
	// 0 while walking, turning or in stance, 1 while standing relaxed.
	float IdleBlend = 0.f;
	float SmoothedYawRate = 0.f;
	float PreviousActorYaw = 0.f;
	FVector PreviousPlanarVelocity = FVector::ZeroVector;
	FVector SmoothedAcceleration = FVector::ZeroVector;
	bool bMotionInitialized = false;

public:
	// Lying awake, the waist turns this share of what it does standing towards where it looks: lying on the arms and
	// hips, more would roll the body over.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Down", meta=(ClampMin="0", ClampMax="1"))
	float DownSpineTwistShare = 0.f;

	// Lying, how quickly the neck and head come round to a new look: quicker, they threw the body on the ground round.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Down", meta=(ClampMin="0.1"))
	float DownLookInterpSpeed = 2.5f;

	// Starting to get up, the look goes over from the chest as it lies to the body's own frame over this long, eased in and
	// out: at once, the neck, the head and the waist turned in a frame and took the arms with them.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Gait|Down", meta=(ClampMin="0", Units="s"))
	float DownLookHandoverSeconds = 0.8f;

private:
	// Lying on the ground: where the eyes go, as a yaw and a pitch about the chest as it lies.
	bool DownLookAngles(float& OutYaw, float& OutPitch) const;
	// Lying awake: the look and the fists, for the limp pose.
	void UpdateDownAwakePose(float DeltaTime, bool bHoisted);
	// The face's look and the eyes' place, into the gait state.
	void UpdateFace(float DeltaTime, bool bHoisted);
	// The free look of V: the turn it adds to the neck and head over the look of the view, and where the eyes go about the
	// body (see FreeLookHeadYawMaxDegrees).
	void UpdateFreeLook(float DeltaTime, float LookYaw, float LookPitch);
	bool bFreeLook = false;
	float FreeLookBeyondSeconds = 0.f;
	float FreeLookSide = 0.f;
	float FreeLookYaw = 0.f;
	float FreeLookPitch = 0.f;
	// The eyes' way about the body (yaw, pitch), how far past their usual reach they may go now, and the camera's way.
	FVector2D FreeLookEyes = FVector2D::ZeroVector;
	float FreeLookEyeReach = 0.f;
	FVector2D FreeLookCamera = FVector2D::ZeroVector;
	float FacePainFlash = 0.f;
	float FaceLastHealth = -1.f;
	float FaceLevels[4] = { 0.f, 0.f, 0.f, 0.f };
	float BlinkLeft = 0.f;
	float NextBlinkIn = 1.f;
	// Where blinks and glances fall: seeded from the body's name, so a run plays out alike each time.
	FRandomStream LookChance;
	float NextEyeSearch = 0.f;
	float FaceLastExertion = 0.f;
	TWeakObjectPtr<AActor> EyeActor;
	// Where the attention is of one nobody plays, and where that turns the head and waist to about the body.
	void UpdateAttention(float DeltaTime);
	bool bAttentionOn = false;
	TWeakObjectPtr<AActor> AttentionActor;
	FVector AttentionPoint = FVector::ZeroVector;
	double NextAttentionAt = 0.0;
	double NextAttentionMoverLook = 0.0;
	double LastAttentionMover = -100.0;
	float AttentionYaw = 0.f;
	float AttentionPitch = 0.f;
	FVector EyePoint = FVector::ZeroVector;
	float EyeAlphaNow = 0.f;
	// The player's glance at the item targeted or reached for: where it is, how far on (0 to 1), and the turn it adds to the
	// head about the view's (pitch, yaw, degrees).
	void UpdateItemGlance(float DeltaTime);
	// The ways the face looks as the head is now posed (forward, up, left in the world), as the eyes' pose takes them.
	bool HeadFaceAxes(FVector& OutForward, FVector& OutUp, FVector& OutLeft) const;
	// Dev: the glance, the head's facing and the eyes about the view, for aedir.ItemGlanceLog.
	void LogItemGlance(float DeltaTime);
	bool bItemGlanceOn = false;
	FVector ItemGlancePoint = FVector::ZeroVector;
	float ItemGlanceAlpha = 0.f;
	FVector2D ItemGlanceTurn = FVector2D::ZeroVector;
	float ItemGlanceLogLeft = 0.f;
	// What the fists' arms hold up, for the pose.
	void FillFistArms(const UAedirInteractionComponent* Interaction);
	// Lying, the look eased in, yaw and pitch.
	FVector2D DownLook = FVector2D::ZeroVector;
	// How much of the look is still taken about the lying chest, 1 lying and down to 0 getting up.
	float DownLookHandover = 0.f;
	// Down last frame; and just up, how far below standing the hips still are and how fast they rise out of it.
	bool bWasDown = false;
	float GestureRising = 0.f;
	float StandUpDrop = 0.f;
	float StandUpDropRate = 0.f;
};
