#pragma once

#include "CoreMinimal.h"
#include "Audio/AedirSfxSubsystem.h"
#include "PhysicsEngine/ConstraintInstance.h"
#include "Combat/AedirCombatTypes.h"
#include "Components/ActorComponent.h"
#include "Engine/HitResult.h"
#include "AedirBalanceComponent.generated.h"

class ACharacter;
class UCapsuleComponent;
class UCharacterMovementComponent;
class UAedirStatsComponent;
class UPrimitiveComponent;
class UPhysicalAnimationComponent;
class UAedirCombatComponent;
class UAedirInteractionComponent;
class UAedirGaitComponent;
class UAedirFistArms;
class USkeletalMeshComponent;

// How a body that is down gets back on its feet, which depends on how it lies.
UENUM(BlueprintType)
enum class EAedirGetUpStyle : uint8
{
	None,
	// Face down: pushed up onto the hands and knees, one foot brought forward, then up off it.
	FromFront,
	// On the back: propped up on the hands, sat on the hips, the feet drawn in to them, then up over the feet.
	FromBack
};

// One step of getting up off the ground: where the hips are and how the body is bent there. Heights and distances are in
// cm for a body whose hips stand 95 cm high; back is from where the hips lay towards the feet; the trunk's angle is from
// lying flat with the head the way it lay (0) to upright (90) and on over the feet (past 90). Bends are in degrees:
// the hips and knees forward, the back bowed forward, the arms raised forward from hanging, the elbows bent.
USTRUCT(BlueprintType)
struct FAedirGetUpStage
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HipHeightCm = 13.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HipBackCm = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float TrunkDegrees = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HipBend = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float KneeBend = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float BackBow = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float ArmRaise = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float ElbowBend = 0.f;

	// How much the hands lean on the ground here, 0 to 1.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="1"))
	float Hands = 1.f;

	// How much the knees (face down) or the feet (on the back) are held to the ground at their spot, 0 to 1.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="1"))
	float Legs = 0.f;

	// Seconds this step takes to come to from the one before, for a body fresh and whole.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float Seconds = 1.f;

	// How far one leg, picked at random as the body starts up, is put forward of the other, 0 to 1: its hip and knee bent
	// as LeadHipBend and LeadKneeBend, its foot set down flat LeadFootAheadCm ahead of where the step has the hips (face
	// down: kneeling on the other knee, the body pushes up off that foot).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="1"))
	float Lead = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float LeadHipBend = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float LeadKneeBend = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float LeadFootAheadCm = 0.f;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FAedirBalanceEvent);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FAedirHitReaction, EAedirBodyZone, Zone, float, Energy, bool, bStaggered, bool, bKnockedDown);

// How hard the muscles of one part of the body hold it to the pose. Strength is how stiff the pull is, force is the most it can give: past that, what the body runs into wins.
USTRUCT(BlueprintType)
struct FAedirBoneMotor
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Balance|Motors")
	float OrientationStrength = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Balance|Motors")
	float AngularVelocityStrength = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Balance|Motors")
	float PositionStrength = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Balance|Motors")
	float VelocityStrength = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Balance|Motors")
	float MaxLinearForce = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Balance|Motors")
	float MaxAngularForce = 0.f;
};

// Where a hand is told by its side (0 the left, 1 the right): both of them.
inline constexpr int32 AedirBothHands = 2;

UCLASS(ClassGroup=(Aedir), meta=(BlueprintSpawnableComponent))
class AEDIR_API UAedirBalanceComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	// Each part of the body, and what the hands hold, is kept from going through anything: the hands and forearms are swept
	// along the way they move each step (continuous collision), every part meets others minding its own motion.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	bool bBodiesSwept = true;

	UAedirBalanceComponent();

	UPROPERTY(BlueprintAssignable, Category="Aedir|Balance")
	FAedirBalanceEvent OnBalanceLost;

	UPROPERTY(BlueprintAssignable, Category="Aedir|Balance")
	FAedirBalanceEvent OnFell;

	UPROPERTY(BlueprintAssignable, Category="Aedir|Balance")
	FAedirBalanceEvent OnGotUp;

	// Server only. Fired once per resolved hit with the outcome of the hit reaction.
	UPROPERTY(BlueprintAssignable, Category="Aedir|Balance")
	FAedirHitReaction OnHitReaction;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	FName PelvisBoneName = FName(TEXT("pelvis"));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float MaxLeanDegrees = 25.f;

	// Off balance, the hips also turn this far towards the side the body goes over to (degrees, at the most).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float LeanTwistDegrees = 18.f;

	// Driven off balance below StumbleWalkBelowBalance, or staggering, the body is carried the way it goes over and walks
	// after it in hurried steps until it has its feet back under it: at StumbleWalkMinShare of StumbleWalkSpeed (cm/s) just
	// below it, at all of it as it nears falling.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance", meta=(ClampMin="0", ClampMax="1"))
	float StumbleWalkBelowBalance = 0.9f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance", meta=(ClampMin="0", ClampMax="1"))
	float StumbleWalkMinShare = 0.45f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float StumbleWalkSpeed = 300.f;

	// A shove walks the capsule the way the balance went (the old stumble walk). Off, the capsule is walked by nobody: the
	// body moves and the capsule follows it (bCapsuleFollowsBody), and the feet step after it as the weight has them.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Capture")
	bool bShoveWalksCapsule = true;

	// The capsule is drawn after the trunk where the trunk goes faster than it, CapsuleFollowPerSecond of the difference a
	// second, once that is past CapsuleFollowFromSpeed: the body leads and the capsule (and the steps with it) follows,
	// rather than holding it back.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Capture")
	bool bCapsuleFollowsBody = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Capture", meta=(ClampMin="0"))
	float CapsuleFollowPerSecond = 6.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Capture", meta=(ClampMin="0", Units="CentimetersPerSecond"))
	float CapsuleFollowFromSpeed = 30.f;

	// The hurried walk dies away over this long after the blow that started it, however long the balance takes to come
	// back, so a hard blow throws the body a few steps, not across the field: slowly at first, then quickly.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float StumbleWalkSeconds = 0.9f;

	// Whether the body is walking after its fall just now: it neither turns to whoever it fights nor is held to them.
	bool IsStumbling() const { return bStumbling; }

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float RecoveryPerSecond = 0.5f;

	// A blow slows getting the balance back for a moment, the more the more balance it cost: down to HardHitRecoveryShare
	// of the usual pace after one that takes it all, and HeadHitRecoveryShare as much again after one to the head; the pace
	// comes back by HitRecoveryReturnPerSecond of the way a second. A blow to the head also costs HeadBalanceLossShare times
	// the balance a blow of the same energy would elsewhere.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float HardHitRecoveryShare = 0.65f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float HeadHitRecoveryShare = 0.85f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float HitRecoveryReturnPerSecond = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float HeadBalanceLossShare = 1.25f;

	// Where the weight is: the bodies as they are pushed about, ComPhysicalShare of the way from where the pose has them,
	// carried on by how fast the trunk is thrown off the feet for ComCarrySeconds (the point it is falling towards).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance", meta=(ClampMin="0", ClampMax="1"))
	float ComPhysicalShare = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float ComCarrySeconds = 0.3f;

	// With the weight beyond the feet by more than FallChanceFromCm, or the balance gone below FallBalanceThreshold, the body
	// may go down at any moment it cannot catch itself: at most FallChancePerSecond, from FallChanceFullCm beyond the feet or
	// with no balance left, twice that at no health left.
	// A blow taking at least GetUpKnockLoss of the balance while the body is getting up puts it down again; a lesser one sets
	// it back GetUpBlowStepLoss steps of getting up for all its balance (a tenth of it, a tenth of that).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance", meta=(ClampMin="0", ClampMax="1"))
	float GetUpKnockLoss = 0.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float GetUpBlowStepLoss = 3.f;

	// Down but awake, the head turns slackly to where the player looks (anyone else, to whom it fights): at DownLookHz, with
	// DownLookShare of the strength, never more than DownLookMaxDegrees at once.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down")
	float DownLookHz = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0", ClampMax="1"))
	float DownLookShare = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down")
	float DownLookMaxDegrees = 60.f;

	// And the trunk turns with it, from the waist, as one lying turns to look: the chest twisted about the spine towards
	// where the head looks, DownTwistShare as hard as the head (the belly DownTwistBellyShare of that), at most
	// DownTwistMaxDegrees at once.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0", ClampMax="1"))
	float DownTwistShare = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0", ClampMax="1"))
	float DownTwistBellyShare = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down")
	float DownTwistMaxDegrees = 50.f;

	// Down but awake, the muscles keep this much of their strength (1 as standing): enough to hold and move the limbs,
	// loose enough for the body to lie on the ground rather than stand stiff on it like a statue; dead or senseless they
	// keep only RagdollMotorShare.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0", ClampMax="1"))
	float DownAwakeMotorShare = 0.2f;

	// Down but awake, the arms keep this much (1 as standing), to guard and strike from the ground as they do standing.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0", ClampMax="1"))
	float DownAwakeArmShare = 0.35f;

	// Lain down on purpose, unhurt and still, the body first stretches its limbs out over DownStretchSeconds, keeping
	// DownStretchBendShare of the slack pose's bends in the back, hips, knees and elbows. Then an arm nothing is asked of (no fist, no hurt place held, nothing in the hand) and the legs are
	// let down to lie on the ground (aedir.DownRest), over the first time, and are the body's own again within the second (s).
	// Still is the hips slower than DownRestHipsSpeedCm.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0.01", Units="s"))
	float DownRestInSeconds = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0.01", Units="s"))
	float DownStretchSeconds = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0", ClampMax="1"))
	float DownStretchBendShare = 0.15f;

	// While they stretch out the legs slide over the ground with this friction, so a foot planted under a bent knee does not
	// prop it up.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0", ClampMax="1"))
	float DownStretchLegFriction = 0.05f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0.01", Units="s"))
	float DownRestOutSeconds = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0", Units="cm/s"))
	float DownRestHipsSpeedCm = 40.f;

	// Going down awake, the body is looser still while it falls and lands: what it keeps lying awake is FallLooseShare of
	// itself for FallLooseSeconds from the fall, coming back over FallLooseReturnSeconds, so it folds onto the ground instead
	// of landing set in one shape. The arms keep FallLooseArmKeep of what the rest gives up, to catch the fall on them.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0", ClampMax="1"))
	float FallLooseShare = 0.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0", Units="s"))
	float FallLooseSeconds = 1.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0", Units="s"))
	float FallLooseReturnSeconds = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0", ClampMax="1"))
	float FallLooseArmKeep = 0.5f;

	// Falling awake, the arms' springs are not dropped: they keep at least FallArmSpringShare of their standing strength,
	// weakened with the balance lost down to FallArmSpringLeastShare of that with none left, so a hurt body still keeps its
	// hand on its wound, or reaches out to catch itself, all the way down.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0", ClampMax="1"))
	float FallArmSpringShare = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0", ClampMax="1"))
	float FallArmSpringLeastShare = 0.5f;

	// Staggering or falling, each elbow's (and wrist's) turn against the arm above it is damped at this rate (per second),
	// as the joint's own stiffness does: the forearm does not swing and jerk about on a loosened arm.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0"))
	float ElbowFallDampingPerSecond = 14.f;

	// The same for the neck's and the head's turn against the part under them, so the head goes with the trunk as one chain.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0"))
	float NeckFallDampingPerSecond = 12.f;

	// How shaken the body is (handed to the muscles, see HeadPostureShakenShare) eases in at once and out over this long.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0.05", Units="s"))
	float ShakenEaseOutSeconds = 0.6f;

	// Starting to get up, the muscles go from what they keep lying awake to all of it over this long, eased in and out, so
	// the body tightens into getting up little by little instead of stiffening in one frame.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0.05", Units="s"))
	float HoistTenseSeconds = 1.6f;

	// Knocked off its feet by a blow, or out of getting up, an awake body's legs go as slack as a senseless one's and come
	// back to its lying strength over this long (s): kept firm, the crouch the blow broke straightened under the weight
	// and threw the body up off the ground.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float KnockLegSlackSeconds = 1.2f;

	// Fainting on its feet (knocked senseless, or dying, with nothing else throwing it over) the body does not drop as a log:
	// the knees go first, pushed forward at FaintKneeAccel over the first FaintKneeSeconds, and the trunk is held over the
	// hips (a spring of FaintTrunkHz, the hips' sideways speed taken off at FaintHipsDragPerSecond) so the body sinks
	// straight down onto its seat. Once the hips are within FaintSeatCm of the ground (for a 95 cm hip height), or after
	// FaintSeconds at most, the hold lets go over FaintLetGoSeconds and the trunk falls over as it will.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down")
	bool bFaintOntoSeat = true;

	// How a body going out on its feet lets go depends on why. Knocked senseless by blows (or choked) the muscles do not go
	// slack at once: they keep FaintTone of their hold and let go of it, eased, over KnockoutSlackSeconds, all of them alike,
	// so the body is slack by the time it is down. Bled out (below BloodFaintBelowShare of its blood, or dying) the legs go
	// first, over BloodFaintLegSeconds, and the rest over BloodFaintBodySeconds as it sinks onto its seat (above).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0", ClampMax="1"))
	float FaintTone = 0.7f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0.05", Units="s"))
	float KnockoutSlackSeconds = 1.f;

	// Knocked out from a folded pose (kneeling or crouched in surrender, or crouching), the muscles keep no more than this of
	// their hold and let it go over FoldedKnockoutSlackSeconds: held at FaintTone, the folded legs were driven to the lying
	// pose hard enough to snap open and throw the body up off the ground.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0", ClampMax="1"))
	float FoldedKnockoutTone = 0.1f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0.05", Units="s"))
	float FoldedKnockoutSlackSeconds = 0.35f;

	// Knocked out on its feet (not from a folded pose) the body slumps: the knees go and it sinks toward its seat as the
	// muscles let go, instead of falling over stiff.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down")
	bool bKnockoutSlumps = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0", ClampMax="1"))
	float BloodFaintBelowShare = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0.05", Units="s"))
	float BloodFaintLegSeconds = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0.05", Units="s"))
	float BloodFaintBodySeconds = 1.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0.1", Units="s"))
	float FaintSeconds = 1.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0"))
	float FaintKneeAccel = 900.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0", Units="s"))
	float FaintKneeSeconds = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0"))
	float FaintTrunkHz = 2.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0"))
	float FaintHipsDragPerSecond = 3.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0", Units="cm"))
	float FaintSeatCm = 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0.05", Units="s"))
	float FaintLetGoSeconds = 1.3f;

	// Let go once seated, the trunk and the head fall slowed by this much of their speed each second, fading with the hold,
	// so the body slumps over onto the ground instead of slamming its head down.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0"))
	float FaintSlumpDragPerSecond = 9.f;

	// Come round after lying senseless, the muscles, the arms' joints and the look come back to what an awake body has over
	// this long: the first for a body with all its breath and health, the second for one with none. It gets up only once this
	// share of it is back.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0.1", Units="s"))
	float WakeSecondsMin = 2.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0.1", Units="s"))
	float WakeSecondsMax = 4.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0", ClampMax="1"))
	float WakeGetUpShare = 0.9f;

	// Lying awake, an arm meeting the ground is hurt only when stopped faster than this (a punch or a guard thrown from
	// the ground is not), as an arm thrown on it by a fall would be.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0", Units="cm/s"))
	float DownArmHarmlessSpeed = 1600.f;

	// Giving up while getting up, the hands leave the ground once the body leans on them no more than this: before, without
	// them, the trunk stays folded over the hips and it falls back.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance", meta=(ClampMin="0", ClampMax="1"))
	float HoistSurrenderHandsBelow = 0.5f;

	// Until then one of them is held up all the same, and the other alone bears the body.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	bool bHoistSurrenderOneHand = true;

	// And the trunk is held up to its step this much the quicker.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance", meta=(ClampMin="1"))
	float HoistSurrenderTrunkScale = 1.8f;

	// The share of the arms' weight the trunk bears for them then, and how upright it has to be to stand.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance", meta=(ClampMin="0", ClampMax="1"))
	float HoistSurrenderArmBearShare = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance", meta=(ClampMin="0", ClampMax="1"))
	float HoistSurrenderUpright = 0.55f;

	// Giving up lying on the ground, a body rolls slowly over onto its back first, at this speed (degrees/s), until its belly
	// faces this far up (-1 to 1); not getting up meanwhile for longer than SurrenderRollMostSeconds.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Surrender", meta=(ClampMin="0", Units="deg"))
	float SurrenderRollDegrees = 110.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Surrender", meta=(ClampMin="-1", ClampMax="1"))
	float SurrenderRollBellyUp = 0.75f;

	// A body is looked at this often (s) for having gone through the ground: no ground within this far below it (cm) and
	// ground above it. It is put back this far over the ground (cm).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Fall", meta=(ClampMin="0.05", Units="s"))
	float UnderWorldCheckSeconds = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Fall", meta=(ClampMin="100", Units="cm"))
	float UnderWorldLookCm = 20000.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Fall", meta=(ClampMin="0", Units="cm"))
	float UnderWorldLiftCm = 40.f;

	// Walking into somebody standing at more than BodyPushLeastSpeed (cm/s), within this of touching (cm), gives them this
	// share of the speed it comes into them with (more for a heavier body, less for a lighter), and pushes at their balance
	// this much a second.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Push", meta=(ClampMin="0"))
	float BodyPushLeastSpeed = 25.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Push", meta=(ClampMin="0", Units="cm"))
	float BodyPushReachCm = 4.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Push", meta=(ClampMin="0", ClampMax="1"))
	float BodyPushShare = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Push", meta=(ClampMin="0"))
	float BodyPushBalancePerSecond = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Surrender", meta=(ClampMin="0", Units="s"))
	float SurrenderRollMostSeconds = 5.f;

	// How much of the way to that speed the trunk is brought each second.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Surrender", meta=(ClampMin="0"))
	float SurrenderRollGrip = 15.f;

	// How far an awake body's elbows give while it is down, sideways and along their bend either way of its middle (degrees).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance", meta=(ClampMin="5", ClampMax="150"))
	float DownElbowSideDegrees = 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance", meta=(ClampMin="30", ClampMax="150"))
	float DownElbowBendDegrees = 85.f;

	// The body's own elbow joints let the forearm bend some 60 degrees backwards (they bend as far either way of their
	// middle). Each elbow is stopped here instead, in every state, living, lying or dead: bent back no further than
	// ElbowStopDegreesMinMax.X past straight, nor folded past .Y, measured along the elbow's own fold. Past either end the
	// forearm's turn on is taken off and it is brought back inside at ElbowStopReturnPerSecond.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Arms")
	bool bElbowStop = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Arms")
	FVector2D ElbowStopDegreesMinMax = FVector2D(-5.f, 150.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Arms", meta=(ClampMin="0"))
	float ElbowStopReturnPerSecond = 12.f;

	// The stop comes on over this many degrees past either end, not at once, so an arm hanging near straight does not chatter on it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Arms", meta=(ClampMin="0.1"))
	float ElbowStopSoftDegrees = 4.f;

	// A person's arm, for the log of turns past it (aedir.ArmAngleLog): the elbow bent back past .X or folded past .Y
	// (degrees along its fold), bent sideways off its fold more than ElbowSideMostDegrees, the upper arm reaching back
	// behind the chest more than ShoulderBackMostDegrees past straight down the side, the hand bent off the forearm more
	// than WristMostDegrees.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Arms")
	FVector2D ElbowHumanDegreesMinMax = FVector2D(-12.f, 160.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Arms")
	float ElbowSideMostDegrees = 35.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Arms")
	float ShoulderBackMostDegrees = 65.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Arms")
	float WristMostDegrees = 90.f;

	// A fist (or a hand) driven into something fixed, a wall, a tree, a rock, standing: it sounds as a fist on a forearm
	// from this speed on, the slow take up to the middle of these two and the hard one past it (cm/s); it is hurt past the
	// harmless speed, the wound this share of the blow's energy and this much damage for each cm/s past it; and it springs
	// back off the thing with this share of the speed it came in at.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Fist", meta=(ClampMin="0", Units="cm/s"))
	float FistWorldSoundMinSpeed = 150.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Fist", meta=(ClampMin="0", Units="cm/s"))
	float FistWorldSoundMaxSpeed = 700.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Fist", meta=(ClampMin="0", Units="cm/s"))
	float FistWorldHarmlessSpeed = 380.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Fist", meta=(ClampMin="0"))
	float FistWorldWoundShare = 1.f;

	// The weight behind it (kg), and how far out from the knuckles' or the toes' bone towards the thing it is marked (cm).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Fist", meta=(ClampMin="0"))
	float FistWorldWoundKg = 5.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Fist", meta=(ClampMin="0"))
	float FistWorldMarkOutCm = 1.5f;

	// A part of the body that strikes the ground or something fixed faster than this breaks rather than knocks itself.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Impacts", meta=(ClampMin="0", Units="cm/s"))
	float ImpactBreakSpeed = 900.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Fist", meta=(ClampMin="0"))
	float FistWorldDamagePerSpeed = 0.012f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Fist", meta=(ClampMin="0", ClampMax="1"))
	float FistWorldBounceShare = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Fist", meta=(ClampMin="0", Units="cm/s"))
	float FistWorldBounceMaxSpeed = 420.f;

	// Called as a fist meets something fixed, at the speed it came in with; gives back the harm done to the hand.
	float KnockFist(FName Bone, float Speed, const FHitResult& Hit);

	// The same for a foot kicked into something fixed, sprung back by its own share of the speed.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Fist", meta=(ClampMin="0", ClampMax="1"))
	float KickWorldBounceShare = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Fist", meta=(ClampMin="0", Units="cm/s"))
	float KickWorldBounceMaxSpeed = 350.f;

	float KnockFoot(FName Bone, float Speed, const FHitResult& Hit);

	// The head driven into something fixed, heard as that take of a fist on the body, and marked where it struck (MarkAt, on
	// the skin of the forehead).
	float KnockHead(float Speed, const FHitResult& Hit, float SoundTake, const FVector& MarkAt);

	// The head knocked on something fixed takes this many times a fist's harm, and as many times its wear towards a mark.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Fist", meta=(ClampMin="0"))
	float HeadKnockDamageShare = 1.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Fist", meta=(ClampMin="0"))
	float HeadKnockWoundShare = 0.55f;

	// A head is hurt by something fixed from this speed on (cm/s), slower than a fist: the weight of the body leaning into
	// it comes to a stop on the brow (HeadKnockCrushKg behind it, not a fist's FistWorldWoundKg).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Fist", meta=(ClampMin="0", Units="cm/s"))
	float HeadKnockHarmlessSpeed = 150.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Fist", meta=(ClampMin="0", Units="kg"))
	float HeadKnockCrushKg = 12.f;

	// Each hard knock on something fixed also crushes the place that struck it, as blows on one place of a body do (the
	// wound component's crush: the skin splits and bleeds after a few, the flesh is crushed, a bad one cracks the bone):
	// this share of the knock's energy (half the weight behind it times its speed squared), times how hard the thing is,
	// stone and metal, wood, earth (0 to 1; a soft thing gives and spares the hand).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Fist", meta=(ClampMin="0"))
	float FistWorldCrushShare = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Fist", meta=(ClampMin="0", ClampMax="1"))
	float KnockHardStone = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Fist", meta=(ClampMin="0", ClampMax="1"))
	float KnockHardWood = 0.75f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Fist", meta=(ClampMin="0", ClampMax="1"))
	float KnockHardEarth = 0.25f;

	// A body already lying on the ground takes this share of the push of a blow or a kick a standing one would: it has
	// the ground under it and nothing to be thrown off, so it is shoved, not sent flying.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0", ClampMax="1"))
	float DownBlowPushShare = 0.35f;

	// A foot on the ground is held still by the pose only while the body stands: slower than the Min it is held,
	// faster than the Max it is let go to its muscles, so a walking foot rolls off the ground instead of skating.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Feet", meta=(ClampMin="0", Units="cm/s"))
	float PlantedFootSpeedMinCm = 2.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Feet", meta=(ClampMin="0", Units="cm/s"))
	float PlantedFootSpeedMaxCm = 6.f;

	// And only once it has come within this of where the pose sets it (cm).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Feet", meta=(ClampMin="0"))
	float PlantedFootCatchCm = 4.f;

	// Getting up, the mesh put back on the capsule further than this (or turned more than 20 degrees) starts the hair's
	// simulation afresh.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Down", meta=(ClampMin="0", Units="cm"))
	float HairResetMeshMoveCm = 20.f;

	// Getting up, the hands rest this high over the ground (their middle, in cm for a body of size 1): pulled lower, into
	// it, they shook against it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistHandAboveGroundCm = 8.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float FallChanceFromCm = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float FallChanceFullCm = 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float FallChancePerSecond = 0.8f;

	// The weight beyond the feet counts towards going over only once the balance is going: none of it at full balance, all
	// of it from this much balance down.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance", meta=(ClampMin="0", ClampMax="1"))
	float FallTipBelowBalance = 0.5f;

	// Going over is never moved by hand: the spring that carries the hips (and the trunk's upright hold, and the legs under
	// them) weakens, and the weight itself tips and lowers the body. The hold is lost for the weight past the edge of the
	// feet (judged with both feet down: while one steps, as it was when it went up), beyond ToppleFreeCm, at
	// StandHoldWeakenPerSecondPerCmMinMax of it a second for every cm further out (X just past the edge, Y at
	// ToppleFallOutsideCm, in between by the distance), and from ToppleStepFromCm out a foot steps after it. Below
	// SinkFromBalance of its balance it is lost too, StandHoldBalanceWeakenPerSecond a second at no balance left (as the
	// balance lost between to the power SinkLossPower). Back over the feet with the balance there, it comes back at
	// StandHoldRecoverPerSecond. All distances for a body of size 1.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Topple", meta=(ClampMin="0", Units="cm"))
	float ToppleFreeCm = 2.f;

	// Going on its own legs faster than this (not staggered, stumbling or just struck), the weight against the feet is not
	// read as going over: a walker's or runner's weight is always ahead of the feet it stands on, and the capture point
	// (which counts where the swing foot lands) judges the fall there.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Topple", meta=(ClampMin="0", Units="cm/s"))
	float ToppleSelfMovingSpeed = 60.f;

	// Standing on its own feet with nothing having struck, shoved or staggered it, a body swinging its own trunk and arms
	// (punching, winding up, turning) is not falling while its real weight is this far or more inside the edge of its feet:
	// the capture point then neither asks for a catch step nor takes the hold off the hips. Steps and the hold's give come
	// from the real weight against the real feet.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Topple", meta=(Units="cm"))
	float CaptureOwnInsideCm = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Topple")
	FVector2D StandHoldWeakenPerSecondPerCmMinMax = FVector2D(0.03, 0.08);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Topple", meta=(ClampMin="0"))
	float StandHoldBalanceWeakenPerSecond = 1.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Topple", meta=(ClampMin="0", ClampMax="1"))
	float SinkFromBalance = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Topple", meta=(ClampMin="0.5"))
	float SinkLossPower = 1.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Topple", meta=(ClampMin="0"))
	float StandHoldRecoverPerSecond = 1.5f;

	// A blow takes this share of the balance it costs off the hold at once, so the body gives under it and sways back as the
	// hold returns.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Topple", meta=(ClampMin="0", ClampMax="3"))
	float StandHoldBlowShare = 1.6f;

	// Worn (hurt and tired, 0 to 1) and with its senses knocked low, a blow takes that much more off the hold: up to
	// 1 + HitHoldWornGain times worn out, and 1 + HitHoldDazedGain times with no senses left.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Stagger", meta=(ClampMin="0"))
	float HitHoldWornGain = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Stagger", meta=(ClampMin="0"))
	float HitHoldDazedGain = 1.5f;

	// A hard blow to the body (belly, chest, the small of the back) of BodyBlowJoulesMinMax.X or more as it lands doubles the
	// body over and drives it back: the hold on the hips gives BodyBlowHoldDropMinMax (X at the least such blow, Y at
	// BodyBlowJoulesMinMax.Y and over), the trunk folds over toward where the blow came from at BodyBlowFoldDegreesPerSecond
	// (as much of it), and it staggers for BodyBlowStaggerSecondsMinMax; the hips pushed back past the feet bring the catch
	// steps back by the weight's rule.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Stagger")
	FVector2D BodyBlowJoulesMinMax = FVector2D(14.0, 45.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Stagger")
	FVector2D BodyBlowHoldDropMinMax = FVector2D(0.12, 0.45);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Stagger", meta=(ClampMin="0"))
	float BodyBlowFoldDegreesPerSecond = 220.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Stagger", meta=(Units="s"))
	FVector2D BodyBlowStaggerSecondsMinMax = FVector2D(0.4, 1.1);

	// Just struck, the hold comes back only BlowHoldRecoverShare as fast, rising to its full pace over BlowHoldRecoverSeconds
	// after the blow: blow after blow the wobble builds instead of being gone within a frame or two.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Stagger", meta=(ClampMin="0", ClampMax="1"))
	float BlowHoldRecoverShare = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Stagger", meta=(ClampMin="0", Units="s"))
	float BlowHoldRecoverSeconds = 1.2f;

	// With its senses below ConsciousHoldFrom (a share of them) the hold on the hips comes back no further than down to
	// ConsciousHoldLeast with none left: a dazed body wobbles and staggers under what a clear one would stand.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Stagger", meta=(ClampMin="0", ClampMax="1"))
	float ConsciousHoldFrom = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Stagger", meta=(ClampMin="0", ClampMax="1"))
	float ConsciousHoldLeast = 0.55f;

	// The least of the hold left, the hips and the trunk's upright hold at that share of their pull; the legs and the rest of
	// the trunk keep StandHoldLegsKeepShare of their strength at none.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Topple", meta=(ClampMin="0", ClampMax="1"))
	float StandHoldMin = 0.03f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Topple", meta=(ClampMin="0", ClampMax="1"))
	float StandHoldLegsKeepShare = 0.1f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Topple", meta=(ClampMin="0", Units="cm"))
	float ToppleStepFromCm = 3.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Topple", meta=(ClampMin="1", Units="cm"))
	float ToppleFallOutsideCm = 22.f;

	// The body goes down (lets go into its fall) once the hips have really sunk FallSinkCm under where the pose has them, or
	// the trunk has really tipped FallTipDegrees off the pose's: by then it is already seen going over.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Topple", meta=(ClampMin="1", Units="cm"))
	float FallSinkCm = 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Topple", meta=(ClampMin="1", ClampMax="90", Units="Degrees"))
	float FallTipDegrees = 40.f;

	// A blow hard enough to fell the body takes the hold away at once (to StandHoldMin) and throws the body the way it went:
	// it folds and goes over by its own weight, and lets go into its fall as any toppling body does. Not gone over within
	// FelledMostSeconds, it lets go then. Only a body knocked senseless or killed drops limp at once.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Topple", meta=(ClampMin="0.1", Units="s"))
	float FelledMostSeconds = 0.9f;

	// The balance, the hold on the hips and whether the body goes over are worked out in steps of this many a second, however
	// fast the frames come, so a blow turns out the same at 25 frames a second as at 60.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Topple", meta=(ClampMin="30", ClampMax="480", Units="Hz"))
	float BalanceStepHz = 120.f;

	// A push sent as the body lets go lands this long after, and never in the frame it let go.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Topple", meta=(ClampMin="0", Units="s"))
	float ToppleDelaySeconds = 0.04f;

	// The capture point: where the weight is falling to, the centre of mass carried on by how fast it really moves for the time
	// a body of its height takes to fall over (CoM + v * sqrt(h / g)), less as much of that speed along the body's own going
	// as the going has (the next step catches that, and a body lagging its going is not falling back). How far it lies past the feet
	// (beyond CaptureFreeCm, standing, and up to CaptureMovingFreeCm more at CaptureMovingSpeed and over, since walking is a
	// fall caught every step) is how badly the balance is lost. No hold carries a body whose weight is falling past its feet:
	// from X of CaptureHoldOutCmMinMax past them the hold on the hips and the trunk goes, down to CaptureHoldLeast at Y, as
	// fast as CaptureHoldDropPerSecond, and the body really tips that way. Less than X past them (a stop from a walk, a sword
	// swung up) a step catches it with the hold whole. The speed of the body's own arms does not count: it moves them knowing
	// it. All distances for a body of size 1.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Capture")
	bool bCapturePointBalance = true;

	// Half the width of the ground a foot stepping out to catch the weight will stand on, counted with the feet while the
	// step is on its way, for a body of size 1.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Capture", meta=(ClampMin="0"))
	float CatchFootHalfCm = 8.f;

	// The weight is judged where it would be if the holds that no ground gives (the hips to the capsule, the trunk upright
	// in the world) let go: their turning force over the body's weight, this share of it, eased over this long, and no more
	// than this far for a body of size 1.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Capture")
	bool bCaptureHoldMoment = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Capture", meta=(ClampMin="0", ClampMax="2"))
	float CaptureHoldMomentShare = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Capture", meta=(ClampMin="0", Units="s"))
	float CaptureHoldMomentSeconds = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Capture", meta=(ClampMin="0"))
	float CaptureHoldMomentMostCm = 80.f;

	// The holds' turn only tells how far the weight would go on over once it is really past the feet: over the feet the
	// legs stand under it, and what the holds pull there is the legs and the hips straining against each other, not weight
	// held up (counted in full it judged a body standing over its feet 13-69 cm off them, took its hold, sank its hips,
	// and the sunk hips strained the more). It counts for no more than this many times what the weight, carried on by its
	// speed, is past the feet (aedir.HoldMomentOut 0 counts it in full).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Capture", meta=(ClampMin="0"))
	float CaptureHoldMomentPerOut = 1.f;

	// Walking on under its own keys (no blow, no stumble), this share of the hold moment counts: the hips pulling the body
	// along with the capsule, round a turn most of all, is the walk itself and not a weight held up (counted in full it
	// sank the hips and left a foot behind on every turn of the view).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Capture", meta=(ClampMin="0", ClampMax="1"))
	float CaptureHoldMomentWalkingShare = 0.f;

	// The share of it counted while the body stands in the fight stance (a mouse button held) with no blow or stumble on it:
	// the arms winding up and swinging a weapon wrench the trunk hard, but the planted feet take that, and counted in full it
	// threw the hold off a body standing still and tipped it over.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Capture", meta=(ClampMin="0", ClampMax="1"))
	float CaptureHoldMomentStanceShare = 0.f;

	// Coming to a stop on its own after the keys are let go (no blow, no stumble), the walking share counts while its own
	// going is still faster than this: the hips held to a capsule that brakes harder than legs could are that stop, not a
	// weight held up. Counted in full, a sideways run let go of judged the weight 15-60 cm past the feet with it over them,
	// the hold gave and the body fell (aedir.HoldMomentStopping 0 counts it in full).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Capture", meta=(ClampMin="0", Units="cm/s"))
	float CaptureHoldMomentStoppingSpeed = 20.f;

	// Standing, a step the body takes (setting its feet for the fight stance and out of it, round a turn, or a calm step to
	// catch its weight) is as controlled as a walking one: the weight over the one foot left down takes no balance. It did,
	// and the step meant to catch the weight cost balance itself and threw a body standing still into a stumble and over.
	// Under a blow or in a stumble the weight off the feet still counts; a weight really falling still drops the hold.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	bool bOwnStepKeepsBalance = true;

	// How long the hips take to firm up to their walking hold once walking on under its own keys, and to go soft again
	// on a blow, a stumble, a fall or letting go of the keys.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance", meta=(ClampMin="0", Units="s"))
	float HipWalkEaseSeconds = 0.3f;

	// Only the going the body made itself (walking on, or slowing after it at its braking) is taken off the capture point's
	// speed; a shove that drags the capsule along counts in full. Off until the gait takes stopping steps: stopped from a
	// run, the capsule brakes sooner than the body and the run's own speed would be read as a fall.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Capture")
	bool bCaptureSelfGoingOnly = false;

	// Slowing after the keys are let go, the body's own going falls at least this fast, whatever the movement's braking.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Capture", meta=(ClampMin="0"))
	float CaptureSelfBrakeLeast = 400.f;

	// After the physics was held still (the photo camera) the capture point waits this long before it counts again, while
	// the bodies put back settle.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Capture", meta=(ClampMin="0", Units="s"))
	float CaptureAfterPauseSeconds = 0.25f;

	// For this long after a blow or a shove the body is caught unready: the hold goes from X of CaptureBlowHoldOutCmMinMax
	// past the feet, down to CaptureHoldLeast at Y, instead of CaptureHoldOutCmMinMax.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Capture", meta=(ClampMin="0", Units="s"))
	float CaptureAfterBlowSeconds = 2.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Capture")
	FVector2D CaptureBlowHoldOutCmMinMax = FVector2D(6.0, 20.0);

	// Staggering from a blow, all the body's speed counts, the capsule's too: it is the shove carrying it, not its own going.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Capture")
	bool bCaptureStaggerCounts = true;

	// How much of the body's real speed carries the capture point on.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Capture", meta=(ClampMin="0", ClampMax="2"))
	float CaptureVelocityShare = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Capture", meta=(ClampMin="0", Units="cm"))
	float CaptureFreeCm = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Capture", meta=(ClampMin="0", Units="cm"))
	float CaptureMovingFreeCm = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Capture", meta=(ClampMin="1"))
	float CaptureMovingSpeed = 300.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Capture", meta=(Units="cm"))
	FVector2D CaptureHoldOutCmMinMax = FVector2D(10.0, 24.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Capture", meta=(ClampMin="0", ClampMax="1"))
	float CaptureHoldLeast = 0.04f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Capture", meta=(ClampMin="0.1"))
	float CaptureHoldDropPerSecond = 6.f;

	// The hips tip (CaptureLeanDegreesMinMax) and turn (CaptureTurnDegreesMinMax) toward the side the weight falls to, from
	// X of CaptureLeanOutCmMinMax past the feet to Y, so the body is seen going over that way as the feet hurry after it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Capture", meta=(Units="cm"))
	FVector2D CaptureLeanOutCmMinMax = FVector2D(1.0, 16.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Capture", meta=(Units="Degrees"))
	FVector2D CaptureLeanDegreesMinMax = FVector2D(3.0, 22.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Capture", meta=(Units="Degrees"))
	FVector2D CaptureTurnDegreesMinMax = FVector2D(2.0, 14.0);

	// Catch steps: from X of CaptureStepOutCmMinMax past the feet a foot steps out toward the capture point, calm; by Y the
	// steps come as quick and long as they get (the urgency the gait sizes and times them by).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Capture", meta=(Units="cm"))
	FVector2D CaptureStepOutCmMinMax = FVector2D(2.0, 16.0);

	// The check (aedir.TrailCheck): a frame with the capture point more than CaptureCheckOutCm past the feet while the hold
	// is above CaptureCheckHold is a body held up by no force a body has, and counts as a fault.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Capture", meta=(ClampMin="0", Units="cm"))
	float CaptureCheckOutCm = 20.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Capture", meta=(ClampMin="0", ClampMax="1"))
	float CaptureCheckHold = 0.5f;

	// Lying down on purpose (the crouch key held): the hold that carries the hips goes down to LieDownHoldLeast over
	// LieDownSecondsMinMax (X rested and whole, Y worn out or hurt), the hips sink and fold, a hand goes out to the ground
	// from LieDownHandFromShare of the way, and the body settles down onto the ground under the same hold, not dropped.
	// Let go before LieDownCommitShare of the way, the hold comes back at LieDownReturnPerSecond and it stands up again;
	// past it, it goes on down.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|LieDown", meta=(Units="s"))
	FVector2D LieDownSecondsMinMax = FVector2D(2.4, 1.6);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|LieDown", meta=(ClampMin="0", ClampMax="1"))
	float LieDownHoldLeast = 0.05f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|LieDown", meta=(ClampMin="0", ClampMax="1"))
	float LieDownHandFromShare = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|LieDown", meta=(ClampMin="0", ClampMax="1"))
	float LieDownCommitShare = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|LieDown", meta=(ClampMin="0.1"))
	float LieDownReturnPerSecond = 1.5f;

	// All the way down and still not let into its physics this long after (on its knees from a mortal wound nothing else
	// lets it go), the body goes down into its physics. On its knees from a mortal wound (stage 3 on) it cannot begin to lie
	// down: the wound has it go down when it does.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|LieDown", meta=(ClampMin="0", Units="s"))
	float LieDownMostSeconds = 2.f;

	// Where the hand goes down: out to the side of the hips and ahead of them, for a body of size 1.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|LieDown", meta=(Units="cm"))
	float LieDownHandSideCm = 30.f;
	// Down at the end of lying down, the muscles let the body the last of the way for this long, slowing every part
	// against where it goes by LieSettleSlowPerSecond at first and less and less after.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|LieDown", meta=(ClampMin="0", Units="s"))
	float LieSettleSeconds = 1.2f;

	// Getting up with one hand kept up for its button or what it holds, after this long getting no further up the other
	// hand comes down too: getting up wins over the fist.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", Units="s"))
	float HoistOneHandStallSeconds = 1.f;

	// The hand that stays on a wound getting up (aedir.PressGetUp) may lose it for this long, as the body turns, before it is
	// taken for free and goes to the ground.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", Units="s"))
	float HoistPressLostSeconds = 0.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|LieDown", meta=(ClampMin="0"))
	float LieSettleSlowPerSecond = 8.f;
	// On its knees, a knee this near the ground (the joint's middle, cm) carries weight, over this half width and this far ahead of it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Kneel", meta=(ClampMin="0", Units="cm"))
	float KneeSupportReachCm = 16.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Kneel", meta=(ClampMin="0", Units="cm"))
	float KneeSupportHalfWidthCm = 5.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Kneel", meta=(ClampMin="0", Units="cm"))
	float KneeSupportAheadCm = 5.f;

	// Settling, the joints narrow from the living room to the limp one in steps this far apart.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|LieDown", meta=(ClampMin="0.01", Units="s"))
	float LieLimitStepSeconds = 0.05f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|LieDown", meta=(Units="cm"))
	float LieDownHandForwardCm = 20.f;

	// Starts (true) or stops (false) lying down on purpose.
	void SetLyingDown(bool bWant);

	// Dev: draw the trunk steadily over with this acceleration (cm/s2, world) for this long, with no blow.
	void SetDevLean(const FVector& AccelWorld, float Seconds);
	// How far through lying down on purpose the body is, 0 standing to 1 down.
	// How far into lying down the body is; just laid down it stays folded as it was while it settles, letting go slowly.
	float GetLieDownShare() const { return bIsRagdoll && LieSettleLeft > 0.f ? FMath::SmoothStep(0.f, 1.f, LieSettleLeft / FMath::Max(LieSettleSeconds, 0.05f)) : LieDownShare; }
	// How much of the slack pose's bends a body down keeps: less as it stretches out to rest (see DownStretchSeconds).
	float GetLimpBendShare() const { return FMath::Lerp(1.f, DownStretchBendShare, FMath::SmoothStep(0.f, 1.f, DownStretchNow)); }

	// How far the capture point lies past the feet, beyond the free margin, for a body of size 1; and where it is.
	float GetCaptureOutCm() const { return CaptureOutCm; }
	FVector GetCapturePointWorld() const { return CapturePointWorld; }
	int32 GetCaptureFaults() const { return CaptureFaults; }

	// How much of the hold that carries the hips is left, 1 all of it.
	float GetStandHold() const { return StandHold; }
	// Dev: one line on what holds the hips up standing (the hold, what the capture lets it keep, the holds' turn read as
	// the weight off the feet), for the low-hips log.
	FString DescribeStandHold() const;
	FString DescribeHold() const;

	// How far the hips are set lower by the pose while the body finds its feet after getting up, in the world's cm.
	float GetBalanceSinkCm() const { return SettleSinkNow + BlowSink + SoftSink; }

	// The whole body gives softly under a blow (aedir.HitSoftness, which all of how far it goes is multiplied by): the part
	// struck, the trunk round it, the hips and the knees. Every range below goes from a blow landing with SoftBlowJoulesMinMax.X
	// to one with .Y (joules as the body gets them), less under it and up to SoftBlowMostOver times over it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|SoftBlow")
	FVector2D SoftBlowJoulesMinMax = FVector2D(6.75, 27.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|SoftBlow", meta=(ClampMin="1"))
	float SoftBlowMostOver = 1.35f;

	// The stagger's own lean comes on top of these: together a 60 J dev blow ends at 20-28 degrees.
	// How far the trunk bends and turns: away from a blow on the chest, over one in the belly or the flank, round from one on
	// the shoulder, down to the side of a leg struck; and the most of it however many come.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|SoftBlow", meta=(Units="deg"))
	FVector2D SoftTrunkDegreesMinMax = FVector2D(4.5, 11.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|SoftBlow", meta=(ClampMin="0", Units="deg"))
	float SoftTrunkMostDegrees = 20.f;

	// How far the hips sink with the knees giving, and how fast they are carried along.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|SoftBlow", meta=(Units="cm"))
	FVector2D SoftHipSinkCmMinMax = FVector2D(2.5, 11.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|SoftBlow", meta=(ClampMin="0", Units="cm"))
	float SoftHipSinkMostCm = 20.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|SoftBlow", meta=(Units="cm/s"))
	FVector2D SoftHipSpeedMinMax = FVector2D(6.0, 20.0);

	// An arm or a leg struck goes along with the blow at this speed, and its muscles lose this share of their hold.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|SoftBlow", meta=(Units="cm/s"))
	FVector2D SoftLimbSpeedMinMax = FVector2D(70.0, 260.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|SoftBlow")
	FVector2D SoftLimbSlackMinMax = FVector2D(0.45, 0.8);

	// The same for the whole body's muscles, and for the neck's: it gets no knock of its own, only a little softer.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|SoftBlow")
	FVector2D SoftBodySlackMinMax = FVector2D(0.06, 0.12);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|SoftBlow")
	FVector2D SoftNeckSlackMinMax = FVector2D(0.1, 0.2);

	// The stumble a blow starts is walked at this share of its speed: a body driven back faster than the blow could throw it
	// left its feet behind and went over, sooner the fewer frames there were to step in.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|SoftBlow", meta=(ClampMin="0", ClampMax="1"))
	float SoftStumbleShare = 0.57f;

	// Of the push a blow on the head sends on into the chest and the trunk, this share is left.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|SoftBlow", meta=(ClampMin="0", ClampMax="1"))
	float SoftHeadOnChestShare = 0.15f;

	// A blow on the head lands this share of its way off the head's middle, and for SoftNeckWatchSeconds after a blow the neck
	// turns the head no further off its place on the chest than this (X round, Y in bending).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|SoftBlow", meta=(ClampMin="0", ClampMax="1"))
	float SoftHeadOffMiddleShare = 0.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|SoftBlow", meta=(Units="deg"))
	FVector2D SoftNeckMostDegrees = FVector2D(25.0, 30.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|SoftBlow", meta=(ClampMin="0", Units="s"))
	float SoftNeckWatchSeconds = 1.5f;

	// How long from the blow until the body is upright again. It gives in SoftInSeconds, is held for SoftHoldShare of the
	// time and comes back over the rest, the trunk, the hips and the limbs each at its own pace (SoftReturnPaces: more is
	// slower). Longer by these shares for a tired body, a worn one, and one struck again before it is back.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|SoftBlow", meta=(Units="s"))
	FVector2D SoftRecoverSecondsMinMax = FVector2D(0.4, 1.5);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|SoftBlow", meta=(ClampMin="0.02", Units="s"))
	float SoftInSeconds = 0.18f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|SoftBlow", meta=(ClampMin="0", ClampMax="0.8"))
	float SoftHoldShare = 0.18f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|SoftBlow")
	FVector SoftReturnPaces = FVector(1.0, 0.85, 1.15);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|SoftBlow", meta=(ClampMin="0"))
	float SoftTiredGain = 0.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|SoftBlow", meta=(ClampMin="0"))
	float SoftWornGain = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|SoftBlow", meta=(ClampMin="0"))
	float SoftAgainGain = 0.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|SoftBlow", meta=(ClampMin="0.1", Units="s"))
	float SoftRecoverMostSeconds = 3.5f;

	// A blow gives the body way instead of dropping it (aedir.BlowGive). How hard one is goes from the lightest at
	// BlowGiveJoulesMinMax.X to the hardest at .Y (joules as they land). What it takes off the hold drains out of it over
	// BlowDrainSecondsMinMax (Y for the lightest, X for the hardest), starting and ending softly; blows add up.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|BlowGive")
	FVector2D BlowGiveJoulesMinMax = FVector2D(8.0, 90.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|BlowGive")
	FVector2D BlowDrainSecondsMinMax = FVector2D(0.12, 0.4);

	// The hips sink under it by BlowSinkCmMinMax (the lightest to the hardest) with the knees giving, this
	// much more or less for a blow on the legs or the head, never past BlowSinkMostCm however many come. They go down over
	// about BlowSinkInSeconds, and what is left of it goes by half every BlowSinkHalfSeconds. For a body of size 1.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|BlowGive")
	FVector2D BlowSinkCmMinMax = FVector2D(3.0, 15.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|BlowGive", meta=(ClampMin="0"))
	float BlowSinkLegShare = 1.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|BlowGive", meta=(ClampMin="0"))
	float BlowSinkHeadShare = 0.7f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|BlowGive", meta=(ClampMin="0", Units="cm"))
	float BlowSinkMostCm = 26.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|BlowGive", meta=(ClampMin="0.02", Units="s"))
	float BlowSinkInSeconds = 0.22f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|BlowGive", meta=(ClampMin="0.05", Units="s"))
	float BlowSinkHalfSeconds = 0.45f;

	// A blow that fells it: the hold runs out over FellSecondsMinMax (Y just hard enough, X twice that and over) and the body
	// is driven over with FellShoveShare of the shove; the rest its own weight does. Only one on the head FellAtOnceHeadTimes
	// as hard as fells a body takes the hold and the full shove at once.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|BlowGive")
	FVector2D FellSecondsMinMax = FVector2D(0.25, 0.5);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|BlowGive", meta=(ClampMin="0", ClampMax="1"))
	float FellShoveShare = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|BlowGive", meta=(ClampMin="1"))
	float FellAtOnceHeadTimes = 2.5f;

	// The hold carries the hips and the legs. The trunk's muscles go after it once less than GiveTrunkBelowHold is left, down
	// to GiveTrunkLeast, all of the way in GiveTrunkSeconds at the quickest; the neck's go after the trunk's, down to
	// GiveNeckLeast in GiveNeckSeconds. They come back the same way as the hold does.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|BlowGive", meta=(ClampMin="0.01", ClampMax="1"))
	float GiveTrunkBelowHold = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|BlowGive", meta=(ClampMin="0", ClampMax="1"))
	float GiveTrunkLeast = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|BlowGive", meta=(ClampMin="0.01", Units="s"))
	float GiveTrunkSeconds = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|BlowGive", meta=(ClampMin="0", ClampMax="1"))
	float GiveNeckLeast = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|BlowGive", meta=(ClampMin="0.01", Units="s"))
	float GiveNeckSeconds = 0.25f;

	// Where the weight settles over the feet as the body stands is learnt over ComSettleSeconds while it is steady. The hips
	// tip after the weight gone off from there however it got there: more than ComLeanFromCm off, ComLeanDegreesPerCm for
	// every cm further, at most ComLeanMaxDegrees, that way; walking, ComLeanWalkingShare of that at ComLeanWalkSpeed and
	// over, since walking always carries the weight ahead of the feet.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Weight")
	float ComSettleSeconds = 2.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Weight")
	float ComLeanFromCm = 4.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Weight")
	float ComLeanDegreesPerCm = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Weight")
	float ComLeanMaxDegrees = 12.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Weight", meta=(ClampMin="0", ClampMax="1"))
	float ComLeanWalkingShare = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Weight")
	float ComLeanWalkSpeed = 60.f;

	// Staggering or falling (a blow's stagger, a stumble, felled, or the hold on the hips given below StaggerTiltBelowHold or
	// the balance below StaggerTiltBelowBalance; never in a stance or standing steady), the hips tip toward where the weight
	// is off the middle of the feet, as the feet are left behind under a body going over: StaggerTiltDegreesPerCm for every
	// cm past StaggerTiltDeadZoneCm, at most StaggerTiltMaxDegrees, along that way. The tip comes and goes at
	// StaggerTiltSmoothingSpeed (per second), back to nothing once the body is steady again.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Stagger", meta=(ClampMin="0", Units="deg"))
	float StaggerTiltDegreesPerCm = 1.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Stagger", meta=(ClampMin="0", Units="deg"))
	float StaggerTiltMaxDegrees = 22.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Stagger", meta=(ClampMin="0", Units="cm"))
	float StaggerTiltDeadZoneCm = 3.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Stagger", meta=(ClampMin="0.1"))
	float StaggerTiltSmoothingSpeed = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Stagger", meta=(ClampMin="0", ClampMax="1"))
	float StaggerTiltBelowHold = 0.85f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Stagger", meta=(ClampMin="0", ClampMax="1"))
	float StaggerTiltBelowBalance = 0.7f;

	// The tilt comes in and goes out eased over this long as the staggering starts and ends, never switched on in one frame.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Stagger", meta=(ClampMin="0.05", Units="s"))
	float StaggerTiltBlendSeconds = 0.35f;

	// The softer tilt (aedir.SoftTilt): every lean of the hips counts towards one most of SoftLeanMostDegrees, goes most of
	// its way in SoftLeanSeconds, eased in and out, and never faster than SoftLeanMostSpeed.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Stagger", meta=(ClampMin="0", ClampMax="47", Units="deg"))
	float SoftLeanMostDegrees = 24.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Stagger", meta=(ClampMin="0.05", Units="s"))
	float SoftLeanSeconds = 0.4f;

	// Degrees a second.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Stagger", meta=(ClampMin="1"))
	float SoftLeanMostSpeed = 70.f;

	// Staggering, the hips tip by how far the feet are left behind them: this much for every cm past SoftLeanLagFromCm.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Stagger", meta=(ClampMin="0"))
	float SoftLeanDegreesPerLagCm = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Stagger", meta=(ClampMin="0", Units="cm"))
	float SoftLeanLagFromCm = 6.f;

	// After the body has moved or shifted its feet, where the weight settles is taken afresh for this long, so a step
	// that ends a little off is a new stance, not the weight gone off.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Weight")
	float ComResettleSeconds = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Weight")
	float ComFeetShiftCm = 2.f;

	// Not walking, the balance goes with the weight more than ComDriftLossFromCm off where it settles, by up to
	// ComDriftLossPerSecond from ComDriftLossFullCm off; it comes back by about RecoveryPerSecond at the same time.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Weight")
	float ComDriftLossFromCm = 9.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Weight")
	float ComDriftLossFullCm = 24.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Weight")
	float ComDriftLossPerSecond = 0.7f;

	// A blow costs this share of the balance it would by its energy alone; the weight thrown off the feet by it does the
	// rest.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit", meta=(ClampMin="0", ClampMax="1"))
	float HitBalanceLossShare = 0.45f;

	// A blow that cannot fell (a fist in the trunk) leaves the body at least this much of its balance (above SinkFromBalance,
	// so the legs do not give under it), and pushes its bones
	// with this share of the shove another blow would: it is driven back and staggers, and stays on its feet.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit", meta=(ClampMin="0", ClampMax="1"))
	float UnfelledLeastBalance = 0.62f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit", meta=(ClampMin="0", ClampMax="1"))
	float UnfelledBoneImpulseShare = 0.55f;

	// For this long after such a blow the weight it threw off the feet cannot take the balance below UnfelledLeastBalance.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit", meta=(ClampMin="0", Units="s"))
	float UnfelledSeconds = 2.5f;

	// Such a blow drives the body back no faster than the fist's own momentum shared with the whole body would (times
	// UnfelledPushShare), and the hurried steps after it go at UnfelledStumbleShare of their speed: a step or two back, not
	// across the field.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit", meta=(ClampMin="0"))
	float UnfelledPushShare = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit", meta=(ClampMin="0", ClampMax="1"))
	float UnfelledStumbleShare = 0.3f;
private:
	double UnfelledUntil = -1.0;
public:

	// A blow on a shoulder or an upper arm moves the arm only this share of its push; the rest goes into the trunk, so the
	// arm is not thrown up beside the head.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit", meta=(ClampMin="0", ClampMax="1"))
	float ShoulderBlowArmShare = 0.3f;

	// A blow slackens the muscles of the trunk, head and arms for a moment, so it is felt through the body: a fresh, unhurt
	// body by BlowSlackFitShare for BlowSlackFitSeconds, a worn one (no health and no breath left) by BlowSlackWornShare for
	// BlowSlackWornSeconds, half worn halfway between; all of it from a push of BlowSoftFullPush, less from a smaller one.
	// The slack lasts as long as that for a blow pushing BlowSoftFullPush, in proportion for a lighter one, at most
	// BlowSlackMaxScale times as long for a harder one. After that the muscles take hold again over BlowSlackReturnSeconds.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit")
	float BlowSlackMaxScale = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit", meta=(ClampMin="0", ClampMax="1"))
	float BlowSlackFitShare = 0.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit", meta=(ClampMin="0", ClampMax="1"))
	float BlowSlackWornShare = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit")
	float BlowSlackFitSeconds = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit")
	float BlowSlackWornSeconds = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit")
	float BlowSlackReturnSeconds = 0.2f;

	// The part struck, and what hangs from it, is carried a little along with the blow (aedir.BlowCarry): at
	// BlowCarrySpeedShare of the blow's speed, between these two (cm/s), its muscles down by BlowCarrySlack for
	// BlowCarrySlackSeconds so they do not stop it at once. A trunk takes BlowCarryTrunkShare of it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit", meta=(ClampMin="0"))
	float BlowCarrySpeedShare = 0.12f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit")
	FVector2D BlowCarrySpeedMinMax = FVector2D(20.0, 160.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit", meta=(ClampMin="0", ClampMax="1"))
	float BlowCarryTrunkShare = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit", meta=(ClampMin="0", ClampMax="0.95"))
	float BlowCarrySlack = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit", meta=(ClampMin="0", Units="s"))
	float BlowCarrySlackSeconds = 0.12f;

	// The part struck (the trunk, the head or an arm) goes slacker still than the rest: by BlowPartSlackShare of what it has
	// left for BlowPartSlackSeconds at a push of BlowSoftFullPush (in proportion, up to BlowSlackMaxScale times, as above),
	// taking hold again over BlowPartReturnSeconds, so the blow is seen where it landed.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit", meta=(ClampMin="0", ClampMax="1"))
	float BlowPartSlackShare = 0.65f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit", meta=(ClampMin="0", Units="s"))
	float BlowPartSlackSeconds = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit", meta=(ClampMin="0.01", Units="s"))
	float BlowPartReturnSeconds = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit")
	float BlowSoftFullPush = 250.f;

	// How worn the body is for that: half from health gone, half from stamina gone, 0 to 1.
	float GetWornShare() const;

	// Hitting the ground or something that does not give, a part of the body faster than ImpactHarmlessSpeed (cm/s) is
	// hurt: ImpactWoundShare of its weight's energy wears the place as a blow does (a bruise, and with more, blood), and
	// it takes ImpactDamagePerSpeed of health for each cm/s past it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit")
	float ImpactHarmlessSpeed = 380.f;

	// A part meets the ground only as fast as it was going into it the frame before, and this much more (cm/s): the push
	// the physics gives a part found inside the ground, after a long frame or a teleport, is no speed it came at.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit", meta=(ClampMin="0"))
	float ImpactApproachSlackCmPerSecond = 100.f;

	// Put somewhere at once (lifted out of the ground, put back in its pose after a long frame), the body hurts nothing it
	// meets for this long (s).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit", meta=(ClampMin="0", Units="s"))
	float ImpactAfterTeleportSeconds = 0.15f;

	// After a thing is put in or taken from either hand, or the hands go onto or off a two-handed grip, the posed hands
	// move to their new places over some frames: for this long that is not read as a swing to drive the arms in (s).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Swing", meta=(ClampMin="0", Units="s"))
	float SwingHeldChangeGraceSeconds = 0.5f;

	// A frame longer than this is a hitch: the hand's move over it is not read as a swing (s).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Swing", meta=(ClampMin="0.02", Units="s"))
	float SwingReadLongestFrameSeconds = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit")
	float ImpactWoundShare = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit")
	float ImpactDamagePerSpeed = 0.02f;

	// For the free camera, whose time all but stands still: what every loose body is doing as it starts, put back as it ends.
	void HoldBodiesStill(bool bHold);

	// A body worn down weakens: below LowHealthFrom of its health, the lower it gets the harder each blow throws it (up to
	// 1 + LowHealthHitGain times, at none left), the less it takes to knock it down (down to LowHealthKnockdownShare of a
	// whole body's), and the slower it gets its balance back (down to LowHealthRecoveryShare).
	// A whole body already gives this much to blows: they throw it HealthyHitShare times as hard, knock it down from
	// HealthyKnockdownShare of the energy and let its balance come back at HealthyRecoveryShare. Worn down, it goes on from
	// there to the LowHealth values at none left.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float HealthyHitShare = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float HealthyKnockdownShare = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float HealthyRecoveryShare = 0.75f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float LowHealthFrom = 0.85f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float LowHealthHitGain = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float LowHealthKnockdownShare = 0.45f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float LowHealthRecoveryShare = 0.35f;

	// Out of breath the body weakens too, but only so far: below TiredFrom of its stamina, the lower it gets the harder
	// blows throw it (up to 1 + TiredHitGain times at none left), the less it takes to knock it down (down to
	// TiredKnockdownShare) and the slower its balance comes back (TiredRecoveryShare). Its arms hold the weaker the less
	// stamina it has, from full to none, down to TiredStrengthShare; its legs and trunk likewise down to UprightExhaustedShare.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float TiredFrom = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float TiredHitGain = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float TiredKnockdownShare = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float TiredRecoveryShare = 0.7f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float TiredStrengthShare = 0.75f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float FallBalanceThreshold = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float FallDelaySeconds = 1.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float GetUpBalanceThreshold = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float MinRagdollSeconds = 2.5f;

	// Muscles per part of the body, at full strength.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Balance|Motors")
	FAedirBoneMotor SpineMotor = { 9000.f, 900.f, 9000.f, 900.f, 0.f, 0.f };

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Balance|Motors")
	FAedirBoneMotor HeadMotor = { 6000.f, 600.f, 6000.f, 600.f, 0.f, 0.f };

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Balance|Motors")
	FAedirBoneMotor UpperArmMotor = { 9000.f, 900.f, 9000.f, 900.f, 0.f, 0.f };

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Balance|Motors")
	FAedirBoneMotor LowerArmMotor = { 9000.f, 900.f, 9000.f, 900.f, 0.f, 0.f };

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Balance|Motors")
	FAedirBoneMotor HandMotor = { 12000.f, 1200.f, 12000.f, 1200.f, 0.f, 0.f };

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Balance|Motors")
	FAedirBoneMotor ThighMotor = { 30000.f, 3000.f, 30000.f, 3000.f, 0.f, 0.f };

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Balance|Motors")
	FAedirBoneMotor CalfMotor = { 40000.f, 4000.f, 40000.f, 4000.f, 0.f, 0.f };

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Balance|Motors")
	FAedirBoneMotor FootMotor = { 60000.f, 6000.f, 60000.f, 6000.f, 0.f, 0.f };

	// The hips are physical too, held up and upright by a pull towards where the legs would carry them. Off, they follow the
	// pose exactly and only the rest of the body is physical.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Upright")
	bool bActivePelvis = true;

	// The whole body is simulated, the hips too: they are tied to the capsule by a joint free in every direction, whose
	// motors pull them where the legs would carry them, as hard as the body is strong. Every other part is held by its joint
	// to the part above it, so weight and blows travel through the body. Off, the hips are a simulated mass moved by hand.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Upright")
	bool bPhysicalHips = false;

	// The whole body on the engine's physics control (see UAedirBodyControlComponent): every part simulated and held by its
	// joint, the trunk kept upright and the feet led to their steps in the world, the hips by a control to the capsule.
	// Off, the older motors and hand-moved hips are used.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Upright")
	bool bUseBodyControl = true;

	// The hip joint's pull: how stiff the spring to where the hips belong is and how hard it damps, for position and for
	// turning, at full strength. Force per cm and per degree, in the units of a physics constraint drive.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Upright")
	float HipJointLinearStiffness = 30000.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Upright")
	float HipJointLinearDamping = 2500.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Upright")
	float HipJointAngularStiffness = 60000.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Upright")
	float HipJointAngularDamping = 4000.f;

	// How quickly the hips are pulled back to where they belong (rad/s) and how much that pull is damped (1 = no overshoot).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Upright")
	float PelvisHoldFrequency = 16.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Upright")
	float PelvisHoldDamping = 1.f;

	// The same for keeping them turned upright and facing the way the body faces.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Upright")
	float PelvisTurnFrequency = 14.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Upright")
	float PelvisTurnDamping = 1.f;

	// The most acceleration the legs can give the hips at full strength, in cm/s2.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Upright")
	float PelvisMaxAccel = 3500.f;

	// How much of its strength to stand a body keeps with no stamina left, and with no health left.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Upright")
	float UprightExhaustedShare = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Upright")
	float UprightDyingShare = 0.45f;

	// A body stands as strongly as its Strength over this, kept within UprightStrengthShareMinMax: a weak one sags more under
	// its own weight and gives sooner.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Upright", meta=(ClampMin="1"))
	float UprightStrengthRef = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Upright")
	FVector2D UprightStrengthShareMinMax = FVector2D(0.6f, 1.f);

	// Bled out, the spring that carries the hips and every muscle go slack: from BloodSlackFromShare of the blood down to
	// none, eased, they keep down to BloodSlackStrengthShare of their strength (on top of what lost health takes).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Upright", meta=(ClampMin="0.05", ClampMax="1"))
	float BloodSlackFromShare = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Upright", meta=(ClampMin="0", ClampMax="1"))
	float BloodSlackStrengthShare = 0.25f;

	// How much of their strength the muscles keep for the blood left (see BloodSlackFromShare), 1 with enough of it.
	float GetBloodStrength() const;

	// A mortal wound: a cut through the skin into the muscle (at least MortalCutDeepShareMin deep, or to the bone, and
	// MortalCutLeastSeverity bad) on one of MortalWoundBones: the throat and the belly only (a cut on an arm, the shoulder or
	// the groin is held with one hand, the other side's). On a limb in MortalRootBones (none by default) only within
	// MortalRootReachCm of the joint with the trunk counts. The body lets
	// go of what it holds and presses both hands to it; an NPC gives up the fight. Its strength drains with its blood:
	// staggering at once, bent over the wound from MortalBendBloodShare of its blood, on one knee from MortalOneKneeBloodShare,
	// on both from MortalBothKneesBloodShare, down on its side from MortalSideBloodShare, each stage held at least
	// MortalStageLeastSeconds. Its stand hold keeps MortalHoldShareMinMax.Y of its strength staggering, down to .X on both knees.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|MortalWound")
	bool bMortalWounds = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|MortalWound")
	TArray<FName> MortalWoundBones = { TEXT("neck_01"), TEXT("neck_02"), TEXT("spine_01"), TEXT("spine_02"), TEXT("spine_03"), TEXT("pelvis") };

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|MortalWound")
	TArray<FName> MortalRootBones;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|MortalWound", meta=(ClampMin="0", Units="cm"))
	float MortalRootReachCm = 14.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|MortalWound", meta=(ClampMin="0", ClampMax="1"))
	float MortalCutDeepShareMin = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|MortalWound", meta=(ClampMin="0", ClampMax="1"))
	float MortalCutLeastSeverity = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|MortalWound", meta=(ClampMin="0", ClampMax="1"))
	float MortalBendBloodShare = 0.9f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|MortalWound", meta=(ClampMin="0", ClampMax="1"))
	float MortalOneKneeBloodShare = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|MortalWound", meta=(ClampMin="0", ClampMax="1"))
	float MortalBothKneesBloodShare = 0.7f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|MortalWound", meta=(ClampMin="0", ClampMax="1"))
	float MortalSideBloodShare = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|MortalWound", meta=(ClampMin="0", Units="s"))
	float MortalStageLeastSeconds = 2.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|MortalWound")
	FVector2D MortalHoldShareMinMax = FVector2D(0.45f, 0.85f);

	// How fast the stand hold follows the stage, a share a second.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|MortalWound", meta=(ClampMin="0.01"))
	float MortalHoldEaseRate = 0.5f;

	// Gone down on its side: the sideways shove (cm/s) it goes over with, away from the wound so the hands stay on it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|MortalWound", meta=(ClampMin="0", Units="cm/s"))
	float MortalSideToppleSpeed = 220.f;

	// It goes over this long after the stage starts: the trunk has come up out of the bend and leans away from the wound.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|MortalWound", meta=(ClampMin="0", Units="s"))
	float MortalSideLeanSeconds = 1.2f;

	// And this share of it back, against the bend over the wound that would take it onto its face.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|MortalWound", meta=(ClampMin="0", ClampMax="1"))
	float MortalSideToppleBackShare = 0.6f;

	// Going down from both knees (aedir.MortalSag): what holds the trunk and the hips eases out over MortalSagSecondsMinMax
	// (Y with as much blood as the stage starts at, X with none), down to MortalSagHoldLeast of the hold and MortalSagWaistLeast
	// of the waist's muscle. The body sags and tips over the way its own weight goes, with no shove; it is let go for good
	// once it has gone over, or after MortalSagMostSeconds with the hold all out.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|MortalWound")
	FVector2D MortalSagSecondsMinMax = FVector2D(2.0, 3.5);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|MortalWound", meta=(ClampMin="0", ClampMax="1"))
	float MortalSagHoldLeast = 0.05f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|MortalWound", meta=(ClampMin="0", ClampMax="1"))
	float MortalSagWaistLeast = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|MortalWound", meta=(ClampMin="0", Units="s"))
	float MortalSagMostSeconds = 2.5f;

	// Lying with the wound under it, it rolls over (as one giving up rolls onto its back, at SurrenderRollDegrees) until the
	// wound faces this far up.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|MortalWound", meta=(ClampMin="-1", ClampMax="1"))
	float MortalRollWoundUp = 0.4f;

	// Seconds after going down before it starts to roll the wound up.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|MortalWound", meta=(ClampMin="0", Units="s"))
	float MortalRollAfterSeconds = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|MortalWound")
	bool bMortalNpcGivesUp = true;

	// The stage (see GetMortalStage) from which an NPC gives up: at once by default, so it stops fighting.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|MortalWound", meta=(ClampMin="1", ClampMax="5"))
	int32 MortalNpcGivesUpStage = 1;

	// The fastest a mortally wounded body goes on its feet, in cm/s: a stagger, not a run.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|MortalWound", meta=(ClampMin="0", Units="cm/s"))
	float MortalMostWalkSpeed = 110.f;

	// Pressed by the hands, a wound bleeds this much less: MortalPressBleedCut with both hands on it, ClutchPressBleedCut
	// with one (as a wound held in passing). A hand counts in full within PressNearCmMinMax.X of the place, not at all from .Y.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|MortalWound", meta=(ClampMin="0", ClampMax="1"))
	float MortalPressBleedCut = 0.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|MortalWound", meta=(ClampMin="0", ClampMax="1"))
	float ClutchPressBleedCut = 0.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|MortalWound")
	FVector2D PressNearCmMinMax = FVector2D(10.f, 20.f);

	// The mortal wound's number, or INDEX_NONE; its stage: 0 none, 1 staggering, 2 bent over it, 3 on one knee, 4 on both
	// knees, 5 down on its side.
	int32 GetMortalWoundId() const { return MortalWoundId; }
	int32 GetMortalStage() const { return MortalStage; }
	bool IsMortallyWounded() const { return MortalWoundId != INDEX_NONE; }
	// How far the hold has eased out going down from both knees, 0 to 1, and whether it goes down that way at all.
	float GetMortalSag() const { return FMath::SmoothStep(0.f, 1.f, MortalSag); }
	static bool IsMortalSagOn();
	// The side the mortal wound is on: -1 the left, 1 the right.
	float GetMortalSide() const { return MortalSide; }

	// How much less the wound of that number bleeds for the hands pressed on it now, 0 to MortalPressBleedCut.
	float GetWoundPressShare(uint8 WoundId) const;

	// Hips pushed this far off where the legs carry them start to cost balance, all of it per second at the second distance,
	// and faster for a weak body.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Upright")
	float PelvisDriftFreeCm = 18.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Upright")
	float PelvisDriftLossCm = 45.f;

	// How far the hips of a body with no strength left sink, the least share of its pull a weak body keeps, and how far below
	// the hips the feet are, which sets how far a shove tips the body over them.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Upright")
	float PelvisWeakSagCm = 12.f;

	// A staggering blow drives the feet back this share of its speed along the ground, and the hips this share.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Impacts")
	float StaggerFeetShare = 0.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Impacts")
	float StaggerHipsShare = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Upright")
	float PelvisMinHoldShare = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Upright")
	float PelvisTipLeverCm = 90.f;

	// Seconds it takes to get up off the ground: Min for a body fresh and whole, Max for one with no stamina and no health left,
	// and in between by how much of each is gone (GetUpTiredShare and GetUpHurtShare of the way each).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float GetUpSecondsMin = 1.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float GetUpSecondsMax = 4.5f;

	// A player's body stays down until it is told to get up: S face down, W on the back. Bodies nobody plays get up by themselves.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	bool bPlayerChoosesGetUp = true;

	// The chest tells which way a body lies, and the head which way it is stretched out.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	FName ChestBoneName = FName(TEXT("spine_03"));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	FName HeadBoneName = FName(TEXT("head"));

	// A body with a leg gone still tries to get up, and falls again this far through it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float LegLostGetUpGivesWayAt = 0.55f;

	// Over this first share of getting up the hips, hands and feet go from where they lay to where the moves start.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float GetUpSetOutShare = 0.15f;

	// Getting up off the back, the body stands up over its drawn-in feet, this far past where its hips lay.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float GetUpFromBackStandCm = 32.f;

	// How far towards GetUpSecondsMax getting up slows with no stamina left, and with no health left; the two add up.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="1"))
	float GetUpTiredShare = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="1"))
	float GetUpHurtShare = 0.5f;

	// Getting up is the body lifting its own hips, as long as the player holds W, A, S or D (anyone else, always): up, and
	// over to the way the key goes, the body turning round to face that way as it rises (GetUpTurnDegreesPerSecond). Let go
	// it sinks back down at GetUpSinkPace of its rising pace, and lies down again once it is back on the ground.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float GetUpTurnDegreesPerSecond = 120.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0"))
	float GetUpSinkPace = 0.6f;

	// The hips go this far over towards the way of the keys while lifting, and the trunk leans after them.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float GetUpLeanCm = 10.f;

	// How hard the body lifts itself, 0 to 1: full at the start; a blow on the way up takes GetUpBlowLiftLoss times the
	// balance it cost off it, and it comes back at GetUpLiftRecoverPerSecond. The rise goes at the pace of the lift, and with
	// none left the body sinks even with the key held; its muscles hold it with no less than GetUpWeakMuscleShare.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float GetUpBlowLiftLoss = 3.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float GetUpLiftRecoverPerSecond = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="1"))
	float GetUpWeakMuscleShare = 0.4f;

	// Getting up the body is always physical, held to the moves by its muscles, even while aedir.DirectPose shows it posed
	// on its feet.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	bool bPhysicalGetUp = true;

	// Getting up, before this many of its steps are done, a body found lying the other way (its belly this far up, or down)
	// begins again the way it lies now.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistRestyleBeforeStep = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="1"))
	float HoistRestyleBellyUp = 0.5f;

	// Just come into the world, the body is held in its pose for this long, its physics off, and only then let into it: from
	// its first frame it stands as it should instead of its arms and legs flying out of the rest pose it was made in.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance", meta=(ClampMin="0"))
	float SpawnPosedSeconds = 0.4f;

	// The moves of getting up wait for the physical hips: trailing the pose by up to GetUpHipTrailFreeCm they go on at full
	// pace, slower the further, and stop at GetUpHipTrailStopCm until the muscles have brought the hips up after them.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float GetUpHipTrailFreeCm = 4.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float GetUpHipTrailStopCm = 14.f;

	// Sunk back to the ground, the body can start getting up again after this many seconds.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float GetUpRetrySeconds = 0.6f;

	// Getting up hauled up by the hips (bHoistGetUp): the body stays loose, a ragdoll with weak muscles, and pulls on the
	// pelvis and the chest take it through the steps of getting up (FrontGetUpStages face down, BackGetUpStages on the
	// back), one after the other as long as the key towards the feet is held. The pull carries HoistWeightShare of the
	// body's weight times the lift left after the blows (GetUpLift), plus a spring of HoistSpringPerSecondSq towards where
	// the step has the hips, damped by HoistDampingPerSecond; struck, the lift drops and the body sinks under its own weight
	// until it comes back. Let go, the steps go back at GetUpSinkPace and the body sinks down again. Tired or hurt, the
	// springs, the steps and the recovery go at down to HoistWeakestShare. The trunk is turned to the step's angle at
	// HoistUprightHz. Past the last but one step, up to HoistDoneHeightShare of the standing height, upright to
	// HoistDoneUpright and slower than HoistDoneSpeedCm for HoistDoneHoldSeconds, the body is on its feet: standing and
	// stepping take it over, its muscles bringing it into the standing pose over HoistSettleSeconds.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	bool bHoistGetUp = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistWeightShare = 1.f;

	// Face down: the hands go down beside the shoulders; up onto the hands and knees, the back flat; the hips back over the
	// heels as the trunk comes upright, sitting on the knees; then up. The first step is the body lying.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	TArray<FAedirGetUpStage> FrontGetUpStages;

	// On the back: the hands down beside the hips, the belly tightened, back and head a little up, the feet drawn in to the
	// hips with the knees up; the trunk up and over the feet, the hips with it, crouched on them; then up.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	TArray<FAedirGetUpStage> BackGetUpStages;

	// A player's body gets up only with the keys held towards its feet (as seen from the camera), within this cosine of
	// that way: face down the other way is for crawling.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="-1", ClampMax="1"))
	float GetUpKeyFeetCosine = 0.4f;

	// Face down the knees, on the back the feet, are held to their spot on the ground this far towards the feet from where
	// the hips lay (in cm for a 95 cm hip height), this far out to each side, by a spring of GetUpLegSpringPerSecondSq.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float GetUpKneeBackCm = 22.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float GetUpFeetBackCm = 34.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float GetUpLegOutCm = 12.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float GetUpLegSpringPerSecondSq = 120.f;

	// On the back the hands go down beside the hips, this far out and this far towards the head.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistBackHandOutCm = 22.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistBackHandAheadCm = 8.f;

	// The steps go on only while the hips keep up with them: trailing where the step has them by up to HoistTrailFreeCm at
	// full pace, slower the further, not at all from HoistTrailStopCm.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistTrailFreeCm = 22.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistTrailStopCm = 40.f;

	// The hips come within this much of where a step has them before the next step begins (in cm for a 95 cm hip height).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistStepArriveCm = 12.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistStepWaitSeconds = 0.45f;

	// How much faster than the steps' own seconds a body hauls itself up: the steps, the hands going down and the waits all
	// go this many times as fast.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0.25", ClampMax="3"))
	float HoistPace = 1.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistSpringPerSecondSq = 50.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistDampingPerSecond = 14.f;

	// The hips carry less of the weight the higher they are above where the step has them, none this far above (in cm for
	// a 95 cm hip height).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistCarryEaseCm = 15.f;

	// The pull never speeds the hips up by more than this beyond carrying the weight, in cm/s².
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistMaxExtraAccel = 300.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistRampSeconds = 1.f;

	// With the keys held, first the neck takes up the head, harder over HoistHeadSeconds, turning the face to the way the
	// camera looks (HoistHeadHz, lifted HoistHeadLiftShare of the way up). After HoistHandDelaySeconds the hand nearer the
	// ground reaches over HoistHandReachSeconds to its spot on the ground and leans on it (a spring of
	// HoistHandSpringPerSecondSq) for as long as the steps have the hands down; the steps start once both are down. The pull
	// comes in over HoistRampSeconds, and let go it fades over that.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistHeadSeconds = 0.8f;

	// The head's take-up, the muscles' hold and the pull all come in eased in and out rather than evenly from the first
	// frame, so the body goes over from lying to getting up without a jolt.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	bool bHoistEasedStart = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistHeadHz = 3.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="1"))
	float HoistHeadLiftShare = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistHandDelaySeconds = 0.45f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistHandReachSeconds = 0.6f;

	// Deciding to get up, a hurt body first gathers itself for HoistGatherPauseSeconds with nothing moving, then goes into the
	// start of getting up eased over HoistGatherSeconds (at the least). A hand that holds a wound comes off it eased over
	// HoistHandLeaveSeconds, from when it starts for the ground, and only then is put down.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", Units="s"))
	float HoistGatherPauseSeconds = 0.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0.05", Units="s"))
	float HoistGatherSeconds = 0.9f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0.05", Units="s"))
	float HoistHandLeaveSeconds = 0.9f;

	// The second hand goes down this long after the first; both palms are turned flat to the ground at HoistPalmHz.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistSecondHandLateSeconds = 0.18f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistPalmHz = 7.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistHandSpringPerSecondSq = 250.f;

	// The hand is pulled to the ground no harder than this, in cm/s² for the whole arm; leaning on it lifts this share of
	// the weight above the belly, until the hips are hauled up.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistHandMaxAccel = 3500.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="1"))
	float HoistHandPushShare = 0.45f;

	// Where the hand goes: this far out from the shoulder, away from the chest, and this far on towards the head.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistHandOutCm = 18.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistHandAheadCm = 12.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0.1", ClampMax="1"))
	float HoistWeakestShare = 0.5f;

	// How hard the hips are pulled across the ground to where the step has them (1/s²).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistAcrossSpringPerSecondSq = 10.f;

	// Finding its feet, the hips are held over where it stands that much harder: the trunk leant forward over the feet
	// otherwise carried them on past the feet as the legs straightened, and the body stood up over feet left behind.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="2000"))
	float HoistAcrossFeetSpringPerSecondSq = 80.f;

	// The chest is drawn out from the hips the way the step has the trunk by a spring of HoistChestSpringPerSecondSq, carrying HoistChestCarryShare of the
	// weight above the belly (the hips carry the rest).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistChestSpringPerSecondSq = 25.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="1"))
	float HoistChestCarryShare = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistUprightHz = 2.4f;

	// The hips are turned at this pace to face the way the body will stand: the head's way face down, the feet's on the back.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistTurnHz = 1.f;

	// Getting up the hips, the belly and the chest are rolled about the line of the spine to where the step has the belly:
	// down at first lying face down, up on the back, and round to the way the body will stand as the trunk comes up. As
	// quick as a spring of HoistRollHz, never faster than HoistRollMostDegreesPerSecond, and before the hands bear by
	// HoistRollEarlyShare of it. (Read off the line between the thighs, which points anywhere with the body on its side, the
	// turn spun it like a top, and nothing kept it from rolling over as it was hauled up: aedir.GetUpSteady 0 for that.)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", Units="Hz"))
	float HoistRollHz = 1.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="1"))
	float HoistRollMostDegreesPerSecond = 120.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="1"))
	float HoistRollEarlyShare = 0.8f;

	// The turning force the arms and legs can roll the body with against the ground, at the most (Nm, for a whole body).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0"))
	float HoistRollMostNm = 140.f;

	// The body gets up where its hips are, not where they lay at first: slid or pushed off further than this from where the
	// step has them, the step comes along (on the ground at once, before HoistAnchorGroundSteps; later only when it has
	// waited on them for HoistAnchorStallSeconds, closing HoistAnchorFollowPerSecond of the rest). Left behind, the hips
	// 40 cm aside held the first step up for good, on the flat ground.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", Units="cm"))
	float HoistAnchorSlackCm = 9.f;

	// X face down, Y on the back.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	FVector2D HoistAnchorGroundSteps = FVector2D(1.0, 2.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", Units="s"))
	float HoistAnchorStallSeconds = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0"))
	float HoistAnchorFollowPerSecond = 4.f;

	// A try that failed is followed by a rest (X after the first, Y after HoistCarefulAfterFails of them in one fall), and
	// the next goes the more carefully: slower, down to HoistCarefulPace of the pace, and by then at least as steady as
	// HoistCarefulSteady and as strong as HoistCarefulStrength. A worn body tipped over the same way again and again.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(Units="s"))
	FVector2D HoistRetryRestSecondsMinMax = FVector2D(0.5, 1.4);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="1"))
	int32 HoistCarefulAfterFails = 2;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0.1", ClampMax="1"))
	float HoistCarefulPace = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="1"))
	float HoistCarefulSteady = 0.85f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="1"))
	float HoistCarefulStrength = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistDoneHeightShare = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="1"))
	float HoistDoneUpright = 0.9f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistDoneSpeedCm = 90.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistDoneHoldSeconds = 0.15f;

	// Hauled up onto its feet, the body is handed back to its capsule; the hold of its hips and feet on the capsule and the
	// ground, and the muscles' strength, come in over HoistSettleSeconds, so it is taken into the standing pose softly.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistSettleSeconds = 1.2f;

	// Handed over to the standing pose, the arms keep their shape this long before they go after it (see the body control).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", Units="s"))
	float HandoverArmHoldSeconds = 0.15f;

	// From this share of it on it can walk again, and its feet are held where they stand.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="1"))
	float HoistSettleMoveShare = 0.5f;

	// Hauled up, the body finds its feet as it is, not as the pose would have it: the pose's hips start as low as the real
	// ones are and come up from there at SettleRiseCmPerSecond, so the muscles neither let them sag nor fling them up;
	// the capsule slides in under where the hips really are (SettleFollowPerSecond of the way each second) instead of the
	// hips being pulled over to it, and left behind the feet step after it. The weight is taken where the bodies really
	// are, and off the feet by more than SettleStepMarginCm it steps to catch itself. It may walk only once it really
	// stands: the hips within SettleStoodCm of the standing pose, the trunk up to SettleStoodUpright, and the weight over
	// the feet; at most after SettleHoldMaxSeconds.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="1", ClampMax="300"))
	float SettleRiseCmPerSecond = 35.f;

	// A weapon swung hard is driven by its arm's muscles harder than a guard is held (UAedirBodyControlComponent::
	// SwingArmBoost), as a punch is: not at all while the pose moves the hand holding it slower than the first of
	// SwingArmHandCmPerSecMinMax about the chest, fully from the second, and the drive lets go over SwingArmDriveFadeSeconds
	// once the swing slows.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Body")
	FVector2D SwingArmHandCmPerSecMinMax = FVector2D(150.f, 450.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Body", meta=(ClampMin="0.01", ClampMax="2"))
	float SwingArmDriveFadeSeconds = 0.2f;

	// Getting up, a hand goes to the ground in an arc: while more than HoistHandArcFromCm from its spot (along the
	// ground) it is led up to HoistHandArcLiftShare of the way still to go above it (at most HoistHandArcMaxCm) and
	// HoistHandArcOutCm out from the trunk, all of it from HoistHandArcFullCm further on, less as it comes in.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="50"))
	float HoistHandArcFromCm = 5.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="1", ClampMax="100"))
	float HoistHandArcFullCm = 20.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="2"))
	float HoistHandArcLiftShare = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="60"))
	float HoistHandArcMaxCm = 20.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="40"))
	float HoistHandArcOutCm = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="30"))
	float SettleFollowPerSecond = 6.f;

	// The pose's hips are never more than SettleLeadCm above the real ones nor sunk more than SettleSinkMaxCm, and are
	// first measured once the pose has come within SettlePoseCatchCm of them.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="40"))
	float SettleLeadCm = 6.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="80"))
	float SettleSinkMaxCm = 35.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="5", ClampMax="200"))
	float SettlePoseCatchCm = 40.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="-30", ClampMax="30"))
	float SettleStepMarginCm = 2.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="30"))
	float SettleStoodCm = 3.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="1"))
	float SettleStoodUpright = 0.93f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0.2", ClampMax="10"))
	float SettleHoldMaxSeconds = 2.5f;

	// Coming up the last of the way the body finds its feet: from HoistFeetFromSteps before the end of the steps on (coming in
	// over HoistFeetEaseSteps) each foot is held flat to the ground where it stands, by a spring of HoistFootSpringPerSecondSq
	// and turned flat at HoistFootHz, and the hips are lifted no higher than the legs reach from them (HoistLegReachShare of
	// their length). A foot further than HoistFootTriggerCm from under its hip is stepped there in HoistFootStepSeconds,
	// HoistFootStepCm over the ground, one at a time, set down HoistFootAheadCm before the hips.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="3"))
	float HoistFeetFromSteps = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0.05", ClampMax="1"))
	float HoistFeetEaseSteps = 0.2f;

	// Kneeling on one knee, the forward foot is carried over the ground until it is within HoistLeadArrivedCm of its spot,
	// its knee drawn up over that spot at HoistLeadKneeShare of the hold on the foot. Standing up off it (a foot set down
	// more than HoistLeadPlantedAheadCm before the hips), it stays where it is and the other foot is brought in beside it,
	// while the hips are carried forward over the two in the first HoistOverFeetSteps of the last step, before they rise.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="40"))
	float HoistLeadArrivedCm = 8.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="3"))
	float HoistLeadKneeShare = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="-50", ClampMax="80"))
	float HoistLeadPlantedAheadCm = 12.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0.05", ClampMax="1"))
	float HoistOverFeetSteps = 0.5f;

	// Getting up, from step GetUpOverFeetFromStep on (over the next step), the rise is one pull of the hips up and over the
	// feet: the hips go no higher than GetUpOffFeetHipsCm while the whole weight is GetUpOverFeetFreeCm + GetUpOverFeetRangeCm
	// or more off the middle of the feet, up to what the step has them at within GetUpOverFeetFreeCm (for a 95 cm hip
	// height). The trunk leans over toward the feet GetUpTrunkTiltPerCm for every cm the weight is off them, at most
	// GetUpTrunkTiltMaxDegrees, upright once over them.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="4"))
	float GetUpOverFeetFromStep = 2.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", Units="cm"))
	float GetUpOverFeetFreeCm = 12.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="1", Units="cm"))
	float GetUpOverFeetRangeCm = 25.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", Units="cm"))
	float GetUpOffFeetHipsCm = 40.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", Units="deg"))
	float GetUpTrunkTiltPerCm = 1.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", Units="deg"))
	float GetUpTrunkTiltMaxDegrees = 40.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0"))
	float HoistFootSpringPerSecondSq = 1200.f;

	// And how hard it is held up and down (1/s²): softly, as pressed down hard it throws the hips up through the leg.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0"))
	float HoistFootLiftSpringPerSecondSq = 260.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0"))
	float HoistFootHz = 4.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0.5", ClampMax="1"))
	float HoistLegReachShare = 0.98f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="1"))
	float HoistFootTriggerCm = 24.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0.05", Units="s"))
	float HoistFootStepSeconds = 0.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0"))
	float HoistFootStepCm = 9.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistFootAheadCm = 3.f;

	// With both feet found (no further than HoistFeetFoundCm from where they stand) it counts as up sooner: from
	// HoistDoneFromSteps before the end of the steps on, this high, this upright and after this long.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0"))
	float HoistFeetFoundCm = 9.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="2"))
	float HoistDoneFromSteps = 0.65f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="1"))
	float HoistDoneFeetHeightShare = 0.72f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="1"))
	float HoistDoneFeetUpright = 0.82f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", Units="s"))
	float HoistDoneFeetHoldSeconds = 0.08f;

	// In the last step and still not up after HoistDoneEasySeconds, the body counts as up from HoistDoneEasyHeightShare of
	// the standing height and HoistDoneEasyUpright; still not after HoistGiveUpSeconds, it gives up and lies down again to
	// try anew, never left hanging half up.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistDoneEasySeconds = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistDoneEasyHeightShare = 0.62f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="1"))
	float HoistDoneEasyUpright = 0.85f;

	// From HoistDoneEasySeconds to this long into the last step, as upright as this is enough in the end.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0"))
	float HoistDoneLateSeconds = 2.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="-1", ClampMax="1"))
	float HoistDoneLateUpright = 0.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistGiveUpSeconds = 3.5f;

	// The steps wait for the hips, and a body whose hips cannot come after them (a leg caught under it, a foot that found no
	// ground) was held by the pull half up, crouched in the air where no body could hang. Not a HoistStallProgress further on
	// in HoistStallSeconds with the key held, it lets itself down to try again.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0.01"))
	float HoistStallProgress = 0.08f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0.1", Units="s"))
	float HoistStallSeconds = 2.f;

	// The check (aedir.TrailCheck): a body getting up that comes on neither through the moves nor up with its hips for this
	// long is stuck there, and counts as a fault.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0.5", Units="s"))
	float GetUpCheckSeconds = 4.f;

	// Getting up the body stands on what it has on the ground, and is only as steady as its lift and strength: struck or
	// worn, the chest leaning off where the step has it is drawn on over by its weight (HoistTipShare of what gravity would
	// do to it there), and the trunk is held up the less, down to HoistUnsteadyHoldShare. The walking keys lean it back:
	// pressed off the way they were first held to get up, the chest and the hips are pushed that way at up to
	// HoistKeyBalanceAccel (cm/s2); a body nobody plays leans back by itself, HoistSelfBalanceShare as well. Leaning over by
	// more than HoistTipOverCm (for a 95 cm hip height) it goes over and lies down again.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0"))
	float HoistTipShare = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="1"))
	float HoistUnsteadyHoldShare = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0"))
	float HoistKeyBalanceAccel = 450.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="1"))
	float HoistSelfBalanceShare = 0.7f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistTipOverCm = 32.f;

	// Only a body less steady than this can go over: one at its full strength holds whatever its trunk does on the way up.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0", ClampMax="1"))
	float HoistTipUnsteady = 0.8f;

	// Walked or run into while getting up, the body loses this much of its lift per cm/s it was met at (beyond BumpMinSpeed,
	// and a little from the touch itself), and its trunk is shoved as a standing one's is.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0"))
	float GetUpBumpLiftPerSpeed = 0.006f;

	// Getting up even a walk into the body counts: from this closing speed on.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float GetUpBumpMinSpeed = 60.f;

	// The leg put forward getting up is lifted over the ground as it comes: its foot held up by this share of how far it
	// still has to go, at most HoistStepLiftMaxCm (for a 95 cm hip height), and set down flat once there.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp", meta=(ClampMin="0"))
	float HoistStepLiftShare = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float HoistStepLiftMaxCm = 16.f;

	// Getting up, the hand that is in use (its button held, or holding something) stays off the ground, free to fight or hold
	// with: only one may; the other takes the weight alone. -1 for both on the ground.
	int32 GetHoistFreeHand() const { return bHoisting ? HoistFreeHand : -1; }
	// Getting up, the hand (0 left, 1 right) that stays on a wound while the other one pushes, or -1.
	int32 GetHoistPressHand() const { return bHoisting || IsGettingUp() ? HoistPressHand : -1; }

	// For this long an arm (0 left, 1 right) touches nothing: it holds somebody and would be thrown about by what it holds.
	void LetArmThrough(int32 Side, float Seconds);
	// The same for the whole body: what it carries close to it would be pinned by it.
	void LetBodyThrough(float Seconds);
	// Somebody has this body in their hands and lifts it: for this long it does not try to get up.
	void SetHeldUp(float Seconds);
	// Lifted off its feet by hands that carry its whole weight: it hangs from them, loose but awake.
	void LiftOffFeet();
	// The body's whole weight in kilos.
	float GetBodyKilos() const;

	// Getting up, this hand (0 left, 1 right) is needed on the ground and not the body's own to fight with.
	bool IsHandOnGround(int32 Side) const { return bHoisting ? HoistFreeHand != Side && HoistFreeHand != AedirBothHands : IsGettingUp() && HoistPressHand != Side; }
	// Getting up, how far this hand is on its way down to the ground, 0 to 1; until it starts it may stay where it was (on
	// a wound, say).
	float GetHoistHandReach(int32 Side) const;
	// Hauled up and about to stand, the hands are still the ground's until the body is on its feet: one let go to a wound
	// then was carried over half-way into the standing pose and flung out and back.
	// Getting up, how much of its hold on a wound a hand still keeps (1 all, eased to 0 over HoistHandLeaveSeconds).
	float GetHoistHandStay(int32 Side) const;

	bool IsHandGoingDown(int32 Side) const
	{
		return bHoisting ? GetHoistHandReach(Side) > 0.f : (bHoistFinished && bIsRagdoll && Side != HoistFreeHand && HoistFreeHand != AedirBothHands) || (IsGettingUp() && HoistPressHand != Side);
	}

	// Walked or run into by someone while getting up.
	void BumpedGettingUp(const class AAedirCreature* By, const FVector& Point, FName Part = NAME_None);

	// While the hips are being hauled up: how far the pull has come in, 0 to 1.
	float GetHoistShare() const { return bHoisting ? (bHoistEasedStart ? FMath::SmoothStep(0.f, 1.f, HoistDrive) : HoistDrive) : 0.f; }
	// The leg put forward getting up: 0 the left, 1 the right.
	int32 GetHoistLeadSide() const { return HoistLeadSide; }
	bool IsHoisting() const { return bHoisting; }
	// Just hauled up onto its feet, being taken into the standing pose.
	bool IsSettling() const { return HoistSettleLeft > 0.f; }
	// Dev: one line on how the body stands while it gets up and finds its feet ([RiseWatch]).
	FString DescribeRise() const;
	// How far an awake body has come round from lying senseless, 0 to 1.
	float GetWakeShare() const { return WakeShare; }
	// The step of getting up the body is at (between two, mixed), and how far along the steps it is (0 lying, 1 the first
	// step, and on); false unless being hauled up.
	bool GetHoistStage(FAedirGetUpStage& OutStage, float& OutProgress) const;

	// How far the hips are over towards the way of the keys, in cm in the body frame (X forward, Y right); zero unless
	// getting up.
	FVector GetGetUpLeanLocal() const;
	// How hard the body still lifts itself getting up, 0 to 1.
	float GetGetUpLift() const { return GetUpLift; }

	// How much further than the physics asset's knee joints have it (to about 115 degrees) the knees fold, so a body kneeling
	// can sit right back on its heels; the straight end stays as it is. KneeBendTwistSign is which way of the joint's twist
	// the bend lies. 0 keeps the asset's.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float KneeExtraBendDegrees = 40.f;

	// Put somewhere else at once (a teleport, a save loaded), no catch step goes after the weight for this long, while the
	// body arrives over its feet.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance", meta=(ClampMin="0", Units="s"))
	float JumpArriveSeconds = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float KneeBendTwistSign = -1.f;

	// How weak the muscles are at the start of getting up.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|GetUp")
	float GetUpMuscleShare = 0.7f;

	// A knockdown tips the body over the way the blow went: the head starts off at this share of the speed a stagger would give.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Impacts")
	float KnockdownToppleShare = 0.6f;

	// Going down, no part of the body is thrown upwards faster than this, in cm/s.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Impacts")
	float RagdollEntryMaxRiseSpeed = 60.f;

	// For this long after going down that limit holds on every part, whatever pushes it: the joints and the ground taking
	// hold of a body caught mid-step.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Impacts")
	float RagdollEntrySettleSeconds = 0.4f;

	// The fastest a part found in the ground is let out of it, in cm/s.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Impacts")
	float RagdollEntryOutOfGroundSpeed = 40.f;

	// Over that moment no part of a leg moves faster than this against the speed the body went down at, in cm/s.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Impacts")
	float RagdollEntryLegSpeed = 250.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Impacts")
	float RagdollEntryLegSpinDegrees = 540.f;

	// Run into a wall, the part of the body that met it is thrown back off it by WallImpactPartRebound of the speed it
	// came in at past WallImpactSpeedThreshold, and the trunk by WallImpactTrunkRebound of it, each for its own weight.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Impacts", meta=(ClampMin="0"))
	float WallImpactPartRebound = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Impacts", meta=(ClampMin="0"))
	float WallImpactTrunkRebound = 0.25f;

	// Running into another body: from what closing speed in cm/s it counts.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Impacts")
	float BumpMinSpeed = 180.f;

	// Balance it costs per cm/s beyond that.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Impacts")
	float BumpLossPerSpeed = 0.0015f;

	// The most balance one shove costs.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Impacts")
	float BumpMaxLoss = 0.6f;

	// How hard the trunks jolt per cm/s.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Impacts")
	float BumpImpulsePerSpeed = 7.f;

	// How hard the body holds itself up now, 0 to 1: health, stamina, a daze and getting up all take from it; down, none.
	UFUNCTION(BlueprintPure, Category="Aedir|Balance|Upright")
	float GetUprightStrength() const;

	// The hit a loose body gets on top of its faint muscles.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Balance|Motors")
	float RagdollMotorShare = 0.04f;

	// How hard each joint resists turning at all, as a rate per second: a joint's own drag, with no pose it is pulled to. The
	// physics asset's joints came with stiff drives to its reference pose, which held a dead body's arms and legs up in it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Motors")
	float JointDragPerSecond = 2.f;

	// Running into a wall, a tree or anything that does not give (a loose thing of at least StillObjectWallMassKg lying
	// still counts): from WallImpactSpeedThreshold (cm/s, into it) the body is thrown off its balance, all of what
	// WallImpactFullLossSpeed past it would cost at most, and knocked back off it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float WallImpactSpeedThreshold = 120.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float WallImpactFullLossSpeed = 260.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float StillObjectWallMassKg = 25.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float ObjectImpactMassSpeedThreshold = 2000.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float FallSpeedBalanceThreshold = 600.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float FallDamagePerSpeed = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float ImpactBalanceScale = 0.0005f;

	// Support foot bones. The support polygon is built from the heel and toe points of every grounded foot.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Support")
	FName FootLeftBone = FName(TEXT("foot_l"));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Support")
	FName FootRightBone = FName(TEXT("foot_r"));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Support")
	FName BallLeftBone = FName(TEXT("ball_l"));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Support")
	FName BallRightBone = FName(TEXT("ball_r"));

	UPROPERTY(Replicated, VisibleAnywhere, BlueprintReadOnly, Category="Aedir|Balance")
	float Balance = 1.f;

	UPROPERTY(Replicated, VisibleAnywhere, BlueprintReadOnly, Category="Aedir|Balance")
	FVector2D LeanDirection = FVector2D::ZeroVector;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, ReplicatedUsing=OnRep_Ragdoll, Category="Aedir|Balance")
	bool bIsRagdoll = false;

	// Remaining seconds of stagger. Server writes it, clients read it.
	UPROPERTY(Replicated, VisibleAnywhere, BlueprintReadOnly, Category="Aedir|Balance")
	float StaggerSeconds = 0.f;

	// How far the holds no ground gives are carrying the weight off where it is, eased.
	FVector CaptureHoldShift = FVector::ZeroVector;
	// How long the capture point still waits after the physics went on again.
	float CaptureSettleLeft = 0.f;
	// The capsule's going the body made itself, in cm/s.
	float SelfGoingSpeed = 0.f;
	// The raw readings behind it, for the capture log.
	FVector RawHold = FVector::ZeroVector;
	FVector RawFootTorque = FVector::ZeroVector;
	FVector RawHipPull = FVector::ZeroVector;

	// The dev lean: how hard and how long is left.
	FVector DevLeanAccel = FVector::ZeroVector;
	float DevLeanSeconds = 0.f;

	// When the last blow or shove from outside came, in world seconds.
	double LastBlowTime = -100.0;

	// What let the capture point count or not on the last sample, for the capture log.
	FString CaptureGates;

	// The body's own components the weight is judged with every frame, found once; and the points and outlines of the feet,
	// kept so a sample makes no new arrays.
	void FindOwnComponents();
	bool bOwnComponentsFound = false;
	TWeakObjectPtr<UAedirCombatComponent> OwnCombat;
	TWeakObjectPtr<UAedirInteractionComponent> OwnInteraction;
	TWeakObjectPtr<UAedirGaitComponent> OwnGait;
	TWeakObjectPtr<UAedirFistArms> OwnFistArms;
	// Per body of the mesh, in its order: the bone's index (or none) and whether it is of the body's own arms, read once for
	// the physics asset the bodies were made from.
	TArray<int32> SampleBoneIndex;
	TArray<bool> SampleOwnArm;
	TWeakObjectPtr<const UObject> SampleBodiesAsset;
	TArray<FVector2D> SampleSupportPoints;
	TArray<FVector2D> SampleHull;
	TArray<FVector2D> SampleCatchPoints;
	TArray<FVector2D> SampleCatchHull;

	// Remaining seconds of daze from head hits. Server writes it, clients read it.
	UPROPERTY(Replicated, VisibleAnywhere, BlueprintReadOnly, Category="Aedir|Balance")
	float DazeSeconds = 0.f;

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION(BlueprintCallable, Category="Aedir|Balance")
	void ApplyBalanceImpact(FVector WorldDirection, float Magnitude);

	UFUNCTION(BlueprintCallable, Category="Aedir|Balance")
	void ApplyImpulseImpact(FVector WorldImpulse);

	UFUNCTION(BlueprintCallable, Category="Aedir|Balance")
	void HandleLanded(float LandingSpeed);

	// Server only. Resolves a physical hit into balance loss, bone impulse, stagger, knockdown and daze.
	void ApplyHitReaction(const FAedirImpactInfo& Impact);

	// Pure model helpers, shared by the hit reaction and by tests.
	static float ComputeBalanceLoss(EAedirBodyZone Zone, float EnergyJoules, float Athletism, float StaminaFraction);
	static bool ShouldStagger(float BalanceLoss);
	static float GetKnockdownEnergy(EAedirBodyZone Zone);
	static float ComputeDazeSeconds(EAedirBodyZone Zone, float EnergyJoules);
	static float ComputeStaggerSpeed(float EnergyJoules);

	// Pure centre of mass model helpers, shared by the balance update and by tests.
	// OutHull receives the convex hull in counter-clockwise order (monotone chain).
	static void ComputeConvexHull2D(const TArray<FVector2D>& Points, TArray<FVector2D>& OutHull);

	// Signed distance in cm from Point to the hull boundary: positive inside, negative outside.
	// Hulls with fewer than three points return the negative distance to the nearest point or segment.
	static float ComputeSupportMargin(const TArray<FVector2D>& Hull, const FVector2D& Point);

	// Balance drained this tick while the centre of mass projection is outside the support polygon.
	static float ComputeComBalanceLoss(float MarginCm, float DeltaSeconds);

	UFUNCTION(BlueprintPure, Category="Aedir|Balance")
	float GetBalance() const;
	// An arm left to itself (nothing held, no fight stance, reach, grip, press on a wound or punch) counts as free for
	// aedir.BodySoftness: so over ArmFreeInSeconds, and no more within ArmFreeOutSeconds of anything asked of it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Softness", meta=(ClampMin="0.01", Units="s"))
	float ArmFreeInSeconds = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Softness", meta=(ClampMin="0.01", Units="s"))
	float ArmFreeOutSeconds = 0.03f;

	// How far the weight is inside the edge of the feet, in cm; less than 0 past it.
	float GetComEdgeCm() const { return ComEdgeCm; }

	// A leg is gone: this body does not get up again.
	void SetLegLost() { bLegLost = true; }
	// Cut-off limbs are whole again: the body stands on its legs again and has the limbs' bodies and muscles back.
	void RegrowLimbs() { bLegLost = false; if (BodyMesh) { ReshapeBodyPhysics(); } }
	// A leg's bone broke under the body: it goes down now, and gets up again in its time.
	void BuckleLeg() { if (IsAuthoritative() && !bIsRagdoll) { EnterRagdoll(MinRagdollSeconds); } }

	// A head thrown round past where a neck turns is set back on it.
	void KeepHeadOnNeck(float DeltaTime);
	float HeadTwistedSeconds = 0.f;

	UFUNCTION(BlueprintPure, Category="Aedir|Balance")
	bool IsRagdoll() const;

	UFUNCTION(BlueprintPure, Category="Aedir|Balance")
	bool IsStaggering() const;

	// While a body that was down gets back on its feet: how much of the way it still has to come, 1 just off the ground.
	UFUNCTION(BlueprintPure, Category="Aedir|Balance")
	float GetGetUpShare() const;

	UFUNCTION(BlueprintPure, Category="Aedir|Balance")
	bool IsGettingUp() const { return GetUpLeft > 0.f; }

	// How far through getting up the body is, 0 just off the ground to 1 standing.
	UFUNCTION(BlueprintPure, Category="Aedir|Balance")
	float GetGetUpProgress() const { return GetUpTotal > 0.f ? 1.f - GetUpLeft / GetUpTotal : 1.f; }

	UFUNCTION(BlueprintPure, Category="Aedir|Balance")
	EAedirGetUpStyle GetGetUpStyle() const { return GetUpStyle; }

	// Down and able to get up again, and how it lies, which says what it takes.
	UFUNCTION(BlueprintPure, Category="Aedir|Balance")
	bool IsReadyToGetUp() const { return bIsRagdoll && bReadyToGetUp; }

	UFUNCTION(BlueprintPure, Category="Aedir|Balance")
	EAedirGetUpStyle GetLyingStyle() const { return LyingStyle; }

	// The player's movement keys while down: forward (W) gets a body up off its back, back (S) one lying face down.
	// The keys held while down or getting up, as a way across the ground (zero for none in particular): down, they start
	// getting up; on the way up they keep the body lifting, towards that way.
	void RequestGetUp(const FVector& KeyWay);

	// Height of the hips above the ground when standing.
	float GetPelvisStandHeight() const;

	// Where the hips lay when getting up started, as the pose puts hips: moved from standing in the frame of the body, and turned.
	bool GetGetUpStartHips(FVector& OutOffset, FQuat& OutTurn) const;

	UFUNCTION(BlueprintPure, Category="Aedir|Balance")
	bool IsDazed() const;

	UFUNCTION(BlueprintPure, Category="Aedir|Balance")
	float GetDazeSeconds() const;

	// 0 when not dazed, 1 at the full daze duration.
	UFUNCTION(BlueprintPure, Category="Aedir|Balance")
	float GetDazeFactor() const;

	UFUNCTION(BlueprintPure, Category="Aedir|Balance")
	FRotator GetPelvisLean() const;

	// How far the trunk is bent by the blows it took, in degrees: back (pitch), aside (roll) and turned (yaw).
	FRotator GetHitSway() const { return FRotator(HitSway.X + SoftSway.X, HitSway.Z + SoftSway.Z, HitSway.Y + SoftSway.Y); }
	// How worn down the body is, for its balance: 0 above LowHealthFrom of its health, 1 at none left.
	float GetHurtShare() const;
	// How out of breath the body is, for its balance and strength: 0 above TiredFrom of its stamina, 1 at none left.
	float GetTiredShare() const;

	// A blow bends the trunk the way it drove, at the place it struck, and the trunk springs back: how fast it springs, in
	// Hz, and how much the spring is damped (1 for no overshoot).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit")
	float HitSwayHz = 1.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit")
	float HitSwayDampingRatio = 0.75f;

	// How fast a blow sets the trunk bending, in degrees a second for each unit of the blow's push (kg cm/s, scaled).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit")
	float HitSwayDegreesPerSecondPerPush = 0.8f;

	// A blow off the middle turns the trunk too: degrees a second for each unit of push and cm off the middle.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit")
	float HitSwayTwistPerPushCm = 0.02f;

	// The furthest the trunk is bent by blows, in degrees.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit")
	float HitSwayMaxDegrees = 28.f;

	// A blow to the head or the neck, and the pushes on the chest sent with it, sway the trunk in the pose only this share as
	// much as the same push on the trunk would: the head is light and snaps on its neck (HeadSway); the whole trunk swayed
	// by all of it as well flung the arms about.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|HitReaction", meta=(ClampMin="0", ClampMax="1"))
	float HeadBlowTrunkSwayShare = 0.3f;

	// An arm caught against its own joints for a while has its muscles pull it home harder this long, rather than being put
	// back on its pose at once.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float ArmFreeSeconds = 0.5f;

	// Elbows and knees only fold one way. Which way is taken from the skeleton and, for an arm, from the pose (always folded
	// the right way) in the upper arm's and the thigh's own frame; a physical forearm or shin bent more than
	// JointGuardBackDegrees the other way, or a shin turned more than JointGuardSideDegrees off to the side, is past its range. It is turned back at
	// JointGuardReturnDegPerDegree a second for each degree past it (at most JointGuardMaxReturnDeg a second), and an arm's
	// muscles pull JointGuard boost harder (the arm-free boost) for JointGuardBoostSeconds after.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|JointGuard", meta=(ClampMin="0", ClampMax="60", Units="Degrees"))
	float JointGuardBackDegrees = 8.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|JointGuard", meta=(ClampMin="10", ClampMax="90", Units="Degrees"))
	float JointGuardSideDegrees = 40.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|JointGuard", meta=(ClampMin="0"))
	float JointGuardReturnDegPerDegree = 12.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|JointGuard", meta=(ClampMin="0", Units="Degrees"))
	float JointGuardMaxReturnDeg = 720.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|JointGuard", meta=(ClampMin="0", Units="s"))
	float JointGuardBoostSeconds = 0.4f;

	// The pose must fold a joint at least this far for the way it folds to be learned from it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|JointGuard", meta=(ClampMin="2", ClampMax="90", Units="Degrees"))
	float JointGuardLearnFromDegrees = 20.f;

	// How far round the hand and the forearm's middle (cm) something counts as having stopped the arm, so the arm is not
	// taken to be caught against its own joints and goes on pushing it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float ArmAgainstReachCm = 8.f;

	// A blade held in the hand stopped against something (a tree, another blade) holds the arm off as surely: anything this
	// near its length (cm), from this share of the way out from the grip, counts.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance")
	float HeldAgainstReachCm = 4.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance", meta=(ClampMin="0", ClampMax="1"))
	float HeldAgainstFromShare = 0.15f;

	// An arm far off its pose is caught against its joints only while it does not come on towards the pose: a hand going
	// after a fast pose at this speed or more (cm/s) towards it is only behind it, not caught.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance", meta=(ClampMin="0"))
	float ArmTrapFollowCmPerSecond = 40.f;

	// Just let into its physics, a body's arms are still finding their pose: none is caught for this long (s).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance", meta=(ClampMin="0", Units="s"))
	float ArmTrapSpawnSeconds = 1.f;

	// A blow does not push all at once: HitPushNowShare of it lands at once and the rest keeps pushing over
	// HitPushSpreadSeconds after it, falling off, so the body is seen carried on by it. The whole push is HitPushScale of
	// what the blow's weight and speed give.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit")
	float HitPushScale = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit")
	float HitPushNowShare = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit")
	float HitPushSpreadSeconds = 0.2f;

	// A blow to the head knocks the head on its neck as a weight on a spring: it is left behind the way the blow drove it
	// and comes back. How fast it springs (Hz), how damped, degrees a second for each unit of push, at most so far.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit")
	float HeadSwayHz = 3.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit")
	float HeadSwayDampingRatio = 0.55f;

	// The neck resisting (aedir.NeckFirm): the head takes this many times the push of any other part, its muscles keep at
	// least NeckFirmLeast of their hold through a blow, and its sway comes back damped by NeckFirmDampingRatio, no further
	// than NeckFirmMostDegrees.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit", meta=(ClampMin="0"))
	float NeckFirmHeadShare = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit", meta=(ClampMin="0", ClampMax="1"))
	float NeckFirmLeast = 0.45f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit", meta=(ClampMin="0.1"))
	float NeckFirmDampingRatio = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit", meta=(ClampMin="5", Units="deg"))
	float NeckFirmMostDegrees = 50.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit")
	float HeadSwayDegreesPerSecondPerPush = 2.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Balance|Hit")
	float HeadSwayMaxDegrees = 35.f;

	// How far the head is knocked on its neck by the blows it took: back (pitch), aside (roll) and turned (yaw).
	FRotator GetHeadSway() const { return FRotator(HeadSway.X, HeadSway.Z, HeadSway.Y); }

	// A blow that landed on this body: the bone, where on it (in the bone's frame), when (world seconds) and how hard it
	// pushed.
	struct FAedirBlowLanded
	{
		FName Bone;
		FVector Local = FVector::ZeroVector;
		FVector World = FVector::ZeroVector;
		double Time = -1000.0;
		float Push = 0.f;
	};
	// The last few blows, the oldest first: two landing at once on two places are two blows.
	const TArray<FAedirBlowLanded, TInlineAllocator<4>>& GetRecentBlows() const { return RecentBlows; }

	// Mass-weighted centre of mass of the body, sampled every 0.1 s. Zero until the first sample.
	UFUNCTION(BlueprintPure, Category="Aedir|Balance")
	FVector GetCenterOfMassWorld() const;

	// Signed support margin in cm, positive while the centre of mass projection is inside the support polygon.
	// Zero while airborne or ragdolled.
	UFUNCTION(BlueprintPure, Category="Aedir|Balance")
	float GetSupportMargin() const;

	UFUNCTION(BlueprintPure, Category="Aedir|Balance")
	bool IsCenterOfMassOutsideSupport() const;

	// True while the support margin is below -2 cm and the creature is not ragdolled. OutDirectionWorld is the horizontal
	// unit direction from the support centroid towards the centre of mass, OutUrgency is clamp(-margin / 12, 0, 1).
	bool GetRecoveryStepRequest(FVector& OutDirectionWorld, float& OutUrgency) const;

	// Protective arm reflex. OutAlpha is the smoothed blend in [0, 1], OutGroundTargetWorld the ground point ahead of the fall.
	// Returns false when the reflex is not active.
	bool GetProtectiveReflex(float& OutAlpha, FVector& OutGroundTargetWorld) const;

private:
	bool IsAuthoritative() const;
	UAedirStatsComponent* FindStats() const;

	// Whether a dying body has already let go of what it held.
	bool bDroppedOnDeath = false;
	bool bDroppedSenseless = false;
	// The mortal wound: which, the stage, how long in it, the hold share eased to it, the side it is on (-1 left, 1 right),
	// whether the player's walking keys are held off, and whether the hands let go of what they held and it gave up.
	int32 MortalWoundId = INDEX_NONE;
	int32 MortalStage = 0;
	float MortalStageFor = 0.f;
	float MortalHoldShare = 1.f;
	// How far the hold has eased out going down (0 to 1, even in time) and how long it has been all out.
	float MortalSag = 0.f;
	float MortalSagFullFor = 0.f;
	// How free each arm is now (see ArmFreeInSeconds).
	float ArmFreeNow[2] = { 0.f, 0.f };
	// How far the left arm, the right arm and the legs rest on the ground now, and when that was last logged.
	float DownRestNow[3] = { 0.f, 0.f, 0.f };
	// How far the limbs are stretched out, and whether this body lay down on purpose rather than fell.
	float DownStretchNow = 0.f;
	bool bLaidItselfDown = false;
	// What the legs are made of while they slide, and whether they are now.
	UPROPERTY(Transient)
	TObjectPtr<class UPhysicalMaterial> SlidingLegMaterial;
	bool bLegsSlide = false;
	void SetLegsSlide(bool bSlide);
	// Nothing is asked of this arm: no fight, no hurt place held, no reach, nothing in the hand.
	bool IsArmFree(int32 Side) const;
	double NextDownRestLogTime = 0.0;
	float MortalSide = 1.f;
	bool bMortalInputOff = false;
	// The controller whose move input was shut off on the knees (the ignore is a count on that controller): the same one is
	// given it back, even if another has taken the body since or the body leaves play.
	TWeakObjectPtr<AController> MortalInputController;
	bool bMortalLetGo = false;
	bool bMortalCrouchOff = false;
	bool bMortalCouldCrouch = true;
	double NextMortalLogTime = 0.0;
	void UpdateMortalWound(float DeltaTime);
	void SetMortalInputOff(bool bOff);
	void SetMortalCrouchOff(bool bOff);
	void SetBalance(float NewBalance);
	void AddLeanDirection(const FVector& WorldDirection, float Magnitude);
public:
	// A step taken to catch the body has landed.
	void OnRecoveryStepTaken();
private:
	// Whether the body stands still enough for its feet on the ground to be held by the pose.
	bool bStandingForPlant = true;

	// Hands the body control what the body is down: dead, senseless or awake, and how much muscle it keeps.
	void UpdateDownMuscles(float DeltaTime);
	// Staggering or falling, the elbows' and wrists' turn against the arm above them is damped (ElbowFallDampingPerSecond).
	void DampElbows(float DeltaTime);
	// Logs the neck and the head against the chest, and the face's head against the body's (aedir.HeadLog).
	void LogHeadOnNeck() const;
	// Each elbow kept inside a person's range of bend (bElbowStop), and the arms' turns past a person's logged (aedir.ArmAngleLog).
	void StopElbows(float DeltaTime);
	// Each arm's elbow fold axis in its upper arm's frame, and the chest's front in its own, read once from the rest pose.
	bool ReadArmFrames();
	bool bArmFramesRead = false;
	FVector ElbowFoldInUpperArm[2] = { FVector::ZeroVector, FVector::ZeroVector };
	FVector ChestFrontInChest = FVector::ZeroVector;
	int32 ArmBadFrames = 0;
	float StaggerTiltWeight = 0.f;
	// The shake log (aedir.ShakeLog): each hand's and foot's motion through a stagger or fall, its slow part taken off.
	void LogShake(float DeltaTime);
	FVector ShakeSlow[4];
	FVector ShakeSpinSlow[4];
	FVector ShakeLastVelocity[4];
	FVector ShakeLastAccel[4];
	double ShakeSum[4][3] = {};
	int32 ShakeFrames = 0;
	float ShakeEpisodeSeconds = 0.f;
	// The standing hips' shake (aedir.PelvisJitterLog): their motion above the shake log's cut, over windows of a few seconds.
	FVector JitterSlow = FVector::ZeroVector;
	FVector JitterSpinSlow = FVector::ZeroVector;
	double JitterSum[2] = {};
	int32 JitterFrames = 0;
	float JitterSeconds = 0.f;
	int32 ArmCheckedFrames = 0;
	float ShakenShare = 0.f;
	float GetWakeStrength() const { return FMath::Square(FMath::Clamp(WakeShare, 0.f, 1.f)); }
	// How much of the muscle it keeps lying awake the body has while it falls and lands (FallLooseShare), 1 once it has lain
	// a while, is hauling itself up, or stands.
	float GetFallLoose() const;
	float WakeShare = 1.f;
	float JointsWake = 1.f;
	// Coming up the last of the way: where each foot stands, and the step it takes there.
	// Holds and steps the feet on the last of the way up; whether both are found.
	bool UpdateHoistFeet(float Share, const FVector& Hips, const FVector& Right, double GroundZ, float Size, float Strength, float DeltaTime);
	bool bHoistFeetSet = false;
	// Where the body is to stand once its feet are found, and whether it stands up off a foot put forward.
	FVector HoistStandAt = FVector::ZeroVector;
	bool bHoistStandKnown = false;
	bool bHoistFootStepping[2] = { false, false };
	FVector HoistFootSpot[2] = { FVector::ZeroVector, FVector::ZeroVector };
	FVector HoistFootFrom[2] = { FVector::ZeroVector, FVector::ZeroVector };
	float HoistFootElapsed[2] = { 0.f, 0.f };
	FQuat HoistFootRest[2] = { FQuat::Identity, FQuat::Identity };
	float HoistAnkleCm = 9.f;
	// A foot whose toes are this near the ground stands on them.
	static constexpr float HoistToesDownCm = 3.f;
	float HoistBallCm = 3.f;
	// For aedir.GetUpWatch: how long and how high both feet were off the ground coming up the last of the way and after.
	void WatchRisingFeet(float DeltaTime);
	float FeetWatchLeft = 0.f;
	float FeetWatchSeconds[2] = { 0.f, 0.f };
	float FeetWatchAir[2] = { 0.f, 0.f };
	float FeetWatchMost[2] = { 0.f, 0.f };

	void DecayLeanDirection(float Amount);
	void UpdateFallState();
	void UpdateServerState(float DeltaTime);
	void ApplyCenterOfMassLoss(float DeltaTime);
	void EnterRagdoll(float MinimumSeconds);
	void UpdatePelvisLean(float DeltaTime);
	void UpdateStumbleWalk(float DeltaTime);
	// The capsule drawn after the trunk where the trunk runs ahead of it (bCapsuleFollowsBody).
	void UpdateCapsuleFollow(float DeltaTime);
	bool bStumbling = false;
	double StumbleBlowTime = -100.0;
	FVector RecoveryWatchFrom = FVector::ZeroVector;
	FVector FallStruckFrom = FVector::ZeroVector;
	bool bFallStruck = false;
	float HitRecoveryScale = 1.f;
	float BlowSoftness = 0.f;
	float HipWalkShare = 0.f;
	double BlowSoftUntil = -100.0;
	// The struck part's own slack: the trunk, the head, the left arm and the right arm.
	float PartSoftness[4] = { 0.f, 0.f, 0.f, 0.f };
	double PartSoftUntil[4] = { -100.0, -100.0, -100.0, -100.0 };
	double NextSlackLogTime = 0.0;
	double RecoveryWatchSince = -1.0;
	float RecoveryWatchLowest = 1.f;
	TMap<FName, double> LastPartImpactTime;
	TArray<TPair<FVector, FVector>> HeldBodyMotion;
	void HurtPartOnImpact(FName Bone, const FVector& NormalImpulse, const FHitResult& Hit, bool bFromApproach = false);
	void RunIntoWall(const FVector& OwnerVelocity, const FHitResult& Hit, class UAedirStatsComponent* StatsComponent, float Athletism);
	// Lying loose, each part is watched for being stopped short against the ground or something fixed.
	void WatchPartImpacts();
	TArray<FVector> LastPartVelocity;

	// Until when (world seconds) the body, just put somewhere at once, hurts nothing it meets.
	double PartImpactQuietUntil = 0.0;

	// What each hand held the frame before, for the speed of its swing: a thing just put in the hand is no swing.
	TWeakObjectPtr<const AActor> SwingHeldLast[2];

	// The two-handed grip the frame before, and how long the swing's speed is still not read after either hand's thing
	// or the grip changed (s).
	float SwingGripLast = 0.f;
	float SwingReadGraceLeft = 0.f;
	double NextStumbleLogTime = 0.0;
	double NextHipsLogTime = 0.0;
	void UpdateHitSway(float DeltaTime);
	// Back, aside and turned, in degrees, and how fast each is changing.
	FVector HitSway = FVector::ZeroVector;
	FVector HitSwayVelocity = FVector::ZeroVector;
	FVector HeadSway = FVector::ZeroVector;
	FVector HeadSwayVelocity = FVector::ZeroVector;
	// What is left of blows still pushing.
	struct FPendingPush
	{
		FName Bone;
		FVector Impulse;
		FVector Location;
		float Left = 0.f;
		float SwayShare = 1.f;
	};
	TArray<FPendingPush> PendingPushes;
	TArray<FAedirBlowLanded, TInlineAllocator<4>> RecentBlows;
	// For aedir.PainLeanLog: each blow followed for PainLeanWatchSeconds, how far the chest, the upper chest and the head
	// went along the blow's way (+, away from the striker) and against it, from where they were against the hips at the blow.
	struct FBlowTiltWatch
	{
		FName Bone;
		float Push = 0.f;
		FVector Way = FVector::ZeroVector;
		FVector Side = FVector::ZeroVector;
		FVector Start[3];
		float Most[3] = { 0.f, 0.f, 0.f };
		float Least[3] = { 0.f, 0.f, 0.f };
		float MostSide[3] = { 0.f, 0.f, 0.f };
		float Age = 0.f;
	};
	TArray<FBlowTiltWatch, TInlineAllocator<4>> BlowTiltWatches;
	void UpdateBlowTiltWatches(float DeltaTime);
	// One part of a blow's push landing: on the physical body, the trunk's and head's sway and the hips.
	// SwayShare: how much of the push sways the trunk in the pose (a blow to the head sways it less than its push).
	void LandPush(FName Bone, const FVector& Impulse, const FVector& Location, float SwayShare = 1.f);
	void UpdatePendingPushes(float DeltaTime);
	void DrivePelvis();
	void SetRagdollPresentation(bool bRagdoll);
	void ApplyRagdollPhysics(bool bRagdoll);
	void ApplyBodyContacts(bool bRagdoll);
	void ApplyLegPhysics(bool bRagdoll);
	void UpdateGetUp(float DeltaTime);
	void StartHoist();
	void UpdateHoist(float DeltaTime);
	void UpdateFaint(float DeltaTime);
	void StopHoist(const TCHAR* Why);
	void LookWhileDown();
	void WidenKnees();
	// The knee joints' own twist range either way, as the physics asset has it, once read.
	float KneeAssetTwistHalf = 0.f;
	// Whether the keys asking the body up are held now (a body nobody plays always holds them), towards its feet.
	bool IsGetUpKeyHeld() const;
	const TArray<FAedirGetUpStage>& HoistStages() const;
	FAedirGetUpStage SampleHoistStage(float Progress) const;
	bool bHoisting = false;
	// How far along the steps of getting up the body is: 0 lying, 1 at the first step, and on.
	float HoistProgress = 0.f;
	// Getting up with one hand kept up: the furthest step reached, and how long it has got no further.
	float HoistOneHandBest = 0.f;
	float HoistOneHandStallFor = 0.f;
	// Got no further with one hand up: both are down for the rest of this getting up.
	bool bHoistBothHandsDown = false;
	// The way the head lay from the hips when the body started getting up, flat.
	FVector HoistHeadward = FVector::ForwardVector;
	float HoistGroundZ = 0.f;
	float HoistTrailLogged = 0.f;
	// The belly's way in the hips', the belly's and the chest's own frames.
	FVector HoistBellyLocal[3] = { FVector::ZeroVector, FVector::ZeroVector, FVector::ZeroVector };
	// The tries that failed in the fall that began at HoistFailsFall, and when the next may start.
	int32 HoistFails = 0;
	double HoistFailsFall = -1.0;
	double HoistRetryAt = 0.0;
	// When the body of this fall was first able to get up, for the log.
	double HoistAbleSince = 0.0;
	// The most the hips turned about the upright (deg/s), how far in all (deg), the fastest the head went and the hips'
	// belly side has rolled off where it is wanted, over this try: for the log.
	float HoistYawMost = 0.f;
	float HoistYawTurned = 0.f;
	float HoistHeadMost = 0.f;
	float HoistRollOff = 0.f;
	float GetHoistCareful() const { return FMath::Clamp(static_cast<float>(HoistFails) / static_cast<float>(FMath::Max(HoistCarefulAfterFails, 1)), 0.f, 1.f); }
	float HoistStepWaited = 0.f;
	bool bHoistFinished = false;
	float HoistDrive = 0.f;
	// How far, 0 to 1, the muscles have tightened from lying awake to getting up (HoistTenseSeconds).
	float HoistTense = 0.f;
	// How long the legs stay slack yet after a blow knocked the body down (KnockLegSlackSeconds).
	float KnockLegSlackLeft = 0.f;
	// Fainting onto its seat: how long the hold has left, how long it has gone on, and where the ground is under it.
	float FaintLeft = 0.f;
	float FaintFor = 0.f;
	float FaintGroundZ = 0.f;
	bool bFaintSeated = false;
	// Gone out on its feet: whether it bled out (the legs first) or was knocked out (all at once, slowly), and how long ago.
	bool bFaintBloodless = false;
	float FaintToneFor = -1.f;
	// The tone and the let-go time of the faint going on (from a folded pose less and sooner).
	float FaintToneNow = 0.7f;
	float FaintSlackSecondsNow = 1.f;
	float HoistDoneFor = 0.f;
	float HoistRestFor = 0.f;
	float HoistHeldSeconds = 0.f;
	int32 HoistHand = -1;
	int32 HoistFreeHand = -1;
	// The hand kept on a wound getting up, and how long it has been off it.
	int32 HoistPressHand = -1;
	// The last blow and those of the ten seconds before it, for the line of a fall's cause.
	FName FallBlowBone = NAME_None;
	float FallBlowJoules = 0.f;
	float FallBlowHoldBefore = 1.f;
	int32 FallBlowCount = 0;
	float FallBlowSumJoules = 0.f;
	float HoistPressLostFor = 0.f;
	int32 PickHoistPressHand() const;
	// The leg of a kick goes through other bodies: what it strikes is moved by the blow alone, not by the force that drives
	// the leg, which threw bodies about.
	void UpdateKickLegContacts();
	int32 KickThroughLeg = -1;
	FVector ChestFaceLocal = FVector::ZeroVector;
	float SpawnPosedLeft = 0.f;
	float SpawnAge = 0.f;
	int32 HoistLeadSide = 0;
	// The way the keys were held to get up, against which the keys lean the body back, and how far it leans off its step.
	FVector HoistNeutralKey = FVector::ZeroVector;
	float HoistLeanLogged = 0.f;
	float HoistLastStepFor = 0.f;
	float HoistStallFrom = 0.f;
	float HoistStallFor = 0.f;
	FVector HoistSelfLean = FVector::ZeroVector;
	FVector HoistLeanSmoothed = FVector::ZeroVector;
	// How the body lay when it started getting up.
	EAedirGetUpStyle HoistStyle = EAedirGetUpStyle::None;
	FVector HoistFaceLocal = FVector(0.f, 1.f, 0.f);
	FVector HoistPalmLocal[2] = { FVector(-1.f, 0.f, 0.f), FVector(1.f, 0.f, 0.f) };
	float HoistPalmDownLogged = 0.f;
	float ChestAboveHips = 40.f;
	float HoistSeconds = 0.f;
	float HoistHighest = 0.f;
	float HoistSettleLeft = 0.f;
	// The pose's hands about its chest a frame ago, and how hard each arm is driven by a weapon swing now.
	FVector SwingHandLast[2] = { FVector::ZeroVector, FVector::ZeroVector };
	bool bSwingHandKnown = false;
	float SwingArmDrive[2] = { 0.f, 0.f };
	double HeldUpUntil = 0.0;
	float BodyThroughLeft = 0.f;
	void SetBodyThrough(bool bThrough);
	// The sound, the spring back and the harm of a part driven into something fixed, and the part behind it.
	float KnockPart(FName Bone, FName BehindBone, float Speed, float BounceShare, float BounceMax, const FHitResult& Hit, EAedirSfx Sound = EAedirSfx::PunchForearm, float SoundTake = -1.f,
		const FVector* MarkAt = nullptr, float DamageShare = 1.f, float WoundShare = 1.f);
	void WatchKnock(float DeltaTime);
	FName KnockWatchBone;
	FVector KnockWatchFrom = FVector::ZeroVector;
	FVector KnockWatchAway = FVector::ZeroVector;
	float KnockWatchLeft = 0.f;
	float KnockWatchMost = 0.f;
	bool bFootPlanted[2] = { false, false };
	// How far a body just hauled up has found its feet, 1 standing as usual.
	float GetFoundFeetShare() const;
	FVector HoistAnchor = FVector::ZeroVector;
	// Dev:for a moment after going down, how high the hips rise and how fast the parts move ([Fall] in the log).
	void WatchFall(float DeltaTime);
	void SettleRagdollEntry(float DeltaTime);
	void LiftLegsOutOfGround();
	// The ground a body gets up on, under anything loose, any body and anything held or worn.
	bool TraceStandingGround(const FVector& Start, const FVector& End, FVector& OutHitPoint, bool bLog = true) const;
	// Loose things a body stood up in the middle of, passed through until it is off them.
	void IgnoreLooseThingsAtFeet();
	void ForgetThingsSteppedOff();
	TArray<TWeakObjectPtr<AActor>> SteppedOffThings;
	void CapRagdollEntrySpeeds();
	float RagdollSettleLeft = 0.f;
	float RagdollRiseLimit = 0.f;
	FVector RagdollCarried = FVector::ZeroVector;
	float FallWatchLeft = 0.f;
	float FallStartZ = 0.f;
	float FallMaxRise = 0.f;
	float FallMaxUpSpeed = 0.f;
	float FallMaxSpeed = 0.f;
	float FallEntrySpeed = 0.f;
	FName FallFastestBone;
	float FallFastestAt = 0.f;
	// Pulls the physical hips towards where the pose and the capsule want them, as hard as the body is strong.
	void HoldPelvis(float DeltaTime);
	// The body on physics control: whether it is used, and its update every frame while standing.
	bool UsesBodyControl() const;
	void UpdateBodyControl(float DeltaTime);
	UPROPERTY(Transient)
	TObjectPtr<class UAedirBodyControlComponent> BodyControl;

	// The capsule size the hips were last tied to.
	float BoundCapsuleHalfHeight = -1.f;

	// Time left for a body just carried over to arrive before it is judged again.
	float BodyTeleportGrace = 0.f;

	// How the mesh sat on the capsule when the body went down, to put it back exactly so when it gets up.
	FTransform MeshRelativeAtFall = FTransform::Identity;
	// Physical hips: the joint to the capsule, made once, and its pull set every frame.
	bool UsesPhysicalHips() const;
	void SetupHipJoint();
	void DriveHipJoint(const FVector& TargetLocation, const FQuat& TargetRotation, float Strength, float DeltaTime);
	FTransform HipJointFrame = FTransform::Identity;
	bool bHipJointActive = false;
	UPROPERTY(Transient)
	TObjectPtr<class UPhysicsConstraintComponent> HipJoint;
	void PushHips(const FVector& Impulse);
	bool bHipsInitialized = false;
	FVector HipsLocation = FVector::ZeroVector;
	FVector HipsVelocity = FVector::ZeroVector;
	float BodyMassKg = 70.f;
	void BumpInto(class AAedirCreature* Other, const FHitResult& Hit);
	float GetUpLeft = 0.f;
	float GetUpTotal = 0.f;
	FVector GetUpKeyWay = FVector::ZeroVector;
	FVector2D GetUpLean = FVector2D::ZeroVector;
	float GetUpLift = 1.f;
	float GetUpHipTrailMost = 0.f;
	float GetUpWaitedSeconds = 0.f;
	float GetUpHipTrailSum = 0.f;
	float GetUpRiseSeconds = 0.f;
	// Where the hips lay when getting up started.
	FTransform GetUpStartPelvis = FTransform::Identity;
	EAedirGetUpStyle ReadLyingStyle() const;
	// Puts a body that went through the ground back on top of it.
	void UpdateUnderWorld(float DeltaTime);
	// Shoves along somebody standing that this body walks into.
	void UpdateBodyPush(float DeltaTime);
	float UnderWorldCheckIn = 0.f;
	// The way the belly faces in the world.
	FVector ReadBellyWay() const;
	// Rolls a body giving up on the ground over onto its back; true while it still rolls.
	bool UpdateSurrenderRoll(float DeltaTime);
	float SurrenderRollSeconds = 0.f;
	UFUNCTION(Server, Unreliable)
	void ServerRequestGetUp(FVector KeyWay);

	double GetUpRequestTime = -100.0;
	double LastGetUpRequestSent = -100.0;
	UPROPERTY(Replicated)
	EAedirGetUpStyle GetUpStyle = EAedirGetUpStyle::None;
	UPROPERTY(Replicated)
	EAedirGetUpStyle LyingStyle = EAedirGetUpStyle::None;
	UPROPERTY(Replicated)
	bool bReadyToGetUp = false;
	// How the body was moving the frame before, since by the time a hit is reported the movement has already stopped it.
	FVector LastVelocity = FVector::ZeroVector;
	// When this body last ran into another, so one shove is not counted on every frame of the contact.
	double LastBumpTime = -100.0;
	bool bLegLost = false;
	void ReshapeBodyPhysics();
	void PutMeshOnCapsule();
	float PhysicsShapeScale = 0.f;
	// The joints of the physics asset were laid for another skeleton, each a few centimetres short of where the bone it
	// holds begins, and drew every limb and the trunk shorter once the physics held the body: each joint is put back on
	// the child bone's own origin, as the skeleton has it.
	void FitJointsToSkeleton();
	void ApplyJointLimits(bool bRagdoll, bool bArmsOnly = false);
	// Lying awake, the arms' joints have the room they have standing.
	bool bDownArmsAwake = false;
	TArray<FConstraintProfileProperties> LooseJointLimits;
	FString AppliedFreeJoint;
	FVector AppliedArmTuning = FVector::ZeroVector;
	FTransform MeshRestRelative = FTransform::Identity;
	const FAedirBoneMotor& GetBoneMotor(FName BoneName) const;
	void ProcessHit(AActor* OtherActor, UPrimitiveComponent* OtherComponent, const FHitResult& Hit);
	void SetupMotors();
	void UpdateMotors(float DeltaTime, bool bForce);
	void UpdateArmTraps(float DeltaTime);
	void UpdateJointGuard(float DeltaTime);
	// For the two elbows and the two knees: the way each folds, in its upper bone's frame, and whether it is known yet.
	FVector JointFoldWay[4] = { FVector::ZeroVector, FVector::ZeroVector, FVector::ZeroVector, FVector::ZeroVector };
	float JointGuardLogTime = 0.f;
	void LimitArmSpin();
	void UpdatePosedArms();
	float ArmTrapSeconds[2] = { 0.f, 0.f };
	float ArmTrapCooldown[2] = { 0.f, 0.f };
	// An arm let go of what caught it: how long it still pulls harder to its pose, and whether it passes through things
	// meanwhile (only an arm let through on purpose, as one closing on a body to grab it; one caught never does).
	float ArmFreeLeft[2] = { 0.f, 0.f };
	bool bArmFreeThrough[2] = { false, false };
	void SetArmFree(int32 Side, bool bFree, bool bThrough = false);
public:
	// Whether something other than the body itself and what it holds is against this arm's forearm or hand.
	bool IsArmAgainstSomething(int32 Side) const;
private:
	void UpdateArmFree(float DeltaTime);
	void UpdateLegBlend(float DeltaTime);
	float ArmPhysicsBlend = 1.f;
	float LegPhysicsBlend = 0.f;
	void ApplyMotorGroup(int32 GroupIndex, float Strength);
	// Read every frame, so a short catch of the weight past the feet is seen alike at any frame rate; bCadence marks the
	// reads a tenth of a second apart, that count down the distrust after a teleport.
	void SampleCenterOfMass(float SinceLast, bool bCadence);
	void AddFootSupportPoints(FName FootBone, FName BallBone, TArray<FVector2D>& OutPoints) const;
	// On its knees, the ground each knee stands on.
	void AddKneeSupportPoints(TArray<FVector2D>& OutPoints) const;
	void SampleProtectiveReflex();
	void SmoothProtectiveReflex(float DeltaTime);
	FVector GetFallVelocity();
	bool TraceGround(const FVector& Start, const FVector& End, FVector& OutHitPoint) const;

	UFUNCTION()
	void OnRep_Ragdoll();

	UFUNCTION(NetMulticast, Unreliable)
	void MulticastBoneImpulse(FName Bone, FVector Impulse, FVector Location);

	UFUNCTION(NetMulticast, Unreliable)
	void MulticastBlowCarry(FName Bone, FVector Velocity);

	// The whole body giving under a blow (aedir.HitSoftness): where it landed, which way it went, how hard, back in how long.
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastSoftBlow(FName Bone, FVector Way, FVector Location, float Joules, float Recover);

	UFUNCTION(NetMulticast, Unreliable)
	void MulticastTopple(FVector TopVelocity);
	void ApplyTopple(const FVector& TopVelocity);
	FVector PendingTopple = FVector::ZeroVector;
	int32 PendingToppleFrames = 0;
	float PendingToppleLeft = 0.f;
	// Time not yet worked out in balance steps.
	float BalanceStepCarry = 0.f;
	void StepBalance(float DeltaTime);

	UFUNCTION()
	void OnCapsuleHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComponent, FVector NormalImpulse, const FHitResult& Hit);

	UFUNCTION()
	void OnMeshHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComponent, FVector NormalImpulse, const FHitResult& Hit);

	UPROPERTY(Transient)
	TObjectPtr<ACharacter> CharacterOwner;

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> BodyMesh;

	UPROPERTY(Transient)
	TObjectPtr<UCapsuleComponent> BodyCapsule;

	// Physical motors: every simulated limb body is driven towards the procedural pose; the strength scales with stamina, injury and daze.
	UPROPERTY(Transient)
	TObjectPtr<UPhysicalAnimationComponent> MotorComponent;

	TArray<FName> MotorGroupBones[5];
	float AppliedMotorStrength[5] = { -1.f, -1.f, -1.f, -1.f, -1.f };
	float MotorUpdateTimer = 0.f;
	// How slack the body still is from the last blow it took, from 1 just struck down to 0.
	float Flinch = 0.f;

	// Centre of mass model, refreshed every 0.1 s on every machine.
	float ComSampleTimer = 0.f;
	FVector CenterOfMassWorld = FVector::ZeroVector;
	// Horizontal unit direction from the support centroid to the centre of mass projection.
	FVector ComOffsetDirection = FVector::ZeroVector;
	float SupportMargin = 0.f;
	bool bSupportGrounded = false;
	// The weight off the middle of the feet in the body's own frame (cm), how near it is to their edge (cm, under 0 past
	// it), and whether the body stands so it can lose its balance by it.
	FVector2D ComFromFeetLocal = FVector2D::ZeroVector;
	// Where it settles as the body stands, and how far off from there it is now.
	FVector2D ComSettledLocal = FVector2D::ZeroVector;
	FVector2D ComDriftLocal = FVector2D::ZeroVector;
	bool bComSettledKnown = false;
	FVector2D LastFeetCentre = FVector2D::ZeroVector;
	double ComResettleUntil = 0.0;
	float ComEdgeCm = 100.f;
	bool bComEdgeCounts = false;
	double NextComLogTime = 0.0;

	// Protective reflex. The target is sampled every 0.1 s, the blend is smoothed every tick.
	float TargetProtectiveAlpha = 0.f;
	float ProtectiveAlpha = 0.f;
	FVector ProtectiveGroundWorld = FVector::ZeroVector;
	// Alpha at the last tick the reflex was active, used to soften the fall damage on landing.
	float LastProtectiveReflexAlpha = 0.f;

	FRotator CurrentLean = FRotator::ZeroRotator;
	// The hips' tip after the weight off the middle of the feet while staggering or falling (pitch, roll), smoothed.
	FRotator StaggerTilt = FRotator::ZeroRotator;
	bool bStaggerTilting = false;
	// All the hips' leans together with aedir.SoftTilt (degrees forward and right), and how fast they go (degrees a second).
	FVector2D SoftLean = FVector2D::ZeroVector;
	FVector2D SoftLeanSpeed = FVector2D::ZeroVector;
	float TimeBelowThreshold = 0.f;
	// Just hauled up: how far below the standing pose the hips were when handed over, how far below it the pose has them
	// now, how long since, and whether the body is held still until it stands.
	float SettleSinkStart = -1.f;
	float SettleSinkNow = 0.f;
	// The blows' give: hold still to drain, how fast it goes, over how long; the hips' sink, its speed and where it is bound;
	// the trunk's and the neck's share of their muscles; and how long felled, over how long, from which hold.
	float HoldOwed = 0.f;
	float HoldOwedSpeed = 0.f;
	float HoldDrainSeconds = 0.2f;
	float BlowSink = 0.f;
	float BlowSinkSpeed = 0.f;
	float BlowSinkWanted = 0.f;
	float GiveTrunk = 1.f;
	float GiveNeck = 1.f;
	float FelledFor = 0.f;
	float FellSeconds = 0.f;
	float FelledFromHold = 1.f;
	float SettleElapsed = 0.f;
	bool bSettleHolding = false;
	void UpdateSettle(float DeltaTime);
	// The hold that carries the hips weakening and coming back (see StandHoldWeakenPerSecondPerCmMinMax), and whether the
	// body has gone over far enough to let go into its fall.
	void UpdateStandHold(float DeltaTime);
	bool HasToppledOver() const;
	// How far the hips have really sunk under where the pose has them (cm, for a body of size 1), and how far the trunk is
	// really tipped off the pose's (degrees).
	void ReadToppledBody(float& OutSunkCm, float& OutTippedDegrees) const;
	// For aedir.BalanceLog: one line a frame of the weight against the feet, what holds the body and how it falls; how long
	// the weight has been past the edge of the feet, and the balance the weight and the recovery took and gave this frame.
	void LogBalanceFrame(float DeltaTime);
	// Dev (aedir.HoldLog, 1 the player, 2 everybody): every frame, how far the weight is past the feet, how much of the hold
	// that carries the hips is left, how far the hips give off where the pose has them, how high they are over the ground
	// and how far the trunk is tipped, standing and going down alike.
	void LogHold() const;
	void LogLag() const;
	// What a blow takes off the hold: at once, or drained (aedir.BlowGive), Force 0 to 1 against one that fells.
	void TakeHold(float Amount, float Force);
	// One even step of the hold draining, the hips sinking and the trunk and the neck going after the hold.
	void StepBlowGive(float DeltaTime);
	void LogBlowGive() const;
	// The soft give of aedir.HitSoftness: the trunk's bend (back, right, round; degrees), the hips' sink (cm) and the muscles'
	// slack (trunk, neck, left arm, right arm, left leg, right leg, all), each with its speed and where it is bound; held until
	// then, and back in so long.
	void StepSoftBlow(float DeltaTime);
	void KeepNeckInRange(float DeltaTime);
	FVector SoftSway = FVector::ZeroVector;
	FVector SoftSwaySpeed = FVector::ZeroVector;
	FVector SoftSwayWanted = FVector::ZeroVector;
	float SoftSink = 0.f;
	float SoftSinkSpeed = 0.f;
	float SoftSinkWanted = 0.f;
	float SoftSlack[7] = {};
	float SoftSlackSpeed[7] = {};
	double SoftHeldUntil = -100.0;
	double SoftBlowTime = -100.0;
	float SoftReturnSeconds = 0.3f;
	// For aedir.BlowCarryLog: how far the struck part went along with the blow, off its pose, over the next 0.4 s.
	void WatchBlowCarry();
	FName CarryBone;
	FVector CarryWay = FVector::ZeroVector;
	FVector CarryOff = FVector::ZeroVector;
	double CarrySince = -1.0;
	float CarryMost = 0.f;
	float CarryMostAt = 0.f;
	float CarrySpeed = 0.f;
	// The weight past the feet: how far beyond ToppleFreeCm (for a body of size 1) and which way in the world, sampled with
	// the centre of mass; how far the hips have tipped and sunk for it, and for how long it has been out, and far out.
	void UpdateTopple(float DeltaTime);
	float ToppleOutCm = 0.f;
	FVector ToppleWay = FVector::ZeroVector;
	// The capture point, how far past the feet it is, which way, and the hold it leaves.
	FVector CapturePointWorld = FVector::ZeroVector;
	float CaptureOutCm = 0.f;
	FVector CaptureWay = FVector::ZeroVector;
	float CaptureHoldTarget = 1.f;
	float CaptureHeldSeconds = 0.f;
	int32 CaptureFaults = 0;
	// Lying down on purpose: wanted, and how far through it.
	bool bWantsLieDown = false;
	// How long the body has been all the way down lying down without going into its physics.
	float LieDownFullSeconds = 0.f;
	float LieDownShare = 0.f;
	// How long the muscles still let the body down after it lay down.
	float LieSettleLeft = 0.f;
	// Time to the next narrowing of the joints while settling.
	float LieLimitStepLeft = 0.f;
	// Watching a body getting up for coming on.
	float GetUpWatchProgress = 0.f;
	float GetUpWatchHipsZ = 0.f;
	float GetUpWatchSeconds = 0.f;
	int32 GetUpFaults = 0;
	// How much of its hold the spring that carries the hips has left for the weight past the feet and the balance lost (1 all).
	float StandHold = 1.f;
	// Felled by a blow and going over: how long yet before it lets go whatever, and how long it stays down then.
	bool bFelled = false;
	float FelledLeft = 0.f;
	float FelledDownSeconds = 0.f;
	float ToppleOutSeconds = 0.f;
	// After a teleport or the body put back in its pose, how long yet and how many samples yet the weight is
	// not judged against the feet.
	void DistrustCenterOfMass();
	float JumpArriveLeft = 0.f;
	bool IsCenterOfMassTrusted() const;
	float ComDistrustSeconds = 0.f;
	int32 ComDistrustSamples = 0;
	// How long yet, in frames no longer than a thirtieth of a second, the body just let into its physics is not judged
	// for going over.
	float ToppleSpawnSettleLeft = 1.f;
	FVector ComActorLast = FVector::ZeroVector;
	bool bComActorSeen = false;
	float OutsideSeconds = 0.f;
	float LastComLoss = 0.f;
	float LastRecovery = 0.f;
	float SupportAreaCm2 = 0.f;

	// Where the slow drift of a standing body is, and what sets one body's drift apart from another's.
	float SwayClock = 0.f;
	float SwaySeed = 0.f;

	// Balance a blow took beyond what there was to lose. A stumbling body has to win this back before it stands again.
	float StumbleDebt = 0.f;
	double RagdollStartTime = 0.0;
	// The fall (by when it went down) whose gathering pause before getting up is already done: begun again, it goes on at once.
	double GatheredForFall = -1.0;
	float CurrentRagdollMinSeconds = 0.f;
	float LastFallSpeed = 0.f;
	float PelvisRestHeight = 0.f;
	bool bWasFalling = false;

	// The arms whose joints were last given the limp limits for being broken (1 left, 2 right).
	uint8 BrokenArmJoints = 0;
};
