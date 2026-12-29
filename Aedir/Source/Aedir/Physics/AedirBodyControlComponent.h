#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "PhysicsControlData.h"
#include "AedirBodyControlComponent.generated.h"

class UCapsuleComponent;
class UPhysicsControlComponent;
class USkeletalMeshComponent;

// The muscles of a fully physical body, on the engine's physics control: every part is simulated and pulled towards the pose
// by its joint to the part above it, mass-independent and critically damped, so weight, blows and momentum go through the
// body as a chain. The joints alone cannot carry the weight of everything above them, so the trunk is also turned upright
// in the world, the feet are led to where the steps set them, and a standing body carries only part of its weight. The hips
// are held to the capsule by their own control and the mesh stays on the capsule. Strength follows stamina and health;
// down, everything goes limp and carries its full weight.
// How one part of the body is held at full softness (aedir.BodySoftness 1).
USTRUCT(BlueprintType)
struct FAedirSoftPart
{
	GENERATED_BODY()

	// Share of its muscles' Hz it keeps.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body", meta=(ClampMin="0.05", ClampMax="1"))
	float StrengthShare = 1.f;

	// Damping of its muscles: under 1 it swings through once and settles, 1 and more it never does.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body", meta=(ClampMin="0.3", ClampMax="3"))
	float DampingRatio = 1.f;

	// How much of the pose's own speed its muscles are told: all of it (1) it moves with the pose, none (0) it follows late.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body", meta=(ClampMin="0", ClampMax="1"))
	float FollowSpeedShare = 1.f;

	FAedirSoftPart() = default;
	FAedirSoftPart(float InStrength, float InDamping, float InFollow) : StrengthShare(InStrength), DampingRatio(InDamping), FollowSpeedShare(InFollow) {}
};

UCLASS(ClassGroup=(Aedir), meta=(BlueprintSpawnableComponent))
class AEDIR_API UAedirBodyControlComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UAedirBodyControlComponent();

	// How quickly each part is pulled back to the pose, in Hz at full strength: a higher number is a stiffer muscle.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	float SpineStrength = 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	float HeadStrength = 19.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	float ArmStrength = 55.f;

	// The arms' muscles have a strength of their own, not only a stiffness: however far the pose has gone on, no joint of an
	// arm is turned faster up than this (radians per second squared) by a body of ArmStrengthRef with an empty hand, rested.
	// What stops the arm or the thing in its hand holds it with no more than that, and the arm comes back to the pose no
	// faster. 0 leaves the arms unbounded.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body", meta=(ClampMin="0"))
	float ArmMostAcceleration = 6000.f;

	// The same for the wrists, which are weaker than the arm above them: a blade held against something is turned by its
	// wrist no harder than this, so it cannot lever the hand and the arm round the place it rests on. 0 leaves them unbounded.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body", meta=(ClampMin="0"))
	float WristMostAcceleration = 6000.f;

	// Pressing with the hand or what it holds on something fixed (a trunk, a wall), the shoulder (X), the elbow (Y) and the
	// wrist (Z) push with no more than these torques (newton metres), as a person of ArmStrengthRef does, whatever they carry.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	FVector ArmPressTorqueNm = FVector(80.f, 60.f, 20.f);

	// On, no joint of an arm ever turns with more than a person's torque, whatever the hand carries or meets: up to
	// ArmSwingTorqueNm (shoulder, elbow, wrist; newton metres) moving freely, coming down to ArmPressTorqueNm where the arm is
	// stopped by something and presses on it. Both by Strength (ArmStrengthShareMinMax) and breath (ArmTiredShare).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	bool bArmForceCapped = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	FVector ArmSwingTorqueNm = FVector(400.f, 250.f, 120.f);

	bool IsArmForceCapped() const;
	// A struck, wounded or broken arm has less strength in all of it, the most each joint pulls with, its wrist and its grip,
	// not only a softer spring: at the most it can pull, as in a swing, a softer spring alone changed nothing.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	bool bArmWeakens = false;

	// The least and the most of its strength such an arm is left with: at the least it still lifts its own weight.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	FVector2D ArmLeftShareMinMax = FVector2D(0.4f, 1.f);

	// What an arm (0 left, 1 right) has left of its strength after its wounds, a break and the slack of a blow just now.
	float GetArmLeft(int32 Side) const;
	// What this body's arms have of a rested person's strength at ArmStrengthRef (Strength and breath).
	float GetArmForceShare() const;
	// How easily two bodies' turn against each other, or a place on both drawn apart, gives to a torque (1/(kg cm2)) or a force
	// (1/kg): the least of the axes of the given turn, so a bound set by it is never passed on any of them.
	// The parent is the body a muscle hangs from, or a joint's second one.
	static double GetTurnGive(const struct FBodyInstance* Parent, const struct FBodyInstance* Child, const FQuat& Axes);
	static double GetPullGive(const struct FBodyInstance* Parent, const struct FBodyInstance* Child, const FVector& At, const FQuat& Axes);
	// Dev: each joint of an arm, how far it is off its pose, what holds it and the most it may (for aedir.HandMoveLog).
	FString DescribeArmForces(int32 Side) const;

	// An arm held up in the fight stance makes good this share of what the trunk and the collarbone under it have swung off
	// the pose, turned at the shoulder by no more than ArmSteadyMostDegrees, so its hand goes where the mouse sends it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body", meta=(ClampMin="0", ClampMax="1"))
	float ArmSteadyShare = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body", meta=(ClampMin="0", ClampMax="90"))
	float ArmSteadyMostDegrees = 40.f;

	// The Strength at which the arms have ArmMostAcceleration; a stronger or weaker body has more or less of it by its
	// Strength over this, kept within ArmStrengthShareMinMax.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body", meta=(ClampMin="1"))
	float ArmStrengthRef = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	FVector2D ArmStrengthShareMinMax = FVector2D(0.5f, 2.5f);

	// Out of breath, the arms have this share of their strength; rested, all of it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body", meta=(ClampMin="0", ClampMax="1"))
	float ArmTiredShare = 0.6f;


	// A hand or forearm made solid again inside something (a blade let out of wood it was passing) is pushed out of it no
	// faster than this (cm/s), rather than thrown out in a frame.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body", meta=(ClampMin="0"))
	float HandMostDepenetrationSpeed = 60.f;

	// The hands (and what they hold) are swept along their way between frames, so a blade at swing speed cannot pass through
	// another, or through a wall, between two of them.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	bool bHandsSweptAlong = true;

	// How fast up each arm can be turned now (left, right; radians per second squared, 0 for no bound).
	float GetArmMostAcceleration(int32 Side, bool bWrist = false) const;

	// How near the arm's joint nearest the end of its range is to it, and so how tensed the arm is: 0 short of where the
	// hold starts (ArmEndNearShareMinMax.X), 1 at the end.
	float GetArmEndShare(int32 Side) const { return ArmEnd[FMath::Clamp(Side, 0, 1)]; }
	FName GetArmEndBone(int32 Side) const { return ArmEndBone[FMath::Clamp(Side, 0, 1)]; }

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	float LegStrength = 24.f;

	// The hips' hold on the capsule: where they are and how they are turned. Soft enough (Hz) that the hips give under the
	// body's weight: they sink on a landing, dip under a blow and bob as it walks, and the legs bring them back.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	float HipLinearStrength = 6.f;

	// Walking on under its own keys the hips keep to the capsule this hard (Hz) instead: soft, they wobbled about it every
	// step, a jerk in the walk the feet did not have. Landings, blows and stumbles keep the soft hold above.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	float HipWalkLinearStrength = 20.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	float HipAngularStrength = 15.f;

	// How strongly the trunk and head are turned upright in the world, in Hz: a blow or a landing bends them over a moment.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	float PostureStrength = 16.f;

	// How strongly each foot is pulled to where the pose sets it, in Hz.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	float FootStrength = 6.f;

	// Share of its weight a body carries while standing at full strength; down it carries all of it. Weaker or more tired it
	// carries more of it (towards all at no strength), and sags under it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	float StandingGravity = 0.7f;

	// How hard the hips are lifted while getting up, against how hard they are held standing: the legs and arms do not yet
	// carry the body, so the hips' muscles lift all of it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	float RiseHipShare = 0.25f;

	// Getting up, the trunk, the head and the arms hold to the pose with only this share of their strength, so blows and
	// the body's own moves show on them; the legs and the hips keep theirs to lift it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	float RisingMuscleShare = 0.4f;

	// A blow slackens the arms only this share as much as the trunk and the head (0 not at all, 1 alike): slack, they were
	// flung about by the jolt of the trunk, most after a blow to the head or the neck, which pushes the chest hardest.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body", meta=(ClampMin="0", ClampMax="1"))
	float BlowArmSlackShare = 0.2f;

	// Standing, the feet carry part of the body's weight (StandingGravity); getting up, this share of what they take off is
	// given back to it, so the muscles lift a body that weighs what it does.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body", meta=(ClampMin="0", ClampMax="1"))
	float RisingWeightShare = 1.f;

	// The neck and the head are turned toward the pose in the world with this share of the trunk's upright hold
	// (PostureStrength); the rest of their hold is their joints to the chest (HeadStrength), which carry them with it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body", meta=(ClampMin="0", ClampMax="2"))
	float HeadPostureShare = 1.f;

	// Struck, staggering or falling, the neck and the head keep only this share of that hold in the world, so they ride on
	// the bent trunk through their joints, as one with it, instead of standing upright where the pose has them.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body", meta=(ClampMin="0", ClampMax="1"))
	float HeadPostureShakenShare = 0.15f;

	// The muscles' targets are set from the animation every frame near the player's view; further than X they are set
	// FarControlSeconds apart, further than Y VeryFarControlSeconds apart (the physics between keeps the last targets), and
	// dead every DeadControlSeconds. Saves the frame in a crowd (aedir.BodyFarRate 0 sets every frame).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body|Cost", meta=(Units="cm"))
	FVector2D FarControlCmMinMax = FVector2D(1000.0, 2500.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body|Cost", meta=(ClampMin="0", Units="s"))
	float FarControlSeconds = 1.f / 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body|Cost", meta=(ClampMin="0", Units="s"))
	float VeryFarControlSeconds = 1.f / 15.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body|Cost", meta=(ClampMin="0", Units="s"))
	float DeadControlSeconds = 0.1f;

	// Up off the ground, the getting-up strengths (RiseHipShare, RisingMuscleShare, RisingWeightShare) give way to the
	// standing ones over this long, so the same hold that lifted the body goes on carrying it with no jump in between.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body", meta=(ClampMin="0.05", Units="s"))
	float RiseHandOverSeconds = 0.8f;

	// A foot is turned to the pose in the world only with this share of its pull at no hold left (all of it at a full
	// hold): a foot held flat to the ground by its turn alone would carry a body whose weight has gone past it, which only
	// the ground under the foot can do. With the hold gone it rolls onto its edge and the body goes over it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body", meta=(ClampMin="0", ClampMax="1"))
	float StandHoldFootTurnKeepShare = 0.15f;

	// The trunk and the head hold to the pose with this share of their strength all the time, so blows move them.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	float TrunkMuscleShare = 0.85f;

	// What is left of every muscle in a body that is down.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	float LimpShare = 0.07f;

	// What is left of every muscle in a dead body. At the moment of death the muscles still hold the shape the body had
	// then with DeadStartShare of their strength, and give way to DeadShare over DeadFadeSeconds: the body goes down as a
	// whole and settles, its joints still resisting being folded, rather than flowing to the ground like dough.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	float DeadStartShare = 0.09f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	float DeadShare = 0.03f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	float DeadFadeSeconds = 3.f;

	// Down or dead, the elbows and wrists keep only this share of what the rest of a loose arm keeps, so the forearms and
	// hands hang and fall as weights instead of standing up in the air.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body", meta=(ClampMin="0", ClampMax="1"))
	float LimpForearmShare = 0.25f;

	// Hauled up off the ground by the hips, a body still down keeps these shares of its muscles for the trunk and the head,
	// and for the legs, pulling it weakly towards standing.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body", meta=(ClampMin="0", ClampMax="1"))
	float HoistMuscleShare = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body", meta=(ClampMin="0", ClampMax="1"))
	float HoistLegShare = 0.45f;

	// Down but awake, the legs keep this share of the strength the rest of the body keeps: enough to draw them in, not to
	// straighten them against the ground and push the body along.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body", meta=(ClampMin="0", ClampMax="1"))
	float DownAwakeLegShare = 0.3f;

	// Lying awake with nothing asked of them, the arms and the legs keep only these shares of their muscle, so they lie on
	// the ground by their weight instead of being held in the air over it (see SetDownRest).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body", meta=(ClampMin="0", ClampMax="1"))
	float DownRestArmShare = 0.012f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body", meta=(ClampMin="0", ClampMax="1"))
	float DownRestLegShare = 0.03f;

	// Just hauled up, the legs' share of their strength they come in from (to all of it as the hold comes in).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body", meta=(ClampMin="0", ClampMax="1"))
	float SettleLegStartShare = 0.85f;

	// And its hips are held on the capsule by this share of their hold from the first: they carry the body's weight (the
	// legs standing do not meet the ground), and held by none they let it drop.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body", meta=(ClampMin="0", ClampMax="1"))
	float SettleHipStartShare = 0.85f;

	// And its feet are held where they stand by this share of what they are later.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body", meta=(ClampMin="0", ClampMax="1"))
	float SettleFootStartShare = 0.5f;

	// And for the neck, which holds the head up and turns it the way the body rises.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body", meta=(ClampMin="0", ClampMax="1"))
	float HoistHeadShare = 0.6f;

	// And for the arms, which push the body up off the ground.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body", meta=(ClampMin="0", ClampMax="1"))
	float HoistArmShare = 0.3f;

	// The arm kept off the ground to fight with while the body gets up has this share of its muscle.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body", meta=(ClampMin="0", ClampMax="1"))
	float HoistFreeArmShare = 0.6f;

	// What is left of the muscles of a leg whose bone is broken: it swings loose, still hanging together. A broken arm keeps
	// what a limp body's arm has (LimpShare).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	float BrokenShare = 0.02f;

	// A broken arm's shoulder keeps this much of its strength and holds the arm hanging down at the side, a little out, so
	// the arm swings from it as a weight and does not flap about the shoulder like an empty sleeve.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	float BrokenShoulderShare = 0.7f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	float BrokenArmOutDegrees = 12.f;

	// A broken arm's joints are damped this many times as much as a whole arm's, and dragged on by the body it hangs from
	// (extra damping): as a limp body's arm is, so it swings as a weight of muscle, not as a stick on a string.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	float BrokenArmDampingShare = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	float BrokenArmDrag = 2.f;

	// Damping of the muscles, 1 for no overshoot.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	float DampingRatio = 1.25f;

	// A softer, freer body on its feet: aedir.BodySoftness goes from the settings above (0) to these (1), part by part.
	// SoftPosture is the trunk's upright hold in the world, SoftHeadPosture the head's. The collar and the arm go soft only
	// as far as the arm is free (SetArmsFree): one that aims, guards or holds keeps all it has.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body|Softness")
	FAedirSoftPart SoftSpine = FAedirSoftPart(0.35f, 0.75f, 0.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body|Softness")
	FAedirSoftPart SoftPosture = FAedirSoftPart(0.3f, 0.75f, 0.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body|Softness")
	FAedirSoftPart SoftNeck = FAedirSoftPart(0.4f, 0.75f, 0.2f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body|Softness")
	FAedirSoftPart SoftHeadPosture = FAedirSoftPart(0.35f, 0.8f, 0.2f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body|Softness")
	FAedirSoftPart SoftCollar = FAedirSoftPart(0.4f, 0.9f, 0.3f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body|Softness")
	FAedirSoftPart SoftFreeArm = FAedirSoftPart(0.2f, 0.8f, 0.2f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body|Softness")
	FAedirSoftPart SoftLegs = FAedirSoftPart(0.8f, 1.f, 1.f);

	// The muscles of the collarbone (X) and the upper arm (Y) are damped this many times as much as the others'. A muscle's
	// strength and damping are reckoned by the one part it turns, and these carry the whole arm and what it holds.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	FVector2D ArmCarryDampingShares = FVector2D(1.f, 1.f);

	// A muscle's strength is reckoned on the weight of its own bone alone, while the collarbone and the upper arm carry the
	// whole arm and a sword out at its end: in the fight stance they pull this many times as hard (X the collarbone, Y the
	// upper arm, Z the rest of the arm, as shares of the strength in Hz), so the hand does not come late and swing on past.
	// Only where bArmCarryOneHand or bArmCarryTwoHands says so, and only together with ArmCarryAccelerationShare: held to the
	// old most, a harder pull changes nothing.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	FVector ArmCarryHzShares = FVector(3.f, 3.5f, 2.f);

	// ...and are turned up this many times as fast at most (ArmMostAcceleration, WristMostAcceleration).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body", meta=(ClampMin="1"))
	float ArmCarryAccelerationShare = 16.7f;

	// Whether an arm that swings a weapon alone has that strength for what it carries, and whether both have it with the
	// weapon held in both hands. Off, each arm has only its own.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	bool bArmCarryOneHand = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	bool bArmCarryTwoHands = false;

	// How far an arm (0 left, 1 right) has that strength now (0..1).
	float GetArmCarry(int32 Side) const;

	// Damping of the arms' muscles: well past 1, so a swung or struck arm gives and comes back without wobbling.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	float ArmDampingRatio = 2.2f;

	// An arm's joints near the ends of their range hold as ligaments and the joint's capsule do, not as a wall: from the
	// first share of the way to the end (X) to all of it (Y) a joint is held harder and dragged more, so the arm slows and
	// stops there instead of striking the limit and springing back off it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body|Arm ends")
	FVector2D ArmEndNearShareMinMax = FVector2D(0.65f, 1.f);

	// The pose an arm's joint is pulled to is kept inside its range: as asked up to X of the way to the end, from there eased
	// in so it never gets past Y. Asked past the end, the muscle pulled the joint hard against it, and it shook there or
	// was turned over the other way round it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body|Arm ends")
	FVector2D ArmPoseInRangeShareMinMax = FVector2D(0.75f, 0.95f);

	// How far the upper arm turns about its own length either way (degrees): a shoulder turns the arm in and out by some
	// 70 to 90 degrees; the body's own joints let it 60, and the pose asked more of it in the guard and overhead, where it
	// was held against the end and shook. 0 leaves the joint as the body has it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body|Arm ends", meta=(ClampMin="0", ClampMax="120"))
	float UpperArmTwistDegrees = 75.f;

	// A person's elbow and wrist ranges, in the body's joint frames (degrees, from X to Y): the joints of the body itself let
	// the elbow bend some 60 degrees backwards and as far sideways, and the wrist round 140 degrees every way, and a fast
	// swing threw them there. The arm is held to these by the hold at its ends and its pose is kept inside them. The elbow's
	// bend (0 about as an arm hangs), its bend sideways and its turn about the forearm.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body|Arm ends")
	FVector2D ElbowBendDegreesMinMax = FVector2D(-20.f, 85.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body|Arm ends")
	FVector2D ElbowSideDegreesMinMax = FVector2D(-20.f, 25.f);

	// The elbow kept by how far it bends all told (up to ElbowBendDegreesMinMax.Y), whichever way of its joint frame that
	// lies, instead of its bend and its sideways bend each in their own range. The right elbow's joint frame lies turned
	// from the left's: its fold read as a sideways bend, was held at ElbowSideDegreesMinMax, and the forearm and the blade
	// stood up off the pose. The left's fold reads as its bend, and its sideways range keeps a second hand's elbow out.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body|Arm ends")
	bool bRightElbowKeptByWholeBend = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body|Arm ends")
	bool bLeftElbowKeptByWholeBend = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body|Arm ends")
	FVector2D ElbowTurnDegreesMinMax = FVector2D(-80.f, 80.f);

	// The wrist's bend one way (the first of its swings), the other way (the second) and its turn about the hand.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body|Arm ends")
	FVector2D WristBendDegreesMinMax = FVector2D(-80.f, 80.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body|Arm ends")
	FVector2D WristSideDegreesMinMax = FVector2D(-60.f, 60.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body|Arm ends")
	FVector2D WristTurnDegreesMinMax = FVector2D(-80.f, 80.f);

	// How the hold rises over that way: 1 evenly, more for little at first and most at the very end.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body|Arm ends", meta=(ClampMin="1", ClampMax="6"))
	float ArmEndRisePower = 2.f;

	// A joint coming at its end fast is held as it will be this long ahead (s): braked before the end, not caught at it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body|Arm ends", meta=(ClampMin="0", ClampMax="0.5", Units="s"))
	float ArmEndLeadSeconds = 0.25f;

	// Tensed at an end, a joint lets go of it over this long (s) once it is away from it, instead of from one step to the
	// next: flickering in and out of being held hard at the end, the arm was shaken.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body|Arm ends", meta=(ClampMin="0", ClampMax="2", Units="s"))
	float ArmEndLetGoSeconds = 0.35f;

	// This share of it for the arm of the second hand on a handle held in both.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body|Arm ends", meta=(ClampMin="0", ClampMax="1"))
	float ArmEndSecondHandShare = 0.5f;

	// A joint's own stiffness near its end, times its usual: from X where the hold starts to Y at the end itself.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body|Arm ends")
	FVector2D ArmEndStiffShareMinMax = FVector2D(1.f, 2.5f);

	// The drag on a joint's turning near its end (the joint's capsule), whatever the pose asks: X where the hold starts, Y
	// at the end.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body|Arm ends")
	FVector2D ArmEndDragMinMax = FVector2D(0.f, 25.f);

	// The drag on every joint of an arm sent to the end of its reach (a weapon out at the edge of the mouse's field): X where
	// the hold starts, Y at the end. Stopped there, the arm swung on about the shoulder, whose own joint was nowhere near its
	// end. Fists are not sent there, so a punch thrown on the run still comes round wide with the body.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body|Arm ends")
	FVector2D ArmEndWholeDragMinMax = FVector2D(0.f, 40.f);

	// With any joint of an arm near its end the muscles all round it tense against each other: every joint of that arm is
	// held this many times as hard (X where the nearest one's hold starts, Y at its end), so the arm does not wobble there,
	// while in the middle of its range it stays as free and heavy as ever.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body|Arm ends")
	FVector2D ArmEndTenseShareMinMax = FVector2D(1.f, 3.f);

	// The same for their damping, times the arm's own (ArmDampingRatio).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body|Arm ends")
	FVector2D ArmEndTenseDampingShareMinMax = FVector2D(1.f, 2.5f);

	// Tensed so, the arm can hold with this many times its usual strength (ArmMostAcceleration): the muscles that pull the
	// other way are holding it too.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body|Arm ends")
	FVector2D ArmEndTenseMostShareMinMax = FVector2D(1.f, 2.5f);

	// The wrist and fingers against the rest of the arm: looser, so a blow and the weight of what the hand holds show in it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	float WristShare = 0.4f;

	// The same with one thing held in both hands, which steady each other.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	float TwoHandWristShare = 0.8f;

	// A wrist holding a weapon in one hand is set firmer, braced against what the blade meets: another's blow on it is held,
	// yet still turns the wrist a little.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	float ArmedWristShare = 0.7f;

	// Every frame: how far one thing is held in both hands (0..1).
	void SetTwoHandGrip(float Alpha);
	// Every frame: which hands hold a weapon (left, right).
	void SetHandsArmed(bool bLeft, bool bRight);
	// The hand that holds on second to a weapon held in both (0 left, 1 right, -1 none): its wrist gives to the grip that
	// holds it on the handle, by TwoHandSecondWristShare, and never wrings against the first hand's turn.
	void SetSecondHand(int32 Side);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body", meta=(ClampMin="0", ClampMax="1"))
	float TwoHandSecondWristShare = 0.4f;

	// The same for that hand's forearm, so it turns along with the handle.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body", meta=(ClampMin="0", ClampMax="1"))
	float TwoHandSecondForearmShare = 1.f;
	// How far a blow just now has slackened the muscles (0..1), so it is felt through the body; it passes off by itself.
	void SetBlowSoftness(float Share);
	// How shaken the body is (0..1): struck, staggering or falling. The head's hold in the world gives way by it.
	void SetShaken(float Share);
	// How much the body is walking on under its own keys (0-1): the hips take HipWalkLinearStrength by this share.
	void SetWalkShare(float Share);
	// How much of its muscle the waist keeps standing or kneeling (1 all of it): eased out as a mortally wounded body sags.
	void SetWaistHold(float Share);
	// How free each arm is, 0 (aiming, guarding or holding) to 1 (hanging loose): how far aedir.BodySoftness reaches it.
	void SetArmsFree(float Left, float Right);
	float GetWaistHold() const { return WaistHold; }
	// The same for the neck and the head.
	void SetNeckHold(float Share);
	// How much slacker still the part a blow landed on is (0..1): the trunk, the head, the left arm, the right arm, the left
	// leg, the right leg.
	void SetPartBlowSoftness(const float (&Shares)[6]);
	// How much of the whole body's slack from a blow the neck takes (1 all of it, 0 only its own).
	void SetNeckBlowShare(float Share);
	// How much of RestSoftness the body has all the time, blow or not (0 none, 1 all of it).
	void SetRestSoftness(float Share);
	// How far the trunk, the neck, the legs and an arm that hangs free go toward their soft muscles at rest (as
	// aedir.BodySoftness does); the hands and the wrists stay as firm as they are.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body", meta=(ClampMin="0", ClampMax="1"))
	float RestSoftness = 0.18f;

	// Builds the controls on the body's bones; called again whenever the physics bodies are made anew.
	void Setup(USkeletalMeshComponent* InMesh, UCapsuleComponent* InCapsule);
	bool IsReady() const { return bReady; }

	// Every frame: how strong the body holds itself up (0..1), and how strong each arm is.
	void SetStrengths(float Upright, float LeftArm, float RightArm);

	// Every frame: how much of the hold that carries the hips and keeps the trunk upright the balance has left (0..1).
	void SetStandHold(float Share);

	// The leg throwing a kick (0 left, 1 right, -1 none): its foot is driven along the kick much harder than a step.
	void SetKickLeg(int32 Leg);

	// Getting up, the arm free to fight with (0 left, 1 right, -1 neither).
	void SetHoistFreeArm(int32 Arm);

	// How much harder a kicking foot is driven than a stepping one.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	float KickFootShare = 5.f;

	// Every frame: how much what each hand holds slows its arm (1 for an empty hand).
	void SetArmLoads(float Left, float Right);

	// How near each arm is sent to the end of where it can go (0 well inside, 1 at the end), from what steers it: the arm is
	// tensed for it as for a joint at its end (ArmEndTense*).
	void SetArmReachEnds(float Left, float Right);

	// How far each arm is pressing on something fixed with what it holds (0 to 1): then its joints push with no more than
	// ArmPressTorqueNm.
	void SetArmPressing(float Left, float Right);
	// How far each arm is held up in the fight stance (0 to 1), and so steadied against the trunk (ArmSteadyShare).
	void SetArmSteady(float Left, float Right);
	float GetArmPressing(int32 Side) const { return ArmPressing[FMath::Clamp(Side, 0, 1)]; }

	// Getting up off the ground: the hips stay physical and are lifted by their control, the legs push on the ground.
	void SetRising(bool bInRising);
	// Eases the getting-up strengths into the standing ones once up (RiseHandOverSeconds); called every frame.
	void EaseRising(float DeltaTime);

	// Jumping or falling, the body carries all its weight.
	void SetAirborne(bool bInAirborne);

	// A body down on the ground: limp, every part loose. Back up, it is tied to the capsule again.
	void SetLimp(bool bInLimp);

	// Down but awake (not dead, not senseless), the share of a standing body's muscle it keeps, 0 to 1: it lies firm in its
	// pose and can turn, guard and strike from the ground. 0 leaves it as limp as LimpShare.
	// ArmShare is the same for the arms, which guard and strike from the ground as standing while the rest lies looser.
	void SetDownAwake(float Share, float ArmShare);
	// Lying awake, how far each arm and the legs are let down to rest on the ground (0 to 1).
	void SetDownRest(float LeftArm, float RightArm, float Legs);
	// Just gone out on its feet: the muscles of the trunk and arms (BodyWeight) and of the legs (LegWeight) still hold this
	// much of Tone over what a slack body keeps, 0 to 1 each, fading as the body goes down.
	void SetFaint(float BodyWeight, float LegWeight, float Tone);
	// Knocked off its feet or out of getting up just now: how far, 0 to 1, the legs of a body down but awake are as slack as
	// a senseless one's, so a crouch the blow broke folds under the weight instead of straightening and throwing it up.
	void SetLegSlack(float Share);
	// Down and being hauled up by the hips: how far, 0 to 1, the muscles have come back to HoistMuscleShare.
	void SetHoist(float Share);
	// How much of their hold the hips on the capsule and the feet on the ground have, 0 to 1, and how far the muscles have come
	// from the strength the body hauled itself up with to all of theirs: just handed back to the capsule, it comes in from
	// nothing.
	void SetHoldEase(float Share);
	// Hauled up and handed over to the standing pose, the arms keep the shape they have for this long before they go after
	// the pose: its first moments put a hand where the body never had it, and the arm was flung there and back.
	void HoldArmsThroughHandover(float Seconds);
	// Dead, the body keeps only DeadShare of its muscles.
	void SetDead(bool bInDead);
	// Which limbs have a broken bone: left arm, right arm, left leg, right leg.
	// How far in each limb is broken (0 whole, 1 the hand or foot, 2 from the forearm or shin, 3 the whole limb).
	void SetBrokenLimbs(int32 LeftArm, int32 RightArm, int32 LeftLeg, int32 RightLeg);

	// An arm freed from where it was caught pulls back to its pose ArmFreeBoost times as hard for a moment.
	void SetArmBoost(bool bRight, bool bBoost);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	float ArmFreeBoost = 3.f;

	// A punch being thrown is driven out by its arm this many times as hard as the arm holds its guard, so the hand keeps up
	// with the pose and reaches as far as it does with the physics off.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body", meta=(ClampMin="1", ClampMax="5"))
	float PunchArmBoost = 1.8f;

	// The arm throwing a punch now (0 left, 1 right, -1 none).
	void SetPunchArm(int32 Side);

	// A weapon swung hard is driven by its arm up to this many times as hard as a guard is held, by how hard the swing is.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body", meta=(ClampMin="1", ClampMax="5"))
	float SwingArmBoost = 1.8f;

	// How hard each arm is driven by a weapon swing now (0..1, left and right).
	void SetSwingArms(float Left, float Right);

	// An arm (from the upper arm down) shown as the pose has it, its bodies simulating under it, or shown where its bodies are.
	void SetArmsPosed(bool bLeft, bool bRight);
	bool IsArmPosed(bool bRight) const { return bArmPosed[bRight ? 1 : 0]; }

	// The whole body shown as the pose has it and its bodies moved with the pose (kinematic): no physics in the look of it.
	void SetWholePosed(bool bPosed);
	bool IsWholePosed() const { return bWholePosed; }


	// While getting up the hips are carried through the moves by the pose; otherwise the control holds them.
	void SetHipsCarried(bool bCarried);
	// Whether the whole body passes everything instead of touching it. Told here: the control sets the bodies' collision anew
	// every frame, whatever else has set it.
	void SetPassable(bool bPassable);

	// A foot on the ground stays where the pose plants it; lifted, it swings free.
	void SetFeetPlanted(bool bLeft, bool bRight);

	// Where the pose has a bone this frame, in the world: where its muscles are pulling it.
	FVector GetPoseLocation(FName Bone) const;

	// What the holds that no ground gives (the hips held to the capsule, the trunk and head held upright in the world) are
	// pushing the body with this step, as the turning force about the ground point given. The ground would have to give it
	// back from under the feet: divided by the body's weight it is how far the weight would sit off where it is.
	bool GetUngroundedHoldMoment(const FVector& GroundPoint, FVector& OutMoment, FVector* OutHipLinearMoment = nullptr) const;

	// The turning force the feet are held flat in the world with this step, both feet together, and the force pressing
	// them (each kept to what a foot of its size standing on the ground could give is the caller's to judge).
	bool GetFootHoldTorque(FVector& OutTorque, FVector& OutForce) const;
	// Where and how turned the pose has a bone this frame, in the world. Identity when nothing has been read yet.
	FTransform GetPoseTransform(FName Bone) const;

	// The capsule's physical body was made anew (its collision turned back on): the hips are tied to the new one.
	void RebindHips(UCapsuleComponent* InCapsule);

	// The body was moved at once (a teleport, a respawn): every part is put where the pose has it, at rest.
	void Teleported(const FVector& Offset);


private:
	void ApplyMultipliers();
	void ApplyLegContacts();
	// A broken arm hangs from the shoulder by its own weight, whether the rest is posed or held by its muscles.
	void ApplyBrokenArms();
	// Muscles that hold the shape the body has now (the parent and child bones' turn to each other as they are), not
	// the pose the animation asks; or back to the animation's pose.
	void HoldShapeNow(const TArray<FName>& Names);
	void FollowAnimation(const TArray<FName>& Names);
	// The shoulder muscle of a broken arm holds it hanging at the side.
	void HangBrokenArm(int32 Side);
	// Hangs only what lies from an arm's break out, the arm above still its own.
	void HangBelowBreak(int32 Side);
	// What is left of a dead body's muscles now, fading from the moment of death.
	float GetDeadShareNow() const;

	UPROPERTY(Transient)
	TObjectPtr<UPhysicsControlComponent> Control;
	// The frame the controls' own copy of the pose was last emptied (made anew, or the body carried over by a teleport);
	// until they take it again at their next step, the pose is read off the body.
	uint64 PoseCacheEmptiedFrame = 0;

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> Mesh;

	TArray<FName> SpineControls;
	TArray<FName> PostureControls;
	TArray<FName> HeadPostureControls;
	TArray<FName> FootControls;
	TArray<FName> LegModifiers;
	TArray<FName> LegBones;
	TArray<FName> HeadControls;
	TArray<FName> LeftArmControls;
	// Each side's shoulder, upper arm, elbow and wrist controls, as UpdateArmEnds holds them at their ends, made with the
	// controls; and what joint each is (1 the elbow, 2 the wrist, 0 another), so nothing is read off names every frame.
	TArray<FName> ArmEndControls[2];
	TMap<FName, uint8> ArmEndJointKind;
	TArray<FName> RightArmControls;
	TArray<FName> LeftHandControls;
	TArray<FName> RightHandControls;
	// The elbows' muscles (left, right), of the arm controls above.
	TArray<FName> ForearmControls[2];
	float TwoHandGrip = 0.f;
	int32 SecondHand = -1;
	bool bHandArmed[2] = { false, false };
	float BlowSoftness = 0.f;
	float Shaken = 0.f;
	float WalkShare = 0.f;
	float WaistHold = 1.f;
	float NeckHold = 1.f;
	float ArmFree[2] = { 0.f, 0.f };
	// The softness last applied, and the share of the pose's speed last told to the trunk, its posture, the neck, its
	// posture, the legs and either arm (collar, then the rest); below 0 to be set again.
	float AppliedSoftness = 0.f;
	float AppliedFollow[9] = { 1.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f };
	float PartBlowSoftness[6] = { 0.f, 0.f, 0.f, 0.f, 0.f, 0.f };
	float NeckBlowShare = 1.f;
	float RestShare = 0.f;
	TArray<FName> LegControls;
	TArray<FName> LeftLegControls;
	TArray<FName> RightLegControls;
	bool bDead = false;
	double DeadTime = 0.0;
	bool bBroken[4] = { false, false, false, false };
	int32 BreakLevel[4] = { 0, 0, 0, 0 };
	// The muscles and the bodies of each limb from where it broke out (left arm, right arm, left leg, right leg).
	TArray<FName> BrokenControls[4];
	TArray<FName> BrokenModifiers[4];
	TMap<FName, FName> ModifierBones;
	void GatherBroken();
	// For each muscle, the bone it pulls from and the one it pulls on; and each arm's shoulder muscle.
	TMap<FName, TPair<FName, FName>> MuscleBones;
	FName ShoulderControls[2];
	FName CollarControls[2];
	FName HipControl;
	FName LeftFootControl;
	FName RightFootControl;
	int32 KickLeg = -1;
	int32 HoistFreeArm = -1;
	FPhysicsControlData HipData;
	FName HipModifier;
	FName LeftFootModifiers[2];
	FName RightFootModifiers[2];
	TArray<FName> ArmModifiers[2];
	bool bArmPosed[2] = { false, false };
	bool bArmLoose[2] = { false, false };
	// Holds each arm's joints harder and drags them near the ends of their range, and tenses the whole arm with them.
	void UpdateArmEnds();
	// Sets how often the muscles' targets are set, by the distance to the player's view (see FarControlCmMinMax).
	void UpdateControlRate();
	// Each arm control's target last set by UpdateArmEnds, so an unchanged one is not set again.
	TMap<FName, FQuat> AppliedArmTargets;
	float ArmEnd[2] = { 0.f, 0.f };
	float ArmReachEnd[2] = { 0.f, 0.f };
	FName ArmEndBone[2];
	// What was last set on each arm muscle for its end (its own hold share, the arm's tense share), so it is set anew only
	// when it has changed.
	TMap<FName, FVector2f> AppliedArmEnds;
	// How near its end each arm joint was the time before, when, and how fast it was coming at it then.
	TMap<FName, FVector3f> ArmEndAlongWas;
	// How tensed at its end each arm joint is held, let go of slowly, and when it was last worked out.
	TMap<FName, FVector2f> ArmEndHeld;
	bool bArmHeldForHandover[2] = { false, false };
	double HandoverArmsUntil = 0.0;
	void ReleaseHandoverArms(bool bForce);
	bool bArmBoost[2] = { false, false };
	bool bWholePosed = false;

	bool bReady = false;
	bool bLimp = false;
	float Hoist = 0.f;
	bool bPassableNow = false;
	float DownAwake = 0.f;
	float DownAwakeArms = 0.f;
	float DownRest[3] = { 0.f, 0.f, 0.f };
	float FaintBodyWeight = 0.f;
	float FaintLegWeight = 0.f;
	float FaintTone = 0.f;
	float LegSlack = 0.f;
	int32 PunchArm = -1;
	float SwingArm[2] = { 0.f, 0.f };
	float HoldEase = 1.f;
	bool bAirborne = false;
	bool bRising = false;
	// How much the getting-up strengths still count, 1 getting up, easing to 0 once up.
	float RiseShare = 0.f;
	bool bHipsCarried = false;
	bool bLeftPlanted = false;
	bool bRightPlanted = false;
	float Upright = 1.f;
	float LeftArmShare = 1.f;
	float RightArmShare = 1.f;
	float LeftLoadShare = 1.f;
	float RightLoadShare = 1.f;
	// The bound each arm's muscles were last set to.
	float AppliedArmMost[2] = { -1.f, -1.f };
	float AppliedWristMost[2] = { -1.f, -1.f };
	double AppliedKey = -1.0;
	float AppliedTuning = 0.f;
	float StandHold = 1.f;
	float AppliedStandHold = 1.f;
	float ArmPressing[2] = { 0.f, 0.f };
	float ArmSteady[2] = { 0.f, 0.f };
	float AppliedPressing[2] = { 0.f, 0.f };
	float GetPressedMost(const FName& Name, float Most) const;
	// The bound a joint's torque in newton metres comes to for what its bodies weigh now (rad/s2), 0 with none known.
	float GetTorqueMost(const FName& Name, double Pressing) const;
	// What each arm joint was last set to: how fast it is pulled (Hz) and the most (rad/s2).
	TMap<FName, FVector2f> AppliedArmDrives;
	bool bAppliedForceCap = false;
};
