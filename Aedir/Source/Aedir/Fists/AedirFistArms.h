#pragma once

#include "CoreMinimal.h"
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

	// A weapon held up in the middle is held with the body turned this many degrees to the weapon's side, that side drawn
	// back, not square to the foe. Drawn to the other side the waist goes from there to BladeWaistTurnDegrees the other way.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeGuardWaistDegrees = 28.f;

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
	float MouseSmoothSeconds = 0.03f;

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
	float TwoHandAimDamping = 0.5f;

	// Swung in both hands the blade may run on round this share of a field past the end of the mouse's field, carried by
	// its own weight, before the arms bring it back: a swing let go of rather than a blade set down at the side.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="0.6"))
	float TwoHandRunOnShare = 0.3f;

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
	// on to BladeSideOutDegrees the other way, the blade opening out to the side. At 0.5 the point already stood up near
	// 47 degrees by 60% of the way; from 0.65 on it stays near level there, as in the middle.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0.01", ClampMax="0.99"))
	float BladeSideTurnSplit = 0.65f;

	// In both hands the wrist's second step starts this share of the way out instead (BladeSideTurnSplit in one hand), and
	// goes from the one turn to the other eased in and out rather than quickly at first, so the second hand on the grip is
	// not flung round with it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0.01", ClampMax="0.99"))
	float BladeTwoHandTurnSplit = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	bool bBladeTwoHandEasedTurn = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeSideInDegrees = 50.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeSideOutDegrees = 40.f;

	// Past the middle of the way to its own side the wrist leaves its turn in quickly at first (1 evenly, 2 at twice the
	// speed at the start), so the point swings out and away from the head before the arm comes up beside it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeSideOutEase = 3.f;

	// The wrist bends up (towards the thumb, the point going back over the forearm) or down (towards the little finger,
	// the point going on along the forearm), in degrees, up positive, without turning the hand about the forearm: up
	// this far drawn all the way round to either side (from the middle of the way there on), up this far raised all the
	// way and down this far lowered all the way, so it reaches the ground.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeSideWristUpDegrees = 50.f;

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
	// point, as a rod this thick (cm, radius); a surface facing up more than BladeFixedGroundNormalZ is the ground, which the
	// stance keeps it over already.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0", Units="cm"))
	float BladeFixedFromCm = 12.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0.1", Units="cm"))
	float BladeFixedRadiusCm = 1.f;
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

	// Caught, the blade stays where it bit while the mouse goes on: the arm strains after the mouse, the tension rising
	// from none to all the arm has as the mouse gets BladeCaughtFullTensionField (mouse fields) away from where the arms
	// are held.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0.01"))
	float BladeCaughtFullTensionField = 0.35f;

	// Pulled back out the way it went in at more than BladeWrenchLeastTension, the effort mounts by the tension past that;
	// once it comes to BladeWrenchEffortMinMax (seconds of a full pull, for the shallowest bite and the deepest) the blade is
	// wrenched out. A strong arm gets there sooner: Strength over BladeWrenchRefStrength, kept within
	// BladeWrenchStrengthShareMinMax; out of breath, BladeWrenchTiredShare as fast; a heavier blade, by its weight against
	// BladeAimRefKg, as its swing is.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0", ClampMax="1"))
	float BladeWrenchLeastTension = 0.3f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught")
	FVector2D BladeWrenchEffortMinMax = FVector2D(0.12f, 0.45f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="1"))
	float BladeWrenchRefStrength = 50.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught")
	FVector2D BladeWrenchStrengthShareMinMax = FVector2D(0.5f, 1.6f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0", ClampMax="1"))
	float BladeWrenchTiredShare = 0.5f;

	// Wrenched out it comes away at this many mouse fields a second the way it was pulled.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0"))
	float BladeWrenchJoltSpeed = 2.5f;

	// Forced on into the wood or across it, not back out, at more than this tension for this long, the hand loses its grip
	// and lets the weapon fall.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0", ClampMax="1"))
	float BladeCaughtDropTension = 0.95f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0", Units="s"))
	float BladeCaughtDropSeconds = 1.5f;

	// Straining, the hand gives this far (cm) after the mouse at full tension, the trunk leans that way this many degrees
	// across and up or down, and the hand trembles this far (cm) this many times a second.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0", Units="cm"))
	float BladeCaughtGiveCm = 3.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(Units="deg"))
	float BladeCaughtLeanAcrossDegrees = 14.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(Units="deg"))
	float BladeCaughtLeanUpDownDegrees = 8.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0", Units="cm"))
	float BladeCaughtTrembleCm = 0.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0"))
	float BladeCaughtTrembleHz = 17.f;

	// Held where it bit, it is kept that deep: found deeper or shallower by more than this (cm) the hand is eased back out
	// or in by this share of the difference each frame, no further than BladeCaughtMostShiftCm from where it bit. Found
	// out of the wood for BladeCaughtOutFrames frames running, or with the hand kept further than BladeCaughtMostReachCm
	// from the shoulder (the body went away from it), it has come out.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0", Units="cm"))
	float BladeCaughtDepthSlackCm = 2.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0", ClampMax="1"))
	float BladeCaughtDepthEase = 0.25f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0", Units="cm"))
	float BladeCaughtMostShiftCm = 8.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="1"))
	int32 BladeCaughtOutFrames = 6;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="10", Units="cm"))
	float BladeCaughtMostReachCm = 75.f;

	// The share of the arm's going the wood takes as the blade bites into it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0", ClampMax="1"))
	float BladeBiteStopShare = 1.f;
	// Held in the wood, the blade turns on where it bit no further than this either way, and about its own length no
	// further than this (degrees).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0", ClampMax="45"))
	float BladeCaughtSwingDegrees = 6.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade|Caught", meta=(ClampMin="0", ClampMax="45"))
	float BladeCaughtTwistDegrees = 4.f;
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
	// hand alone and in both) at BladeCrossWristUpPeak of the way and back to none at the end, so the point stays on the foe
	// ahead; it is not bent down going by the head there (BladeSweepWristDownDegrees).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="deg"))
	float BladeAloneCrossWristUpDegrees = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="deg"))
	float BladeTwoHandCrossWristUpDegrees = 15.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0.01", ClampMax="0.99"))
	float BladeCrossWristUpPeak = 0.6f;

	// In both hands, drawn round to its own side, the wrist bends up only this far by the end (BladeSideWristUpDegrees in
	// one): further, the blade came to lie back along the second hand's forearm, and that hand turned right over on the grip.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="deg"))
	float BladeTwoHandSideWristUpDegrees = 50.f;

	// In both hands, drawn round to its own side, the wrist's second turn ends turned out only this far (BladeSideOutDegrees
	// in one): further, the second hand had to twist round its forearm by most of a half turn to stay on the grip.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="deg"))
	float BladeTwoHandSideOutDegrees = 50.f;

	// In both hands, drawn round to its own side, the wrist turns in this far by the split (BladeSideInDegrees in one), so the
	// point stays on the foe ahead and does not rise.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="deg"))
	float BladeTwoHandSideInDegrees = 70.f;

	// Drawn slowly from the middle towards its own side, the wrist bends up as far as this by the split (in one hand alone,
	// and in both) and stays so until the side's own bend (BladeSideWristUpDegrees) passes it, so the point keeps looking
	// ahead at the foe as the hand goes out; it is not bent down going there (BladeSweepWristDownDegrees).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="deg"))
	float BladeOwnSideWristUpDegrees = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="deg"))
	float BladeTwoHandOwnSideWristUpDegrees = 10.f;

	// Drawn slowly across to the other side, from X of the way the wrist bends the blade down, most (BladeCrossWristDownDegrees)
	// at Y and back to none at Z, so going round there the blade passes clear of the own head.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="deg"))
	float BladeCrossWristDownDegrees = 25.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	FVector BladeCrossWristDownStartPeakEnd = FVector(0.6f, 0.8f, 1.f);

	// From that peak on to the end the wrist comes back up and on past straight, bending the blade up this far by the end of
	// the way across, its point raised clear over the own head.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="deg"))
	float BladeCrossEndWristUpDegrees = 25.f;

	// In both hands, brought across to the other side, the wrist's second turn ends turned this far (BladeCrossTurnDegrees in
	// one): from all the way in it went round 120 degrees there, and the second hand, the blade near along its forearm,
	// was turned round twice as fast as the first.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(Units="deg"))
	float BladeTwoHandCrossTurnDegrees = 45.f;

	// Brought across to the other side a blade's wrist turns out this far by BladeSideTurnSplit of the way, the point kept
	// on the other, then back in to BladeCrossTurnDegrees at the end, the blade reaching from the other side round back.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeCrossInDegrees = -90.f;

	// A blade held in one hand alone goes this share of the way across past the middle (a fist SingleArmAcrossShare).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeAloneAcrossShare = 1.f;

	// Drawn over to the other side, a blade goes round only this share of the arc a fist would, so it does not reach as far.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeCrossArcShare = 0.9f;

	// Over at the other side a blade's hand comes in this close to the chest (a fist SideRadiusCm), so the elbow stays bent.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float BladeCrossRadiusCm = 31.f;

	// A blade in one hand brought across to the other side points its elbow this way (forward, out to its own side, up, in
	// the body's frame), BladeCrossElbowShare of the way from where the guard has it, by the time it is SingleArmAcrossShare
	// of the way over: out before the chest and down, away from the body, rather than back in against it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	FVector BladeCrossElbowWay = FVector(0.7f, 0.f, -0.7f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="1"))
	float BladeCrossElbowShare = 0.8f;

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

	// An arm held up in the guard, or on the grip, may bend its elbow this far round to either side of the way the elbow
	// folds (degrees); further round, the upper arm is turned about its length until it is no further, so the arm never
	// bends backwards, the hand kept as it is.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists")
	float ElbowHingeFreeDegrees = 60.f;

	// A swung blade is turned in the hand about its own length so an edge goes first along the way its middle goes in the
	// pose, the wrist turning it at most this far (degrees), from no turn at the lower speed of the middle (cm/s) to all of it
	// at the upper one, following that turn at this rate a second. Only a real swing is that fast: below it the blade held up
	// or moved slowly would be turned back and forth by its own small motions and the wrist would seem to shake.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="180"))
	float BladeEdgeLeadMaxDegrees = 150.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	FVector2D BladeEdgeLeadSpeedMinMax = FVector2D(150.f, 400.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0.1"))
	float BladeEdgeLeadRate = 60.f;

	// And never faster than this (degrees a second), so where the way the middle goes turns over at once the blade is turned
	// round over a moment and not in a frame.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="1", Units="deg"))
	float BladeEdgeLeadMaxDegreesPerSecond = 1200.f;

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
	float BladeCrossTurnDegrees = 30.f;

	// Held in both hands, the second hand closes on the grip this far below the first, towards the pommel.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float TwoHandGapCm = 8.5f;

	// On a short handle the second hand comes no further down than this far past the end of the pommel, closing over it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float TwoHandPastPommelCm = 5.5f;

	// The second arm's elbow points at least this share out to its own side (0 straight down or back, 1 straight out), so
	// it never bends in through the chest.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float TwoHandElbowOutShare = 0.f;

	// Brought across past its own shoulder, the second elbow stays this far before the shoulder, out of the chest.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float TwoHandElbowFrontCm = 18.f;

	// Drawn round to the right in both hands, the second elbow rises this much more at the end, in cm, so its forearm comes
	// to the grip along it and the wrist is not bent over.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float TwoHandElbowRiseCm = 6.f;

	// Drawn all the way round to the right the second elbow hangs down at its own side by this share, rather than standing
	// up in the air where the first elbow's mirror has it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="1"))
	float TwoHandElbowRightHangShare = 0.3f;

	// The grip is never carried further from the second arm's shoulder than this share of that arm's length, so the second
	// arm stays bent: X in the guard and at the sides, Y thrown out in the middle (as far as the thrust goes out there).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	FVector2D TwoHandSecondReachShare = FVector2D(0.8f, 0.88f);

	// The second shoulder is taken where the trunk's turn carries it this long ahead, in seconds, so a fast swing round to
	// its side does not leave the grip beyond the arm as the shoulder goes back.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="0.2", Units="s"))
	float TwoHandShoulderLeadSeconds = 0.05f;

	// ...and raised all the way, this share, so both arms go up over the head.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0.5", ClampMax="1"))
	float TwoHandSecondReachRaisedShare = 0.95f;

	// Carried low in both hands, the second elbow stays at least this far below its shoulder, in cm, however the view turns.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float TwoHandRestElbowBelowShoulderCm = 29.f;

	// The furthest the second hand turns at the wrist off the line its forearm gives it to close on the grip, in degrees (at
	// 32 it lay 28 degrees across the grip at rest, crooked to the carrying hand; at 60, 7):
	// past it the hand would turn into the blade.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float TwoHandWristMaxDegrees = 180.f;

	// The second hand on the grip turns about its own forearm to take hold at most the first this far one way (as the blade
	// goes round to the carrying hand's side) and the second the other, and goes on from the turn it had: past half a turn
	// the shortest way round flipped to the other side and the hand went right round.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="179", Units="deg"))
	float TwoHandPalmMaxTurnDegrees = 179.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="179", Units="deg"))
	float TwoHandPalmMaxTurnBackDegrees = 179.f;

	// The further the second hand is off its hold on the grip, the less its wrist reaches for it, not at all from this far off
	// (starting 50 degrees before).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="60", ClampMax="180", Units="deg"))
	float TwoHandWristLetGoDegrees = 180.f;

	// The second hand turns its palm round its forearm to its hold on the grip only as far as that way is clear: not at all
	// with the hold's palm this little off along the forearm (share of it across), wholly from 0.4 more.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade", meta=(ClampMin="0", ClampMax="0.6"))
	float TwoHandPalmUnclearShare = 0.f;

	// Held in both hands and drawn round to its own side, the blade comes in this close to the chest (in one hand
	// SideRadiusCm), so the second arm still reaches it bent.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fists|Blade")
	float TwoHandSideRadiusCm = 34.f;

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
	// A two-handed sword or axe, or a polearm: swung the same way, always in both hands.
	static bool IsBothHandsWeapon(const class AAedirItemActor* Item);
	// Anything these hands swing on the mouse: a one-handed blade or a weapon for both hands.
	static bool IsFistWeapon(const class AAedirItemActor* Item);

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
	int32 GetCaughtSlot() const { return CaughtSlot; }

	// The mouse moved while a button is held (mouse axis units, up positive).
	void AddMouse(const FVector2D& Delta);

	// A one-handed blade in the right hand with the left hand empty: the right button clicked takes it in both hands or
	// back in one, held down it lets the left hand go and raises it on its own. A weapon for both hands is always held in both.
	bool CanTakeBothHands() const;
	bool NeedsBothHands() const;
	bool IsTwoHand() const { return bTwoHand; }
	void SetTwoHand(bool bInTwoHand);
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
	// How the held blade's middle goes across it, against the body's own going (world, cm/s).
	FVector GetBladeGoing(EAedirHand Hand) const { return BladeGoing[Index(Hand)]; }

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
	bool HeldNow(int32 Slot) const { return bHeld[Slot] && FlinchLeft[Slot] <= 0.f && !bOnGround[Slot] && !bArmUseless[Slot]; }
	float Alpha[2] = { 0.f, 0.f };
	float CalmLeft = 0.f;
	FVector LastFistFromChest[2] = { FVector::ZeroVector, FVector::ZeroVector };
	FVector LastElbowFromChest[2] = { FVector::ZeroVector, FVector::ZeroVector };
	bool bLastShown[2] = { false, false };
	// How far each arm is the fists' to pose: up, or carried in both hands.
	float ShownAlpha[2] = { 0.f, 0.f };
	FVector FistWorld[2] = { FVector::ZeroVector, FVector::ZeroVector };
	FVector KnockOff[2] = { FVector::ZeroVector, FVector::ZeroVector };
	float KnockOffLeft[2] = { 0.f, 0.f };
	FVector ElbowWorld[2] = { FVector::ZeroVector, FVector::ZeroVector };
	FVector2D Aim = FVector2D::ZeroVector;
	// Where the mouse has put the arms to go, and how fast they are on their way there.
	FVector2D MouseAim = FVector2D::ZeroVector;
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
	// How deep the held blade lies in something fixed that stops it (cm), the way out of it, and what it is.
	float MeasureBladeInFixed(const AAedirItemActor* Item, FVector& OutWayOut, UPrimitiveComponent*& OutThing) const;
	// A blade stuck in something fixed: held where it bit (the arms' aim then), the way back out (aim), how deep it bit (cm),
	// the effort spent pulling it out so far, the strain now (0..1) and how long it has been forced on the wrong way.
	bool bCaught = false;
	int32 CaughtSlot = 1;
	FVector2D CaughtAim = FVector2D::ZeroVector;
	FVector2D CaughtOut = FVector2D::ZeroVector;
	float CaughtBiteCm = 0.f;
	float CaughtEffort = 0.f;
	float CaughtTension = 0.f;
	float CaughtPull = 0.f;
	float CaughtDropFor = 0.f;
	int32 CaughtClearFrames = 0;
	TWeakObjectPtr<const UPrimitiveComponent> CaughtThing;
	// Where the hand holding it is kept in the world: where it was as it bit, that much further in, and where that was.
	FVector CaughtHandWorld = FVector::ZeroVector;
	FVector CaughtNormal = FVector::ZeroVector;
	FVector CaughtHandStart = FVector::ZeroVector;
	// The blade that bit, passing the world until it is clear of the wood, and how long it has been coming clear.
	TWeakObjectPtr<AAedirItemActor> CaughtItem;
	// What joins the hand on a caught blade to the world while the wood holds it.
	UPROPERTY(Transient)
	TObjectPtr<class UPhysicsConstraintComponent> CaughtJoint;
	float ClearingFor = 0.f;
	// A blade checked by a bone: the arms are held where they were for this long more.
	float BladeHoldLeft = 0.f;
	FVector2D BladeHoldAim = FVector2D::ZeroVector;
	// Meets and catches on fixed things, and holds or lets go of a blade caught in one; the hand and trunk shown straining.
	void UpdateBladeOnFixed(float DeltaTime);
	void MeetFixed(int32 Slot, const AAedirItemActor* Item, const FHitResult& Hit, float AlongCm, const FVector& Came);
	void HoldArmInFixed(int32 Slot, float Share) const;
	bool PinBladeInFixed(int32 Slot, const AAedirItemActor* Item, float AlongCm, const FVector& At, const FVector& Sink);
	void LetGoCaught(const TCHAR* Why);
	void StartShudder(float Joules, const FVector& Way);
	// The arms' aim the blade shown now was posed from, and the one before it; where three places along each blade were then.
	FVector2D AimShown[2] = { FVector2D::ZeroVector, FVector2D::ZeroVector };
	FVector BladePointsWas[2][3];
	bool bBladePointsKnown[2] = { false, false };
	// A shudder going through the blade after it was stopped hard: how long it has left, how big it was and across which way.
	float ShudderLeft = 0.f;
	float ShudderSize = 0.f;
	FVector ShudderWay = FVector::ZeroVector;
	bool bArmed[2] = { false, false };
	float BladeAhead[2] = { 0.f, 0.f };
	float BladeAim[2] = { 0.f, 0.f };
	float BladeWristUp[2] = { 0.f, 0.f };
	FVector BladeLean[2] = { FVector::UpVector, FVector::UpVector };
	FVector BladeAimWay[2] = { FVector::ForwardVector, FVector::ForwardVector };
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
	bool bDevFrozen = false;
	float HipDrop = 0.f;
};
