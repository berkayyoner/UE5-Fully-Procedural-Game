#pragma once

#include "CoreMinimal.h"
#include "Audio/AedirSfxSubsystem.h"
#include "Components/ActorComponent.h"
#include "Combat/AedirCombatTypes.h"
#include "Engine/NetSerialization.h"
#include "Items/AedirItemTypes.h"
#include "AedirCombatComponent.generated.h"

class AActor;
class AAedirCreature;
class AAedirItemActor;
class UPrimitiveComponent;
struct FHitResult;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FAedirHitDealt, AAedirCreature*, Victim, float, Damage);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FAedirImpact, AActor*, Victim, FName, Bone, float, Energy, float, Damage);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FAedirClash, AAedirCreature*, Other);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FAedirKick, AAedirCreature*, Victim);

USTRUCT(BlueprintType)
struct AEDIR_API FAedirSwingState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Aedir|Combat")
	bool bActive = false;

	UPROPERTY(BlueprintReadOnly, Category="Aedir|Combat")
	EAedirSwingType Type = EAedirSwingType::Jab;

	UPROPERTY(BlueprintReadOnly, Category="Aedir|Combat")
	float Elapsed = 0.f;

	UPROPERTY(BlueprintReadOnly, Category="Aedir|Combat")
	float Duration = 0.f;

	// Swing direction in view space: X is mouse right, Y is mouse up, normalized. Scripted swings leave it zero.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Combat")
	FVector2D Direction = FVector2D::ZeroVector;
};

// Compact arm state replicated from the server. Remote proxies and the owning client read it.
USTRUCT()
struct AEDIR_API FAedirArmNetState
{
	GENERATED_BODY()

	UPROPERTY()
	FVector_NetQuantize HandWorld = FVector::ZeroVector;

	UPROPERTY()
	FVector_NetQuantize10 HandVelocity = FVector::ZeroVector;

	UPROPERTY()
	uint8 Active = 0;
};

// Compact kick state replicated from the server. Remote machines need the leg and the start point to draw the kick.
USTRUCT()
struct AEDIR_API FAedirKickNetState
{
	GENERATED_BODY()

	UPROPERTY()
	bool bActive = false;

	UPROPERTY()
	bool bLeftLeg = false;

	UPROPERTY()
	float Elapsed = 0.f;

	// Foot world location at the start of the kick. The foot returns here at the end of the arc.
	UPROPERTY()
	FVector_NetQuantize StartWorld = FVector::ZeroVector;

	// Where the camera looked when the kick started.
	UPROPERTY()
	FVector_NetQuantizeNormal Direction = FVector::ForwardVector;

	UPROPERTY()
	float LiftCm = 0.f;

	// Landed: where the foot was then and when in the kick; from there it springs back to where it started.
	UPROPERTY()
	bool bLanded = false;

	UPROPERTY()
	FVector_NetQuantize LandedWorld = FVector::ZeroVector;

	UPROPERTY()
	float LandedElapsed = 0.f;

	// Landed on something fixed: off it the foot springs back faster.
	UPROPERTY()
	bool bOffFixed = false;
};

// Local simulation state of one arm. Not replicated; the server copy is published through FAedirArmNetState.
struct FAedirArmDynamics
{
	FVector ShoulderWorld = FVector::ZeroVector;
	FVector HandWorld = FVector::ZeroVector;
	FVector HandVelocity = FVector::ZeroVector;
	FVector PrevHandWorld = FVector::ZeroVector;
	FVector PrevTipWorld = FVector::ZeroVector;

	// X is yaw in degrees relative to the owner facing, Y is pitch in degrees.
	FVector2D AimOffsetDeg = FVector2D::ZeroVector;
	float Extension = 0.5f;

	// The aim as the arm has got to it. Hand and blade both come from this, so they move as one and the wrist stays as it is.
	FVector2D PoseAimDeg = FVector2D::ZeroVector;
	FVector2D PoseAimSpeed = FVector2D::ZeroVector;

	// Smoothed mouse speed in counts per second, and how far the arm follows the aim (1) instead of holding the guard in front of the face (0).
	float MouseSpeed = 0.f;
	float PunchBlend = 0.f;

	// World direction the blade points in while a weapon is in the stance. It lags the mouse, more so for a heavy weapon.
	FVector WeaponDir = FVector::ZeroVector;
	// It has weight: the wrist gives and the blade carries on a little after the arm has stopped.
	FVector WeaponDirSpeed = FVector::ZeroVector;

	// The closed loop between the pose and what is shown: how much further the hand (in the body's frame) and the blade are
	// asked than the pose has them, learned from where they really came to, so a pose held settles exactly where it is meant
	// to be whichever way it was come to.
	FVector ServoHandLocal = FVector::ZeroVector;
	FQuat ServoBladeLocal = FQuat::Identity;
	FVector2D ServoAimDeg = FVector2D::ZeroVector;

	bool bScriptedControl = false;
	FVector ScriptedTargetWorld = FVector::ZeroVector;

	float ActiveAlpha = 0.f;
	bool bInitialized = false;

	// A blade that bit in and stuck: the tip stays where it went in, in the frame of that bone, until it is pulled free.
	TWeakObjectPtr<USkeletalMeshComponent> LodgedIn;
	FName LodgedBone = NAME_None;
	FVector LodgedTipLocal = FVector::ZeroVector;
	FVector LodgedDirLocal = FVector::ZeroVector;
	float LodgedSeconds = 0.f;
	// How deep it went in: the deeper, the harder the pull that tears it out.
	float LodgedDepthCm = 0.f;
};

// How a held weapon has been moving, to know what it takes to hold and swing it.
struct FAedirHeldWeight
{
	TWeakObjectPtr<class AAedirItemActor> Item;
	FVector LastCenter = FVector::ZeroVector;
	FVector LastVelocity = FVector::ZeroVector;
	FVector Accel = FVector::ZeroVector;
	bool bHasVelocity = false;
	float StrainSeconds = 0.f;
};

struct FAedirTimedContact
{
	TWeakObjectPtr<AActor> Target;
	// The part of a body struck (a limb, the trunk, the head), so one cut that goes on from an arm into the trunk lands twice.
	FName Part = NAME_None;
	double Time = 0.0;
};

UCLASS(ClassGroup=(Aedir), meta=(BlueprintSpawnableComponent))
class AEDIR_API UAedirCombatComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UAedirCombatComponent();

	UPROPERTY(BlueprintAssignable, Category="Aedir|Combat")
	FAedirHitDealt OnHitDealt;

	UPROPERTY(BlueprintAssignable, Category="Aedir|Combat")
	FAedirImpact OnImpact;

	UPROPERTY(BlueprintAssignable, Category="Aedir|Combat")
	FAedirClash OnClash;

	// Broadcast on the server when a kick reaches a creature.
	UPROPERTY(BlueprintAssignable, Category="Aedir|Combat")
	FAedirKick OnKick;


	// A swing is heard cutting the air from this speed of its tip against the body that swings it, in cm/s, averaged over
	// WhooshAverageSeconds; at the full speed it is heard at its loudest.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Sound")
	float WhooshMinSpeed = 1900.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Sound")
	float WhooshFullSpeed = 4000.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Sound")
	float WhooshAverageSeconds = 0.06f;

	// Flat bonus for a bare-handed hit. Held items add their own Damage instead.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat")
	float FistDamage = 9.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat")
	float ImpactDamageScale = 0.1f;

	// A weapon's blow does no harm below WeaponNoHarmJoules and its full harm from WeaponFullHarmJoules: a touch or a light
	// tap of the steel only marks, a real swing wounds. A fist's from FistNoHarmJoules to FistFullHarmJoules.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Damage")
	float WeaponNoHarmJoules = 15.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Damage")
	float WeaponFullHarmJoules = 200.f;

	// An edge that meets the skin with less than EdgeCutLeastJoules behind it (counted at the speed the edge goes, into the
	// skin or drawn along it, after what is worn over the place) opens no cut and is not heard cutting: it only touches. An
	// edge already drawing a cut it opened goes on cutting along its way whatever it presses with.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Damage")
	float EdgeCutLeastJoules = 20.f;

	// Nor does an edge going slower than this against the skin cut it, however hard it is pressed: a slow press only presses,
	// and a slow draw at most scratches (cm/s).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Damage", meta=(ClampMin="0", Units="cm/s"))
	float EdgeCutLeastSpeed = 450.f;

	// A cut is drawn on along the skin only as far as what was left of the blow pays for, this many joules to each cm of it:
	// an ordinary cut is a few cm long, and only a hard one runs on.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Damage", meta=(ClampMin="0"))
	float CutJoulesPerCm = 6.f;

	// A weapon's harm: each joule of the blow counts WeaponEnergyDamageScale (a fist ImpactDamageScale) besides the
	// weapon's own damage, and all of it is weighed by WeaponDamageShare.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Damage")
	float WeaponEnergyDamageScale = 0.05f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Damage")
	float WeaponDamageShare = 0.6f;

	// How much of the arm's own weight comes behind a weapon's point: a blade turned by the wrist carries little of the arm
	// with it, so the steel lands with its own weight and this share of the arm's.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Damage")
	float WeaponArmMassShare = 0.35f;

	// A weapon is a stiff body turning about its own middle of weight as it strikes: what lands of its weight at the point
	// that strikes is its weight over 1 + (distance from that middle / its turning radius)^2, so a blow with the point lands
	// with about a quarter of a sword's steel and one with the middle of the blade with nearly all of it. This share of that
	// is taken (0 lands the whole weight at any point, as before).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Damage", meta=(ClampMin="0", ClampMax="1"))
	float WeaponPointMassShare = 1.f;

	// Where the weight of a blade (or a spear, or a staff) lies, as a share of its whole length from the pommel's end.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Damage", meta=(ClampMin="0", ClampMax="1"))
	float WeaponBalanceShare = 0.3f;

	// ...and where it lies in a head-heavy weapon (an axe, a mace, a hammer).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Damage", meta=(ClampMin="0", ClampMax="1"))
	float HeadHeavyBalanceShare = 0.8f;

	// A weapon's turning radius about its middle of weight, as a share of its whole length (an even rod 0.29; a head-heavy
	// weapon with its weight in one place less).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Damage", meta=(ClampMin="0.05", ClampMax="1"))
	FVector2D WeaponTurnRadiusShare = FVector2D(0.29f, 0.2f);

	// How hard a weapon's blow pushes and throws the body it lands on, of what its weight and speed would give: steel cuts and
	// bruises more than it shoves.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Damage")
	float WeaponPushShare = 0.45f;

	// How hard a fist's (or a kick's) blow pushes and throws the body it lands on, against what its weight and speed would
	// give with the share every blow passes on: above 1 a solid punch rocks the body and can stagger it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Damage", meta=(ClampMin="0"))
	float FistPushShare = 1.5f;

	// No one blow takes more than this share of a body's health, the head this larger one: a fight is a few good blows, not
	// one, but a heavy blow to the head can all but end it, and knock the body out (UAedirStatsComponent::TakeHeadBlow).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat")
	float BlowMaxHealthShare = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat")
	float HeadBlowMaxHealthShare = 0.9f;

	// A blow to the head shakes the senses: the first SensesFreeJoules of what gets through do nothing, each joule past them
	// takes SensesPerJoule of the hundred.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Damage")
	float SensesFreeJoules = 20.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Damage")
	float SensesPerJoule = 0.22f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Damage")
	float FistNoHarmJoules = 3.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Damage")
	float FistFullHarmJoules = 35.f;

	// What share of its harm a fist does where it lands: the head takes it all; the trunk, the arms and the legs much less,
	// a blow to the body taking the wind (stamina, FistBodyStaminaPerJoule for each joule) rather than the life.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Damage")
	float FistHeadShare = 0.85f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Damage")
	float FistTrunkShare = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Damage")
	float FistArmShare = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Damage")
	float FistLegShare = 0.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Damage")
	float FistBodyStaminaPerJoule = 0.3f;

	// A weapon's blow to the body takes this much stamina for each joule that gets through.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Damage")
	float WeaponBodyStaminaPerJoule = 0.1f;

	void TakeWind(AAedirCreature* Victim, EAedirBodyZone Zone, float Stamina);

	// Blunt blows landing on one place again and again crush it (how many, how near and how hard: the crush settings on
	// UAedirWoundComponent). Its flesh crushed, the place takes CrushFleshDamage of the health, a limb that much injury
	// (CrushFleshInjury, 0 to 1), the head CrushHeadSenses of the senses and the trunk CrushTrunkStamina of the wind; its bone
	// crushed, a limb breaks there, the neck breaks, the head is knocked senseless and the ribs give for CrushBoneDamage more.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Crush", meta=(ClampMin="0"))
	float CrushFleshDamage = 8.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Crush", meta=(ClampMin="0", ClampMax="1"))
	float CrushFleshInjury = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Crush", meta=(ClampMin="0", ClampMax="100"))
	float CrushHeadSenses = 45.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Crush", meta=(ClampMin="0"))
	float CrushTrunkStamina = 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Crush", meta=(ClampMin="0"))
	float CrushBoneDamage = 18.f;

	// A crushed bone is a real wound and its damage goes past what fists alone may take; every further blow on a crushed
	// skull or chest does CrushedBoneBlowDamage more of it, so a beating can kill.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Crush", meta=(ClampMin="0"))
	float CrushedBoneBlowDamage = 10.f;

	// A blunt blow struck by this body (a fist, a foot, a club) adds to the blows before it on that place of the victim, and
	// does what the place has come to under them.
	void CrushPlace(AAedirCreature* Victim, FName Bone, const FVector& At, const FVector& Normal, float EnergyJoules, float Protection);

	// A solid fist knocks a little dust off the body: none below FistDustFromJoules, the most at FistDustFullJoules (the
	// puff's own look is set on AAedirDustPuff).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Fx")
	float FistDustFromJoules = 40.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Fx")
	float FistDustFullJoules = 130.f;

	// A weapon blow knocks dust off what it lands on by its energy, from the first to the second number (J): all of it off
	// dry ground or a loose thing, a share off a body, wood or stone (the shares are set on AAedirDustPuff).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Fx")
	FVector2D WeaponDustJoulesMinMax = FVector2D(30.f, 300.f);

	// A fist, a head or a foot knocked on something fixed throws off what it is made of, by the blow's energy from the first
	// to the second number (J): dust and crumbs off the ground, bark and its dust off a tree, grit off stone (the looks are
	// set on AAedirDustPuff and AAedirKnockBits). Lighter than a body's dust, the thing does not give.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Fx")
	FVector2D FixedKnockOffJoulesMinMax = FVector2D(15.f, 90.f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat")
	float SwingStaminaCost = 7.f;

	// A stronger body puts more of its weight behind a blow: from the usual strength (10) to the most, its fist or weapon
	// strikes as if this much heavier again (1 for twice), in proportion between; a weaker one less. The blow's push and harm
	// grow with it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat")
	float StrengthBlowGain = 1.f;

	// The speed of a fist into the body (cm/s) that counts as 0% and as 100% of a punch's speed when its sound is chosen:
	// each punch sound belongs to a share between them, and the one nearest the blow's share is played.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat")
	float PunchSoundSpeedMin = 180.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat")
	float PunchSoundSpeedMax = 1300.f;

	// How loud a punch sound is (share of its full loudness) for the slowest punch and for one at 100% of the speed above.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat", meta=(ClampMin="0", ClampMax="1"))
	float PunchSoundLoudMin = 0.75f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat", meta=(ClampMin="0", ClampMax="1"))
	float PunchSoundLoudMax = 1.f;

	float GetStrengthBlowScale() const;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat")
	float SwingDurationBase = 0.45f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat")
	float SwingReach = 75.f;

	// How thick a bare fist is where it strikes, in cm. A held thing strikes with its own shape.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat")
	float FistRadius = 5.f;

	// How far past the knuckle bones the closed fist's front is, in cm: the curled fingers stand that far out, and the hand's
	// own body stops against what it meets there, so a blow is felt out to it and not only round the bones.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat", meta=(ClampMin="0", Units="cm"))
	float FistFrontCm = 4.f;

	// A blade swung in the stance loses its going in what it strikes, each layer it gets through taking this many joules from
	// the blow: the skin, the muscle under it, the bone; it goes on with what is left (the square root of the share of the
	// energy), never less than BladeFleshLeastKeep while it still cuts on. A blow with less behind it than the layers it reached
	// take stops in the body; an edge reaches the muscle only with more than the skin takes behind it, and the bone only with
	// more than the skin and the muscle take.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|HitFeel", meta=(ClampMin="0"))
	float BladeSkinJoules = 30.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|HitFeel", meta=(ClampMin="0"))
	float BladeMuscleJoules = 110.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|HitFeel", meta=(ClampMin="0"))
	float BladeBoneJoules = 220.f;
	// What worn padding, mail and plate cut through take of a blow before the body does (J). An edge with less than this on
	// mail or plate does not cut it at all and lands through it as a blunt blow.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|HitFeel", meta=(ClampMin="0"))
	float BladePaddingJoules = 50.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|HitFeel", meta=(ClampMin="0"))
	float BladeMailJoules = 1200.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|HitFeel", meta=(ClampMin="0"))
	float BladePlateJoules = 3000.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|HitFeel", meta=(ClampMin="0", ClampMax="1"))
	float BladeFleshLeastKeep = 0.2f;

	// Getting to the bone the edge catches on it, the arms held where they are this long, before the cut carries on.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|HitFeel", meta=(ClampMin="0", Units="s"))
	float BladeBoneCatchSeconds = 0.06f;

	// Off what it does not cut, the blade springs back with this share of its speed (the arms' going turned round), and
	// shudders: off mail, off plate, a blunt blow or the flat off the body, and an edge glancing off bare skin goes on with
	// BladeGlanceKeep of it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|HitFeel", meta=(ClampMin="0", ClampMax="1"))
	float BladeMailBounce = 0.25f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|HitFeel", meta=(ClampMin="0", ClampMax="1"))
	float BladePlateBounce = 0.35f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|HitFeel", meta=(ClampMin="0", ClampMax="1"))
	float BladeBluntBounce = 0.2f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|HitFeel", meta=(ClampMin="0", ClampMax="1"))
	float BladeGlanceKeep = 0.6f;

	// Something fixed is felt by a fist this much wider and this much further out than a body is (cm).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Impact", meta=(ClampMin="0"))
	float FistFixedMarginCm = 2.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Impact", meta=(ClampMin="0"))
	float FistFixedReachCm = 6.f;

	// Felt only in that reach out ahead and not yet touched, a fist still going at more than this share of the speed it came
	// at is not there yet: it is counted when it gets there, at the speed it gets there at, so a long frame does not count it
	// a frame early while it is still gathering speed.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Impact", meta=(ClampMin="0", ClampMax="1"))
	float FistFixedStillComingShare = 0.7f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat")
	float SwingCooldown = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat")
	float BalanceImpactScale = 0.02f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat")
	float AIAttackRange = 130.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat")
	float AISightRange = 1800.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat")
	float AISightHalfAngleDeg = 70.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat")
	float AIAttackInterval = 0.9f;

	// How long a fighter of the world waits back on guard between one swing of fist or blade and the next (seconds, a
	// little more or less each time); an NPC sets it from how aggressive it is.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat")
	float AISwingWaitSeconds = 0.5f;

	// A foe out of sight and hearing is gone after for so long (s), one that struck it for so long.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI", meta=(ClampMin="0", Units="s"))
	float AIMemorySeconds = 8.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI", meta=(ClampMin="0", Units="s"))
	float AIGrudgeSeconds = 25.f;

	// Hearing: how far off a body standing still is heard (cm), how much further for each cm/s of its speed, the share of
	// that crouching, how much further in a fight (cm), and the share of it all that gets through a wall.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI", meta=(ClampMin="0", Units="cm"))
	float AIHearBaseCm = 250.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI", meta=(ClampMin="0"))
	float AIHearPerSpeed = 3.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI", meta=(ClampMin="0", ClampMax="1"))
	float AIHearCrouchShare = 0.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI", meta=(ClampMin="0", Units="cm"))
	float AIHearFightCm = 600.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI", meta=(ClampMin="0", ClampMax="1"))
	float AIHearMuffledShare = 0.55f;

	// Running away it makes for a place this far off (cm).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI", meta=(ClampMin="0", Units="cm"))
	float AIFleeCm = 1500.f;

	// Choosing whom to fight: the nearest, one lying down or getting up counted this much further off than it is, so one on
	// its feet comes first; and of those within AITargetNearSlackCm of the nearest, the last to strike.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat")
	float AITargetDownExtraCm = 600.f;

	// The foe it fights lying awake and not given up is kept as long as its body lies this near, seen or not; only another
	// foe nearer and standing turns it away (cm).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI", meta=(ClampMin="0", Units="cm"))
	float AIKeepDownFoeCm = 2500.f;

	// So is one lying senseless or dying but not dead: it is not left lying there and walked away from.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI")
	bool bAIKeepsSenselessFoe = true;

	// Given up, it backs away from a foe on its feet that comes nearer than this (cm), at this much of a walk at most.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI", meta=(ClampMin="0", Units="cm"))
	float AISurrenderKeepAwayCm = 260.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI", meta=(ClampMin="0", ClampMax="1"))
	float AISurrenderBackInput = 1.f;

	// An NPC with a one-handed blade and its other hand free takes the blade in both hands.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI")
	bool bAITwoHandOneHanders = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat")
	float AITargetNearSlackCm = 200.f;

	// In a fight of several on each side, each pairs off with a foe of its own: a foe already fought by this many friends
	// counts as this much further off for each (cm), and the foe it fights now this much nearer, so it stays on it until
	// that one is down, out or has given up. One that strikes it is turned to all the same (AITargetNearSlackCm).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI", meta=(ClampMin="0", Units="cm"))
	float AIPairUpExtraCm = 800.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI", meta=(ClampMin="0", Units="cm"))
	float AIFocusKeepCm = 300.f;

	// How a fight of many breaks up (aedir.FightCrowd). No more than AIMostOnOne go at one man at once; at one stronger than
	// they are as many more as he is stronger, up to AIMostOnOneStrong. Whoever is over that, the furthest off first, looks
	// for another foe (a foe with enough on him counts AICrowdedFoeCm further off) or keeps AIWaitRingCm from this one,
	// going round to his back.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI|Crowd", meta=(ClampMin="1"))
	int32 AIMostOnOne = 2;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI|Crowd", meta=(ClampMin="1"))
	int32 AIMostOnOneStrong = 5;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI|Crowd", meta=(ClampMin="0", Units="cm"))
	float AICrowdedFoeCm = 1500.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI|Crowd", meta=(ClampMin="0", Units="cm"))
	float AIWaitRingCm = 330.f;

	// One already at a foe keeps its place there until another is this much nearer to him.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI|Crowd", meta=(ClampMin="0", Units="cm"))
	float AIPlaceKeepCm = 80.f;

	// The first of those waiting does not wait politely: the foe's back to it (wider than AIChanceBehindDegrees off the way
	// he faces), or he reeling or under AIChanceBelowBalance of his balance, it goes in for a time out of AIChanceSecondsMinMax,
	// then holds off for one out of AIChancePauseSecondsMinMax before it takes another.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI|Crowd", meta=(ClampMin="0", ClampMax="180", Units="deg"))
	float AIChanceBehindDegrees = 110.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI|Crowd", meta=(ClampMin="0", ClampMax="1"))
	float AIChanceBelowBalance = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI|Crowd")
	FVector2D AIChanceSecondsMinMax = FVector2D(1.5, 3.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI|Crowd")
	FVector2D AIChancePauseSecondsMinMax = FVector2D(3.0, 6.0);

	// From people of another fight (friends with another foe, foes busy with somebody else) nearer than this it steps away,
	// harder the nearer (AIOtherFightInput at touching), so the pairs drift apart.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI|Crowd", meta=(ClampMin="0", Units="cm"))
	float AIOtherFightRoomCm = 350.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI|Crowd", meta=(ClampMin="0", ClampMax="1"))
	float AIOtherFightInput = 0.6f;

	// Waiting outside for its turn or a chance.
	bool IsWaitingOutside() const { return bAIWaits; }

	// A foe nearer than AICloseFoeCm is fought whoever else fights it: the pairing above counts nothing there, all of it from
	// twice as far. One within AIFeelFoeCm is felt there even unseen and unheard.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI", meta=(ClampMin="0", Units="cm"))
	float AICloseFoeCm = 180.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI", meta=(ClampMin="0", Units="cm"))
	float AIFeelFoeCm = 140.f;

	// Running away it looks back: a foe, or a friend of the foe, within AIFleeWatchCm with nothing between is seen behind it
	// and it runs on. Afraid, a run costs it only AIFleeRunStaminaShare of the breath it would.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI", meta=(ClampMin="0", Units="cm"))
	float AIFleeWatchCm = 2500.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI", meta=(ClampMin="0", ClampMax="1"))
	float AIFleeRunStaminaShare = 0.3f;

	// A friend standing beyond the foe within this many degrees of it, seen from here, does not hold back a blow.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI", meta=(ClampMin="0", ClampMax="90", Units="Degrees"))
	float AIFriendBehindFoeDegrees = 35.f;

	// A foe lying senseless or dying counts as this much further off still: every foe still fighting comes first, and only
	// with none left does it go back to the one it laid out.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI", meta=(ClampMin="0", Units="cm"))
	float AISenselessFoeExtraCm = 5000.f;

	// In a fight of several, a friend nearer than AIFriendRoomCm (more by the weapon's reach, AIFriendRoomReachShare of it)
	// is stepped away from, harder the nearer (AIFriendRoomInput at touching), so friends do not crowd and get in each
	// other's swings.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI", meta=(ClampMin="0", Units="cm"))
	float AIFriendRoomCm = 160.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI", meta=(ClampMin="0", ClampMax="2"))
	float AIFriendRoomReachShare = 0.9f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI", meta=(ClampMin="0", ClampMax="1"))
	float AIFriendRoomInput = 0.8f;

	// No blow is thrown while a friend stands where it would go: within the reach and AIFriendSwingSlackCm more, inside
	// AIFistArcDegrees of the way it faces bare-handed, AIWeaponArcDegrees with a weapon swung wide.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI", meta=(ClampMin="0", Units="cm"))
	float AIFriendSwingSlackCm = 60.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI", meta=(ClampMin="0", ClampMax="180", Units="deg"))
	float AIFistArcDegrees = 45.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|AI", meta=(ClampMin="0", ClampMax="180", Units="deg"))
	float AIWeaponArcDegrees = 70.f;

	// Close in, now and then a hand takes hold of the one fought by an arm and holds on for a while, the other hand striking:
	// tried every AIGrabEverySeconds, taken AIGrabChance of the time, held AIGrabHoldSeconds. Bare-handed either hand; with a
	// blade no longer than AIGrabMaxWeaponCm the free one; with anything bigger never.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat")
	float AIGrabEverySeconds = 3.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat", meta=(ClampMin="0", ClampMax="1"))
	float AIGrabChance = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat")
	float AIGrabHoldSeconds = 2.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat")
	float AIGrabMaxWeaponCm = 45.f;

	// The fight is left to itself for a while (going for something on the ground): no swings, no closing in.
	void SetAIStandAside(bool bStandAside) { bAIStandAside = bStandAside; }

	// How far off a fighter of the world keeps from the one it fights: bare-handed AIFistStandOffCm (a fist's reach from
	// the head), armed AIWeaponStandOffShare of the weapon's reach; it closes in past AIStandOffBandCm further and backs off
	// nearer than that much closer.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat")
	float AIFistStandOffCm = 84.f;

	// Bare-handed it begins to throw a punch from this far (the middles of the two bodies, for its size) and steps in through
	// the throw to AIFistStrikeInCm, then gives the ground back: it does not walk right up against the foe first.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat")
	float AIFistThrowFromCm = 72.f;

	// Bare-handed, to throw a punch it steps in this close (the middles of the two bodies, for its size), and on in through
	// the throw: from further a fist reaches only the shoulders and the chest.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat")
	float AIFistStrikeInCm = 58.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat", meta=(ClampMin="0", ClampMax="1"))
	float AIWeaponStandOffShare = 1.f;

	// Armed and not yet coming in to strike, it waits this share of its reach off, out beyond the foe's blade, so it is not
	// easily struck; it steps in to its reach when it means to strike, and back out after.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat", meta=(ClampMin="1"))
	float AIArmedWaitShare = 1.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat")
	float AIStandOffBandCm = 10.f;

	// Within AICautiousRangeCm of the foe it walks in, wary, instead of running onto it; it runs again only after the foe has
	// kept out of its reach for AIRunAfterOutOfReachSeconds, giving ground a little at a time.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|AI", meta=(ClampMin="0", Units="cm"))
	float AICautiousRangeCm = 450.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|AI", meta=(ClampMin="0", Units="s"))
	float AIRunAfterOutOfReachSeconds = 3.f;

	// Out of breath below AIRestBelowStamina of its stamina, it backs off AIRestBackOffCm past where it fights from and
	// catches its breath with its guard still up until it is back to AIRestUntilStamina; a foe who comes within reach
	// meanwhile is struck at once it has more than AIRestStrikeAboveStamina.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat", meta=(ClampMin="0", ClampMax="1"))
	float AIRestBelowStamina = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat", meta=(ClampMin="0", ClampMax="1"))
	float AIRestUntilStamina = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat", meta=(ClampMin="0", ClampMax="1"))
	float AIRestStrikeAboveStamina = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat")
	float AIRestBackOffCm = 250.f;

	// A fighter of the world goes in for a run of so many blows (the first for one not aggressive at all, the second for the
	// most aggressive), draws back this much further than it fights from (for at most AIWithdrawSecondsMax), and circles the
	// foe there, at AICircleInput of its walking pace, for this long before going in again. Driven back off its balance
	// below AIWithdrawBelowBalance it draws back at once. A foe down, spent or open is gone in on at once.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Tactics", meta=(ClampMin="1"))
	int32 AIFlurryBlowsMin = 2;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Tactics", meta=(ClampMin="1"))
	int32 AIFlurryBlowsMax = 4;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Tactics", meta=(ClampMin="0", Units="cm"))
	float AIWithdrawCmMin = 70.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Tactics", meta=(ClampMin="0", Units="cm"))
	float AIWithdrawCmMax = 140.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Tactics", meta=(ClampMin="0.1", Units="s"))
	float AIWithdrawSecondsMax = 1.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Tactics", meta=(ClampMin="0", Units="s"))
	float AICircleSecondsMin = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Tactics", meta=(ClampMin="0", Units="s"))
	float AICircleSecondsMax = 2.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Tactics", meta=(ClampMin="0", ClampMax="1"))
	float AICircleInput = 0.55f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Tactics", meta=(ClampMin="0", ClampMax="1"))
	float AIWithdrawBelowBalance = 0.55f;

	// Driven a step aside by a blow, the fighter only holds off its next blow: its hands stay up in their guard while the
	// body reels, instead of dropping as they do while it lies or gets up.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Tactics")
	bool bAIGuardWhileReeling = true;

	// Bare-handed on guard, the mouse is held this share of the way from the chest (0) to the foe's head (1), and
	// AIFistGuardLift higher still (a share of the mouse's way up), so the fists cover the face.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat", meta=(ClampMin="0", ClampMax="1"))
	float AIFistGuardHeadShare = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat", meta=(ClampMin="-1", ClampMax="1"))
	float AIFistGuardLift = 0.35f;

	// How often a swing goes for the head rather than the body.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat", meta=(ClampMin="0", ClampMax="1"))
	float AIHeadChance = 0.85f;

	// A foe coming in on it faster than AICounterClosingSpeed is met with a fist as it arrives, not waited for: thrown when it
	// will be within reach in AICounterLeadSeconds (about as long as drawing back and throwing take), whatever the wait.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat")
	float AICounterClosingSpeed = 150.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat")
	float AICounterLeadSeconds = 0.3f;

	// One who is down is closed on and struck at by the upper body, between the chest and the head, not at the hips and the
	// legs: 0 the chest, 1 the head.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|AI", meta=(ClampMin="0", ClampMax="1"))
	float AIDownAimHeadShare = 0.4f;

	// A swing at the head is aimed this share of the way up higher than the head itself: coming round from the side the
	// arc is lower than in the middle, and the blow would land on the shoulder.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat", meta=(ClampMin="0", ClampMax="1"))
	float AIHeadAimLift = 0.35f;

	// Bare-handed, a punch is drawn back this share of the mouse's way to the side (a blade 0.9), and to this share of the
	// way from the guard's height to the height it goes for, before it is thrown; it is thrown in to just past the middle,
	// AIFistThrough of the way to the other side, so the arm, swinging after the mouse, stops straight out before the body
	// instead of sweeping on round to the other side.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat", meta=(ClampMin="0", ClampMax="1"))
	float AIFistWindupAcross = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat", meta=(ClampMin="0", ClampMax="1"))
	float AIFistWindupHeightShare = 0.85f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat", meta=(ClampMin="0", ClampMax="1"))
	float AIFistThrough = 0.05f;

	// How fast the mouse is thrown in a strike, in shares of its field a second: bare-handed slow enough for the arm, with
	// its weight and muscles, to follow it all the way round and out (a player's fast throw is about 7); a blade faster.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat", meta=(ClampMin="1"))
	float AIFistStrikeSpeed = 9.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat", meta=(ClampMin="1"))
	float AIBladeStrikeSpeed = 19.f;

	// Armed, a blow is drawn back as a man draws back a weapon, this many shares of the field a second, held there this long
	// before it is swung (so the one it is for can see it coming), and the arm comes back to its guard this long after.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat", meta=(ClampMin="0.5"))
	float AIBladeWindupSpeed = 2.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat", meta=(ClampMin="0", Units="s"))
	float AIBladeHoldSeconds = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat", meta=(ClampMin="0", Units="s"))
	float AIBladeRecoverSeconds = 0.45f;

	// Armed, on guard or coming back to it, a blow swung at it is met with the blade: the foe's weapon point within
	// AIParryWatchCm of its chest, faster than AIParryLeastSpeed and closing on it, is looked ahead AIParryLeadSeconds, and the
	// blade put across its way on the side it comes from (AIParryAcrossMinMax of the field across, more the wider it comes)
	// at the height it will be, the mouse moved AIParrySpeed shares of its field a second, and held there AIParryHoldSeconds
	// after the blow has gone by. Each blow is met so with AIParryChance.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Parry", meta=(ClampMin="0", ClampMax="1"))
	float AIParryChance = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Parry", meta=(ClampMin="0", Units="cm"))
	float AIParryWatchCm = 190.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Parry", meta=(ClampMin="0", Units="cm/s"))
	float AIParryLeastSpeed = 450.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Parry", meta=(ClampMin="0", Units="s"))
	float AIParryLeadSeconds = 0.12f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Parry")
	FVector2D AIParryAcrossMinMax = FVector2D(0.35f, 0.8f);

	// How far out to the side (from the chest) a blow is that is met at the widest of AIParryAcrossMinMax.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Parry", meta=(ClampMin="1", Units="cm"))
	float AIParryWideCm = 70.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Parry", meta=(ClampMin="0.5"))
	float AIParrySpeed = 12.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Parry", meta=(ClampMin="0", Units="s"))
	float AIParryHoldSeconds = 0.35f;

	// Armed, the next blow is drawn back on the side the blade already is, past this share of the field to one side, so it
	// swings back the way it came instead of being hurled round to the other side first; nearer the middle either side.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat", meta=(ClampMin="0", ClampMax="1"))
	float AIBladeKeepSideFrom = 0.25f;

	// Not every punch comes across level: AIFistRisingChance of them are drawn back low and come up across (from low right
	// to high left, or low left to high right), AIFistFallingChance drawn back high and come down across; each starts
	// AIFistDiagonalDrop of the mouse's way below or above the height it goes for.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat", meta=(ClampMin="0", ClampMax="1"))
	float AIFistRisingChance = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat", meta=(ClampMin="0", ClampMax="1"))
	float AIFistFallingChance = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat", meta=(ClampMin="0", ClampMax="2"))
	float AIFistDiagonalDrop = 0.7f;

	// Bare-handed, it watches the foe's guard: an arm let down, or drawn back to its side past AIOpeningAcross of the way,
	// leaves that side open, and fists held lower than AIOpeningLowAim (the mouse's height) leave the head open. Seeing an
	// opening it weighs it again every AIOpeningRecheckSeconds while it stays, going for it AIOpeningChance of the time, at
	// once (after AIOpeningWaitShare of the usual wait between blows): with the other hand, round into the open side, at the
	// head AIOpeningHeadChance of the time; over low fists at the head always.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat", meta=(ClampMin="0", ClampMax="1"))
	float AIOpeningAcross = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat", meta=(ClampMin="-1", ClampMax="1"))
	float AIOpeningLowAim = 0.1f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat", meta=(ClampMin="0.05"))
	float AIOpeningRecheckSeconds = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat", meta=(ClampMin="0", ClampMax="1"))
	float AIOpeningChance = 0.85f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat", meta=(ClampMin="0", ClampMax="1"))
	float AIOpeningWaitShare = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat", meta=(ClampMin="0", ClampMax="1"))
	float AIOpeningHeadChance = 0.8f;

	// A foe with less than AIFoeSpentStamina of its breath left is pressed harder: the blows come after AIFoeSpentWaitShare
	// of the usual wait, at the head AIFoeSpentHeadChance of the time.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat", meta=(ClampMin="0", ClampMax="1"))
	float AIFoeSpentStamina = 0.1f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat", meta=(ClampMin="0", ClampMax="1"))
	float AIFoeSpentWaitShare = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat", meta=(ClampMin="0", ClampMax="1"))
	float AIFoeSpentHeadChance = 0.85f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat")
	float AIApproachSpeedStopDistance = 110.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat")
	bool bLeadFootRight = true;

	// A two-handed blade in the fight stance is held with the body turned this many degrees to its side.
	UPROPERTY(EditAnywhere, Category="Aedir|Combat|Stance")
	float TwoHandedGuardTurnDegrees = 24.f;

	// Turned more than this many degrees to a side, that side's foot is never the one ahead.
	UPROPERTY(EditAnywhere, Category="Aedir|Combat|Stance")
	float LeadFootTurnDegrees = 8.f;
	// Since when the fists have been held out far enough to one side to change the lead foot, and to which side.
	double LeadSwitchSince = -1.0;
	int32 LeadSwitchSide = 0;
	void UpdateLeadFoot();

	// Spring stiffness of an unloaded arm in 1/s^2. Scaled down by weight, low strength, low stamina and injury.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Arm")
	float ArmStiffnessBase = 5000.f;

	// Maximum hand acceleration in cm/s^2 for a healthy, fresh, average-strength arm.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Arm")
	float MaxArmAcceleration = 42000.f;

	// Mass of the arm itself in kg, added to the held item weight.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Arm")
	float ForearmMass = 3.f;

	// Degrees of aim offset per unit of raw mouse movement.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Arm")
	float AimSensitivity = 0.3f;

	// Distance in cm from the primary hand to the grip point of the secondary hand on the weapon.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Grip")
	float GripSpacingCm = 13.f;

	// Share of the weapon mass that the two arms carry together while two-hand gripped. Only the remainder loads the stiffness.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Grip")
	float GripWeaponMassShare = 0.35f;

	// The second hand on a weapon is held to it in its turn as well as in its place, by a spring this stiff (and this damped)
	// at a full grip: it closes on the handle as the pose has it and stays so, never sliding round it or lying crooked on it.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Grip")
	float GripJointTurnStiffness = 40000.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Grip")
	float GripJointTurnDamping = 1500.f;

	// With the arms' force capped (UAedirBodyControlComponent::bArmForceCapped) the second hand holds the weapon with no more
	// than this, in newtons and newton metres: X while the arms press on something, Y while they swing it; by Strength and
	// breath as the arms are.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Grip")
	FVector2D GripMostNewtonsMinMax = FVector2D(350.f, 1200.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Grip")
	FVector2D GripMostTorqueNmMinMax = FVector2D(15.f, 60.f);

	// The turn the second hand is held to on the weapon follows the pose's no faster than this (degrees a second): the
	// hands' turn against each other in the pose shifts a little from frame to frame through a swing, and followed at once
	// it wrung the second hand round the handle and set its wrist trembling.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Grip", meta=(ClampMin="0"))
	float GripJointTurnFollowDegreesPerSecond = 60.f;

	// Stiffness multiplier of the primary arm while two-hand gripped.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Grip")
	float GripPrimaryStiffnessScale = 1.35f;

	// A headbutt: it costs this much stamina, can be thrown again after this long, and not with less balance than this.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Headbutt", meta=(ClampMin="0"))
	float HeadbuttStaminaCost = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Headbutt", meta=(ClampMin="0", Units="s"))
	float HeadbuttCooldown = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Headbutt", meta=(ClampMin="0", ClampMax="1"))
	float HeadbuttLeastBalance = 0.35f;

	// The head is drawn back over the first, thrown forward over the second, and comes back over the third (seconds); the
	// trunk leans back this far drawn back and forward this far thrown (degrees), the hips go this far forward (cm).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Headbutt", meta=(ClampMin="0.01", Units="s"))
	float HeadbuttWindSeconds = 0.18f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Headbutt", meta=(ClampMin="0.01", Units="s"))
	float HeadbuttThrowSeconds = 0.13f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Headbutt", meta=(ClampMin="0.01", Units="s"))
	float HeadbuttRecoverSeconds = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Headbutt")
	float HeadbuttBackDegrees = 12.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Headbutt")
	float HeadbuttLeanDegrees = 34.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Headbutt")
	float HeadbuttHipForwardCm = 10.f;

	// Thrown, the body steps into it at this speed and the head is driven forward at this speed (cm/s).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Headbutt", meta=(ClampMin="0"))
	float HeadbuttLungeSpeed = 150.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Headbutt", meta=(ClampMin="0"))
	float HeadbuttHeadSpeed = 250.f;

	// The forehead lies this far ahead of and above the head's bone (cm); what it meets within this radius and this much
	// further on, until this long into the way back, is struck, with this much weight behind it, at no more than this speed.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Headbutt")
	float HeadbuttForeheadAheadCm = 9.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Headbutt")
	float HeadbuttForeheadUpCm = 7.f;

	// A knock on something fixed is marked this much higher up the forehead than where it strikes from (cm).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Headbutt")
	float HeadbuttMarkUpCm = 4.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Headbutt", meta=(ClampMin="1"))
	float HeadbuttRadiusCm = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Headbutt", meta=(ClampMin="0"))
	float HeadbuttReachCm = 8.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Headbutt", meta=(ClampMin="0", Units="s"))
	float HeadbuttStrikeAfterSeconds = 0.08f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Headbutt", meta=(ClampMin="0.1"))
	float HeadbuttMassKg = 5.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Headbutt", meta=(ClampMin="0"))
	float HeadbuttMaxSpeed = 600.f;

	// It pushes the body it lands on by this share of what its blow carries; head on head the striker loses this share of
	// the senses the struck one did.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Headbutt", meta=(ClampMin="0"))
	float HeadbuttPushShare = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Headbutt", meta=(ClampMin="0", ClampMax="1"))
	float HeadbuttOwnSensesShare = 0.2f;

	// Into something fixed coming at least this fast the head is knocked, costing this much balance and this much of the
	// senses for each cm/s past it; it sounds as the take of a fist on the body for this share of a full blow's speed.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Headbutt", meta=(ClampMin="0", Units="cm/s"))
	float HeadbuttFixedMinSpeed = 120.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Headbutt", meta=(ClampMin="0"))
	float HeadbuttFixedRecoilBalance = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Headbutt", meta=(ClampMin="0"))
	float HeadbuttFixedSensesPerSpeed = 0.06f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Headbutt", meta=(ClampMin="0", ClampMax="1"))
	float HeadbuttSoundTake = 0.4f;

	// Bare-handed, a fighter of the world this near the foe headbutts instead of throwing a fist this share of the time.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Headbutt", meta=(ClampMin="0", ClampMax="1"))
	float AIHeadbuttChance = 0.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Headbutt", meta=(ClampMin="0", Units="cm"))
	float AIHeadbuttInCm = 72.f;

	// A kick is heard on whatever it meets from this speed of the foot on (cm/s), whether it harms or not.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Kick", meta=(ClampMin="0", Units="cm/s"))
	float KickSoundMinSpeed = 120.f;

	// Stamina paid for a kick.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Kick")
	float KickStaminaCost = 18.f;

	// A kick strikes as a fist does, by the foot's speed into the body where it lands, with this weight behind it.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Kick", meta=(ClampMin="0.1"))
	float KickBlowMassKg = 4.5f;

	// A kick pushes the body it lands on by this share of what its blow carries: it shoves and fells, it does not throw a
	// body through the air.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Kick", meta=(ClampMin="0"))
	float KickPushShare = 0.35f;

	// However a kick lands, it never adds more than this to how fast the body it lands on goes the way the kick went (cm/s, the
	// speed of its weight as a whole against what it had as the kick landed, watched for KickLaunchWatchSeconds): what goes over
	// is taken off every part of it alike along that way, so it still folds, flails and falls as it would.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Kick", meta=(ClampMin="50", Units="CentimetersPerSecond"))
	float KickMostLaunchSpeed = 350.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Kick", meta=(ClampMin="0.05", Units="s"))
	float KickLaunchWatchSeconds = 0.6f;

	// The foot that has landed is drawn back to the ground in this long (seconds).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Kick", meta=(ClampMin="0.05"))
	float KickRecoilSeconds = 0.4f;

	// Kicked into something fixed (a wall, a tree, a rock) coming at least this fast, the toes this far ahead of the foot's
	// bone, the foot is hurt and springs back in this long, and it costs this much balance. Level enough it is ground.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Kick", meta=(ClampMin="0", Units="cm/s"))
	float KickFixedMinSpeed = 150.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Kick", meta=(ClampMin="0"))
	float KickFixedReachCm = 14.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Kick", meta=(ClampMin="0.05"))
	float KickFixedRecoilSeconds = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Kick", meta=(ClampMin="0", ClampMax="1"))
	float KickFixedRecoilBalance = 0.12f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Kick", meta=(ClampMin="0", ClampMax="1"))
	float KickFixedGroundNormal = 0.6f;


	// At the end of its swing the foot is this far above the level 90 cm below the hip, with the view level; looking up
	// lifts it up to KickMaxLiftCm more.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Kick")
	float KickExtendHeightCm = 80.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Kick")
	float KickMaxLiftCm = 55.f;

	// Looking down, or at somebody lying before it within this far ahead and to the side, it goes lower, by at most this.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Kick", meta=(ClampMin="0"))
	float KickMaxDropCm = 68.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Kick", meta=(ClampMin="0"))
	float KickDownReachCm = 120.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Kick", meta=(ClampMin="0"))
	float KickDownSideCm = 35.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Kick")
	float KickCooldown = 1.2f;

	// A kick off the ground stands on one leg, its foot held where it was put down. The body gone on from that foot by more
	// than KickOffFootLeastCm (walking or running into the kick) loses balance the way it went, up to
	// KickOffFootBalancePerSecond a second at KickOffFootMostCm and beyond: a step's carry throws it over, a shuffle does not.
	// A kick from a jump does not stand at all.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Kick")
	float KickOffFootLeastCm = 22.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Kick")
	float KickOffFootMostCm = 50.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Kick", meta=(ClampMin="0"))
	float KickOffFootBalancePerSecond = 2.f;

	// A fist's or a weapon's speed is taken over at least this many seconds, never from a single frame alone.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Impact")
	float StrikeSpeedSpanSeconds = 0.025f;

	// Getting up from the ground, finding its feet and this long after, nothing a body's arms or weapon do is a blow, a
	// button held or not: the arms going over from the ground to the standing pose fly through whoever stands by.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Impact", meta=(ClampMin="0", Units="s"))
	float StrikeAfterRisingSeconds = 0.5f;

	// The wind-up of a kick: the foot is drawn this far back of the hip and up to this far below it, the knee bent, before the
	// leg swings up through the front to where the camera looks.
	// The rear foot towards where the kick goes kicks; feet nearer level than this the far one from the kick does.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Kick")
	float KickRearFootLevelCm = 4.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Kick")
	float KickWindUpBackCm = 18.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Kick")
	float KickWindUpBelowHipCm = 70.f;

	// How far the kicking foot is stretched, its toes pointed on along the shin so the instep and the shin strike: 0 the foot
	// keeps its rest angle to the shin, 1 the toes in line with it.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Kick", meta=(ClampMin="0", ClampMax="1"))
	float KickToePointShare = 0.6f;

	// Minimum tip speed in cm/s for a contact to count as a hit rather than a touch.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Impact")
	float MinImpactSpeed = 250.f;

	// A bare fist sliding over the body (a hook thrown from the guard close in, round across the trunk) strikes with this share
	// of its speed across the skin besides its speed straight into it, so it lands from up against the body as well as from
	// further off. A fist resting there, slow every way, still does not.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Impact", meta=(ClampMin="0", ClampMax="1"))
	float FistSlideStrikeShare = 0.f;

	// Only a fist punching counts its slide, one thrown at least this far out (the punch's share of its reach): the guard
	// fist brushed over the other's arm or chest as it is drawn round strikes nothing.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Impact", meta=(ClampMin="0", ClampMax="1"))
	float FistSlideMinPunch = 0.3f;

	// Time in seconds before the same victim can be hit again by the same hand.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Impact")
	float ImpactCooldown = 0.3f;

	// A weapon swung one way spends its force on the first thing it strikes: a body, a weapon held up against it, a prop or
	// the ground. Until the swing is over nothing else it then runs into is hurt, so a blade or a haft put in its way guards
	// what is behind it. The swing is over once the weapon has slowed below StrokeRestSpeed (cm/s) or turned more than
	// StrokeTurnDegrees from the way it went, though not before StrokeSpentLeastSeconds; a blade going on along the part it
	// struck first still cuts it.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Impact")
	float StrokeRestSpeed = 150.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Impact")
	float StrokeTurnDegrees = 75.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Impact")
	float StrokeSpentLeastSeconds = 0.2f;

	// Blades meeting this fast into each other (cm/s) take the swing's force; slower they only touch.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Impact")
	float StrokeBladeMeetSpeed = 150.f;

	// A blade swung into another in a hand stops on it: the swing springs back off it with this share of its going, and the
	// arms stay where they met it this long before they come on again.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Clash", meta=(ClampMin="0", ClampMax="1"))
	float BladeOnBladeBounce = 0.35f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Clash", meta=(ClampMin="0", Units="s"))
	float BladeOnBladeHoldSeconds = 0.12f;
	// Coming into the other at least this fast (cm/s, straight into it) the swing is stopped; slower, it only lies on it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Clash", meta=(ClampMin="0", Units="cm/s"))
	float BladeOnBladeStopIntoSpeed = 100.f;
	// Lying on the other and pressed on along it, a blade is held back by it: the arms' going along it is lost over this
	// long (s), so it presses and slides slowly rather than grinding past it to whoever holds it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Clash", meta=(ClampMin="0.01", Units="s"))
	float BladeBindSlowSeconds = 0.08f;
	// After the last touch of the other blade the mouse stays held to the arms (UAedirFistArms::BladeBindAimLeadShare) this long.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Clash", meta=(ClampMin="0", Units="s"))
	float BladeBindHoldSeconds = 0.2f;
	// Two blades nearer than this (the steel of both, edge to edge) are touching: closing on each other they are stopped here.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Clash", meta=(ClampMin="0", Units="cm"))
	float BladeMeetThicknessCm = 1.2f;
	// How many steps ahead two closing blades are looked for meeting: above 1 leaves room for the arms driving them on.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Clash", meta=(ClampMin="0"))
	float BladeMeetAheadSteps = 1.5f;
	// What share of their closing speed two blades stopped this way spring back apart with.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Clash", meta=(ClampMin="0", ClampMax="1"))
	float BladeMeetRestitution = 0.3f;
	// Two blades meeting push each other by how hard each arm can turn its blade (UAedirFistArms::GetBladePress): of the push
	// that stops them, this share more goes to the weaker one, as the stronger arm drives on through it...
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Clash", meta=(ClampMin="0", ClampMax="2"))
	float BladeBindStrengthShare = 0.f;
	// ...and resting on each other in a bind, the stronger presses the weaker aside at up to this (cm/s a second, all the
	// strength on one side).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Clash", meta=(ClampMin="0"))
	float BladeBindPressCmPerSec2 = 0.f;
	// An arm with no fight stance of its own presses this hard (N m).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Clash", meta=(ClampMin="0"))
	float BladeBindDefaultPressNm = 45.f;
	// A blade that touched another's this long ago or less and strikes the hand or forearm holding it within this much of its
	// grip has come down along it onto its cross, and is caught there.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Clash", meta=(ClampMin="0", Units="s"))
	float BladeCrossCatchSeconds = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Clash", meta=(ClampMin="0", Units="cm"))
	float BladeCrossCatchCm = 20.f;
	// An edge that reaches the bone without the blow to go through bites into it BoneBiteDepthCmMinMax deep, from just
	// reaching it to having BladeBoneJoules left there, times the blade's share: BoneBiteBladeShareMinMax by its weight over
	// BoneBiteBladeKgMinMax, all of it for an axe on a haft. A point run into the trunk bites BoneBiteThrustCmMinMax by how
	// hard it came. Shallower than BoneBiteLeastCm, it does not hold.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Lodged")
	FVector2D BoneBiteDepthCmMinMax = FVector2D(1.f, 5.f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Lodged")
	FVector2D BoneBiteBladeShareMinMax = FVector2D(0.3f, 0.85f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Lodged")
	FVector2D BoneBiteBladeKgMinMax = FVector2D(1.f, 2.5f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Lodged")
	FVector2D BoneBiteThrustCmMinMax = FVector2D(1.5f, 5.f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Lodged", meta=(ClampMin="0", Units="cm"))
	float BoneBiteLeastCm = 0.6f;

	// A blunt blow (a fist, a mace, a club) breaks the bone it strikes when what gets through the armour over it is more than
	// this (J): from the first number for a body of BlowBreakStrengthMinMax.X Strength to the second for one of .Y. A blow on
	// a hand or a collarbone goes by the forearm's, on a foot by the shin's, and counts BlowBreakEndShare of itself.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Bones")
	FVector2D BlowBreakForearmJoulesMinMax = FVector2D(190.f, 380.f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Bones")
	FVector2D BlowBreakUpperArmJoulesMinMax = FVector2D(260.f, 520.f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Bones")
	FVector2D BlowBreakThighJoulesMinMax = FVector2D(350.f, 700.f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Bones")
	FVector2D BlowBreakShinJoulesMinMax = FVector2D(290.f, 580.f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Bones")
	FVector2D BlowBreakStrengthMinMax = FVector2D(5.f, 60.f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Bones", meta=(ClampMin="0", ClampMax="1"))
	float BlowBreakEndShare = 0.5f;
	// How far past the end of the cross a hand or forearm still lies in its shadow (cm): about the half of a hand's thickness.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Combat|Clash", meta=(ClampMin="0"))
	float BladeCrossHandCm = 4.f;

	// After two weapons meet, neither hurts anybody until it is swung anew: its striking end has to go at least
	// StrokeNewSwingCm away from where the meeting left it, a way other than the one the swing was going, so the hands
	// trembling or springing back off the meeting is no new blow. Having lain still (under StrokeRestSpeed) for
	// StrokeRestSeconds, a swing on the same way counts as new too.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Impact", meta=(ClampMin="0.0"))
	float StrokeNewSwingCm = 45.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Impact", meta=(ClampMin="0.0"))
	float StrokeRestSeconds = 0.35f;

	// The front of a hand closed on a weapon, the roots of the fingers turned to the foe, takes no harm: a weapon that
	// lands there is stopped as by a guard. The front begins HandGuardFromCm out from the middle of the hand towards the
	// knuckles; the back of the hand and the wrist are hurt as before.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Impact")
	bool bArmedHandFrontGuards = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Impact")
	float HandGuardFromCm = 1.f;

	// Distance in cm between two weapon segments that counts as a clash.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Clash")
	float ClashRadius = 7.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Clash")
	float ClashMinCombinedSpeed = 120.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Clash")
	float ClashCooldown = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Clash")
	float ClashSearchRadius = 300.f;

	// Looking for bodies around it (sight, blades to meet) from the list of bodies rather than the physics scene: a body counts
	// when its capsule, or its pelvis by this much more (limbs of one lying down), is within the search radius.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Combat")
	float BodySearchLimbSlackCm = 100.f;

	float FlinchLeft[2] = { 0.f, 0.f };

	UPROPERTY(Replicated, VisibleAnywhere, BlueprintReadOnly, Category="Aedir|Combat")
	bool bLeftGuard = false;

	UPROPERTY(Replicated, VisibleAnywhere, BlueprintReadOnly, Category="Aedir|Combat")
	bool bRightGuard = false;

	UPROPERTY(Replicated, VisibleAnywhere, BlueprintReadOnly, Category="Aedir|Combat")
	FAedirSwingState LeftSwing;

	UPROPERTY(Replicated, VisibleAnywhere, BlueprintReadOnly, Category="Aedir|Combat")
	FAedirSwingState RightSwing;

	UPROPERTY(Replicated, VisibleAnywhere, Category="Aedir|Combat|Arm")
	FAedirArmNetState LeftArmNet;

	UPROPERTY(Replicated, VisibleAnywhere, Category="Aedir|Combat|Arm")
	FAedirArmNetState RightArmNet;

	// True while the weapon is held in one hand and either it is two-handed or both guards are held.
	UPROPERTY(Replicated, VisibleAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Grip")
	bool bTwoHandGrip = false;

	UPROPERTY(Replicated, VisibleAnywhere, Category="Aedir|Combat|Kick")
	FAedirKickNetState KickNet;

	// Damage reduction per body zone, indexed by EAedirBodyZone. Range 0..0.9.
	UPROPERTY(Replicated, VisibleAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Armor")
	TArray<float> ArmorProtection;

	// Injury per limb, indexed by EAedirLimb. Range 0..1.
	UPROPERTY(Replicated, VisibleAnywhere, BlueprintReadOnly, Category="Aedir|Combat|Injury")
	TArray<float> LimbInjury;

	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// Owning client sends the change to the server; the server applies it to the replicated guard flag.
	UFUNCTION(BlueprintCallable, Category="Aedir|Combat")
	void SetGuard(EAedirHand Hand, bool bActive);

	// Local player only. While the guard is held the mouse moves the arm: MouseDeltaThisFrame uses raw mouse axis values (MouseY is positive when the mouse moves down).
	UFUNCTION(BlueprintCallable, Category="Aedir|Combat")
	void AddSwingInput(EAedirHand Hand, FVector2D MouseDeltaThisFrame, float DeltaTime);

	// Thrust mode (Alt held): the weapon points where the camera looks and the mouse pushes it forward and pulls it back.
	void SetThrustMode(bool bActive);

	// Places an arm at an exact aim, for tests without a mouse.
	void DevSetArmAim(EAedirHand Hand, FVector2D AimDegrees, float Extension);
	// Where the arm wants the hand and the blade, and where they are, in the body's frame.
	FString DevDescribeArm(EAedirHand Hand) const;

	// Direction the blade held by this hand should point in, with how much of the stance is blended in.
	bool GetWeaponAim(EAedirHand Hand, FVector& OutDirectionWorld, float& OutAlpha) const;

	// The second hand of a two-hand grip: which hand it is and where it closes on the weapon, in the space of the hand that carries the weapon.
	bool GetSecondaryGrip(EAedirHand& OutHand, FVector& OutPointInPrimaryHand, FVector& OutBladeInPrimaryHand, float& OutAlpha) const;

	// True while the right mouse button holds a weapon with the second hand up on its blade.
	bool IsHalfSwording() const;

	// The second hand comes off the weapon for a while, as when it is torn loose.
	void LoseGrip(float Seconds);

	// What the joint holding the second hand on the weapon carries, or -1 when there is none.
	float GetGripJointForce() const;

	// A weapon that only hangs from the hand, with no stance and no move to or from the belt going on.
	bool IsHangingWeapon(EAedirHand Hand) const;

	// How far the second hand has gone over to the half-sword hold, from 0 to 1.
	float GetHalfSwordShare() const;

	// Which way the elbow of this hand points in the stance, in the frame of the body.
	bool GetElbowHint(EAedirHand Hand, FVector& OutLocal, float& OutAlpha) const;

	// How firmly the wrist keeps its angle: in a fight the arm does the moving, in a thrust the blade lies along the forearm.
	float GetWristFirmShare(EAedirHand Hand) const;
	// How far a weapon is held out before the body (0 drawn in, 1 the arms straight): the wrist then lets the blade run on from the forearm.
	float GetHeldOutShare(EAedirHand Hand) const;
	bool IsSteeringWeapon() const;
	// Sets one point of the measured sword stance table for this run (rows bottom to top, columns left to right), for fitting it.
	static void DevSetStanceCell(int32 Row, int32 Col, const FVector& Hand, float BladePitch, float BladeYaw);

	// How far the arm alone aims the weapon, the wrist held at one angle: all of it in a fight with a blade in hand.
	float GetArmLedShare(EAedirHand Hand) const;

	// The angle between the forearm and a weapon that only hangs from the hand.
	float GetHangWristDegrees(EAedirHand Hand) const;

	// A big object in both hands: where its middle is, how big it is, and how far the hands have come to it.
	bool GetObjectCarry(FVector& OutCenterWorld, float& OutRadiusCm, float& OutAlpha) const;

	// Holds a kick at that share of its length, for a look at the pose. Below zero lets it run.
	void DevHoldKick(float Share);
	FVector2D DevGetPoseAim(EAedirHand Hand) const { return GetArm(Hand).PoseAimDeg; }

	// How far the spine turns with a weapon pulled to the side.
	float GetSwingTwistDegrees() const;

	// How far the trunk bends forward with the weapon (negative: back), from how low or high the arm has it.
	float GetSwingBendDegrees() const;
	bool HasAITarget() const { return AITarget != nullptr; }
	// Whom this body is fighting now, so the HUD can tell a foe that is fighting the player from one that only could.
	AAedirCreature* GetAITarget() const { return AITarget; }

	// Whether this creature can see or hear another from where it stands.
	bool CanNotice(const AAedirCreature* Other) const { return Other && (CanSeeTarget(Other) || CanHearTarget(Other)); }
	void SetAIGrudge(AAedirCreature* Attacker);
	// Its leader was struck: the one who did it comes before every other foe, also one striking this body, until it is down
	// and out or AIGrudgeSeconds have gone by with no further blow.
	void DefendAgainst(AAedirCreature* Attacker, const AAedirCreature* Defended);
	bool IsDefending(double Now) const;
	float GetPunchLeanDegrees() const;

	// Puts the blade of that hand there at once, when it takes over a weapon from elsewhere.
	void SetWeaponDirNow(EAedirHand Hand, const FVector& DirectionWorld);

	// Another blade struck the weapon in that hand, carrying this much of its speed into it.
	void ReceiveClash(EAedirHand Hand, const FVector& Push);
	// True where a blow lands on the front of a hand closed on a weapon (bArmedHandFrontGuards).
	bool IsOnArmedHandFront(FName Bone, const FVector& At) const;

	// Local player only. Mouse wheel steps change how far the arm reaches, 0..1.
	UFUNCTION(BlueprintCallable, Category="Aedir|Combat")
	void AddExtensionInput(EAedirHand Hand, float WheelDelta);

	// Server or NPC entry point. Validates guard, cooldown and stamina before starting the swing.
	UFUNCTION(BlueprintCallable, Category="Aedir|Combat")
	bool StartSwing(EAedirHand Hand, EAedirSwingType Type);

	// The head drawn back and thrown at what is before it. The owning client starts it at once and asks the server, which
	// works out what it strikes; the server and NPCs start it directly.
	UFUNCTION(BlueprintCallable, Category="Aedir|Combat|Headbutt")
	bool StartHeadbutt();
	bool CanStartHeadbutt() const;
	bool IsHeadbutting() const { return HeadbuttElapsed >= 0.f; }
	// How far the head is drawn back (-1) or thrown (1) just now.
	float GetHeadbuttShare() const;
	static float EvaluateHeadbutt(float Elapsed, float WindSeconds, float ThrowSeconds, float RecoverSeconds);

	// Owning client predicts the kick and asks the server to apply it. The server and NPCs apply it directly.
	UFUNCTION(BlueprintCallable, Category="Aedir|Combat|Kick")
	bool StartKick();

	// Server only.
	UFUNCTION(BlueprintCallable, Category="Aedir|Combat|Armor")
	void SetArmorProtection(EAedirBodyZone Zone, float Protection);

	UFUNCTION(BlueprintPure, Category="Aedir|Combat|Armor")
	float GetArmorProtection(EAedirBodyZone Zone) const;

	UFUNCTION(BlueprintPure, Category="Aedir|Combat|Injury")
	float GetLimbInjury(EAedirLimb Limb) const;
	// Every limb as sound as it was.
	void ClearLimbInjuries();

	UFUNCTION(BlueprintPure, Category="Aedir|Combat|Arm")
	FVector GetHandVelocity(EAedirHand Hand) const;

	UFUNCTION(BlueprintPure, Category="Aedir|Combat|Arm")
	FVector GetTipWorld(EAedirHand Hand) const;

	UFUNCTION(BlueprintPure, Category="Aedir|Combat")
	bool IsGuardActive(EAedirHand Hand) const;

	UFUNCTION(BlueprintPure, Category="Aedir|Combat")
	bool IsInFightStance() const;

	// Hurt just now: that hand comes out of the guard for this long and a swing of it going is dropped; the guard comes back
	// after if still held. The stance, the other hand and the view go on.
	void Flinch(EAedirHand Hand, float Seconds);
	bool IsFlinching(EAedirHand Hand) const { return FlinchLeft[Hand == EAedirHand::Left ? 0 : 1] > 0.f; }

	// A dent shown where a blow landed on plate, on every machine.
	// A puff of dust knocked off where a solid fist landed, on every machine.
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastFistDust(FVector_NetQuantize Point, FVector_NetQuantizeNormal Normal, float Strength);

	// Dust and bits knocked off a fixed thing of that Ground (EAedirDustGround) by a body's blow, on every machine.
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastKnockOff(FVector_NetQuantize Point, FVector_NetQuantizeNormal Normal, float Strength, uint8 Ground);

	UFUNCTION(NetMulticast, Unreliable)
	void MulticastArmourDent(class AAedirCreature* Victim, FName Bone, FVector_NetQuantize Point, FVector_NetQuantizeNormal Normal, float EnergyJoules);

	UFUNCTION(BlueprintPure, Category="Aedir|Combat")
	bool GetGuardPose(EAedirHand Hand, float& OutAlpha) const;

	// Returns the simulated hand position of the arm. Alpha is the arm activity, 1 while guarded or swinging.
	UFUNCTION(BlueprintPure, Category="Aedir|Combat")
	bool GetSwingPose(EAedirHand Hand, FVector& OutHandTargetWorld, float& OutAlpha) const;

	UFUNCTION(BlueprintPure, Category="Aedir|Combat")
	float GetFistAlpha(EAedirHand Hand) const;

	UFUNCTION(BlueprintPure, Category="Aedir|Combat")
	bool IsLeadFootRight() const;

	// True while the weapon is held in one hand and the second hand is on its grip.
	UFUNCTION(BlueprintPure, Category="Aedir|Combat|Grip")
	bool IsTwoHandGrip() const;

	// The hand that holds the weapon. While two-hand gripped the other hand is the secondary hand.
	UFUNCTION(BlueprintPure, Category="Aedir|Combat|Grip")
	EAedirHand GetGripHand() const;

	UFUNCTION(BlueprintPure, Category="Aedir|Combat|Kick")
	bool IsKicking() const;

	// Foot target of the kicking leg while a kick is in progress or still blending out. Returns false when the kick pose is not active.
	UFUNCTION(BlueprintPure, Category="Aedir|Combat|Kick")
	bool GetKickPose(bool& bOutLeftLeg, FVector& OutFootTargetWorld, float& OutAlpha) const;

	// For the dev tools: a bare fist of this speed lands on this bone of the body given, as one thrown would.
	void DevFistBlow(AAedirCreature* Victim, FName Bone, float SpeedCmPerSec);

	// Which way the kick goes, level.
	FVector GetKickDirection() const { return FVector(KickNet.Direction); }

	// How far the kicking foot is stretched and pointed along its shin, 0 to KickToePointShare.
	float GetKickToePoint() const;

	// Pure helpers used by the impact model and by tests.
	static float ComputeImpactEnergy(float MassKg, float SpeedCmPerSec);

	// A body's own blow or knock landing this hard (a fist, a foot, a head, a fall, a body thrown against something) knocks
	// a little dust off where it lands, back along Normal: none below FistDustFromJoules, the most at FistDustFullJoules.
	void KnockDust(const FVector& Point, const FVector& Normal, float EnergyJoules, const TCHAR* What = TEXT("blow"));
	// The same for any blow or knock, puffing from JoulesMinMax.X to the most at JoulesMinMax.Y.
	void KnockDustBetween(const FVector& Point, const FVector& Normal, float EnergyJoules, const FVector2D& JoulesMinMax, const TCHAR* What);
	// A held weapon or a fist struck on the world or a loose thing: dust by its energy and what it struck.
	void KnockDustOnWorld(const FHitResult& Hit, const FVector& Normal, float EnergyJoules, bool bWeapon, const TCHAR* What);
	// A fist, a head or a foot knocked on something fixed (Hit): what the thing is made of is thrown off where it was struck,
	// back along Normal, by FixedKnockOffJoulesMinMax.
	void KnockOffFixedThing(const FHitResult& Hit, const FVector& Normal, float EnergyJoules, const TCHAR* What);
	static EAedirBodyZone ClassifyBodyZone(FName BoneName);
	static float GetZoneDamageMultiplier(EAedirBodyZone Zone);
	static float ComputeDamageTypeFactor(EAedirDamageType Type, float AxialAlignment);
	static bool GetBoneLimb(FName BoneName, EAedirLimb& OutLimb);

	// Foot target of the kick arc. T01 is 0 at the start; the foot is drawn back and up to the wind-up by 0.42, swings round the
	// hip up through the front to the full extension at 0.62, and is back at the start at 1.
	static FVector EvaluateKickArc(const FVector& Start, const FVector& Hip, const FVector& Forward, float T01, float LiftCm = 0.f, float WindUpBackCm = 18.f, float WindUpBelowHipCm = 70.f, float ExtendHeightCm = 80.f);

private:
	bool IsAuthoritative() const;
	bool IsAutonomousProxy() const;
	bool IsSimulatedProxy() const;
	static int32 HandIndex(EAedirHand Hand);
	FAedirSwingState& GetSwingState(EAedirHand Hand);
	const FAedirSwingState& GetSwingState(EAedirHand Hand) const;
	FAedirArmDynamics& GetArm(EAedirHand Hand);
	const FAedirArmDynamics& GetArm(EAedirHand Hand) const;
	FAedirArmNetState& GetArmNet(EAedirHand Hand);
	const FAedirArmNetState& GetArmNet(EAedirHand Hand) const;
	AAedirItemActor* GetHeldItem(EAedirHand Hand) const;
	EAedirLimb GetArmLimb(EAedirHand Hand) const;

	void SetGuardInternal(EAedirHand Hand, bool bActive);
	bool CanStartSwing(EAedirHand Hand) const;
	bool IsArmActive(EAedirHand Hand) const;
	bool IsArmPosed(EAedirHand Hand) const;
	bool IsSecondaryGripHand(EAedirHand Hand) const;
	float ComputeWeightFactor(EAedirHand Hand) const;
	float ComputeSwingDuration(EAedirHand Hand) const;
	float GetEffectiveWeaponLength(EAedirHand Hand) const;
	float GetArmTotalMass(EAedirHand Hand) const;
	bool TryStartSwing(EAedirHand Hand, EAedirSwingType Type, const FVector2D& Direction);
	void StartSwingInternal(EAedirHand Hand, EAedirSwingType Type, const FVector2D& Direction);
	void CancelSwing(EAedirHand Hand);
	void UpdateSwings(float DeltaTime);
	FVector GetSwingWorldTarget(EAedirHand Hand, EAedirSwingType Type, float Alpha) const;
	FVector GetSwingLocalTarget(EAedirHand Hand, EAedirSwingType Type, float Alpha) const;
	void SetGuardRestAim(EAedirHand Hand);

	bool EvaluateTwoHandGrip() const;
	void UpdateTwoHandGrip();
	FVector GetGripPointWorld() const;

	void BeginHeadbutt();
	void UpdateHeadbutt(float DeltaTime);
	void ResolveHeadbuttSweep(const FVector& From, const FVector& To, float DeltaTime);
	// The middle of the forehead, the further up by ExtraUpCm.
	FVector GetForeheadWorld(float ExtraUpCm = 0.f) const;
	UFUNCTION()
	void OnRep_HeadbuttCount();
	// A blow of some part of the body (a foot, the head) landing on another, as a fist does: by how fast it came in where it
	// met it, with that much weight behind it, heard as that take of that sound.
	// The fist sound for a blow landing on this bone: the face, a forearm or hand, or the rest of the body.
	static EAedirSfx FistSoundAt(FName Bone, EAedirBodyZone Zone);
	void ApplyBodyPartBlow(AAedirCreature* Victim, const FHitResult& Hit, const FVector& Motion, float Speed, float SoundSpeed, float MassKg, float PushShare, EAedirSfx Sound, float SoundTake, const TCHAR* Label);

	bool CanStartKick() const;
	bool TryStartKick();
	void BeginKick();
	void UpdateKick(float DeltaTime);
	// The kicking foot against something fixed; true when it struck it.
	bool KickFixedThing(const FVector& From, const FVector& To, float DeltaTime);
	void ResolveKickSweep(const FVector& From, const FVector& To, float DeltaTime);
	void ApplyKickImpact(AAedirCreature* Victim, const FHitResult& Hit, const FVector& FootMotion, float FootSpeed);
	// Watches the body a kick landed on and keeps it under KickMostLaunchSpeed.
	void UpdateKickLaunch(float DeltaTime);
	// The speed of a body's weight as a whole (its parts in physics weighed together, or its walking speed if none are).
	static FVector BodyLaunchVelocity(const AAedirCreature* Body, float* OutMassKg = nullptr);
	// For the hit log: every touch of the kicker's own body on the one it kicked, for KickContactWatchSeconds after the kick
	// landed, with the push it gave (to tell whether the leg's own body shoves it beyond the blow).
	UFUNCTION()
	void OnKickVictimTouched(UPrimitiveComponent* Touched, AActor* OtherActor, UPrimitiveComponent* OtherPart, FVector NormalImpulse, const FHitResult& Hit);
	void StopKickContactWatch();
	void UpdatePoseServo(EAedirHand Hand, FAedirArmDynamics& Arm, float DeltaTime);
	void PushFriend(AAedirCreature* Victim, FName Bone, EAedirBodyZone Zone, const FVector& Location, const FVector& Motion, float Energy, float MassKg, float Speed) const;
	FVector GetFootBoneWorld(bool bLeftLeg) const;
	FVector GetPelvisWorld() const;

	void UpdateArms(float DeltaTime);
	FVector ComputeArmShoulder(EAedirHand Hand) const;
	FVector ComputeArmTarget(EAedirHand Hand, const FAedirArmDynamics& Arm) const;
	FVector ComputeArmTip(EAedirHand Hand, const FAedirArmDynamics& Arm) const;
	void IntegrateArm(EAedirHand Hand, FAedirArmDynamics& Arm, float DeltaTime);

	// Holds a stuck blade where it is lodged until the time is up or the arm tears it out.
	void UpdateLodged(EAedirHand Hand, FAedirArmDynamics& Arm, float DeltaTime);
	// A direction for the blade from the hand, turned about the hand until the blade lies clear of the own body.
	FVector ClearDirOfOwnBody(EAedirHand Hand, const FVector& HandWorld, const FVector& Dir) const;
	// The hand and blade of the reference key poses blended for where the mouse is, in the body's frame. False when off.
	bool ComputeKeyPose(EAedirHand Hand, const FAedirArmDynamics& Arm, FVector& OutHandLocal, FVector& OutBladeLocal) const;
	// The blade stays in the bone it struck, this deep along the way it went in.
	void LodgeIn(FAedirArmDynamics& Arm, USkeletalMeshComponent* VictimBody, FName Bone, const FHitResult& Hit, const FVector& Way, float DepthCm);

	// The arm is stopped where it met a body: it goes back to where it was before this frame's move and loses its speed,
	// a share of it thrown back the other way.
	void BlockAgainstBody(FAedirArmDynamics& Arm, float Bounce);
	// A bare fist thrown at something fixed: a wall, a tree, a rock.
	void StrikeFixedThing(EAedirHand Hand, FAedirArmDynamics& Arm, const FVector& From, const FVector& To, const FVector& PrevTo, float RadiusCm);

	// What the hand holds is kept out of the body that holds it: the blade turns aside from the trunk, the head and the legs.
	void KeepOutOfOwnBody(EAedirHand Hand, FAedirArmDynamics& Arm);

	// A body a blade has just cut clean through, which it may pass on through for a moment.
	TWeakObjectPtr<AActor> PassVictim[2];
	double PassUntil[2] = { 0.0, 0.0 };

	// The body each hand's weapon last touched, and when: a blade that stays against it does not strike again.
	// When a clash or a knock on the world was last heard, and each hand's last swing through the air.
	double LastClashSoundTime = -1.0;
	// The blade this one last touched and when, and when a scrape and sparks were last made.
	TWeakObjectPtr<const AActor> LastBladeTouch;
	double LastBladeTouchTime = -1.0;
	double LastScrapeSoundTime = -1.0;
	// How far the blades have slid along each other while touching since the scrape was last heard.
	float ScrapeSlidCm = 0.f;
	double LastSparkTime = -1.0;
	double LastClashKnockTime = -1.0;
	void KnockOnWorld(const AAedirItemActor* Item, const FHitResult& Hit, float KnockSpeed);
	bool HearBladesMeet(EAedirHand Hand, const AAedirItemActor* Item, const AAedirItemActor* OtherItem, const AActor* Holder, const FVector& Point, const FVector& Normal, const FVector& Relative, float MyAlong, float TheirAlong, float ClashSpeed);
	// Where each hand's weapon was last frame, from its grip to its point, and how fast both ends went.
	struct FAedirBladeSeen
	{
		TWeakObjectPtr<const AAedirItemActor> Item;
		FVector Grip = FVector::ZeroVector;
		FVector Tip = FVector::ZeroVector;
		FVector GripVelocity = FVector::ZeroVector;
		FVector TipVelocity = FVector::ZeroVector;
		// The same the frame before.
		FVector CameGripVelocity = FVector::ZeroVector;
		FVector CameTipVelocity = FVector::ZeroVector;
		// The nearest blade another holds across this one, and on which side of it this one lay last frame.
		TWeakObjectPtr<const AAedirItemActor> Watched;
		float WatchedSide = 0.f;
		// The way square to both blades that side was measured along, kept so a blade turning past the other's line is not taken
		// for one going through it.
		FVector WatchedAcross = FVector::ZeroVector;
		// What fixed thing in the world it last touched, and when.
		TWeakObjectPtr<const AActor> WorldThing;
		double WorldTouchTime = -1.0;
	};
	FAedirBladeSeen BladeSeen[2];
	double LastWorldKnockTime = -1.0;
	int32 BladesThroughCount = 0;
	void UpdateBladeContacts(float DeltaTime);
	// Tells (aedir.HitLog) when this blade is found on the other side of another's without the two having stopped on each
	// other: the physics let one through.
	void WatchBladeThrough(FAedirBladeSeen& Seen, const AAedirItemActor* Item, const FVector& Grip, const FVector& Tip, float DeltaTime);
	// Two blades closing on each other faster than the physics step can catch (thin steel turning about the hand goes more
	// than its own thickness in one step): the closing is taken out of both bodies by an equal and opposite push where
	// they will meet, before they pass. Returns whether it pushed.
	// Whether a blow onto this victim's hand or forearm came down along the blade it holds, touched just before, onto that
	// blade's cross, which stops it there.
	bool IsCaughtOnCross(const AAedirCreature* Victim, FName Bone, const FVector& At, double Now) const;
	bool MeetBladeAhead(const AAedirItemActor* Item, const AAedirItemActor* Other, const FVector& OnMine, const FVector& OnTheirs, const FVector& Across, float DeltaTime);
	int32 BladesMetAheadCount = 0;
public:
	// Whether the weapon in this hand has touched another's or a thing in the world within the last Seconds.
	bool HasHeldTouchedWithin(EAedirHand Hand, double Seconds) const;
	// How fast a place on a weapon held in one of this body's hands moves now.
	FVector GetHeldPointVelocity(const AAedirItemActor* Item, const FVector& Point) const;
	// The physics stopped the weapon in this hand against another (OtherItem, held by OtherHolder) or against the world
	// (none), the two meeting at Relative speed: the clash, the scrape or the knock is heard, and sparks fly off steel.
	void OnHeldPhysicalContact(EAedirHand Hand, const FHitResult& Hit, const AAedirItemActor* OtherItem, const AActor* OtherHolder, const FVector& Relative);
private:
	// Where each hand's edge last opened the skin, on whom and when, so the cut it draws runs on from there.
	FVector LastSlicePoint[2] = { FVector::ZeroVector, FVector::ZeroVector };
	TWeakObjectPtr<AActor> LastSliceVictim[2];
	double LastSliceTime[2] = { -1.0, -1.0 };
	// What is left of the blow behind each hand's cut to draw it on with (J).
	float SliceJoulesLeft[2] = { 0.f, 0.f };
	void LetEdgeThroughSkin(EAedirHand Hand, const FVector& From, const FVector& To, const FVector& FromVelocity, const FVector& ToVelocity);
	void SliceAlong(EAedirHand Hand, class AAedirCreature* Victim, const FHitResult& Hit, const FVector& TipVelocity, const FVector& BladeDir, double Now, float CameInSpeed, float MassEff, bool bInCut);
	void Rebound(EAedirHand Hand, FAedirArmDynamics& Arm, const FVector& Normal, float IntoSpeed, float Length);
	double LastWhooshTime[2] = { -1.0, -1.0 };
	TWeakObjectPtr<AActor> TouchVictim[2];
	FName TouchPart[2];
	double TouchTime[2] = { -1.0, -1.0 };
	float TouchSpeed[2] = { 0.f, 0.f };
	// How fast the striking end of each hand went over the last frames, with when: a blow is counted at the speed it came
	// in at, which the frame it is stopped against the body no longer shows.
	TArray<TPair<double, FVector>> RecentStrikeVelocity[2];
	// Each hand's swing that has spent its force (StrokeRestSpeed): on what and which part, when, and the way it was going.
	bool bStrokeSpent[2] = { false, false };
	double StrokeSpentTime[2] = { -1.0, -1.0 };
	FVector StrokeSpentWay[2] = { FVector::ZeroVector, FVector::ZeroVector };
	TWeakObjectPtr<const AActor> StrokeSpentOn[2];
	FName StrokeSpentPart[2];
	FVector StrokeVelocity[2] = { FVector::ZeroVector, FVector::ZeroVector };
	// The weapon in this hand has struck something with its swing's force: nothing else is hurt until the swing is over.
	void SpendStroke(EAedirHand Hand, const AActor* On, FName Part, const TCHAR* What);
	// Ends a spent swing once the weapon has slowed or turned (StrokeRestSpeed, StrokeTurnDegrees).
	void UpdateStroke(EAedirHand Hand, const FVector& TipVelocity);
	// Spent on another weapon: where the striking end was left, from the body, and since when it has lain still
	// (StrokeNewSwingCm).
	bool bStrokeMetWeapon[2] = { false, false };
	bool bStrokeRested[2] = { false, false };
	FVector StrokeAnchor[2] = { FVector::ZeroVector, FVector::ZeroVector };
	float StrokeStillSeconds[2] = { 0.f, 0.f };
	// Where each hand's striking segment was over the last moments (time, near end, far end), so its speed is taken over a
	// span long enough that a part jumping for a single frame is not taken for a blow.
	struct FAedirStrikeTrace
	{
		double Time = 0.0;
		FVector From = FVector::ZeroVector;
		FVector To = FVector::ZeroVector;
	};
	TArray<FAedirStrikeTrace> StrikeTrail[2];
	// Dev: the nearest a thrown fist came to what it went for.
	float AINearestFistCm = 0.f;
	// Whether the body bent down over someone down by itself, and whether it still wants to this frame.
	bool bAIStooped = false;
	bool bAIWantsStoop = false;
	float AINearestLag = 0.f;
	float AINearestReach = 0.f;
	float AIArmLength = 0.f;
	void ApplyRemoteArmState(EAedirHand Hand, FAedirArmDynamics& Arm, float DeltaTime);
	void PublishArmState(EAedirHand Hand, const FAedirArmDynamics& Arm);
	void SendArmAimToServer(float DeltaTime);
	void UpdateArmActivity(EAedirHand Hand, FAedirArmDynamics& Arm, float DeltaTime);

	void UpdateClashes(float DeltaTime);
	void RefreshClashCandidates();
	bool IsClashCooldownElapsed(const AAedirCreature* Other, double Now) const;
	void ResolveClash(EAedirHand Hand, FAedirArmDynamics& Arm, AAedirCreature* Other, const FVector& OtherVelocity, const FVector& Normal, float CombinedSpeed, double Now);

	void UpdateImpacts(EAedirHand Hand, FAedirArmDynamics& Arm, float DeltaTime);
	bool IsImpactOnCooldown(EAedirHand Hand, const AActor* Victim, double Now, FName Part = NAME_None) const;
	void RegisterImpact(EAedirHand Hand, AActor* Victim, double Now, FName Part = NAME_None);
	// The part of a body a bone belongs to, for telling blows apart.
	static FName GetStruckPart(FName Bone);
	void ProcessImpactSweep(EAedirHand Hand, FAedirArmDynamics& Arm, const FVector& From, const FVector& To, const FVector& FromVelocity, const FVector& ToVelocity, float RadiusCm, float MassEff, double Now);

	// Where what the hand strikes with really is this frame: the held thing as the body carries it, or the fist. From the
	// handle end to the far end, and how thick it is.
	bool GetStrikingSegment(EAedirHand Hand, FVector& OutFrom, FVector& OutTo, float& OutRadiusCm) const;

	// That segment as it was last frame, so a blow is the path the real weapon took.
	FVector StrikePrevFrom[2];
	FVector StrikePrevTo[2];
	TWeakObjectPtr<const AActor> StrikePrevItem[2];
	bool bStrikePrevValid[2] = { false, false };
	// Time left after getting up before the arms strike again.
	float RisingStrikeCalmLeft = 0.f;
	void ApplyCreatureImpact(EAedirHand Hand, FAedirArmDynamics& Arm, AAedirCreature* Victim, const FHitResult& Hit, const FVector& TipVelocity, float RelativeSpeed, float MassEff, float AxialAlignment);
	void ApplyPhysicsImpact(FAedirArmDynamics& Arm, const FHitResult& Hit, UPrimitiveComponent* HitComponent, float RelativeSpeed, float MassEff);
	void ApplyLimbInjury(EAedirLimb Limb, float Amount);
	void HealLimbInjuries(float DeltaTime);

	void UpdateAI(float DeltaTime);
	void UpdateAITarget(double Now);
	bool CanSeeTarget(const AAedirCreature* Target) const;
	// Lying or getting up, awake and not given up.
	static bool IsDownAwake(const AAedirCreature* Target);
	// Down, awake or senseless, alive and not given up: the foe it fights is kept while it lies near.
	bool IsKeptDown(const AAedirCreature* Target) const;
	// Hands up, backs away from a foe on its feet that comes too near.
	void KeepAwayGivenUp(float DeltaTime);
	TWeakObjectPtr<const AAedirCreature> AIKeepingAway;
	// Where the body is, not where its capsule was left when it fell.
	static FVector GetBodyLocation(const AAedirCreature* Target);
	// Whether a sphere of this radius around Center reaches the body (its capsule, or where it lies).
	bool ReachesBody(const FVector& Center, float Radius, const AAedirCreature* Other) const;
	// Whether the noise the target makes reaches this creature's ears.
	bool CanHearTarget(const AAedirCreature* Target) const;

	UFUNCTION(Server, Reliable)
	void ServerSetGuard(EAedirHand Hand, bool bActive);

	UFUNCTION(Server, Unreliable)
	void ServerUpdateArmAim(EAedirHand Hand, FVector2D Aim, float Extension);

	UFUNCTION(Server, Reliable)
	void ServerSetThrustMode(bool bActive);

	UFUNCTION(Server, Reliable)
	void ServerSetHandModes(bool bNewOffHandFree, bool bNewHalfSword);

public:
	// The player's own way of holding: the off hand let go of a weapon it would hold with both (right button held down), and
	// the hand slid up onto the blade (right button clicked).
	void SetOffHandFree(bool bFree);
	void ToggleHalfSword();
	bool IsHalfSwordToggled() const { return bHalfSwordToggled; }
	// For the dev tools: the state of one arm as the combat sees it.
	const FAedirArmDynamics& DevGetArm(EAedirHand Hand) const { return GetArm(Hand); }
	FString DevMeasurePose(EAedirHand Hand) const;
	// While a weapon is up in the stance its arms are moved by the pose itself, not left to their muscles: what is shown is then
	// exactly the pose the model asks, whichever way it came (the arm's own physics stopped short by an amount that hung on the
	// way it came). True for a hand holding the weapon so, or on its grip.
	bool WantsPosedArm(EAedirHand Hand) const;
private:
	UPROPERTY(Replicated)
	bool bOffHandFree = false;
	UPROPERTY(Replicated)
	bool bHalfSwordToggled = false;

	// True while the hand holds a weapon up in the stance, where the mouse moves the blade and not a fist.
	bool IsWeaponStance(EAedirHand Hand) const;
	// Both hands stay on a two-handed weapon also with no button held, except while a hand goes to the belt.
	bool IsGripHeld() const;
	bool IsObjectGrip() const;
	// Long enough for a second hand on it: not knives.
	static bool CanHalfSword(const AAedirItemActor* Item);
	void UpdateGrip(float DeltaTime);
	void UpdateObjectCarry();
	float GetSecondaryGripLocalCm(const AAedirItemActor* Item) const;
	// Where on the item the upper hand of a plain two-handed hold closes: the top of the handle, under the guard.
	static float GetUpperHandleCm(const AAedirItemActor* Item);
	FVector ComputeHalfSwordDir(EAedirHand Hand, const FAedirArmDynamics& Arm) const;
	float GetHalfSwordForwardDegrees(EAedirHand Hand, const FAedirArmDynamics& Arm) const;
	FVector ComputeCarriedDir(EAedirHand Hand) const;
	float GetFightShare() const;
	static FCollisionObjectQueryParams GetHeldBlockObjects();
	bool SweepHeldBlade(const AAedirItemActor* Item, const FVector& HandWorld, const FVector& Direction, float LengthCm, FHitResult& OutHit) const;
	void ResolveHeldCollision(EAedirHand Hand, FAedirArmDynamics& Arm, const FVector& PrevHand, const FVector& PrevDir, float DeltaTime);
	FVector ComputeHalfSwordHand(EAedirHand Hand, const FAedirArmDynamics& Arm, const AAedirItemActor* Item) const;
	FVector ComputeStanceHandLocal(EAedirHand Hand, const FAedirArmDynamics& Arm) const;
	// The mouse moves the hand around the shoulder and the blade follows by its weight.
	bool UsesHandLedSwing(EAedirHand Hand) const;
	FVector ComputeHandLedPivotLocal(EAedirHand Hand) const;
	FVector ComputeHandLedHandLocal(EAedirHand Hand, const FAedirArmDynamics& Arm) const;
	FVector ComputeHandLedBladeDir(EAedirHand Hand, const FAedirArmDynamics& Arm, const AAedirItemActor* Item) const;
	FVector ComputeSwingHandKey(EAedirHand Hand, const FVector& Rest, float Travel) const;
	FVector2D ComputeSwingBladeKey(EAedirHand Hand, const AAedirItemActor* Item, float Travel) const;
	void ComputePolearmPose(EAedirHand Hand, const FAedirArmDynamics& Arm, const AAedirItemActor* Item, FVector& OutHandLocal, FVector& OutDirLocal) const;
	// The pole's pose from the swing and raise angles alone, as it is carried out of the fight.
	void ComputePolearmPoseFromAngles(EAedirHand Hand, const FAedirArmDynamics& Arm, const AAedirItemActor* Item, FVector& OutHandLocal, FVector& OutDirLocal) const;
	void UpdatePoseAim(EAedirHand Hand, FAedirArmDynamics& Arm, float DeltaTime, float StrengthFactor, float WeaponWeight);
	// Spears, staves and the like: too long to hold in front of the groin.
	static bool IsPolearm(const AAedirItemActor* Item);
	FVector ComputeObjectCenter(const FAedirArmDynamics& Arm, const AAedirItemActor* Item) const;
	FVector ComputeWeaponTargetDir(EAedirHand Hand, const FAedirArmDynamics& Arm) const;
	FVector ComputeWeaponModelDir(EAedirHand Hand, const FAedirArmDynamics& Arm) const;
	void UpdateWeaponDir(EAedirHand Hand, FAedirArmDynamics& Arm, float DeltaTime, float StrengthFactor, float WeaponWeight);

	EAedirHand GetAIWeaponHand() const;
	bool UpdateAIWeaponStrike(EAedirHand Hand, float Distance, float Reach, float DeltaTime);
	// Bare fists thrown the way the player throws them: drawn back or out, then at the head or the body of the enemy.
	void UpdateAIFistStrike(float Distance, float Reach, float DeltaTime);
	// The fists' (and a one-handed blade's) fight as the player fights it: the buttons held and a hand on a mouse drawing the
	// arm back to one side, or up, and throwing it across or down.
	void UpdateAIFistArms(class UAedirFistArms* Fists, bool bArmed, float Distance, float Reach, float DeltaTime);
	void ReleaseAIFistArms();
	// Where a blade is put to meet a blow coming from one place and going to another, as a share of the field.
	FVector2D GetParryAim(const class UAedirFistArms* Fists, const FVector& Chest, const FVector& ComesFrom, const FVector& GoesTo, float LookPitch) const;
	void WatchForDevGuard(float DeltaTime);
	FVector GetBladesMeetPoint(const AAedirItemActor* Item, const FVector& MyGrip, const FVector& MyWay, float Length, const AAedirItemActor* OtherItem, float OtherLength, const FVector& Touch, float& OutGap) const;
	void WatchClashFromBeside(const AAedirItemActor* Item, const AAedirItemActor* OtherItem, const FVector& Point) const;
	bool bDevGuardSeen = false;
	FVector DevGuardFrom = FVector::ZeroVector;
	FVector DevGuardNearest = FVector::ZeroVector;
	float DevGuardQuiet = 0.f;
public:
	// For a test (NpcGuard watch): held still, the next fast blow at it is watched and the guard then set on its line.
	bool bDevGuardWatch = false;
private:
	// Resting, it has the breath to strike a foe who has come within reach.
	bool CanAIStrikeWhileResting() const;
	bool bAIStandAside = false;
	// Running away from its foes now (disarmed, maimed or given up).
	bool bAIFleeing = false;
	void SetAIFleeing(bool bFleeing);
	bool HasClearLineTo(const AAedirCreature* Target) const;
	FVector GetFleeWay(const FVector& From) const;
	bool bAIResting = false;
	// A friend stands where a blow would go this frame: none is thrown.
	bool bAIFriendInWay = false;
	// Steps away from friends too near, and finds whether one stands in the way of a blow of this reach.
	void KeepFromFriends(float Reach, bool bArmed);
	// How many of its side go at this foe at once at most, and whether it waits outside for now.
	int32 GetMostOn(const AAedirCreature* Foe) const;
	void UpdateAIWait();
	// How many of its side stand nearer to its foe than it does.
	int32 AIAheadOfMe = 0;
	bool bAIWaits = false;
	double AIChanceUntil = -1.0;
	double AINextChance = 0.0;
	// The fighter's feet carry it toward that place no faster than MostSpeed (cm/s).
	void BrakeAIClosing(const FVector& Toward, float MostSpeed);
	// The fight as a run of blows: pressed in for a few, then drawn back out of reach, then circled round the foe a while
	// before it goes in again.
	enum class EAedirAITactic : uint8 { Press, Withdraw, Circle };
	EAedirAITactic AITactic = EAedirAITactic::Press;
	int32 AIBlowsLeft = 2;
	float AITacticTimer = 0.f;
	float AITacticOffCm = 0.f;
	float AICircleSide = 1.f;
	void UpdateAITactic(float DeltaTime, float Distance, bool bArmed);
	void SetAITactic(EAedirAITactic Tactic, const TCHAR* Why);
	// A blow has been thrown at the foe.
	void NoteAIBlow();
	// A person's run of blows (AAedirNpc::PlanCombination): how many it planned, how many are still to come one straight
	// after the other, how many have gone, and how much longer than usual it keeps its guard after.
	int32 AIComboBlows = 0;
	int32 AIComboLeft = 0;
	int32 AIComboThrown = 0;
	float AIComboRestShare = 1.f;
	void PlanAICombo();
	bool ContinueAICombo(float Distance, float Reach);
	float GetAIAggression() const;
	int32 AIGrabSlot = INDEX_NONE;
	float AIGrabTimer = 0.f;
	void UpdateAIGrab(bool bArmed, float Distance, float DeltaTime);
	void ReleaseAIGrab();
	int32 AIMousePhase = 0;
	// The parry held now: where the mouse is put, how much longer it is held, and whether the blow coming was rolled for.
	FVector2D AIParryAim = FVector2D::ZeroVector;
	float AIParryLeft = 0.f;
	bool bAIParryRolled = false;
	bool bAIParryGo = false;
	int32 AIParries = 0;
	float AIMouseTimer = 0.f;
	// How long the foe has kept out of reach.
	float AIOutOfReachSeconds = 0.f;
	double NextAIKeepLogTime = 0.0;
	float AIMouseWait = 0.f;
	// How near the two bodies come at the least, from the last look at the foe.
	float AIBodiesApartCm = 0.f;
	FVector2D AIMouseWindup = FVector2D::ZeroVector;
	FVector2D AIMouseStrike = FVector2D::ZeroVector;
	int32 AIMousePart = 1;
	// The aim that points a fist from its shoulder at a point, as the player's mouse would set it.
	FVector2D ComputeFistAimAt(EAedirHand Hand, const FVector& PointWorld) const;
	// Where on the enemy a blow goes: 0 the head, 1 the body, 2 the legs.
	FVector GetAITargetPoint(int32 Part) const;
	EAedirHand AIFistHand = EAedirHand::Right;
	int32 AIFistPart = 0;
	FVector2D AIFistWindup = FVector2D::ZeroVector;

	UPROPERTY(Transient)
	TObjectPtr<AAedirCreature> AIGrudge;
	double AIGrudgeUntil = 0.0;
	bool bAIDefends = false;
	int32 AIStrikePhase = 0;
	bool bAITargetDown = false;
	float AIStrikeTimer = 0.f;
	FVector2D AIStrikeEnd = FVector2D::ZeroVector;

	bool bThrustMode = false;
	float DevKickHoldShare = -1.f;
	float HalfSwordAlpha = 0.f;

	// The weight of what each hand holds pulls on that hand.
	FAedirHeldWeight HeldWeight[2];

	// The second hand on a weapon, held where it closed on it.
	TWeakObjectPtr<class UPhysicsConstraintComponent> GripJoint;

	float GripJointStrain = 0.f;
	// The second hand's turn on the carrying one that the grip holds it to now.
	FQuat GripTurnHeld = FQuat::Identity;
	bool bGripTurnHeld = false;

	// Torn loose: the second hand stays off the weapon until this runs out.
	float GripLostSeconds = 0.f;
	float GripOutOfReachSeconds = 0.f;

	void UpdateHeldWeight(float DeltaTime);
	void UpdateGripJoint(float DeltaTime);
	void ReleaseGripJoint();
	bool bHalfSwordWantedLast = false;
	bool bObjectGripLast = false;
	float SecondaryGripBlend = 0.f;
	EAedirHand LastGripHand = EAedirHand::Right;

	UFUNCTION(Server, Reliable)
	void ServerStartHeadbutt();

	UFUNCTION(Server, Reliable)
	void ServerStartKick();

	UPROPERTY(Transient)
	TObjectPtr<AAedirCreature> Creature;

	// Who it fights; shared with every machine, for the compass of the one it fights.
	UPROPERTY(Transient, Replicated)
	TObjectPtr<AAedirCreature> AITarget;

	float GuardAlpha[2] = { 0.f, 0.f };
	float SwingCooldownRemaining[2] = { 0.f, 0.f };
	FAedirArmDynamics Arms[2];
	TArray<FAedirTimedContact> ImpactRecords[2];
	TArray<FAedirTimedContact> ClashRecords;
	TArray<TWeakObjectPtr<AAedirCreature>> ClashCandidates;
	TArray<TWeakObjectPtr<AActor>> ClashedThisTick;
	// What has already struck which body part this tick, and how (a blow, or an edge cutting along): a weapon held in both
	// hands is swept by each hand, and the sweep is taken in steps, but one weapon (or one fist) on one part lands once a tick.
	struct FAedirTickStrike
	{
		TWeakObjectPtr<const UObject> Striker;
		int32 FistHand = -1;
		TWeakObjectPtr<const AActor> Victim;
		FName Part;
		bool bSlice = false;
	};
	TArray<FAedirTickStrike> StruckThisTick;
	// Whether the last blow ApplyCreatureImpact landed opened a wound (a cut, stab or bruise) where it struck.
	bool bBlowOpenedWound = false;
	// True the first time this tick the striker (the weapon in the hand, or the bare fist) reaches this part this way; then
	// it is kept, and every later time this tick it is false.
	bool TakeTickStrike(EAedirHand Hand, const AActor* HeldItem, const AActor* Victim, FName Part, bool bSlice);
	float ClashCandidateTimer = 0.f;
	float ArmAimSendTimer = 0.f;

	// Headbutt timeline (below 0 none). Runs on every machine; only the server sweeps for what it strikes.
	float HeadbuttElapsed = -1.f;
	float HeadbuttCooldownRemaining = 0.f;
	bool bHeadbuttStruck = false;
	bool bHeadbuttThrown = false;
	FVector HeadbuttPrevForehead = FVector::ZeroVector;
	UPROPERTY(ReplicatedUsing=OnRep_HeadbuttCount)
	uint8 HeadbuttCount = 0;

	// Kick timeline. Runs on every machine; only the server sweeps for the strike.
	float KickCooldownRemaining = 0.f;
	float KickPoseAlpha = 0.f;
	bool bKickStruck = false;
	// The body the last kick landed on, watched for how fast it is sent off: for how much longer, its fastest yet and when,
	// and how much speed was taken off it.
	TWeakObjectPtr<AAedirCreature> KickLaunchVictim;
	float KickLaunchLeft = 0.f;
	float KickLaunchPeak = 0.f;
	float KickLaunchPeakAt = 0.f;
	float KickLaunchTaken = 0.f;
	FVector KickLaunchBefore = FVector::ZeroVector;
	TWeakObjectPtr<UPrimitiveComponent> KickContactBody;
	float KickContactLeft = 0.f;
	bool bKickContactNotifyWas = false;
	int32 KickContacts = 0;
	float KickContactMost = 0.f;
	float KickContactTotal = 0.f;
	FVector KickLaunchWay = FVector::ZeroVector;
	bool bKickPrevShin = false;
	FVector KickPrevShinWorld = FVector::ZeroVector;

	FVector KickPrevFootWorld = FVector::ZeroVector;
	// How fast and which way the body went over the ground as the kick began, on the ground; lost once, as the leg comes up.
	FQuat KickLogThigh = FQuat::Identity;
	FQuat KickLogShin = FQuat::Identity;
	float KickLoggedLag = 0.f;

	float AIRetargetTimer = 0.f;
	// Set once its looks round are shifted off the others', so bodies come together do not all look in the same frame.
	bool bAILookShifted = false;
	float AIAttackTimer = 0.f;
	double AILastSeenTime = 0.0;
	bool bAIApproaching = false;
	bool bAINextLeft = true;
	// The foe's guard was open on a side last frame (-1 its left, 1 its right, 0 none), and this opening is to be gone for.
	int32 AIFoeOpenSide = 0;
	bool bAISeizeOpening = false;
	float AIOpeningRecheck = 0.f;

	// Whether this creature has fought with a weapon in hand; one that has lost it, or its arms, runs for its life.
	bool bAIHadWeapon = false;
};
