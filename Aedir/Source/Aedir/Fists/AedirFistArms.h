#pragma once

#include "CoreMinimal.h"
#include "Engine/HitResult.h"
#include "Components/ActorComponent.h"
#include "Items/AedirItemTypes.h"
#include "AedirFistArms.generated.h"

// Bare-handed fighting, built again from the start one step at a time. Only an arm whose button is held works: the left
// button raises the right arm, the right button the left. Held, the fists come together before the chin with the elbows a
// little apart (the guard). The mouse across takes the fists round the body on an arc about the chest, back to the side
// of the arm it is drawn towards; up and down it raises and lowers the guard, the waist bending with it. Drawn fast in
// towards the middle the arc reaches out from the body, a punch; slowed or stopped, it comes back in to the guard.
// A knife or a one-handed sword in a hand is swung the same way, on the same arc: see the blade settings below.
UCLASS(ClassGroup=(Aedir), meta=(BlueprintSpawnableComponent))
class AEDIR_API UAedirFistArms : public UActorComponent
{
	GENERATED_BODY()

public:
	UAedirFistArms();

	// The whole arc the fists go round, from one side of the body to the other, in degrees.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float ArcDegrees = 180.f;

	// Share of the mouse's travel either side of the middle that leaves the guard where it is.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float CenterDeadZone = 0.15f;

	// A weapon kept in guard (the guard key held): the aim goes no further out than this share of the field each way, the
	// mouse meeting a growing give over the outer GuardHoldSoftShare of that, so it comes to the edge softly. Already further
	// out as the key is held, the aim is drawn in to it over GuardHoldEaseSeconds.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Guard", meta=(ClampMin="0.05", ClampMax="1"))
	float GuardHoldFieldShare = 0.8f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Guard", meta=(ClampMin="0.01", ClampMax="1"))
	float GuardHoldSoftShare = 0.3f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Guard", meta=(ClampMin="0.01", Units="s"))
	float GuardHoldEaseSeconds = 0.2f;

	// How far ahead of the arms (share of the field) the mouse can go while the blade lies on another.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="1"))
	float BladeBindAimLeadShare = 0.08f;

	// Between these shares of the mouse's travel across, the elbow of the arm drawn back to its own side rises from down by
	// the ribs to out behind the fist.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float ElbowLiftFrom = 0.1f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float ElbowLiftTo = 0.9f;

	// At the most the elbow is lifted to out at its side, this many degrees over level (below it when negative).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float ElbowLiftDegrees = -10.f;

	// While a punch is out, its arm's elbow is lifted this share of the way at the least, as if drawn to the side.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float PunchElbowLift = 0.8f;

	// Share of the mouse that still turns the view while a fist's button is down.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float CameraShare = 0.01f;

	// How far the mouse goes from the middle to the end of the arc, and to the top or bottom (mouse axis units, 0.07 a count).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float MouseFieldAcross = 131.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float MouseFieldUpDown = 122.f;

	// Knocked off something fixed, the arm's own way round the arc is turned back by this share of its speed.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists", meta=(ClampMin="0", ClampMax="1"))
	float KnockBackAimShare = 0.5f;

	// And the fist is thrown back off it by this much for each cm/s it came in at, at most so far, coming back over this long.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists", meta=(ClampMin="0"))
	float KnockOffCmPerSpeed = 0.035f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists", meta=(ClampMin="0"))
	float KnockOffMaxCm = 22.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists", meta=(ClampMin="0.02"))
	float KnockOffSeconds = 0.3f;

	// The guard: how far before the middle of the shoulders the fists are, how far apart, how high over the shoulders, and the
	// angle between the two elbows.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float GuardForwardCm = 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float GuardGapCm = 12.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float GuardHeightCm = 2.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float ElbowSpreadDegrees = 18.f;

	// Out at the side of the arc the fist is this far from the middle of the shoulders.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float SideRadiusCm = 38.f;

	// A punch: how much further out the middle of the arc goes at most, and the mouse speeds in towards the middle (shares of
	// its travel a second) between which it goes from none of that to all of it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float PunchReachCm = 28.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float PunchSlowSpeed = 2.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float PunchFastSpeed = 7.f;

	// How quickly the arc reaches out for a punch and comes back in after it, in shares a second.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float PunchOutRate = 25.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float PunchBackRate = 2.2f;

	// The mouse up, a fist's elbow is lifted by this much of the way to straight up (the fist itself stays where it was), so a
	// rising punch comes in round from the side rather than up from below.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists", meta=(ClampMin="0", ClampMax="3"))
	float RisingElbowRaise = 0.6f;

	// The mouse down, a fist's far points at the sides come this share nearer the body and FallingSideBackCm further back, and
	// its elbow is lifted by FallingElbowRaise, so a falling punch comes straight down rather than across from up high.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists", meta=(ClampMin="0", ClampMax="0.9"))
	float FallingSideInShare = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float FallingSideBackCm = 12.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists", meta=(ClampMin="0", ClampMax="3"))
	float FallingElbowRaise = 0.35f;

	// A punch thrown stays out while the arm is still coming in to the middle and this long after, before it comes back.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists", meta=(ClampMin="0"))
	float PunchHoldSeconds = 0.12f;

	// Thrown, a punch waits out there for the real hand: from PunchArriveFromShare of the way out it is kept out until the
	// hand (its physics lagging behind the pose) has come within PunchArriveCm of where the fist goes, or stops getting any
	// nearer, or PunchArriveMaxSeconds have gone by; then it stays out PunchArrivedHoldSeconds more before it comes back.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists", meta=(ClampMin="0", ClampMax="1"))
	float PunchArriveFromShare = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists", meta=(ClampMin="0", Units="cm"))
	float PunchArriveCm = 6.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists", meta=(ClampMin="0", Units="s"))
	float PunchArriveMaxSeconds = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists", meta=(ClampMin="0", Units="s"))
	float PunchArrivedHoldSeconds = 0.08f;

	// A blade's cut reaches out through the middle as a punch does, but comes back in this fast and is held out only this
	// share of PunchHoldSeconds and PunchArrivedHoldSeconds: so at the end of a cut the arm and trunk do not go on drifting
	// back from the reach after the blade has stopped, and the physical arm is not set swinging by it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladePunchBackRate = 5.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="1"))
	float BladePunchHoldShare = 0.f;

	// The mouse all the way up or down takes the whole guard round an arc about the chest this many degrees up or down, the
	// fists keeping their shape and distance, and bends the waist back or forward this much.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float ArcUpDegrees = 55.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float ArcDownDegrees = 80.f;

	// The mouse all the way down, a fist reaches this much further out, to strike one lying on the ground.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float FistDownReachCm = 15.f;

	// The mouse all the way down, the hips sink this far, the knees bending, so a blade reaches one lying down. Bare-handed
	// the mouse does not take the body down: to strike one on the ground the fighter crouches (Ctrl).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float DownHipDropCm = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeDownHipDropCm = 15.f;

	// Drawn round to the side the fist leaves the height of the middle behind and goes the other way: from a guard raised it
	// comes down across, from one lowered up. At the side it is this share of the middle's angle the other way.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float ArcSideReverse = 0.25f;

	// The waist turns with the fists across: this many degrees with the mouse all the way to one side.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float WaistTurnDegrees = 45.f;

	// With a weapon up the waist goes further round, the swing carried by the trunk: this many degrees with the mouse all
	// the way to one side.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeWaistTurnDegrees = 70.f;

	// In both hands, drawn all the way to the first hand's side, the trunk goes this much further round (degrees), the second
	// arm's shoulder coming forward with it, so that arm reaches the grip bent and not stretched (user, 2026-12-28).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="40", Units="deg"))
	float TwoHandSideWaistMoreDegrees = 15.f;

	// A weapon held up in the middle is held with the body turned this many degrees to the weapon's side, that side drawn
	// back, not square to the foe. Drawn to the other side the waist goes from there to BladeWaistTurnDegrees the other way.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeGuardWaistDegrees = 28.f;

	// Drawn all the way to the weapon's own side, the side the guard already stands turned to, the waist goes round to this
	// many degrees in all (the guard's turn and the side's together), so that end need not go further round than the other.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeWaistGuardSideDegrees = 70.f;

	// The bare fists' guard is held with the body turned this many degrees to the right, the fists staying on the foe ahead.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float FistGuardWaistDegrees = 22.f;

	// The hips go round with the waist by this share of its turn; the spine twists the rest above them.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists", meta=(ClampMin="0", ClampMax="1"))
	float WaistHipsShare = 0.7f;

	// And no further than this many degrees, the feet staying on the ground ahead.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float WaistHipsMaxDegrees = 45.f;

	// A punch turns the waist on round the other way, the punching shoulder going forward: this many degrees at a full punch.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float PunchWaistTurnDegrees = 30.f;

	// A punch takes the chest forward after the fist, this many degrees at a full punch, so the blow reaches on with the
	// body behind it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float PunchLeanDegrees = 14.f;

	// A fist goes out no further from the shoulder than this share of the arm's own length.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists", meta=(ClampMin="0.5", ClampMax="1"))
	float FistMaxReachShare = 0.99f;

	// However far the mouse goes, the hand is sent no further round its own side than a shoulder can carry it, seen from
	// above about the shoulder from straight ahead (degrees): as far as asked up to X, from there eased in so it never gets
	// past Y. Past it the arm was asked to go round behind the body, and its joints turned it over the wrong way to get
	// there. A fist (it can be drawn back beside the chest) and a held blade (the hand stays out ahead of the shoulder,
	// where the arm can still steer it).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Reach")
	FVector2D FistReachAroundDegreesMinMax = FVector2D(95.f, 120.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Reach")
	FVector2D BladeReachAroundDegreesMinMax = FVector2D(45.f, 72.f);

	// A blade's point is laid no further round its own side than this from straight ahead, seen from above (degrees, as
	// asked up to X, eased in to never past Y): laid on round behind the back the wrist was wrung over the wrong way to hold
	// it there and the arm thrown about with it. Over to the other side it goes on round as a follow-through does.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Reach")
	FVector2D BladePointAroundDegreesMinMax = FVector2D(80.f, 110.f);

	// The arm is tensed as at the end of its range (UAedirBodyControlComponent::ArmEndTense*) as the mouse nears the edge of
	// its field, any way: none of it up to X of the way from the middle, all of it from Y. There, at the end of a fast cut
	// or right up, the arm and what it holds were thrown on past the pose and swung about it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Reach")
	FVector2D ArmTenseFieldShareMinMax = FVector2D(0.75f, 1.f);

	// Coming at the edge fast, the arm is tensed as it will be this long ahead (s), as a person brakes a swing before its end.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Reach", meta=(ClampMin="0", ClampMax="0.5", Units="s"))
	float ArmTenseFieldLeadSeconds = 0.25f;

	// This share of it for an empty fist, whose arm does not go round past its ends and is shaken by being tensed there.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Reach", meta=(ClampMin="0", ClampMax="1"))
	float ArmTenseFieldFistShare = 0.f;

	// The same across the chest to the other side, for fists and blades alike.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Reach")
	FVector2D ReachAcrossDegreesMinMax = FVector2D(70.f, 95.f);

	// The share of the way those ranges (and how far behind the shoulder the elbow and the point may go) are measured from
	// the trunk as it stands turned rather than from the way the body faces: 1 lets the trunk's turn add all its range.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Reach", meta=(ClampMin="0", ClampMax="1"))
	float ArmRangeTrunkShare = 1.f;

	// The fists are placed about the chest steadied: where the real chest has been on the whole (followed at this pace, Hz)
	// moved on by the pose's own chest as it goes, so the trunk's quick bob or shake on its muscles (crouched, a step caught)
	// does not carry the aimed fist with it, while a turn or lean the pose makes still does at once.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Reach", meta=(ClampMin="0.1", ClampMax="20", Units="Hz"))
	float ArmChestSteadyHz = 1.5f;

	// The share of the way the fists are placed about that steadied chest rather than the real one (0 the real chest).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Reach", meta=(ClampMin="0", ClampMax="1"))
	float ArmChestSteadyShare = 1.f;

	// The body stepping round on its feet after the look, standing, does not carry the fists round with it at once: they
	// are held where they were aimed, by this share, and given back to the body's frame at FistViewHoldLetGoHz, never more
	// than FistViewHoldMostDegrees off it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Reach", meta=(ClampMin="0", ClampMax="1"))
	float FistViewHoldShare = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Reach", meta=(ClampMin="0", ClampMax="20", Units="Hz"))
	float FistViewHoldLetGoHz = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Reach", meta=(ClampMin="0", ClampMax="90", Units="deg"))
	float FistViewHoldMostDegrees = 35.f;

	// The fists keep the going they had when the body under them changes its own (a running body slowed or turned, or brought
	// to a stop): each is carried on by it as a weight hung on the arm would be, over about FistMomentumLagSeconds, by this
	// share, never more than FistMomentumMostCm off where it is aimed. A body going on as it was carries nothing.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Reach", meta=(ClampMin="0", ClampMax="2"))
	float FistMomentumShare = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Reach", meta=(ClampMin="0.02", ClampMax="1", Units="s"))
	float FistMomentumLagSeconds = 0.1f;

	// How quickly the carried-on going dies away again (1 at once, without swinging back past the aim).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Reach", meta=(ClampMin="0.1", ClampMax="2"))
	float FistMomentumDamping = 0.7f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Reach", meta=(ClampMin="0", ClampMax="60", Units="cm"))
	float FistMomentumMostCm = 25.f;

	// The elbow is sent no further behind the shoulder than this (cm, as asked up to X, eased in to never past Y): an elbow
	// sent behind the trunk wrung the upper arm round and threw the forearm and what it held over behind the back.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Reach")
	FVector2D FistElbowBehindCmMinMax = FVector2D(20.f, 32.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Reach")
	FVector2D BladeElbowBehindCmMinMax = FVector2D(2.f, 10.f);

	// A blade in one hand is sent out as far as asked up to X of the arm's length from the shoulder, and from there eased in
	// so it never gets past Y: the arm keeps a little bend, and with it a steady elbow.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	FVector2D BladeReachEaseMinMax = FVector2D(0.85f, 0.96f);

	// The waist goes round after where it is wanted as a weight on a spring of this many cycles a second, and never turns
	// faster than this many degrees a second: a trunk is heavier than an arm, and the fists on it must not be flung with it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float WaistTurnHz = 5.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float WaistTurnMaxDegreesPerSecond = 720.f;

	// The foot on the other side from where the mouse is drawn steps forward; it changes over once the mouse has stayed this
	// share of its way out to the other side for LeadFootSwitchHoldSeconds, so the feet do not shuffle with every punch drawn
	// back and thrown.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists", meta=(ClampMin="0", ClampMax="1"))
	float LeadFootSwitchAcross = 0.2f;

	// Turned more than this many degrees to a side, the foot on that side never leads: with the body turned right the left
	// foot is the one ahead.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float LeadFootWaistDegrees = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float LeadFootSwitchHoldSeconds = 0.15f;

	// Drawn round to its own side the fist turns over about the forearm this far, palm going down, as for a hook.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float SideFistTurnDegrees = 90.f;

	// Drawn round to the side, the fist alone (not the elbow) goes this much higher with the mouse all the way up and this
	// much lower with it all the way down.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float SideFistRiseCm = 10.f;

	// One arm up alone reaches past the middle to the other side only this share of the way it would go there.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float SingleArmAcrossShare = 0.5f;

	// Brought across that far, its elbow turns out from the shoulder this share of the way to straight out at its side.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float CrossElbowOut = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float SideFistDropCm = 10.f;

	// A whole punch thrown out costs this much stamina; without enough left, it only goes out as far as what is left pays for.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float PunchStaminaCost = 9.f;

	// Every quick move of a raised fist (faster than PunchSlowSpeed), a swing round or a hook as well as a punch thrown in,
	// costs this much stamina for each whole width of the mouse's field it goes.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float FistFastMoveStaminaPerField = 3.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float WaistBackDegrees = 8.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float WaistForwardDegrees = 38.f;

	// How long an arm takes to come up into the guard and to drop again, in seconds.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float RaiseSeconds = 0.15f;

	// Getting up, finding its feet and RisingCalmSeconds after, a raised fist and its elbow go about the chest no faster than
	// this: the frame of the body turns and the pose changes there at once, and the arm would be flung after it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists", meta=(ClampMin="1", Units="cm/s"))
	float RisingFistSpeedCm = 350.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists", meta=(ClampMin="0", Units="s"))
	float RisingCalmSeconds = 0.6f;

	// The mouse is eased in a little, over about this long (seconds): a jolt of the hand is spread over a few frames.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float MouseSmoothSeconds = 0.01f;

	// The arms follow the mouse as a weight on a spring: bare fists quickly (this many times a second), a blade more slowly,
	// the heavier the slower, and with a little give past where the mouse stopped (damping below 1). A blade of
	// BladeAimRefKg follows at BladeAimHz; one twice as heavy at about 0.7 of it, kept within BladeAimMin/MaxShare of it.
	// Held in both hands, it follows TwoHandAimShare times faster, and with TwoHandAimDamping: two arms put more into it and it
	// runs on further past where the mouse stopped, a swing rather than a placed blade.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float FistAimHz = 14.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float FistAimDamping = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeAimHz = 6.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeAimDamping = 0.85f;

	// However fast the mouse goes, a blade of BladeAimRefKg is carried round no faster than this many mouse fields a second
	// (a field is the travel from the middle out to one side), a heavier one slower by the same share as its spring: its
	// weight is felt dragging behind the hand, and a foe sees it coming.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0.5"))
	float BladeAimMaxSpeed = 6.f;

	// A blade of BladeAimRefKg is got going or stopped no faster than this many mouse fields a second each second, a heavier
	// one slower by its spring's share, in both hands TwoHandAccelShare of it: the weight in a swing.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="1"))
	float BladeAimMaxAccel = 48.f;

	// Nearing the end of the mouse's field a blade is slowed to stop there, with this share of the acceleration it can be
	// stopped with: brought up against the end at full speed, the hand ran on past it for a moment and the arm went round
	// the wrong way.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0.1"))
	float BladeEdgeBrakeShare = 1.f;

	// Up and down a blade may be carried and got going this many times as fast as across (in mouse fields): the arc over the
	// head and down is shorter than the one round the sides and the trunk turns less with it, so at the same pace a blow
	// down was slower at the point than a cut across.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0.5", ClampMax="3"))
	float BladeAimUpDownSpeedShare = 1.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0.2", ClampMax="2"))
	float TwoHandAccelShare = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeAimRefKg = 1.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeAimMinShare = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeAimMaxShare = 1.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float TwoHandAimShare = 1.1f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0.3", ClampMax="1"))
	float TwoHandAimDamping = 0.85f;

	// Run on past where the mouse stopped, the arms come back to it with at least this damping (1 is the most that never
	// swings back past it again), eased in as their going turns from towards it to away from it: the throw keeps its run
	// and its weight, and the arm settles at the end instead of wobbling to and fro (user, 2026-12-27, "nobody's hand
	// wobbles like jelly"). Worked inside the spring's small steps, so alike at any frame rate.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists", meta=(ClampMin="0"))
	float ArmSettleDamping = 1.f;

	// Swung in both hands the blade may run on round this share of a field past the end of the mouse's field, carried by
	// its own weight, before the arms bring it back: a swing let go of rather than a blade set down at the side.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="0.6"))
	float TwoHandRunOnShare = 0.f;

	// Out of breath, below TiredFrom of the stamina, the arms swing and punch slower, down to TiredSpeedShare of their speed
	// with none left.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float TiredFrom = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float TiredSpeedShare = 0.7f;

	// A blade in the hand: held up still, its point looks ahead at the other; drawn round to its own side the wrist turns
	// out the opposite way a fist's does.
	// A blade is held up lower and further out than a fist, before the chest rather than the face: this much lower and this
	// far before the middle of the shoulders, in the middle of the arc.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeGuardDropCm = 22.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeGuardForwardCm = 29.f;

	// A one-handed blade carried at a run, out of the fight stance: its arm swings only this share of a free arm's swing,
	// bends its elbow only this share of a runner's bend, and the wrist bends the blade this far down, point forward and
	// low, so the arm is not brought up and the blade not swung into the own head.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="1"))
	float CarriedBladeRunSwingShare = 0.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="1"))
	float CarriedBladeRunElbowShare = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="deg"))
	float CarriedBladeRunWristDownDegrees = 45.f;

	// A free hand hanging or swung by the walk, its palm towards the thigh, is tipped forward this share of the elbow's bend.
	// Forward for that hand is towards the thumb, so anything but 0 bends the relaxed wrist off the line of the forearm;
	// at 0 the empty hand hangs straight on, as a relaxed one does, standing, walking and running (user rule, 2026-12-27).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Rest")
	float RestWristThumbwardShare = 0.f;

	// In the fight stance the empty hand not in use is held in a fist, closing and opening over about this long (s) as the
	// stance is taken up or let go, or the hand takes something up (user, 2026-12-27).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Rest", meta=(ClampMin="0.01", Units="s"))
	float EmptyHandFistSeconds = 0.15f;

	// With a weapon in the one hand, the other's fist opens to this share shut as the weapon comes to rest near either end
	// of its way, from X of the way out, wholly by Y, and shuts again as the weapon is swung: from X of the mouse's field a
	// second, wholly by Y (user, 2026-12-28).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Rest", meta=(ClampMin="0", ClampMax="1"))
	float EmptyHandFistEndShare = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Rest")
	FVector2D EmptyHandFistEndAimMinMax = FVector2D(0.7f, 0.95f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Rest")
	FVector2D EmptyHandFistSwingSpeedMinMax = FVector2D(0.8f, 2.5f);

	// The trunk's bob and turn at a run would carry that hand back and forth with the shoulder: the upper arm takes back
	// this share of it, turning the hand towards where it has been on the average over the last CarriedBladeRunSteadySeconds.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="1"))
	float CarriedBladeRunSteadyShare = 0.9f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0.01", Units="s"))
	float CarriedBladeRunSteadySeconds = 1.f;

	// A blade is held this much lower all round the arc than the fists' height, in cm (none of it once raised).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="cm"))
	float BladeHoldLowerCm = 5.f;

	// Held still in the guard, the wrist turns the blade this far in towards the middle (the right hand's to the left), so
	// its point is on the foe straight ahead of the body rather than off ahead of the hand.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="deg"))
	float BladeGuardTipInDegrees = 5.f;

	// The mouse all the way up raises a blade this far round over the head and back, for a blow straight down, the fist this
	// much further out than in the guard, so the arm stays a little bent over the head and is never thrown straight up.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeArcUpDegrees = 95.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeUpReachCm = 16.f;

	// Looking up, a blade's swing reaches this much further out as it is thrown (cm at BladeLookUpFullDegrees up and more),
	// so a blow at someone above or taller still gets there. The guard itself stays where it is.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeLookUpPunchCm = 18.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeLookUpFullDegrees = 35.f;

	// Drawn back to its own side, a blade arm's elbow is pointed this far below level, which leaves the upper arm about half
	// way down (45 degrees).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeElbowLiftDegrees = -52.f;

	// The mouse all the way down takes a blade this far round down (a fist goes ArcDownDegrees), the arm reaching this much
	// further out and the waist bending this far forward (a fist's bends WaistForwardDegrees), to strike low.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeArcDownDegrees = 50.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeDownReachCm = 20.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeWaistForwardDegrees = 42.f;

	// Drawn to its own side, a blade's wrist turns in two steps. Up to this share of the way from the middle it turns in, as
	// far as BladeSideInDegrees, the wrist still bending the point round ahead, so it keeps looking at the other; from
	// there to the end it turns back out again,
	// on to BladeSideOutDegrees the other way, the blade opening out to the side. The later it starts, the longer the point
	// stays on the other, and the harder the blade is thrown over the shoulder in what is left of the way: at 0.65 it went
	// round 170 degrees in a seventh of the way, felt as a click under a slow hand; from 0.4 on it goes over evenly.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0.01", ClampMax="0.99"))
	float BladeSideTurnSplit = 0.4f;

	// The same for a blade in one hand brought across to the other side.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0.01", ClampMax="0.99"))
	float BladeCrossTurnSplit = 0.65f;

	// In both hands the wrist's second step starts this share of the way out instead (BladeSideTurnSplit in one hand), and
	// goes from the one turn to the other eased in and out rather than quickly at first, so the second hand on the grip is
	// not flung round with it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0.01", ClampMax="0.99"))
	float BladeTwoHandTurnSplit = 0.6f;

	// The same drawn to the first hand's own side in both hands: sooner, so the blade has more of the way to come round in
	// and is not flung round near the end of it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0.01", ClampMax="0.99"))
	float BladeTwoHandSideTurnSplit = 0.45f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	bool bBladeTwoHandEasedTurn = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeSideInDegrees = 50.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeSideOutDegrees = 80.f;

	// Past the middle of the way to its own side the wrist leaves its turn in quickly at first (1 evenly, 2 at twice the
	// speed at the start), so the point swings out and away from the head before the arm comes up beside it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeSideOutEase = 1.f;

	// How far (0 to 1) the wrist's steps across the way are rounded off where one meets the next, for a blade drawn slowly:
	// each step comes to rest at the split and leaves it from rest, so a smooth mouse gives a smooth blade, not a corner in
	// its path at the split, at the middle or where the elbow has gone all the way out (0 leaves the old corners).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="1"))
	float BladeStepRoundShare = 1.f;

	// A blade passes through the middle of its arc rounded off over this much of the way to either side (in the sine of
	// its angle round, 0 to 1): its reach, height and tilt there no longer come to a corner where the side changes, so a
	// mouse drawn smoothly across the middle draws the blade smoothly across it (0 leaves the corner).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="1"))
	float BladeMiddleRoundWidth = 0.2f;

	// A blade's thrust out through a cut follows the punch on a spring this many times a second (critically damped), so the
	// blade eases out and back instead of starting and stopping with a jolt. 0 takes the punch as it is.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0"))
	float BladePunchEaseHz = 8.f;

	// The wrist bends up (towards the thumb, the point going back over the forearm) or down (towards the little finger,
	// the point going on along the forearm), in degrees, up positive, without turning the hand about the forearm: up
	// this far drawn all the way round to either side (from the middle of the way there on), up this far raised all the
	// way and down this far lowered all the way, so it reaches the ground.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeSideWristUpDegrees = 60.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeRaiseWristUpDegrees = 20.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeLowerWristDownDegrees = 42.f;

	// Held down low, the blade's lowest point is kept this far (cm) above the soles: for each cm it is under that, the wrist
	// bends it up by this many degrees a second more, up to the most, and lets it down again the same way once clear.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="cm"))
	float BladeGroundClearCm = 2.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0"))
	float BladeGroundLiftRate = 15.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="90", Units="deg"))
	float BladeGroundLiftMaxDegrees = 40.f;

	// The held blade is felt for in fixed things (a trunk, a wall, a stone, a table) from this far up the grip (cm) to the
	// point, as a rod this thick (cm, radius: about a blade's half width, so an edge stopped on the surface by its own body is
	// still felt there); a surface facing up more than BladeFixedGroundNormalZ is the ground, which the
	// stance keeps it over already.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0", Units="cm"))
	float BladeFixedFromCm = 12.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0.1", Units="cm"))
	float BladeFixedRadiusCm = 2.f;
	// An axe's bit stands out from its haft: it is felt for as well, its middle this far back from the head's end and this
	// far in from its edge (cm).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0", Units="cm"))
	float BladeBitBackCm = 6.f;
	// How far on past where it is the blade is felt for, as a share of the way it went this frame: what it is about to meet it
	// meets now, at its full speed, before its own body is slowed against it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0", ClampMax="2"))
	float BladeFixedAheadShare = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0", Units="cm"))
	float BladeBitInCm = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0", ClampMax="1"))
	float BladeFixedGroundNormalZ = 0.7f;
	// Found this far (cm) inside something fixed with no way into it seen, the blade has met it there.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0", Units="cm"))
	float BladeFixedTouchCm = 0.5f;
	// Coming into it slower than this (cm/s), resting on it or drawn off it, the blade is let go where the arms take it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0"))
	float BladeFixedLeastIntoSpeed = 40.f;

	// An edge driven into wood bites in as deep as the blow was hard, BladeBiteDepthCmMinMax from BladeBiteJoulesMinMax.X
	// joules to .Y and more, and stays caught there; short of .X it knocks off as from stone. The weight in a blow is the
	// blade's own and this much of the arm behind it (kg).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught")
	FVector2D BladeBiteJoulesMinMax = FVector2D(12.f, 120.f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught")
	FVector2D BladeBiteDepthCmMinMax = FVector2D(1.5f, 6.f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0", Units="kg"))
	float BladeBlowArmKg = 1.5f;

	// Off what does not take an edge (stone, metal, wood struck too lightly) the blade is stopped where it touched and
	// springs back with this share of the speed it came in with.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0", ClampMax="1"))
	float BladeReboundShare = 0.3f;

	// A held blade pressed on something fixed: the arms are sent on past where it stopped by no more than this share of the
	// mouse's field, however far the mouse runs ahead.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0"))
	float BladePressAheadShare = 0.04f;

	// ...and, where they were on ahead of the blade as it touched, drawn back at this rate (per second) until the pose has the
	// point no further than this into it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0", Units="cm"))
	float BladePressMostCm = 12.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0"))
	float BladePressBackRate = 8.f;

	// Clear of it for this long, or drawn away from it, the press is let go of over BladePressLetGoSeconds.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0", Units="s"))
	float BladePressHoldSeconds = 0.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0.02", Units="s"))
	float BladePressLetGoSeconds = 0.25f;

	// With the arms' force capped (UAedirBodyControlComponent::bArmForceCapped) whatever the arm or its blade meets counts, not
	// only fixed things: met with at least this force (N) and the blade's point (or the empty hand) going slower than X (cm/s)
	// it is stopped and presses, faster than Y it is still on its way.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0"))
	float PressTouchNewtons = 5.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught")
	FVector2D PressStillCmPerSecMinMax = FVector2D(100.f, 350.f);

	// A blade stuck in something is pulled or pushed on no further than this share of the mouse's field past where it stuck.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0"))
	float BladeCaughtAheadShare = 0.12f;

	// A blade stopped hard shudders: the hand up to this far (cm) across, this many times a second, dying out over this long;
	// the size by the blow's joules over BladeShudderFullJoules.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0", Units="cm"))
	float BladeShudderCm = 1.2f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0"))
	float BladeShudderHz = 22.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0.01", Units="s"))
	float BladeShudderSeconds = 0.25f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="1"))
	float BladeShudderFullJoules = 60.f;

	// Caught, the wood holds the blade where it bit as a spring of its own: pulled back out the way it went in, with up to
	// BladeBiteHoldNewtonsMinMax (N, the shallowest bite to the deepest), across or along the bite BladeBiteSideShare times as
	// hard, all of it once the blade has been drawn BladeBiteGiveCm; turned in it, with up to BladeBiteHoldTorqueNmMinMax
	// (N m), all of it at BladeBiteGiveDegrees. The arm pulls on it only as hard as its muscles can, so the blade comes out
	// when the arm outpulls the wood: drawn out further than it bit, shifted further than BladeBiteMostShiftCm or turned
	// further than BladeBiteMostTurnDegrees from where it bit, the wood has let it go.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught")
	FVector2D BladeBiteHoldNewtonsMinMax = FVector2D(120.f, 450.f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="1"))
	float BladeBiteSideShare = 2.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0.1", Units="cm"))
	float BladeBiteGiveCm = 0.8f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught")
	FVector2D BladeBiteHoldTorqueNmMinMax = FVector2D(30.f, 90.f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0.5", Units="deg"))
	float BladeBiteGiveDegrees = 3.f;
	// How the wood's hold damps the blade's going in it, 1 for no rebound.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0"))
	float BladeBiteDampingRatio = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0", Units="cm"))
	float BladeBiteMostShiftCm = 8.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0", ClampMax="90", Units="deg"))
	float BladeBiteMostTurnDegrees = 30.f;
	// Found out of the wood for this many frames running, it has come out.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="1"))
	int32 BladeCaughtOutFrames = 6;

	// The hand on a caught blade holds it against a pull of up to BladeGripHoldNewtons (N) at a Strength of
	// BladeGripRefStrength, more or less by Strength over that kept within BladeGripStrengthShareMinMax, out of breath
	// BladeGripTiredShare of it. The holder's own push or pull never opens it: it only gives where a body falling away with the
	// blade in its bone pulls harder than that (BoneWrenchGiveSeconds).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0"))
	float BladeGripHoldNewtons = 400.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="1"))
	float BladeGripRefStrength = 10.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught")
	FVector2D BladeGripStrengthShareMinMax = FVector2D(0.5f, 2.5f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0", ClampMax="1"))
	float BladeGripTiredShare = 0.6f;

	// Bitten into a bone (LodgeBladeInBody), the bone holds the blade as the wood does, tied to the struck body's bone so
	// both bodies stay their own and either drags the other: back out the way it went in with up to BoneBiteHoldNewtonsMinMax
	// (N, the shallowest bite to the deepest), across BladeBiteSideShare times as hard, against turning with up to
	// BoneBiteHoldTorqueNmMinMax (N m); shifted further than BoneBiteMostShiftCm or turned further than
	// BoneBiteMostTurnDegrees from where it bit, the bone has let it go.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Lodged")
	FVector2D BoneBiteHoldNewtonsMinMax = FVector2D(250.f, 1600.f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Lodged")
	FVector2D BoneBiteHoldTorqueNmMinMax = FVector2D(80.f, 300.f);
	// The bite (cm) the deepest hold belongs to.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Lodged", meta=(ClampMin="0.1", Units="cm"))
	float BoneBiteFullCm = 4.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Lodged", meta=(ClampMin="0", Units="cm"))
	float BoneBiteMostShiftCm = 6.f;
	// For this long after it bit (s) the bone's hold takes the blade's going and is not yet asked whether it still holds.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Lodged", meta=(ClampMin="0", Units="s"))
	float BoneBiteSettleSeconds = 0.1f;
	// The same for wood: an axe bitten in had been found torn loose across it in the very frame after, by the blow's own
	// going, under a pull of a few newtons.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Lodged", meta=(ClampMin="0", Units="s"))
	float BladeBiteSettleSeconds = 0.1f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Lodged", meta=(ClampMin="0", ClampMax="90", Units="deg"))
	float BoneBiteMostTurnDegrees = 40.f;
	// Pulled out, the bite tears the wound wider: a cut of this many joules, and this many more for every cm it was in.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Lodged", meta=(ClampMin="0"))
	float BoneBiteTearJoules = 40.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Lodged", meta=(ClampMin="0"))
	float BoneBiteTearJoulesPerCm = 25.f;

	// A body carrying a lodged blade away faster than this (cm/s, its bone against the holder) drags on it: if the bone then
	// holds harder than the hand does, the bite keeps the blade and the hand gives after BoneWrenchGiveSeconds of being
	// outpulled, the weapon wrenched out of it; a hand that holds harder tears the blade out of the bone.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Lodged", meta=(ClampMin="0"))
	float BoneWrenchBodyCmPerSec = 120.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Lodged", meta=(ClampMin="0", Units="s"))
	float BoneWrenchGiveSeconds = 0.12f;
	// The hand's hold on a weapon lodged in a body is this share of its grip (Y at the light end), the weight of the
	// weapon (kg, X to Y) a lever on the fingers against a pull at the blade.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Lodged")
	FVector2D BoneWrenchWeaponKgMinMax = FVector2D(1.f, 3.f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Lodged")
	FVector2D BoneWrenchGripShareMinMax = FVector2D(1.f, 0.7f);

	// Let out of the wood, the wrist that held the blade still as it bit goes back to the pose's turn over this long (s).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0", Units="s"))
	float BladeCaughtWristEaseSeconds = 0.3f;

	// The share of the arm's going the wood takes as the blade bites into it: the blow's going spent cutting the bite.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0", ClampMax="1"))
	float BladeBiteStopShare = 1.f;
	// Found a frame late, a fast blade is put back to where it met the wood no further than this (cm); gone further on
	// past it, it was not caught.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0", Units="cm"))
	float BladeBiteMostBackCm = 30.f;

	// Come out of the wood, the blade passes the world until it is clear of it, at most this long (s).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0", Units="s"))
	float BladeClearMostSeconds = 0.4f;

	// Drawn across from the middle to a side the wrist bends a blade down, most halfway (this far) and none at either end,
	// so the blade is carried out clear of the head as it goes by it; less of it the more the blade is raised.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeSweepWristDownDegrees = 24.f;

	// In both hands only this share of that: the second hand already carries the blade out from the head, and bent down as
	// far the point turned out past the side instead of on ahead.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="1"))
	float BladeTwoHandSweepWristDownShare = 0.45f;

	// A one-handed blade moved slowly (not cut in one turn), in one hand or both: raised from the middle, the wrist bends
	// down this far by the top instead of up (BladeRaiseWristUpDegrees), so a cut across up there passes over the own head
	// and does not strike it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="deg"))
	float BladeRaiseSlowWristDownDegrees = 0.f;

	// A one-handed blade drawn slowly across to the other side: the wrist bends up (negative: down), most (this far, in one
	// hand alone and in both) at BladeCrossWristUpPeak of the way and back to none by BladeCrossWristUpEnd, so the point stays
	// on the foe ahead; it is not bent down going by the head there (BladeSweepWristDownDegrees). In both hands the user wants
	// this bend on the way from the middle to 60% (2026-12-28): it is not to be taken out.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="deg"))
	float BladeAloneCrossWristUpDegrees = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="deg"))
	float BladeTwoHandCrossWristUpDegrees = 12.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0.01", ClampMax="0.99"))
	float BladeCrossWristUpPeak = 0.5f;

	// ...gone by here, where the bend down (BladeCrossWristDownStartPeakEnd) is at its most, which so stays as deep as it is.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0.02", ClampMax="1"))
	float BladeCrossWristUpEnd = 0.8f;

	// In both hands, drawn round to its own side, the wrist bends up this far by the end (BladeSideWristUpDegrees in one);
	// below 0 it bends the blade down, so it is drawn back and low behind the coiled body for the wind-up rather than stood
	// up beside the head. Far up, the blade came to lie back along the second hand's forearm.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="deg"))
	float BladeTwoHandSideWristUpDegrees = -5.f;

	// In both hands, drawn round to its own side, the wrist's second turn ends turned out only this far (BladeSideOutDegrees
	// in one): further, the second hand had to twist round its forearm by most of a half turn to stay on the grip.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="deg"))
	float BladeTwoHandSideOutDegrees = 50.f;

	// In both hands, drawn round to its own side, the wrist turns in this far by the split (BladeSideInDegrees in one), so the
	// point stays on the foe ahead and does not rise.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="deg"))
	float BladeTwoHandSideInDegrees = 50.f;

	// Drawn slowly from the middle towards its own side, the wrist bends up as far as this by the split (in one hand alone,
	// and in both) and stays so until the side's own bend (BladeSideWristUpDegrees) passes it, so the point keeps looking
	// ahead at the foe as the hand goes out; it is not bent down going there (BladeSweepWristDownDegrees).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="deg"))
	float BladeOwnSideWristUpDegrees = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="deg"))
	float BladeTwoHandOwnSideWristUpDegrees = 10.f;

	// Drawn slowly across to the other side, from X of the way the wrist bends the blade down, most (BladeCrossWristDownDegrees)
	// at Y and back to none at Z, so going round there the blade passes clear of the own head. Nothing else may
	// bend it down there (user, 2026-12-28).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="deg"))
	float BladeCrossWristDownDegrees = 25.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	FVector BladeCrossWristDownStartPeakEnd = FVector(0.6f, 0.8f, 1.f);

	// From that peak on to the end the wrist comes back up, to this far past straight by the end of the way across. One hand
	// at the full other side ends with the wrist as it stands in guard: down a little on the way there, then back to straight,
	// not tipped up past it (user rule, 2026-12-27).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="deg"))
	float BladeCrossEndWristUpDegrees = 0.f;

	// The same in both hands: as in one, so the blade goes round the other side and lies back behind as there (user rule,
	// 2026-12-28); bent up 35 degrees it came back over the shoulder and into it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="deg"))
	float BladeTwoHandCrossEndWristUpDegrees = 0.f;

	// In both hands, brought across to the other side, the wrist's second turn ends turned this far (BladeCrossTurnDegrees in
	// one): from all the way in it went round 120 degrees there, and the second hand, the blade near along its forearm,
	// was turned round twice as fast as the first.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="deg"))
	float BladeTwoHandCrossTurnDegrees = 45.f;

	// Brought across to the other side a blade's wrist turns out this far by BladeCrossTurnSplit of the way, the point kept
	// on the other, then back in to BladeCrossTurnDegrees at the end, the blade reaching from the other side round back.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeCrossInDegrees = -90.f;

	// A blade held in one hand alone goes this share of the way across past the middle (a fist SingleArmAcrossShare).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeAloneAcrossShare = 1.f;

	// Drawn over to the other side, a blade goes round only this share of the arc a fist would, so it does not reach as far.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeCrossArcShare = 0.9f;

	// Raised all the way over the head in one hand, a blade's hand comes in this far (cm) towards the head's middle line from
	// where the guard has it at its own side, so the blade stands over the head (in both hands the grip already does).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeOverheadInCm = 10.f;

	// Over at the other side a blade's hand comes in this close to the chest (a fist SideRadiusCm), so the elbow stays bent.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeCrossRadiusCm = 31.f;

	// A blade raised over the head points its elbow this way (forward, out to its own side, up, in the body's frame),
	// BladeOverheadElbowShare of the way there with the mouse all the way up (all of it bent the wrist past its range to keep
	// the blade's way, and it shook there): tipped up with the arc, the guard's elbow
	// came to point straight ahead over the head, and the upper arm had to be turned about itself by most of a half turn to
	// get there, far past what a shoulder can, so the arm stopped short below the pose and shook there.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	FVector BladeOverheadElbowWay = FVector(0.35f, 1.f, 0.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="1"))
	float BladeOverheadElbowShare = 0.5f;

	// A blade in one hand brought across to the other side points its elbow this way (forward, out to its own side, up, in
	// the body's frame), BladeCrossElbowShare of the way from where the guard has it, by the time it is SingleArmAcrossShare
	// of the way over: out before the chest and down, away from the body, rather than back in against it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	FVector BladeCrossElbowWay = FVector(0.7f, 0.35f, -0.6f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="1"))
	float BladeCrossElbowShare = 0.8f;

	// The same in both hands: the first arm's elbow is lifted higher and points ahead (user, 2026-12-28), and the hands are
	// brought this much further back towards the shoulder's line by the end of the way across.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	FVector BladeTwoHandCrossElbowWay = FVector(0.9f, 0.35f, -0.35f);

	// In both hands drawn slowly across, the forearm turns so the point stays on the foe ahead from the middle on (wholly by
	// X of the way), and lets go of it from Y to Z, where the blade goes on round the side (user, 2026-12-28).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	FVector BladeTwoHandCrossOnFoeAims = FVector(0.12f, 0.6f, 0.78f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="cm"))
	float BladeTwoHandCrossBackCm = 6.f;

	// In both hands a cut carries the first arm's elbow out to the side and up (forward, out to its own side, up, off the
	// trunk as it stands turned), BladeTwoHandClearElbowShare of the way. Hanging, it laid the forearm along the way the blade
	// has to go by the middle, and a wrist cannot lay a blade along its own forearm: the point went up over the top instead of
	// round at the foe. All of it up to X of the way out either side, none from Y on.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	bool bBladeTwoHandClearElbow = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	FVector BladeTwoHandClearElbowWay = FVector(0.f, 1.f, 0.4f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="1"))
	float BladeTwoHandClearElbowShare = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	FVector2D BladeTwoHandClearElbowAims = FVector2D(0.6f, 0.95f);

	// In both hands drawn slowly to the first hand's own side, the point stays on the foe up to X of the way, then goes round
	// level to the side instead of up over the top; the end pose takes over from Y on.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	bool bBladeTwoHandSideOnFoe = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	FVector2D BladeTwoHandSideOnFoeAims = FVector2D(0.55f, 1.f);

	// ...how far round from ahead it is at the end of the way (degrees), and how far it is tipped up ahead (X) and there (Y).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="180", Units="deg"))
	float BladeTwoHandSideOnFoeRoundDegrees = 150.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	FVector2D BladeTwoHandSideOnFoeUpDegrees = FVector2D(17.f, 7.f);

	// Out at its own side a blade in one hand is this far from the middle of the shoulders (a fist SideRadiusCm, in both
	// hands TwoHandSideRadiusCm): with the trunk turned round after it, the arm reaches well out to that side and its
	// elbow stays bent (at 46 it opened dead straight, at 43 it keeps about 40 degrees).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeSideRadiusCm = 36.f;

	// Drawn round to the side a blade keeps this share of the middle's angle up or down, the same way (a fist turns the
	// other way, ArcSideReverse), so the whole sweep is tipped up or down with the mouse and strikes high or low.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeArcSideKeep = 0.5f;

	// Held up still, the point looks ahead and this much up (share of up to ahead), the wrist bending the blade on from
	// upright at most this far, as far as a wrist bends.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeGuardUpShare = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeWristBendDegrees = 45.f;

	// In the guard the wrist turns the blade this far in or out at most (degrees) to lay its point on the foe ahead, the
	// body being turned aside.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeWristSideDegrees = 35.f;

	// The real arm, its joints going only so far, can leave the point off to a side of where the pose has it. Held in the
	// guard, the wrist gives this much further (degrees at most) against what the blade is seen to be off, closing this
	// share of it a second.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeTrimMaxDegrees = 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeTrimRate = 4.f;

	// A blade in one hand ends the way out to either side with the wrist as it stands in guard, neither bent up towards the
	// thumb nor down: from X of the aim's travel across it eases there by where the aim goes, all the way by Y, so it comes
	// back smoothly and never drops (user rule, 2026-12-27). In both hands the wrist keeps its own bend.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Reach")
	FVector2D BladeOneHandEndWristNeutralAimMinMax = FVector2D(0.85f, 1.f);

	// Raised in the middle, this share of the way the blade's knuckles are laid in the upright plane through the forearm,
	// so it turns straight over the top.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="1"))
	float BladeOverTopLeanShare = 1.f;

	// Raised over the head in one hand, this share of the point laid back over the top in the upright plane through the hand.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="1"))
	float BladeOverTopAimShare = 1.f;

	// Fully raised in one hand, the point laid back this far round over the top from straight ahead (180 is straight back).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="270"))
	float BladeOverTopBackDegrees = 185.f;

	// A blow from over the head is carried by the arm: the share of the point kept turned on the forearm as it stands while
	// the hand is still above the shoulder and above where it is sent, in one hand and in both.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="1"))
	float BladeCarryShare = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="1"))
	float BladeTwoHandCarryShare = 1.f;

	// How far round over the top from the forearm's own way the point is kept while the arm carries it (90 stands it square
	// off the forearm, more lays it back).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="180"))
	float BladeCarryTurnDegrees = 95.f;

	// A blow counts as coming from over the head this long after the blade was all the way up (less from lower).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="s", ClampMin="0.05"))
	float BladeCarryRaisedSeconds = 0.8f;

	// How far the hand is still above where it is sent: none of the carry at X, all of it at Y.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	FVector2D BladeCarryAboveSentCmMinMax = FVector2D(3.f, 15.f);

	// How far the hand is above the shoulder: none of the carry at X, all of it at Y.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	FVector2D BladeCarryAboveShoulderCmMinMax = FVector2D(0.f, 15.f);

	// How stood up the forearm is (its share upright, from none of the turn over the top at X to all of it at Y).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	FVector2D BladeOverTopForearmUpMinMax = FVector2D(0.45f, 0.8f);

	// An arm held up in the guard, or on the grip, may bend its elbow this far round to either side of the way the elbow
	// folds (degrees); further round, the upper arm is turned about its length until it is no further, so the arm never
	// bends backwards, the hand kept as it is.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float ElbowHingeFreeDegrees = 60.f;

	// A swung blade is turned in the hand about its own length so an edge goes first along the way its middle goes in the
	// pose, the wrist turning it at most this far (degrees), from no turn at the lower speed of the middle (cm/s) to all of it
	// at the upper one, following that turn at this rate a second. Only a real swing is that fast: below it the blade held up
	// or moved slowly would be turned back and forth by its own small motions and the wrist would seem to shake.
	// The most is also how far all of an armed wrist's bends together go, a person's (at 150 a fast cut's wrist was asked
	// round past its end and whipped the arm on after it).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="180"))
	float BladeEdgeLeadMaxDegrees = 70.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	FVector2D BladeEdgeLeadSpeedMinMax = FVector2D(150.f, 400.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0.1"))
	float BladeEdgeLeadRate = 60.f;

	// And never faster than this (degrees a second), so where the way the middle goes turns over at once the blade is turned
	// round over a moment and not in a frame.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="1", Units="deg"))
	float BladeEdgeLeadMaxDegreesPerSecond = 600.f;

	// The blade's own way follows where the hand would turn it as a weight on a spring of its own, apart from the hands'
	// spring, so a swing glides after the mouse instead of the blade being set by the wrist each frame (false: set at once).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade Spring")
	bool bBladeSpring = false;

	// How fast that spring pulls the blade round (Hz), from X with the mouse moved slowly to Y moved fast: the harder the
	// mouse is thrown, the harder the swing...
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade Spring")
	FVector2D BladeSpringHzMinMax = FVector2D(5.f, 14.f);

	// ...over this range of mouse speed (widths of the mouse's field a second).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade Spring")
	FVector2D BladeSpringMouseSpeedMinMax = FVector2D(1.f, 8.f);

	// How quickly the mouse speed it goes by follows the mouse (a second).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade Spring", meta=(ClampMin="0.1"))
	float BladeSpringMouseSpeedRate = 20.f;

	// How much the spring's swing is damped (1: it comes round without running on past). Below 1 the point swings to and
	// fro at the end of every move, the wobble the user does not want (2026-12-27): the lag behind the hand stays at 1.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade Spring", meta=(ClampMin="0.05"))
	float BladeSpringDamping = 1.f;

	// A weapon's turning weight about the hand is its mass at this share of its length out from the grip...
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade Spring", meta=(ClampMin="0.05"))
	float BladeSpringTurnShare = 0.45f;

	// ...and one of this turning weight (kg m2) is pulled round at the full rate; a heavier or longer one slower, as the square
	// root of how much lighter it is, kept within X..Y of the full rate.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade Spring", meta=(ClampMin="0.001"))
	float BladeSpringRefKgM2 = 0.12f;

	// With the spring on, the arms carry the point round the body on an arc as far out as the reach from the shoulder to the
	// grip (cm) and the weapon's length together: the arms' own spring after the mouse is slowed by the weapon's weight that
	// far out against one of BladeAimRefKg and BladeSpringRefLengthCm, so a dagger stays quick and close and a polearm
	// sweeps wide and slow, carrying more on.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade Spring", meta=(ClampMin="0", Units="cm"))
	float BladeSpringArmReachCm = 60.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade Spring", meta=(ClampMin="10", Units="cm"))
	float BladeSpringRefLengthCm = 90.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade Spring")
	FVector2D BladeSpringHeavyShareMinMax = FVector2D(0.5f, 1.25f);

	// The most the arm can turn the blade with (N m) at BladeGripRefStrength and full breath: the spring never pulls harder,
	// so a heavy blade or a weak or tired arm cannot whip it round however fast the mouse goes.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade Spring", meta=(ClampMin="0.1"))
	float BladeSpringTorqueNm = 45.f;

	// That much more with both hands on it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade Spring", meta=(ClampMin="1"))
	float BladeSpringTwoHandTorqueShare = 1.6f;

	// Out of breath the arm turns it with this share of its strength.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade Spring", meta=(ClampMin="0", ClampMax="1"))
	float BladeSpringTiredShare = 0.5f;

	// The spring never turns the blade so fast that its point goes past this (cm/s, the arm's own going counted in; 0: no
	// cap). A longsword cut turns at most about 1000-2000 degrees a second (filmed at 100 fps, science-and-fiction.org,
	// "Cutting mechanics"), the point some 1.1-1.2 m out from where it turns: about 40 m/s at the very most; 50 m/s is the
	// upper bound for any sword's point (Foell, Kiel, "Impact").
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade Spring", meta=(ClampMin="0", Units="cm/s"))
	float BladeSpringMostTipCmPerSec = 4000.f;

	// An axe or a halberd is turned the same way so its bit goes first (true), or swung as the hand holds it (false).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	bool bHaftedEdgeLead = true;
	// The bit is turned to lead when it is no further round from leading than this (degrees); further round, as when the
	// swing comes back the other way and the wrist cannot turn it over in time, the back of the head leads instead, edge on
	// all the same.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="180"))
	float HaftedBitFirstMostDegrees = 110.f;
	// Whether it is so now (bHaftedEdgeLead, and aedir.HaftedEdgeLead not 0).
	bool LeadsHaftedEdge() const;

	// Drawn across this fast (shares of the mouse's travel a second) the blade starts to cut in one turn, edge on along the
	// way it goes, instead of first turning in and then out; from the second speed on it is all one turn.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeOneTurnSpeedMin = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeOneTurnSpeedMax = 3.5f;

	// How quickly a cut goes over into the one-turn way once drawn fast, a share a second: at once, the wrist was thrown from
	// the slow way's turn to the fast one's in a frame and the swing jerked.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0.1"))
	float BladeOneTurnRiseRate = 16.f;

	// How quickly a fast cut goes back to the slow two-turn way once the mouse slows, a share a second.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeOneTurnFadeRate = 2.5f;

	// It starts to go back only once the cut has been slower than its one turn for this long: the mouse's own pace comes in
	// unevenly from frame to frame, and a cut let go of and taken up again every other frame shakes the wrist and the point.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", Units="s"))
	float BladeOneTurnHoldSeconds = 0.1f;

	// Then it goes back gathering pace over this long rather than at its full rate at once, so the blade drawn back to its
	// guard after a cut eases off from where it stopped instead of being jerked away.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", Units="s"))
	float BladeOneTurnFadeEaseSeconds = 0.2f;

	// Cut in one turn either way, the blade is bent this share of the way to sweep round level instead of standing up
	// over the head half way: its point from ahead (none of the way out) to BladeFlatCutRoundDegrees round towards behind
	// (all of it), tipped up from BladeFlatCutUpStartEnd.X ahead to .Y behind, where a slow swing lays it too.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="1"))
	float BladeFlatCutShare = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="180"))
	float BladeFlatCutRoundDegrees = 165.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	FVector2D BladeFlatCutUpStartEnd = FVector2D(0.5, -0.2);

	// In a cut in one turn the point goes this far (cm, for a body of the usual size) above the middle of the shoulders: X in
	// the middle, at the foe's neck, Y at either end of the draw, wherever the hand is. Tipped by set shares alone
	// (BladeFlatCutUpStartEnd) while the hand rose and sank on its way, the point drew a wave, a lying 8 there and back, and
	// went by the foe standing up instead of laid out at them.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	FVector2D BladeFlatCutPointUpMiddleEndCm = FVector2D(15.f, 46.f);

	// The same in both hands, whose hands go by lower before the chest.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	FVector2D BladeTwoHandFlatCutPointUpMiddleEndCm = FVector2D(15.f, 46.f);

	// ...the blade tipped no further up or down for it than this.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="80"))
	float BladeFlatCutTipMostDegrees = 35.f;

	// To lie so the forearm turns about itself as far as this off the turn it has, where the wrist alone cannot bend the blade
	// down to it, and gets there and back at BladeFlatCutRollHz.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="150"))
	float BladeFlatCutRollMostDegrees = 90.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0.5"))
	float BladeFlatCutRollHz = 8.f;

	// How much of the side's wrist bend up gives way to the level sweep.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="1"))
	float BladeFlatCutWristShare = 1.f;

	// The arm's own speed round counts this much as the mouse's towards a cut in one turn, so a swing still under way after the
	// mouse has stopped keeps its one turn.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="2"))
	float BladeOneTurnArmShare = 1.f;

	// A blade swung out costs this much stamina where a fist's punch costs PunchStaminaCost, and every quick move of it
	// (faster than PunchSlowSpeed) this much more for each whole width of the mouse's field it goes.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeSwingStaminaCost = 20.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeFastMoveStaminaPerField = 5.f;

	// Brought all the way across to the other side, a blade's wrist ends turned in this far (it turns in BladeSideInDegrees
	// up to BladeSideTurnSplit of the way, as on its own side).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeCrossTurnDegrees = 45.f;

	// Held in both hands, the second hand closes on the grip this far below the first, towards the pommel.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float TwoHandGapCm = 8.5f;

	// On a short handle the second hand comes no further down than this far past the end of the pommel, closing over it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float TwoHandPastPommelCm = 5.5f;

	// The grip is never carried further from the second arm's shoulder than this share of that arm's length, so the second
	// arm stays bent: X in the guard and at the sides, Y thrown out in the middle (as far as the thrust goes out there).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	FVector2D TwoHandSecondReachShare = FVector2D(0.88f, 0.9f);

	// The second shoulder is taken where the trunk's turn carries it this long ahead, in seconds, so a fast swing round to
	// its side does not leave the grip beyond the arm as the shoulder goes back.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="0.2", Units="s"))
	float TwoHandShoulderLeadSeconds = 0.05f;

	// ...and raised all the way, this share, so both arms go up over the head.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0.5", ClampMax="1"))
	float TwoHandSecondReachRaisedShare = 0.95f;

	// With a weapon in each hand and the mouse drawn to a side, the hand of the other side comes across after it this share of
	// the way one hand alone goes there (0: it keeps its guard, as fists do), held this much lower by the end, so the two arms
	// and blades pass clear of each other.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="1"))
	float DualCrossShare = 0.55f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="cm"))
	float DualCrossLowerCm = 10.f;

	// Held in both hands and drawn round to its own side, the blade comes in this close to the chest (in one hand
	// SideRadiusCm), so the second arm still reaches it bent.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float TwoHandSideRadiusCm = 34.f;

	// In both hands, drawn all the way round to the side of the first hand, the hands come this much lower (towards the
	// belt), eased in with the way round, as the body coils into the wind-up.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="cm"))
	float TwoHandSideDropCm = 18.f;

	// Drawn all the way round to its own side, a blade's hand is carried this far further back behind the shoulder's line
	// and this far further out, eased in with the way round, as the shoulder opens the arm out and back for the wind-up
	// (so the trunk need not wring round further for it).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="cm"))
	float BladeSideShoulderBackCm = 20.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="cm"))
	float BladeSideShoulderOutCm = 5.f;

	// ...and in both hands, the first hand (the second follows it on the grip).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="cm"))
	float BladeTwoHandSideShoulderBackCm = 12.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="cm"))
	float BladeTwoHandSideShoulderOutCm = 10.f;

	// Held in both hands and not raised, the blade is carried as a two-handed sword is: the right hand this far ahead of the
	// middle of the body, to the side (right positive) and up from it, before the hips, the blade aslant across, its point
	// turned this far out to the right and this far up (down negative). Raised, it goes as in one hand.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float TwoHandRestForwardCm = 24.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float TwoHandRestSideCm = 2.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float TwoHandRestHeightCm = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float TwoHandRestYawDegrees = 45.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float TwoHandRestPitchDegrees = 10.f;

	// ...or held low and at ease, as one who threatens nobody holds it (on; off, as set above): the hands before the belt
	// this far ahead, to the side and up from the body's middle, the blade out to the right side with its point below the
	// hands, so the arms do not tire. Measured off Half Sword's standing man: hands 88 cm up, blade 20 degrees down and
	// nearly square across the body.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	bool bTwoHandRestLow = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="cm"))
	float TwoHandRestLowForwardCm = 22.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="cm"))
	float TwoHandRestLowSideCm = 5.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="cm"))
	float TwoHandRestLowHeightCm = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="100", Units="deg"))
	float TwoHandRestLowYawDegrees = 72.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="-80", ClampMax="45", Units="deg"))
	float TwoHandRestLowPitchDegrees = -20.f;

	// The point of a long weapon, or one held crouching or beside a rising slope, is kept this far off the ground.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", Units="cm"))
	float TwoHandRestLowGroundCm = 18.f;

	// Held in both hands and thrust out fast, the elbows lift only this share of what one arm's punch lifts them.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float TwoHandPunchElbowLiftShare = 0.15f;

	// ...and the blade is thrust out this much lower at full reach, in cm.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float TwoHandPunchDropCm = 20.f;

	// ...and goes out only this share as far, the elbows kept a little bent at their sides.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float TwoHandPunchReachShare = 0.7f;

	// Carried low in both hands, the blade and the arms turn with the chest this share of the way the view turns it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float TwoHandRestFollowTwist = 1.f;

	// A polearm in the guard is held low and long: its butt this far ahead of the body's middle (behind negative), to the
	// side (right positive) and up from it (cm), behind the hip of the rear hand, the haft running from there forward this
	// far up and turned this far in across the body (degrees, right positive), so its head stands before the foe's chest.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Polearm", meta=(Units="cm"))
	float PoleGuardButtForwardCm = -8.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Polearm", meta=(Units="cm"))
	float PoleGuardButtSideCm = -20.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Polearm", meta=(Units="cm"))
	float PoleGuardButtHeightCm = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Polearm", meta=(ClampMin="-60", ClampMax="60"))
	float PoleGuardPitchDegrees = 17.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Polearm", meta=(ClampMin="-45", ClampMax="45"))
	float PoleGuardYawDegrees = 7.f;
	// ...and turned this share of the way from there on to where the view looks, its head on the place the eyes are on (a
	// foe looked at), no further round than this (degrees) either way.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Polearm", meta=(ClampMin="0", ClampMax="1"))
	float PoleGuardViewShare = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Polearm", meta=(ClampMin="0", ClampMax="90"))
	float PoleGuardViewMostDegrees = 25.f;
	// The place it is laid on lies this far below where the eyes look (cm): looking at a foe's face, the throat and chest.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Polearm", meta=(Units="cm"))
	float PoleGuardViewBelowCm = 15.f;
	// The guard gives way to the arc as the polearm is drawn round, raised or lowered: from the first share of the way out,
	// wholly by the second.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Polearm")
	FVector2D PoleGuardFadeMinMax = FVector2D(0.15f, 0.5f);
	// In that guard the wrist bends the haft on to its line this far at most (degrees; BladeWristBendDegrees otherwise).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Polearm", meta=(ClampMin="0", ClampMax="120"))
	float PoleGuardWristBendDegrees = 90.f;
	// In that guard the trunk stands turned this far (degrees; negative brings the left shoulder back), the rear hand's
	// shoulder back by the butt and the front hand's forward up the haft.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Polearm", meta=(ClampMin="-90", ClampMax="90"))
	float PoleGuardWaistDegrees = -30.f;
	// The real arms carry a long haft steeper or flatter than its pose (the far hand pulled down by its own arm's weight):
	// held still in the guard, the pose is tipped against what the haft really shows, by this share of the miss a second and
	// no further than this (degrees).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Polearm", meta=(ClampMin="0"))
	float PoleGuardTrimRate = 3.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Polearm", meta=(ClampMin="0", ClampMax="60"))
	float PoleGuardTrimMaxDegrees = 15.f;
	// The same for where the right hand really is against where the guard asks it (the haft held there by the left hand,
	// which hangs on its own arm): the hand is asked that much further the other way, by this share of the miss a second
	// and no further than this (cm).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Polearm", meta=(ClampMin="0"))
	float PoleGuardHandTrimRate = 2.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Polearm", meta=(ClampMin="0", Units="cm"))
	float PoleGuardHandTrimMaxCm = 25.f;

	// A polearm in the guard is thrust by pushing the mouse forward (up) fast: from this speed (mouse field per second) the
	// push goes into the thrust instead of raising it, all of it by the second, while the polearm is no further round or
	// up than PoleThrustAimBand.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Polearm")
	FVector2D PoleThrustSpeedMinMax = FVector2D(1.5f, 5.f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Polearm", meta=(ClampMin="0", ClampMax="1"))
	float PoleThrustAimBand = 0.15f;
	// Thrust, both hands drive the haft on along itself this far (cm), out at this rate (share per second), held out this
	// long (s) and drawn back at this rate.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Polearm", meta=(Units="cm"))
	float PoleThrustReachCm = 70.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Polearm", meta=(ClampMin="0.1"))
	float PoleThrustOutRate = 20.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Polearm", meta=(ClampMin="0", Units="s"))
	float PoleThrustHoldSeconds = 0.15f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Polearm", meta=(ClampMin="0.1"))
	float PoleThrustBackRate = 3.f;
	// The arms reaching out lift the haft as they straighten: thrust, the hands are sent this much lower at full reach (cm),
	// so the point goes on level at the foe.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Polearm", meta=(Units="cm"))
	float PoleThrustDropCm = 35.f;
	// ...and the trunk leans in after it this far at full reach (degrees), the shoulders carrying the arms on.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Polearm", meta=(ClampMin="0", ClampMax="45"))
	float PoleThrustLeanDegrees = 15.f;

	// A blade's whole arc is tipped up or down with the view, this share of its pitch and no further than these, so a blow
	// drawn across goes round the way the view looks and the arm drawn back goes back from there.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeLookTiltShare = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeLookTiltDownMaxDegrees = 60.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeLookTiltUpMaxDegrees = 40.f;

	// How far below the first hand the second closes on this blade's grip: a hand's width, but no further than just past
	// the end of its pommel.
	float GetGripGapCm(const class AAedirItemActor* Blade) const;

	// A knife or a one-handed sword: what these hands swing like a fist, one in a hand.
	static bool IsOneHandBlade(const class AAedirItemActor* Item);

	// How far (0..1) a one-hand blade's wrist has come back to its guard bend with the aim this far out across.
	static float GetEndWristNeutralShare(float AimAcross, const FVector2D& EndAim);

	// Whether a held weapon's point lags on its own spring: bBladeSpring, unless the console's aedir.BladeSpring says 0 or 1.
	bool IsBladeSpringOn() const;
	// A two-handed sword or axe, or a polearm: swung the same way, always in both hands.
	static bool IsBothHandsWeapon(const class AAedirItemActor* Item);
	// Anything these hands swing on the mouse: a one-handed blade or a weapon for both hands.
	static bool IsFistWeapon(const class AAedirItemActor* Item);
	// A long hafted weapon held in both hands: guarded low and long and thrust along its haft.
	static bool IsPoleWeapon(const class AAedirItemActor* Item);
	// The way across its haft an axe's or a halberd's bit points, in the item's own frame: the side of the head that reaches
	// further out from the haft. Zero for a blade with two edges or none.
	static FVector GetBitAxisLocal(const class AAedirItemActor* Item);
	// Where an item's drawn model ends along its length, in the world: the butt (or pommel) and the head (or point).
	static bool GetItemEnds(const class AAedirItemActor* Item, FVector& OutButt, FVector& OutHead);
	// How far a polearm is thrust out now (0..1), and how much of its low guard is held.
	float GetPoleThrust() const { return PoleThrust; }
	float GetPoleGuard() const { return PoleGuardShare; }

	// The button for an arm went down or up. An arm holding something other than a one-handed blade is left to the rest of
	// the game.
	// The first button down starts the fists where the view looks: up or down by its pitch (degrees, up positive).
	void SetHeld(EAedirHand Hand, bool bHeld, float ViewPitchDegrees = 0.f);
	// Whether an arm is up: its button held, and that arm not flinching from a hurt just now.
	bool IsHeld(EAedirHand Hand) const { return HeldNow(Index(Hand)); }
	// Whether its button is held, flinching or not.
	bool IsButtonHeld(EAedirHand Hand) const { return bHeld[Index(Hand)]; }
	// Whether the mouse steers the fists: while any button is held, even with that arm down for a moment, so the view does not
	// turn with it.
	bool IsSteering() const { return bHeld[0] || bHeld[1]; }

	// Hurt just now: that arm comes down out of the guard for this long, whatever its button says, and goes back up after if
	// it is still held; the other arm goes on. A longer one already going is kept.
	// Out of the fight for exactly this long from now (0 back in it at once).
	// A fist stopped by something it struck: the punch is over and the arm comes back in.
	// Off something that does not give it is thrown back (the way and how far, cm) before it comes on to its guard again.
	void KnockBack(EAedirHand Hand, const FVector& Off = FVector::ZeroVector);
	void Flinch(EAedirHand Hand, float Seconds) { FlinchLeft[Index(Hand)] = FMath::Max(Seconds, 0.f); }
	// Someone's hand holds this arm at that place, by that share of the struggle (0 to 1): the fist gets only so far from it
	// and is thrown out the slower. It lasts as long as it is told again every moment.
	void SetHeldBy(EAedirHand Hand, const FVector& HoldWorld, float Share)
	{
		HeldAt[Index(Hand)] = HoldWorld;
		HeldShare[Index(Hand)] = FMath::Clamp(Share, 0.f, 1.f);
		HeldLeft[Index(Hand)] = 0.15f;
	}

	// Held fully, the fist reaches no further than this from the holding hand (cm), and is thrown out this share as fast.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float HeldSlackCm = 12.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists", meta=(ClampMin="0", ClampMax="1"))
	float HeldPunchSpeedShare = 0.25f;
	bool IsFlinching(EAedirHand Hand) const { return FlinchLeft[Index(Hand)] > 0.f; }

	// The blade struck a body and met what it met: it goes on with this share of its speed (below 0 it springs back), is
	// held where it is for this long first (caught on a bone), and shudders by these joules across this way.
	void ResistBlade(EAedirHand Hand, float KeepShare, float HoldSeconds, float ShudderJoules, const FVector& ShudderWayWorld);
	// A blade stuck in something fixed, and how hard the arm strains on it now (0..1).
	bool IsBladeCaught() const { return bCaught; }
	float GetCaughtTension() const { return bCaught ? CaughtTension : 0.f; }
	// How far the wrist on a blade caught in wood is held as it was when it bit: all of it while caught, going to none over
	// BladeCaughtWristEaseSeconds once let go.
	float GetCaughtWristHold(int32 Slot) const;
	int32 GetCaughtSlot() const { return CaughtSlot; }

	// The mouse moved while a button is held (mouse axis units, up positive).
	void AddMouse(const FVector2D& Delta);

	// A one-handed blade in the right hand with the left hand empty: the right button clicked takes it in both hands or
	// back in one, held down it lets the left hand go and raises it on its own. A weapon for both hands is always held in both.
	bool CanTakeBothHands() const;
	bool NeedsBothHands() const;
	bool IsTwoHand() const { return bTwoHand; }
	void SetTwoHand(bool bInTwoHand);
	// The guard key held down (true) or let go: a weapon is kept in guard once it has been held longer than AfterSeconds.
	void SetGuardHold(bool bHold, float AfterSeconds);
	// The blade lies on another (a parry, a bind): for this long the mouse can lead the arms by no more than
	// BladeBindAimLeadShare, so the blade presses on the other as hard as the arm pushes instead of running on past it.
	void HoldBladeOn(EAedirHand Hand, float Seconds);
	// A blade that cut to the bone without the blow to go through bites into it BiteCm deep at At, the way out of the bite
	// WayOut, and stays there held by the bone (BoneBiteHoldNewtonsMinMax) until it is pulled or turned free, the hand
	// wrenched off it, or the stance let go. False if it could not be tied there.
	bool LodgeBladeInBody(EAedirHand Hand, class USkeletalMeshComponent* Body, FName Bone, const FVector& At, const FVector& WayOut, float BiteCm);
	// The body a blade in this hand is bitten into now, if any.
	const AActor* GetLodgedInBody() const { return bCaught && CaughtBody.IsValid() ? CaughtBody->GetOwner() : nullptr; }
	bool IsGuardHeld() const { return GuardHoldLimit < 0.999f; }
	void SetOffHandOut(bool bOut) { bOffHandOut = bOut; }
	// How far the left hand is on the grip of the blade in the right hand (0..1).
	float GetGripAlpha() const { return bTwoHandPaused ? 0.f : GripAlpha; }
	// Whether an arm holds a blade swung as a fist, and how far its point is to be brought round ahead (0..1).
	bool IsArmed(EAedirHand Hand) const { return bArmed[Index(Hand)]; }
	float GetBladeAhead(EAedirHand Hand) const { return BladeAhead[Index(Hand)]; }
	// How far the wrist brings a blade's point round to look ahead (0..1), and how far it bends it up (degrees, down negative).
	float GetBladeAim(EAedirHand Hand) const { return BladeAim[Index(Hand)]; }
	float GetBladeWristUp(EAedirHand Hand) const { return BladeWristUp[Index(Hand)]; }
	// Which way (world) a blade's knuckle row is to lean, turned up or down round the chest with the arm.
	FVector GetBladeLean(EAedirHand Hand) const { return BladeLean[Index(Hand)]; }
	// Which way (world) the wrist brings a blade's point round to while it looks ahead.
	FVector GetBladeAimWay(EAedirHand Hand) const { return BladeAimWay[Index(Hand)]; }
	// How far (0 to 1) the blade in this hand is cutting in one flat turn.
	float GetBladeFlat(EAedirHand Hand) const { return BladeFlat[Index(Hand)]; }
	// How the held blade's middle goes across it, against the body's own going (world, cm/s).
	FVector GetBladeGoing(EAedirHand Hand) const { return BladeGoing[Index(Hand)]; }
	// The blade's own spring for an arm this frame: how fast it pulls the blade round (Hz, 0 for none), how it is damped,
	// and the most it can turn it by (radians a second a second), from the mouse's speed, the weapon and the arm.
	float GetBladeSpringHz(EAedirHand Hand) const { return BladeSpringHzNow[Index(Hand)]; }
	float GetBladeSpringDamping() const { return BladeSpringDamping; }
	float GetBladeSpringMostAccel(EAedirHand Hand) const { return BladeSpringMostAccelNow[Index(Hand)]; }
	float GetBladeSpringMostTipCmPerSec() const { return BladeSpringMostTipCmPerSec; }
	// How far (0..1) a hand is held shut as the empty one not in use in the fight stance.
	float GetEmptyHandFist(int32 Slot) const { return EmptyHandFist[Slot & 1]; }
	// How fast the mouse goes now, in widths of its field a second.
	float GetMouseFieldSpeed() const { return MouseFieldSpeed; }
	// How hard this body's arm can turn a held blade against another (N m), by Strength and breath, for a bind.
	float GetBladePress(EAedirHand Hand) const { return BladePressNow[Index(Hand)]; }

	// Where the pose puts each arm this frame: the fist and the elbow in the world, and how far the arm is in the guard (0..1).
	bool GetArm(EAedirHand Hand, FVector& OutFistWorld, FVector& OutElbowWorld, float& OutAlpha) const;

	// Torso pitch the guard asks for, FRotator convention (forward negative).
	float GetWaistPitch() const { return WaistPitch; }
	// How far the hips sink, the knees bending, to reach down low.
	float GetHipDrop() const { return HipDrop; }
	// Torso turn the fists ask for, FRotator convention.
	float GetWaistYaw() const { return WaistYaw; }
	float GetWaistHipsYaw() const { return FMath::Clamp(WaistYaw * FMath::Clamp(WaistHipsShare, 0.f, 1.f), -WaistHipsMaxDegrees, WaistHipsMaxDegrees); }
	// How far an arm's fist is turned over about its forearm from the guard's, degrees.
	float GetFistTurn(EAedirHand Hand) const { return FistTurn[Index(Hand)]; }

	// For tests and measuring: where the arms stand across and up (-1..1) and how far out the punch is (0..1).
	FVector2D GetAim() const { return Aim; }
	// Where the mouse itself stands; the arms follow it with their weight.
	FVector2D GetMouseAim() const { return MouseAim; }
	// How far a blade now cuts in one turn rather than two (0..1).
	float GetOneTurn() const { return OneTurn; }
	// How far an arm is up in the guard, apart from the second hand holding on.
	float GetRaised(EAedirHand Hand) const { return Alpha[Index(Hand)]; }
	float GetPunch() const { return Punch; }
	// The arm the punch now goes out with (0 left, 1 right).
	int32 GetPunchSlot() const { return PunchSlot; }
	// The punch is being driven out: going out, or waiting out there for the hand.
	bool IsPunchDriving() const { return bPunchRising || bPunchWaiting || PunchArrivedLeft > 0.f; }
	// The furthest the punch went out since this was last asked, and where the mouse stood then.
	float TakePeakPunch(FVector2D& OutAimThen) { const float Peak = PeakPunch; OutAimThen = PeakAim; PeakPunch = 0.f; return Peak; }
	// How straight an arm got since this was last asked: shoulder to wrist over the length of the arm (1 = straight).
	float TakePeakStraight(EAedirHand Hand) { const float Peak = PeakStraight[Index(Hand)]; PeakStraight[Index(Hand)] = 0.f; return Peak; }
	// How far ahead of the chest the wrist got since this was last asked, in cm along the body's facing.
	float TakePeakAhead(EAedirHand Hand) { const float Peak = PeakAhead[Index(Hand)]; PeakAhead[Index(Hand)] = 0.f; return Peak; }
	// For pictures: holds the mouse and the punch where they are put (bFrozen), until let go.
	bool IsDevFrozen() const { return bDevFrozen; }
	void DevSetPose(const FVector2D& InAim, float InPunch, bool bFrozen) { Aim = InAim; MouseAim = InAim; AimSpeed = FVector2D::ZeroVector; Punch = InPunch; bDevFrozen = bFrozen; }

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	// The fists are steered where the player is; the stamina they cost is taken where the stats are kept.
	UFUNCTION(Server, Unreliable)
	void ServerSpendStamina(float Amount);
	void SpendStamina(float Amount);

	static int32 Index(EAedirHand Hand) { return Hand == EAedirHand::Left ? 0 : 1; }

	bool bHeld[2] = { false, false };
	float FlinchLeft[2] = { 0.f, 0.f };
	FVector HeldAt[2] = { FVector::ZeroVector, FVector::ZeroVector };
	float HeldShare[2] = { 0.f, 0.f };
	float HeldLeft[2] = { 0.f, 0.f };
	// Getting up, an arm the body leans on does not come up into the fight; the one kept off the ground does.
	bool bOnGround[2] = { false, false };
	// Down, falling or getting up, a one-handed blade held in both hands is kept in the one: the other hand lets go of it to
	// fall and to push off the ground, and takes hold again once the body stands.
	bool bTwoHandPaused = false;
	float BladeTrim[2] = { 0.f, 0.f };
	float BladeTrimUp[2] = { 0.f, 0.f };
	// A broken (or lost) arm does not come up at all.
	bool bArmUseless[2] = { false, false };
	// A hand broken anywhere (or lost) holds nothing: no second hand on the grip, as the grip joint itself is not made then.
	bool bHandUseless[2] = { false, false };
	bool HeldNow(int32 Slot) const { return bHeld[Slot] && FlinchLeft[Slot] <= 0.f && !bOnGround[Slot] && !bArmUseless[Slot]; }
	float Alpha[2] = { 0.f, 0.f };
	float CalmLeft = 0.f;
	FVector LastFistFromChest[2] = { FVector::ZeroVector, FVector::ZeroVector };
	// The real and the posed chest followed slowly, in the body's own frame, and whether they have been read yet.
	FVector ChestLiveSlow = FVector::ZeroVector;
	FVector ChestPosedSlow = FVector::ZeroVector;
	bool bChestSlowKnown = false;
	// How far round the fists are held off the body's frame (degrees about the upright), and the body's yaw last frame.
	float ViewHoldYaw = 0.f;
	float ViewHoldBodyYawWas = 0.f;
	bool bViewHoldKnown = false;
	// How far the fists are carried on off their aim by the body's change of going (world, cm), how fast that changes, and
	// the body's going last frame.
	FVector MomentumCarry = FVector::ZeroVector;
	FVector MomentumCarryRate = FVector::ZeroVector;
	FVector MomentumBodyWas = FVector::ZeroVector;
	bool bMomentumKnown = false;
	// Where the fists were last placed round (the steadied chest), for the hand-move log.
	FVector FistChestWas = FVector::ZeroVector;
	float BladePunchEased = 0.f;
	float BladePunchEasedRate = 0.f;
	FVector LastElbowFromChest[2] = { FVector::ZeroVector, FVector::ZeroVector };
	bool bLastShown[2] = { false, false };
	// How far each arm is the fists' to pose: up, or carried in both hands.
	float ShownAlpha[2] = { 0.f, 0.f };
	FVector FistWorld[2] = { FVector::ZeroVector, FVector::ZeroVector };
	FVector KnockOff[2] = { FVector::ZeroVector, FVector::ZeroVector };
	float KnockOffLeft[2] = { 0.f, 0.f };
	FVector ElbowWorld[2] = { FVector::ZeroVector, FVector::ZeroVector };
	// How near each arm is sent to the end of where it can go, by the mouse's field (0 inside, 1 at its edge).
	float ReachEnd[2] = { 0.f, 0.f };
	// How near the edge of its field the mouse was the frame before, for how fast it comes at it.
	float FieldEdgeWas[2] = { 0.f, 0.f };
	FVector2D Aim = FVector2D::ZeroVector;
	// Where the mouse has put the arms to go, and how fast they are on their way there.
	FVector2D MouseAim = FVector2D::ZeroVector;
	// The guard key: whether it is down, for how long, after how long it keeps the guard, and how far out the aim may go now.
	bool bGuardHoldDown = false;
	float GuardHoldFor = 0.f;
	float GuardHoldAfter = 0.f;
	float GuardHoldLimit = 1.f;
	// How much longer the blade is held to pressing on another.
	float BladeBindLeft = 0.f;
	FVector2D AimSpeed = FVector2D::ZeroVector;
	FVector2D PendingMouse = FVector2D::ZeroVector;
	// Mouse movement not yet let through the easing.
	FVector2D MouseCarry = FVector2D::ZeroVector;
	float Punch = 0.f;
	// How far the blade cuts in one turn now, from how fast it was last drawn across.
	float OneTurn = 0.f;
	float OneTurnSlowFor = 0.f;
	// The arm the punch belongs to: the one that was drawn back on the side the mouse last came in from.
	int32 PunchSlot = 1;
	float WaistPitch = 0.f;
	float WaistYaw = 0.f;
	float WaistYawRate = 0.f;
	float FistTurn[2] = { 0.f, 0.f };
	// For aedir.EdgeLog: where each held blade's middle was last frame.
	FVector EdgeMiddleWas[2] = { FVector::ZeroVector, FVector::ZeroVector };
	TWeakObjectPtr<const AAedirItemActor> EdgeItemWas[2];
	FVector BladeGoing[2] = { FVector::ZeroVector, FVector::ZeroVector };
	// How far the wrist is bent up to keep the held blade off the ground (degrees).
	float BladeGroundLift[2] = { 0.f, 0.f };
	FVector EdgeAxisWas[2] = { FVector::ForwardVector, FVector::ForwardVector };
	// For aedir.SwingLog: where each held blade's point was last frame, against the body.
	FVector SwingTipWas[2] = { FVector::ZeroVector, FVector::ZeroVector };
	void MeasureBladeGoing(float DeltaTime);
	void LogHandMove(float DeltaTime);
	// For aedir.BladeMeetLog: how the player's blade lies against every other blade in a hand, each frame.
	void LogBladeMeet(float DeltaTime);
	// The side of the other blade the player's lay on the frame before, and how long they have been touching.
	TMap<TWeakObjectPtr<const class AAedirItemActor>, float> BladeMeetSideWas;
	TMap<TWeakObjectPtr<const class AAedirItemActor>, float> BladeMeetTouchFor;
	// Each hand's turn on what it holds the frame before, for the log.
	FQuat HandOnItemWas[2] = { FQuat::Identity, FQuat::Identity };
	// How deep the held blade lies in something fixed that stops it (cm), the way out of it, and what it is.
	float MeasureBladeInFixed(const AAedirItemActor* Item, FVector& OutWayOut, UPrimitiveComponent*& OutThing) const;
	// A blade stuck in something fixed: where on it it bit (cm up from the grip), the place in the world the wood holds it
	// at and the blade's turn then, the way out of the wood, how deep it bit (cm), how hard the wood holds it (N) and how
	// long it has been found out of it.
	bool bCaught = false;
	int32 CaughtSlot = 1;
	float CaughtAlongCm = 0.f;
	FVector CaughtAnchor = FVector::ZeroVector;
	FQuat CaughtTurn = FQuat::Identity;
	FVector CaughtNormal = FVector::ZeroVector;
	float CaughtBiteCm = 0.f;
	float CaughtHoldNewtons = 0.f;
	int32 CaughtClearFrames = 0;
	TWeakObjectPtr<const UPrimitiveComponent> CaughtThing;
	// How hard the wood pulls on the blade now (N) against how hard it can (0..1), how far the blade has been drawn out of
	// the bite and shifted and turned from it (cm, cm, degrees), the most of the pull, and how long the hand has been pulled
	// past its grip.
	float CaughtTension = 0.f;
	float CaughtPullNewtons = 0.f;
	float CaughtOutCm = 0.f;
	float CaughtShiftCm = 0.f;
	float CaughtTurnDegrees = 0.f;
	float CaughtPullMost = 0.f;
	// How long the blade has been caught (s).
	float CaughtFor = 0.f;
	// How long since a caught blade was let go (s), for the wrist that held it.
	float CaughtLetGoAge = 1000.f;
	// The blade that bit, passing the world until it is clear of the wood, and how long it has been coming clear.
	TWeakObjectPtr<AAedirItemActor> CaughtItem;
	// Bitten into a body's bone rather than fixed wood: the body and the bone, and where it holds the blade, the way out and
	// the blade's turn, all in the bone's own frame; whether the blade coming clear came out of a body.
	TWeakObjectPtr<class USkeletalMeshComponent> CaughtBody;
	// How long a body dragging the lodged blade away has outpulled the hand.
	float CaughtWrenchFor = 0.f;
	FName CaughtBone;
	FVector CaughtAnchorLocal = FVector::ZeroVector;
	FVector CaughtNormalLocal = FVector::ZeroVector;
	FQuat CaughtTurnLocal = FQuat::Identity;
	bool bClearingFromBody = false;
	// The wood's hold on the blade: joins the hand holding it to the world where it bit, as a spring of bounded strength.
	UPROPERTY(Transient)
	TObjectPtr<class UPhysicsConstraintComponent> CaughtJoint;
	float ClearingFor = 0.f;
	// A blade checked by a bone: the arms are held where they were for this long more.
	float BladeHoldLeft = 0.f;
	FVector2D BladeHoldAim = FVector2D::ZeroVector;
	// A blade pressed on something fixed: how far it is held so (0 to 1), how long it still counts as touching, where the arms
	// were as it stopped and the way into the thing, both in the mouse's field.
	float BladePress = 0.f;
	float BladePressLeft = 0.f;
	FVector2D BladePressAim = FVector2D::ZeroVector;
	FVector2D BladePressWay = FVector2D(1.0, 0.0);
	FVector2D PressKeep(const FVector2D& Wanted) const;
	void HoldPress(int32 Slot, const class AAedirItemActor* Item, float DeltaTime);
	// The same with the arms' force capped, for either arm and against whatever it meets.
	void HoldPressCapped(int32 Slot, const class AAedirItemActor* Item, float DeltaTime, class UAedirBodyControlComponent* Body);
	UFUNCTION()
	void OnArmHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComponent, FVector NormalImpulse, const FHitResult& Hit);
	void ReadArmHits(float DeltaTime);
	// Gathered through the physics step, and as read at the frame after: how hard each arm presses on what (N).
	float ArmHitImpulse[2] = { 0.f, 0.f };
	float ArmHitBiggest[2] = { 0.f, 0.f };
	TWeakObjectPtr<UPrimitiveComponent> ArmHitWith[2];
	float ArmTouchNewtons[2] = { 0.f, 0.f };
	TWeakObjectPtr<UPrimitiveComponent> ArmTouchWith[2];
	bool bArmHitsHeard = false;
	TWeakObjectPtr<UPrimitiveComponent> ArmHitsHeardOn[2];
	// Dev: how many touches were told of since the start, all of them and those of each arm.
	int32 ArmHitsAnyCount = 0;
	int32 ArmHitsHeardCount[2] = { 0, 0 };
	// How far each arm presses rather than moves (0 to 1), how long that still holds, and where its end was the frame before.
	float PressShare[2] = { 0.f, 0.f };
	float PressShareLeft[2] = { 0.f, 0.f };
	FVector PressEndWas[2] = { FVector::ZeroVector, FVector::ZeroVector };
	bool bPressEndKnown[2] = { false, false };
	bool bPressStuck = false;
	// Meets and catches on fixed things, and holds or lets go of a blade caught in one; the hand and trunk shown straining.
	void UpdateBladeOnFixed(float DeltaTime);
	// The blade spring's rate and strength for each arm from the mouse's speed, the weapon and the arm (BladeSpring...).
	void UpdateBladeSpring(float DeltaTime);
	// The mouse's speed this frame before smoothing, and smoothed, in widths of its field a second.
	float MouseFieldSpeedRaw = 0.f;
	float MouseFieldSpeed = 0.f;
	float BladeSpringHzNow[2] = { 0.f, 0.f };
	float BladeSpringMostAccelNow[2] = { 0.f, 0.f };
	float BladePressNow[2] = { 0.f, 0.f };
	void MeetFixed(int32 Slot, const AAedirItemActor* Item, const FHitResult& Hit, float AlongCm, const FVector& Came);
	void HoldArmInFixed(int32 Slot, float Share) const;
	bool BiteBladeInFixed(int32 Slot, const AAedirItemActor* Item, float AlongCm, const FVector& At, const FVector& Sink, const FVector& Normal, float Deep, class USkeletalMeshComponent* IntoBody = nullptr, FName IntoBone = NAME_None);
	void LetGoCaught(const TCHAR* Why);
	void StartShudder(float Joules, const FVector& Way);
	// The arms' aim the blade shown now was posed from, and the one before it; where three places along each blade were then.
	FVector2D AimShown[2] = { FVector2D::ZeroVector, FVector2D::ZeroVector };
	FVector BladePointsWas[2][4];
	// How fast each of those places went the frame before (cm/s, against the world): what struck is stopped at the surface
	// by the bodies' own collision within the frame it meets it, so it came in as fast as it went then.
	FVector BladePointsGoingWas[2][4];
	// Where on the blade, off its line, the place that meets something lies (item frame): an axe's bit stands out from the haft.
	FVector MeetOffLine = FVector::ZeroVector;
	FVector CaughtOffLine = FVector::ZeroVector;
	// The middle of an axe's bit in the item's own frame, or zero for a blade without one.
	FVector GetBitEdgeLocal(const class AAedirItemActor* Item) const;
	bool bBladePointsKnown[2] = { false, false };
	// A shudder going through the blade after it was stopped hard: how long it has left, how big it was and across which way.
	float ShudderLeft = 0.f;
	float ShudderSize = 0.f;
	FVector ShudderWay = FVector::ZeroVector;
	bool bArmed[2] = { false, false };
	float BladeAhead[2] = { 0.f, 0.f };
	float BladeAim[2] = { 0.f, 0.f };
	// How far each was raised, going back to nothing over BladeCarryRaisedSeconds.
	float BladeRaisedLately[2] = { 0.f, 0.f };
	float BladeWristUp[2] = { 0.f, 0.f };
	FVector BladeLean[2] = { FVector::UpVector, FVector::UpVector };
	FVector BladeAimWay[2] = { FVector::ForwardVector, FVector::ForwardVector };
	float BladeFlat[2] = { 0.f, 0.f };
	bool bTwoHand = false;
	bool bOffHandOut = false;
	float GripAlpha = 0.f;
	float PeakPunch = 0.f;
	float PeakStraight[2] = { 0.f, 0.f };
	float PeakAhead[2] = { 0.f, 0.f };
	float PunchHoldLeft = 0.f;
	// Waiting out there for the real hand to arrive: how long so far, how near it came, whether it has, the hold left after.
	bool bPunchWaiting = false;
	float PunchWaitFor = 0.f;
	float PunchHandLastCm = 0.f;
	int32 PunchStalledFrames = 0;
	bool bPunchRising = false;
	float PunchArrivedLeft = 0.f;
	FVector2D PeakAim = FVector2D::ZeroVector;
	// A polearm's thrust: how far out, how far it is wanted, how long it is held out yet; and how much of its guard is held.
	float PoleThrust = 0.f;
	float PoleThrustWanted = 0.f;
	float PoleThrustHoldLeft = 0.f;
	// The thrust could go no further out last frame (out of breath): it is held where it got to and drawn back as if there.
	bool bPoleThrustStalled = false;
	// The weapon each hand held when its spring was last told of, so a new one is told once.
	TWeakObjectPtr<const class AAedirItemActor> BladeSpringToldItem[2];
	// Whether the spring was on when each hand's weapon was last told of, so turning it on or off tells it again.
	bool bBladeSpringTold[2] = { false, false };
	// How far each hand is held shut as the empty one not in use in the fight stance (EmptyHandFistSeconds).
	float EmptyHandFist[2] = { 0.f, 0.f };
	// The pitch the blade hangs at in both hands at ease, eased as the ground under its point changes (none yet: -1000).
	float TwoHandRestPitchNow = -1000.f;
	float PoleGuardShare = 0.f;
	// How far the polearm's guard pose is tipped down (degrees) for the haft to lie as asked.
	float PoleTrimDown = 0.f;
	// And how far its right hand is asked off its guard place, in the body's own frame (cm).
	FVector PoleHandTrim = FVector::ZeroVector;
	bool bDevFrozen = false;
	float HipDrop = 0.f;
};
