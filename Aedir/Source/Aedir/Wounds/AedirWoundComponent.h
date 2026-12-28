#pragma once

#include "CoreMinimal.h"
#include "Combat/AedirCombatTypes.h"
#include "Components/ActorComponent.h"
#include "Math/RandomStream.h"
#include "Wounds/AedirCutSection.h"
#include "Wounds/AedirSever.h"
#include "Wounds/AedirWoundTypes.h"
#include "AedirWoundComponent.generated.h"

class UAedirBalanceComponent;
class UDecalComponent;
class UMaterialInstanceDynamic;
class USkeletalMeshComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FAedirWounded, EAedirWoundType, Type, FName, Bone, float, Severity);
// A limb is cut off at a joint, through the plane the blow went (world): told before the limb is parted from the body, so
// what is worn over the cut line is cut through first and its lower part goes with the limb.
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FAedirSevered, FName, Bone, FVector, PlanePoint, FVector, PlaneNormal);
// A place blows have landed on again and again has newly come this far: on which part, where it is now in the world.
DECLARE_MULTICAST_DELEGATE_ThreeParams(FAedirCrushReached, FName /*Bone*/, const FVector& /*WorldLocation*/, EAedirCrush /*Stage*/);

// An artery near enough to the skin for a deep cut to open it, on both sides of the body: it runs beside the line from one
// joint to the next (bones named without their side), from Along.X to Along.Y of the way (below 0 or past 1 beyond them),
// StartCm off that line where it begins and EndCm where it ends: X out from the body's middle, Y to the front.
USTRUCT(BlueprintType)
struct FAedirArtery
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery")
	FName Name;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery")
	FName From;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery")
	FName To;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery")
	FVector2D Along = FVector2D(0.f, 1.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery")
	FVector2D StartCm = FVector2D::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery")
	FVector2D EndCm = FVector2D::ZeroVector;

	// How near it a wound on the skin has to lie for a deep one to reach it, and how much it gives of what the greatest do.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery", meta=(ClampMin="0", Units="cm"))
	float ReachCm = 5.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery", meta=(ClampMin="0", ClampMax="1"))
	float Flow = 1.f;
};

// Client-side visual state of one wound. Never replicated.
USTRUCT()
struct FAedirWoundVisual
{
	GENERATED_BODY()

	uint8 Id = 0;
	FRandomStream Random;
	float DripTimer = 0.f;
	// What the artery under it gives (0 to 1, 0 with none in reach; below 0 not looked for yet), and the part of a drop its
	// jet still owes.
	float ArteryFlow = -1.f;
	float JetDebt = 0.f;
	// How bad and how deep the wound was when that was looked for: made worse, it is looked for anew.
	float JetSeverity = -1.f;
	float JetDeep = -1.f;
	// Blood seeping straight onto the ground from a wound lying on it: what has come out since it was last let onto the
	// ground (mL), when it is let next, and whether the wound lay on the ground when last looked.
	float SeepMl = 0.f;
	float SeepTimer = 0.f;
	bool bSeeping = false;
	// All it has let onto the ground while lying there (mL), the way along the ground out from under the body it flows,
	// and how far that way the body's outline lies (cm; below 0, not looked for yet).
	float SeepTotalMl = 0.f;
	FVector SeepWay = FVector::ZeroVector;
	float SeepOutlineCm = -1.f;
	// Where on the ground it seeps onto, so a body rolled or dragged off it starts its flow anew.
	FVector SeepGround = FVector::ZeroVector;
	float DecalRadius = 0.f;

	UPROPERTY()
	TObjectPtr<UDecalComponent> Decal;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> Material;

	// The blood that runs down the skin from an open wound: how far it has got (0 to 1 of its length) and how wet it still is.
	UPROPERTY()
	TObjectPtr<UDecalComponent> Run;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> RunMaterial;

	float RunLength = 0.f;
	float RunWet = 1.f;

	// The streams the blood has run down the skin in, each the way down the skin was while it ran, in the body's bind
	// pose (xyz) and how far it has got (w, 0 to 1 of a run's length): the body turned, fresh blood runs a new way from
	// the wound and the old stream stays where it ran.
	TArray<FVector4f, TInlineAllocator<4>> Streams;
	// How long since fresh blood last ran down each stream (s).
	TArray<float, TInlineAllocator<4>> StreamsUnfedSeconds;
	// The one fresh blood runs down now.
	int32 RunningStream = 0;
	// A new way down the skin waits to have held this long before blood starts a stream down it (a body falling turns
	// through every way at once), with the blood shed meanwhile.
	FVector3f NewWay = FVector3f::ZeroVector;
	float NewWaySeconds = 0.f;
	float NewWayShed = 0.f;
	// Seconds to the next line telling how the streams lie (aedir.SkinBloodLog).
	float StreamLogSeconds = 0.f;
};

UCLASS(ClassGroup=(Aedir), meta=(BlueprintSpawnableComponent))
class AEDIR_API UAedirWoundComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UAedirWoundComponent();

	UPROPERTY(BlueprintAssignable, Category="Aedir|Wounds")
	FAedirWounded OnWounded;

	UPROPERTY(BlueprintAssignable, Category="Aedir|Wounds")
	FAedirSevered OnSevered;

	UPROPERTY(ReplicatedUsing=OnRep_Wounds, VisibleAnywhere, Category="Aedir|Wounds")
	TArray<FAedirWound> ActiveWounds;

	// How dark a bruise is against the material's own measure: more, and less of the skin's own colour shows through it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds", meta=(ClampMin="0"))
	float BruiseOpacityScale = 1.f;

	// How strongly a bruise shows, from the slightest that shows at all to the worst (0 to 1, before BruiseOpacityScale): a
	// bruise only forms past a real blow, so even the slightest is plainly seen.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds")
	FVector2D BruiseStrengthMinMax = FVector2D(0.5f, 1.f);

	// The spray goes this share the way the blow went and the rest off the skin; going into the body, it comes out of the
	// far side, looked for this far through it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blood", meta=(ClampMin="0", ClampMax="1"))
	float WoundSprayBlowShare = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blood", meta=(ClampMin="1", Units="cm"))
	float WoundSprayThroughCm = 60.f;

	// The blood a blow bursts out of the skin (a split, or flicked off a bleeding wound) goes this share on the way the blow
	// went and the rest across it, off the place along the skin: on past the face, away from what struck.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blood", meta=(ClampMin="0.05", ClampMax="1"))
	float SplitSprayAlongShare = 0.45f;

	// How much blood a blow throws out and how far goes with how fast it came: a blow at the first of
	// WoundSpraySpeedMinMax (cm/s) or slower throws WoundSpraySlowShare of the drops at that share of their speed, one at
	// the second or faster all of them as far as ever.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blood")
	FVector2D WoundSpraySpeedMinMax = FVector2D(200.f, 900.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blood", meta=(ClampMin="0", ClampMax="1"))
	float WoundSpraySlowShare = 0.25f;

	// A blunt blow on whole skin throws no blood. One landing within OpenWoundRadiusCm of a wound already open there (not yet
	// closed OpenWoundClosedShare of the way, bleeding or not) throws a gush, as a full cut's spray of severity 1 less the
	// wound's shallowness (OpenWoundDepthShareMinMax from the slightest wound to the worst), by how fast the blow came between
	// OpenWoundBlowSpeedMinMax (cm/s; a solid punch throws it all).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blood", meta=(ClampMin="0", Units="cm"))
	float OpenWoundRadiusCm = 8.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blood", meta=(ClampMin="0", ClampMax="1"))
	float OpenWoundClosedShare = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blood")
	FVector2D OpenWoundDepthShareMinMax = FVector2D(0.6f, 1.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blood")
	FVector2D OpenWoundBlowSpeedMinMax = FVector2D(200.f, 600.f);

	// The skin a blunt blow only now splits throws this share of the gush such a blow would throw off an open wound; what a
	// body bursts of its own on something fixed (its knuckles, its brow) throws the second, open already or not.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blood", meta=(ClampMin="0", ClampMax="1"))
	float FreshSplitSprayShare = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blood", meta=(ClampMin="0", ClampMax="1"))
	float OwnKnockSprayShare = 0.6f;

	// A cut throws between these shares of a full spray's drops by how bad it is, all of them from CutSprayFullSeverity on, or
	// by how deep into the muscle it went if that is more; a slow edge throws down to CutSpraySlowShare of that (its speed
	// between WoundSpraySpeedMinMax).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blood")
	FVector2D CutSprayForceMinMax = FVector2D(0.3f, 1.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blood", meta=(ClampMin="0.05", ClampMax="1"))
	float CutSprayFullSeverity = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blood", meta=(ClampMin="0", ClampMax="1"))
	float CutSpraySlowShare = 0.6f;

	// One stroke of an edge opens the skin at many places along its way, but throws one spray: a place it opens within
	// CutStrokeSeconds of its last and CutStrokeCm of where it first cut throws only what it has over what the stroke has
	// thrown already, and nothing while that is under CutStrokeLeastForce (shares of a full spray).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blood", meta=(ClampMin="0", Units="s"))
	float CutStrokeSeconds = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blood", meta=(ClampMin="0", Units="cm"))
	float CutStrokeCm = 45.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blood", meta=(ClampMin="0", ClampMax="1"))
	float CutStrokeLeastForce = 0.25f;

	// A split drips this many times as often as its bleeding alone would have it: burst knuckles or a burst brow drip plainly
	// while they bleed, though they lose only a few points in all (SplitBleedPerSecondMinMax).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blood", meta=(ClampMin="1"))
	float SplitDripsPerBleed = 4.f;

	// A blow's normal that lies less along the way off the body part than this is not believed.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blood", meta=(ClampMin="-1", ClampMax="1"))
	float WoundOutwardLeastDot = 0.2f;

	// Blood on the skin is fresh, bright and wet when shed and darkens and dulls as it dries over this many game hours (a game
	// hour is three real minutes); while the wound still bleeds it stays at most BloodBleedingDryShare dried.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds")
	float BloodDryGameHours = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds", meta=(ClampMin="0", ClampMax="1"))
	float BloodBleedingDryShare = 0.15f;

	// Blood runs from a wound down the skin the way gravity takes it as the body lies now: turned more than
	// BloodStreamTurnDegrees from the way it was running, fresh blood starts a new stream (at most BloodStreamsMax;
	// past that it goes on down the nearest one there is). What has run stays where it ran. Where the skin is flatter to the ground than BloodStreamLeastSlope (a wound facing up or down) it does not run.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds", meta=(ClampMin="1", ClampMax="90"))
	float BloodStreamTurnDegrees = 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds", meta=(ClampMin="0", ClampMax="1"))
	float BloodStreamLeastSlope = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds", meta=(ClampMin="1", ClampMax="4"))
	int32 BloodStreamsMax = 4;

	// A new way down has to hold this long before fresh blood takes it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds", meta=(ClampMin="0", ClampMax="5"))
	float BloodStreamSettleSeconds = 0.75f;

	// A stream no fresh blood runs down any more dries on its own, while the one still fed stays wet: a thin run of blood
	// on warm skin goes dark and dull within a minute or two; it is all dried this long after the blood left it (s).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds", meta=(ClampMin="1"))
	float BloodStreamDrySeconds = 60.f;

	// Blood from an open wound soaks into the clothes worn over it, the stain growing to ClothSoakShare of the wound's
	// severity (more the more it bleeds) and kept on the clothes; it washes off the body and out of the clothes in water,
	// WaterWashPerSecond of it each second, or all at once with WashBlood (a wash at a lavoir).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds", meta=(ClampMin="0", ClampMax="1"))
	float ClothSoakShare = 0.9f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds")
	float ClothStainRadiusShare = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds", meta=(ClampMin="0", ClampMax="1"))
	float WaterWashPerSecond = 0.35f;

	// Server only. Washes this share of the blood off the body and out of what it wears; blood still coming from a wound
	// covers it again.
	void WashBlood(float Share);

	// The most wounds a body keeps at once, all drawn on the skin; the oldest goes only past this (no more than 250).
	UPROPERTY(EditAnywhere, Category="Aedir|Wounds")
	int32 MaxWounds = 250;

	// Blunt blows wear a place before they mark it: each adds its energy, all of it from BluntFastSpeed up and none of it at
	// BluntSlowSpeed or below (cm/s), less what armour takes; the face takes FaceBluntShare times as much. The place bruises
	// once its wear reaches BluntBruiseJoules, darker the more it takes, at its darkest from BluntDarkestJoules; a blunt
	// blow never opens the skin. The wear wanes by half every BluntWearHalfLifeSeconds.
	UPROPERTY(EditAnywhere, Category="Aedir|Wounds|Blunt")
	float BluntSlowSpeed = 250.f;

	UPROPERTY(EditAnywhere, Category="Aedir|Wounds|Blunt")
	float BluntFastSpeed = 800.f;

	UPROPERTY(EditAnywhere, Category="Aedir|Wounds|Blunt")
	float FaceBluntShare = 2.2f;

	// A bruise is as wide as what struck touched the skin (its radius, in cm): a fist's knuckles; a kick, a fall or the
	// ground (nothing told what struck); a weapon by its weight, from the lightest to the heaviest of BruiseWeaponMassMinMaxKg.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blunt", meta=(ClampMin="0.3"))
	float BruiseFistRadiusCm = 2.2f;

	// A fist's bruise by how hard the blow was, from the slightest that bruises to the worst: the blood spreads under the skin past
	// the knuckles, so its mark is a hand's width across. At 0 it is BruiseFistRadiusCm at any force.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blunt")
	FVector2D BruiseFistRadiusMinMaxCm = FVector2D(3.6f, 5.f);

	// A fist's blow within this share of a bruise's radius of it lands on the same bruise.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blunt", meta=(ClampMin="0"))
	float BruiseFistSameSpotShare = 0.75f;

	// Each blow that lands on a bruise already there makes it this much larger (cm, its radius), up to BruiseMostRadiusCm.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blunt", meta=(ClampMin="0", Units="cm"))
	float BruiseGrowCm = 0.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blunt", meta=(ClampMin="0", Units="cm"))
	float BruiseMostRadiusCm = 7.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blunt", meta=(ClampMin="0.3"))
	float BruiseBodyRadiusCm = 3.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blunt")
	FVector2D BruiseWeaponRadiusMinMaxCm = FVector2D(2.2f, 5.5f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blunt")
	FVector2D BruiseWeaponMassMinMaxKg = FVector2D(0.8f, 4.f);

	// Another blow within this share of a bruise's radius of it lands on the same bruise: it darkens it and does not spread
	// it. Each blow darkens it by its own counted energy against BluntDarkestJoules.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blunt", meta=(ClampMin="0"))
	float BruiseSameSpotShare = 1.5f;

	// A bruise's colour with time (game hours and days): fresh reddish purple, deep purple-blue by BruiseDarkenGameHours,
	// then greenish yellow, fading out over BruiseFadeGameDays more.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blunt", meta=(ClampMin="0.01"))
	float BruiseDarkenGameHours = 3.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blunt", meta=(ClampMin="0.01"))
	float BruiseFadeGameDays = 2.f;

	// How far round a cut its blood is smeared on the skin, from the slightest to the worst (in cm), and round a stab.
	UPROPERTY(EditAnywhere, Category="Aedir|Wounds")
	FVector2D CutBloodRadiusMinMaxCm = FVector2D(1.5f, 4.5f);

	UPROPERTY(EditAnywhere, Category="Aedir|Wounds", meta=(ClampMin="0.5"))
	float PunctureBloodRadiusCm = 1.5f;

	// An edge touching the skin slower than this (cm/s) does not cut it: a light touch of a blade only presses, as a blunt
	// thing does, and is counted as such.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds", meta=(ClampMin="0", Units="cm/s"))
	float EdgeCutLeastSpeed = 420.f;

	// The skin is this thick: a blade faster than EdgeCutLeastSpeed goes through it and on into the muscle; slower, and all
	// that is not an edge, stops at the skin.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="0", ClampMax="4", Units="cm"))
	float SkinThicknessCm = 1.2f;

	// The walls of an open cut (aedir.CutWall 1): a ring round its opening, CutWallSegments round, from the skin down through
	// the skin's own thickness (the dermis, CutWallDermisCm, then the fat down to where the muscle model lies under it) to
	// the muscle, and for a cut into the muscle on down its opening to the bone or the groove's bottom, closed there. It
	// stands CutWallOutCm outside the cut's edge (under the skin left round it) and reaches CutWallBelowCm into the layer
	// under each part. Where the muscle and the bones lie under a cut is looked for within CutWallSearchCm of the line
	// down from each point of the ring, down to CutWallMostDeepCm.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="8", ClampMax="256"))
	int32 CutWallSegments = 96;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="0", Units="cm"))
	float CutWallDermisCm = 0.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="0", Units="cm"))
	float CutWallOutCm = 0.04f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="0", Units="cm"))
	float CutWallBelowCm = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="0.1", Units="cm"))
	float CutWallSearchCm = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="1", Units="cm"))
	float CutWallMostDeepCm = 12.f;

	// The second step: an edge faster than this cuts the muscle too and is stopped by the bone under it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="0", Units="cm/s"))
	float MuscleCutLeastSpeed = 2200.f;

	// How deep such an edge goes: to the bone where it struck, within these (cm; the belly has no bone near).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers")
	FVector2D MuscleCutDepthMinMaxCm = FVector2D(1.6f, 7.f);

	// An edge past the skin but short of MuscleCutLeastSpeed cuts into the muscle this share of the way from the skin to the
	// bone: the least just past EdgeCutLeastSpeed, the most just short of MuscleCutLeastSpeed.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers")
	FVector2D MuscleCutShareMinMax = FVector2D(0.25f, 0.8f);

	// A cut to the bone is at least this bad (0 to 1), and its muscle gapes this share of the skin over it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="0", ClampMax="1"))
	float BoneCutLeastSeverity = 0.45f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="0", ClampMax="1"))
	float MuscleGapeShare = 0.3f;

	// A bone gives only where skin and muscle are cut away over it, to another blow straight on it: within this of the bare
	// place (cm), this long after it was laid bare, while it has not healed past this share.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="0", Units="cm"))
	float BareBoneReachCm = 9.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="0", Units="s"))
	float BareBoneAfterSeconds = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="0", ClampMax="1"))
	float BareBoneHealedShare = 0.5f;

	// What an edge this fast goes through: 0 nothing, 1 the skin and into the muscle, 2 the muscle as well to the bone. What
	// is worn over it slows it for the muscle by the share it protects.
	int32 GetCutLevel(float Speed, float Protection = 0.f) const;
	// How far from the skin to the bone an edge of that level going this fast (cm/s; below 0 not known, the least) cuts: 0
	// the skin alone, 1 to the bone.
	float GetCutDeepShare(int32 Level, float Speed) const;
	// How deep (cm, as the body stands) an edge of that level and speed goes in there before something stops it.
	float GetCutDepthCm(int32 Level, FName Bone, const FVector& WorldLocation, float Speed = -1.f) const;

	// An open cut gapes and shows the muscle under the skin: half its length and half its width, from the slightest cut to
	// the worst (cm), and half the width of the hole a point leaves. It closes as it heals.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers")
	FVector2D CutHalfLengthMinMaxCm = FVector2D(1.6f, 6.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers")
	FVector2D CutHalfWidthMinMaxCm = FVector2D(0.2f, 1.1f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers")
	FVector2D StabHalfWidthMinMaxCm = FVector2D(0.3f, 0.8f);

	// A cut into the muscle gapes wider the deeper it goes, as the cut muscle draws back: this many times its width when it
	// reaches the bone, so the open muscle shows between the lips.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="1", ClampMax="3"))
	float DeepCutWideScale = 1.5f;

	// How thick the blood lies on the skin where it lies full (cm): its runs rise this much from their edges and its pools
	// are this high and flat in the middle, and the light falls on that shape. 0 lays it flat on the skin.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blood", meta=(ClampMin="0", ClampMax="0.5"))
	float SkinBloodFilmCm = 0.08f;

	// The muscle inside a deep cut shows its own fibres and bands under blood lying on it in patches: at the most this share
	// of it is covered (0 the bare muscle, 1 blood all over where the patches are thickest).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="0", ClampMax="1"))
	float CutInsideBloodOverlay = 0.45f;

	// A limb cut off at a joint shows its bone cut with the flesh, standing only this far out of it, on the body and on the
	// piece.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="0", ClampMax="5", Units="cm"))
	float BoneProudCm = 0.25f;

	// How the cut ends themselves look: the ring of skin and fat, and each muscle cut across.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers")
	FAedirCutSectionLook CutSection;

	// How the edge that opens the next wound goes and lies: the cut runs where its sweep meets the skin, and goes as deep as
	// its level (as GetCutLevel has it) and its speed (Motion against the body) take it. Taken by that wound.
	void SetCutWay(const FVector& Motion, const FVector& Blade, int32 Level = 0)
	{
		CutMotion = Motion;
		CutBlade = Blade;
		CutLevel = Level;
	}

	UPROPERTY(EditAnywhere, Category="Aedir|Wounds|Blunt")
	float BluntBruiseJoules = 90.f;

	UPROPERTY(EditAnywhere, Category="Aedir|Wounds|Blunt")
	float BluntDarkestJoules = 320.f;

	UPROPERTY(EditAnywhere, Category="Aedir|Wounds|Blunt")
	float BluntWearHalfLifeSeconds = 120.f;

	// Blows struck by someone landing on one place again and again crush it. A blow lands on the same place when it is within
	// CrushSameSpotCm of where the last ones landed on that part, and adds to them while it comes no more than
	// CrushKeepSeconds after the one before; longer apart, the place starts again. A blow counts only past CrushLeastBlowJoules
	// (less what armour takes). The place is bruised deep once it has taken CrushDeepBruiseJoules in at least two blows; its
	// flesh is crushed at CrushFleshJoulesBlows (joules, and the least number of blows); its bone breaks or is crushed at
	// CrushBoneJoulesBlows.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Crush", meta=(ClampMin="0.5", Units="cm"))
	float CrushSameSpotCm = 8.f;

	// One blow throws its blood once: the sprays of wounds on one part within SprayMergeCm of each other in the same frame
	// (a wound opened and worsened by the same blow) are thrown as one, the worst of them.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood", meta=(ClampMin="0", Units="cm"))
	float SprayMergeCm = 12.f;

	// On the face, which fists aim at again and again but seldom land on the same finger's width of, as far apart as this.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Crush", meta=(ClampMin="0.5", Units="cm"))
	float CrushSameSpotFaceCm = 12.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Crush", meta=(ClampMin="0.1", Units="s"))
	float CrushKeepSeconds = 20.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Crush", meta=(ClampMin="0"))
	float CrushLeastBlowJoules = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Crush", meta=(ClampMin="0"))
	float CrushDeepBruiseJoules = 100.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Crush")
	FVector2D CrushFleshJoulesBlows = FVector2D(220.f, 4.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Crush")
	FVector2D CrushBoneJoulesBlows = FVector2D(400.f, 6.f);

	// One hard blow is enough to break a bone under it, whatever came before: what of the blow gets through (an edge stopped
	// on mail or plate comes through as blunt, at the armour's blunt share) breaks the bone at the least joules of the pair
	// sometimes and at the most always, more often the harder between. Set against the game's blows: its hardest sword and
	// axe blows carry about 450-500 J (some four times a real one's 60-130 J), real bone takes some 10-20 J of its own to
	// break (cadaver elbows and forearms) and more with the flesh and padding round it. So a hard blow through mail cracks
	// a collarbone or a forearm now and then, the ribs and the upper arm less often, the thigh only at the very top; a light
	// one only bruises.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Fracture")
	FVector2D BreakCollarboneJoulesMinMax = FVector2D(170.f, 340.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Fracture")
	FVector2D BreakForearmJoulesMinMax = FVector2D(190.f, 380.f);

	// The small bones of a hand or a foot.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Fracture")
	FVector2D BreakHandFootJoulesMinMax = FVector2D(170.f, 360.f);

	// The ribs, on the chest (the upper spine's bones).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Fracture")
	FVector2D BreakRibsJoulesMinMax = FVector2D(230.f, 460.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Fracture")
	FVector2D BreakUpperArmJoulesMinMax = FVector2D(260.f, 520.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Fracture")
	FVector2D BreakShinJoulesMinMax = FVector2D(260.f, 520.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Fracture")
	FVector2D BreakThighJoulesMinMax = FVector2D(350.f, 700.f);

	// Before its flesh is crushed the skin over the place bursts: a split opens once it has taken CrushSplitJoulesBlows
	// (joules, and the least number of blows), on the face (the skin thin over the bone) CrushSplitFaceShare of those joules.
	// It is as bad as SplitSeverityMinMax, from when it opens to when the bone is crushed, and each further blow on it tears
	// it worse.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Crush")
	FVector2D CrushSplitJoulesBlows = FVector2D(110.f, 3.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Crush", meta=(ClampMin="0.1", ClampMax="1"))
	float CrushSplitFaceShare = 0.6f;

	// Fists seldom land twice on the same place of a face, but its skin lies thin over the bone everywhere: it splits from all
	// the blows on it together, once it is worn (the blunt wear, BluntBruiseJoules and on) FaceSplitWearJoules, where the
	// blow that does it lands, and again each time it is worn FaceSplitStepJoules more.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Crush", meta=(ClampMin="0"))
	float FaceSplitWearJoules = 160.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Crush", meta=(ClampMin="1"))
	float FaceSplitStepJoules = 90.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Crush")
	FVector2D SplitSeverityMinMax = FVector2D(0.3f, 0.85f);

	// How wide a split gapes (half its width, cm) from the slightest to the worst, and how far into the flesh under it it is
	// torn (a share of the way to the bone).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Crush")
	FVector2D SplitHalfWidthMinMaxCm = FVector2D(0.6f, 1.6f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Crush", meta=(ClampMin="0", ClampMax="0.9"))
	float SplitDeepShare = 0.15f;

	// How fast a split bleeds when it opens (blood points a second, of 100), from the mildest to the worst; it slows evenly
	// to nothing as it clots. Burst skin bleeds a lot at first but soon stops: one split loses a few points in all.
	// Read from the class defaults.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Crush", meta=(ClampMin="0"))
	FVector2D SplitBleedPerSecondMinMax = FVector2D(0.05f, 0.2f);

	// How long a split takes to clot (seconds), from the mildest to the worst; a blow on it opens it again. Read from the
	// class defaults.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Crush", meta=(ClampMin="1"))
	FVector2D SplitClotSecondsMinMax = FVector2D(15.f, 45.f);

	// How fast a cut bleeds when it opens (blood points a second, of 100), from the mildest to the worst, before its depth
	// and the vessels under it count; it slows evenly to nothing as it clots. Read from the class defaults.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0"))
	FVector2D CutBleedPerSecondMinMax = FVector2D(0.1f, 0.8f);

	// How long a cut takes to clot (seconds), from the mildest to the worst. Read from the class defaults.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="1"))
	FVector2D CutClotSecondsMinMax = FVector2D(25.f, 80.f);

	// A cut into the muscle bleeds more the deeper it goes: this many times as much at the bone as through the skin alone.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="1"))
	float CutBleedDeepScale = 1.4f;

	// Over the great vessels (the bones listed in CutBleedVesselBones: the neck, the armpits, the groin and inner thighs) a
	// cut bleeds this many times as much.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="1"))
	float CutBleedVesselScale = 1.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding")
	TArray<FName> CutBleedVesselBones = { TEXT("neck_01"), TEXT("neck_02"), TEXT("clavicle_l"), TEXT("clavicle_r"), TEXT("upperarm_l"), TEXT("upperarm_r"), TEXT("thigh_l"), TEXT("thigh_r") };

	// What a cut lets out onto the skin (mL a minute at its worst, as it opens; it slows evenly to nothing as it clots), by
	// how deep it goes: through the skin alone its capillaries and small venules ooze up to some 10 mL a minute along a long cut (X); into the muscle the veins
	// under the skin and the muscle's own branches tens of mL (Y); to the bone the deep vessels that run beside it (the
	// radial and ulnar arteries of the forearm carry some 20 to 50 mL a minute each at rest, their veins as much back) a
	// hundred and more (Z); between the two last by how far it went into the muscle. A milder cut lets out its severity's
	// share of it, no less than CutFlowLeastShare; over the great vessels (CutBleedVesselBones) CutBleedVesselScale times
	// as much. This is what is seen on the skin and dripping off it; the blood lost on the health side is the cut's bleed
	// rate (CutBleedPerSecondMinMax).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0"))
	FVector CutFlowSkinMuscleBoneMlPerMinute = FVector(10.f, 110.f, 320.f);

	// The blood seen goes on for this many times as long as the bleeding that costs blood (the clotting): it wells and runs on
	// while the body no longer loses by it. Life and death go by CutBleedPerSecondMinMax and CutClotSecondsMinMax alone.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="1"))
	float CutFlowLastsScale = 2.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0", ClampMax="1"))
	float CutFlowLeastShare = 0.35f;

	// How fast the front of a cut's blood runs down the skin (cm/s): a trickle creeps (X), a flow of CutRunFastMlPerSecond
	// or more runs down a hanging arm in a few seconds (Y).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0"))
	FVector2D CutRunFrontCmPerSecondMinMax = FVector2D(1.5f, 9.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0.01"))
	float CutRunFastMlPerSecond = 1.5f;

	// A cut's blood drips off the skin in drops of this much (mL; a drop falling off skin holds some 0.05 mL), at most
	// CutDripsMostPerSecond of them (past that it pours, and the drops stand for it), the drops larger the faster it flows.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0.005"))
	float CutDripDropMl = 0.05f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0.1"))
	float CutDripsMostPerSecond = 30.f;

	// How heavily a cut bleeds over the skin (0 a scratch, 1 the worst) comes from how deep it goes, and for a cut through the
	// skin alone from its severity past BloodHeavyFromSeverity, up to BloodHeavySkinShare. By that, from X to Y: its runs are
	// this many times as wide; the sheet of blood under it reaches this far past each end of the cut (cm); and the skin all
	// round it is smeared this far (cm), growing over BloodSmearGrowSeconds, wider by BloodSmearPressedShare under a hand.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0", ClampMax="1"))
	float BloodHeavyFromSeverity = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0", ClampMax="1"))
	float BloodHeavySkinShare = 0.45f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding")
	FVector2D BloodRunWideMinMax = FVector2D(1.f, 2.6f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding")
	FVector2D BloodSheetSideCmMinMax = FVector2D(0.f, 3.5f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding")
	FVector2D BloodSmearCmMinMax = FVector2D(0.6f, 7.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0", ClampMax="1"))
	float BloodSmearStrength = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0.1", Units="s"))
	float BloodSmearGrowSeconds = 12.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0"))
	float BloodSmearPressedShare = 0.4f;

	// Blood comes off a bleeding wound onto a hand or a forearm this near it (cm), whether it presses or only rubs past: a mark
	// growing to BloodRubMostCm.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0", Units="cm"))
	float BloodRubNearCm = 13.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0", Units="cm"))
	float BloodRubMostCm = 5.f;

	// Someone else's blood on this body: at most this many marks, marks nearer than BloodMarkJoinCm running together into one of
	// at most BloodMarkMostCm. They dry as the rest does, and wear off over BloodMarkWearSeconds.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0", ClampMax="60"))
	int32 BloodMarksMost = 24;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0", Units="cm"))
	float BloodMarkJoinCm = 2.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0.1", Units="cm"))
	float BloodMarkMostCm = 4.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="1", Units="s"))
	float BloodMarkWearSeconds = 1800.f;

	// Blood lands on the body's skin at WorldLocation (on Bone), or on what is worn over it.
	void AddBloodMark(FName Bone, const FVector& WorldLocation, float RadiusCm, float MostCm);

	// The stain on the clothes over a wound spreads as the blood soaks through: each mL covers ClothSoakCm2PerMl of cloth, up
	// to ClothStainMostCm across to either side, and it creeps ClothRunShare of that further down. A stab or a split lets out
	// ClothMlPerBleedPoint for each point of blood lost. Once it has crept to the hem the blood drips from there; until then
	// only ClothDripsThroughShare of the drops come through.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0"))
	float ClothSoakCm2PerMl = 14.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="1", Units="cm"))
	float ClothStainMostCm = 18.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0"))
	float ClothRunShare = 1.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0"))
	float ClothMlPerBleedPoint = 8.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0", ClampMax="1"))
	float ClothDripsThroughShare = 0.35f;

	// A cut lying within SeepNearGroundCm of the ground (the body down on it) lets its blood straight onto the ground under
	// it instead of dripping: every SeepEverySeconds what came out since, spread SeepSpreadCm round the place under it, so
	// the pool grows out from under the body.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0"))
	float SeepNearGroundCm = 40.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0.05"))
	float SeepEverySeconds = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0"))
	float SeepSpreadCm = 4.f;

	// Moved further than this along the ground (rolled or dragged), a seeping cut's flow starts again from where it lies.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0.5", Units="cm"))
	float SeepMovedCm = 6.f;

	// How far out from under the body (cm, away from the body's middle along the ground) the seeping blood comes to the
	// ground, a new distance in this range each time, so the pool shows round the body lying on it and not only under it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding")
	FVector2D SeepOutCmMinMax = FVector2D(4.f, 16.f);

	// The blood let out under a body lying on it flows along the ground from under the wound by the shortest way out from
	// under the body (looked for in SeepWays ways, every SeepOutlineStepCm out to SeepOutlineMostCm), downhill ways
	// favoured by SeepDownhillShare of their fall per cm: it reaches SeepReachCmPerRootMl times the square root of all it
	// has let out (mL) along that way, at most SeepPastOutlineCm past the body's outline, and lands anywhere from
	// SeepNearShare of that reach to all of it, so the pool spreads out from beneath and shows past the body.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="1", ClampMax="32"))
	int32 SeepWays = 12;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0.5", Units="cm"))
	float SeepOutlineStepCm = 3.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="1", Units="cm"))
	float SeepOutlineMostCm = 60.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0"))
	float SeepDownhillShare = 4.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0"))
	float SeepReachCmPerRootMl = 7.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0", Units="cm"))
	float SeepPastOutlineCm = 25.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0", ClampMax="1"))
	float SeepNearShare = 0.35f;

	// On a body lying down blood runs round the limb sideways and drips off where the skin turns under, not out of the
	// wound through the body: a run going at least this share sideways in the world drips from the edge of the part it
	// runs round, once it has got that far.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0", ClampMax="1"))
	float DripFromEdgeLeastSideways = 0.5f;

	// Blood from a cut runs this many times as far down the skin as from a stab or a split of the same severity.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0.1"))
	float CutRunLengthScale = 1.6f;

	// A deep cut bleeds over the skin under it as one sheet as wide as its lower lip before splitting into runs: as long as
	// this share of the longest run, at most CutSheetMostCm; none for a cut less deep than CutSheetLeastDeep of the way to the
	// bone, the whole of it for one to the bone. It splits into up to CutRunsMostExtra more runs than a shallow cut has.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0", ClampMax="1"))
	float CutSheetShareOfRun = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0"))
	float CutSheetMostCm = 26.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0", ClampMax="0.99"))
	float CutSheetLeastDeep = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0", ClampMax="3"))
	int32 CutRunsMostExtra = 3;

	// Blood from a stab or a split runs no further than this from the wound (cm), however long it bleeds.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="1"))
	float StabRunLongestCm = 16.f;

	// Beaten this long (the blunt wear on one bone, joules, waning as it does), the bone of the head (X) or of the trunk
	// (Y) gives under every blow more: the skull cracks, the ribs break, and each blow on it then hurts past where fists
	// stop, so a long beating can kill without the bleeding.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Crush", meta=(ClampMin="0"))
	FVector2D BoneGivesWearJoules = FVector2D(550.f, 700.f);

	// Server only. A blunt blow struck by someone lands on this place: adds it to the blows before it there, bruises the place
	// as deep as they have gone together and breaks the bone of a limb under it once they crush it. Says how far the place
	// has newly come with this blow (EAedirCrush::None when no further).
	EAedirCrush AddCrush(FName Bone, const FVector& WorldLocation, const FVector& WorldNormal, float EnergyJoules, float ArmorProtection);

	// Whether the place on Bone round WorldLocation (CrushSameSpotCm) has its bone crushed under blows lately.
	bool IsBoneCrushedAt(FName Bone, const FVector& WorldLocation) const;

	// Whether Bone (the head or the trunk) has been beaten so long, blows anywhere on it together, that its bone gives
	// under every blow more (BoneGivesWearJoules).
	bool IsBoneWornThrough(FName Bone) const;

	// Server only: told each time a place newly comes further under blows (the eyes listen for theirs being crushed).
	FAedirCrushReached OnCrushReached;

	// How much less blood (out of 100) a body has room for with a cut, a stab or a limb off, the worst of each, until it is
	// closed; all of them together no more than BloodRoomLostMax. Opened or opened again, the worst lets this much out at once.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blood", meta=(ClampMin="0"))
	float CutBloodRoom = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blood", meta=(ClampMin="0"))
	float PunctureBloodRoom = 14.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blood", meta=(ClampMin="0"))
	float SeverBloodRoom = 20.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blood", meta=(ClampMin="0", ClampMax="100"))
	float BloodRoomLostMax = 70.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blood", meta=(ClampMin="0"))
	float WoundBloodAtOnce = 5.f;

	// A split lets out this much at once at its worst (blood points), each time a blow opens or tears it: burst skin bleeds
	// shallow, and the blows that keep tearing one do not each take what a cut does.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blood", meta=(ClampMin="0"))
	float SplitBloodAtOnce = 1.5f;

	// A parted limb's stump runs with blood all the time, this many drops a second, and goes on for this long after death,
	// thinning out; the piece cut off runs from its cut end this many a second for this long.
	UPROPERTY(EditAnywhere, Category="Aedir|Wounds")
	float StumpDropsPerSecond = 16.f;

	UPROPERTY(EditAnywhere, Category="Aedir|Wounds")
	float StumpDeadBleedSeconds = 90.f;

	UPROPERTY(EditAnywhere, Category="Aedir|Wounds")
	float PieceDropsPerSecond = 8.f;

	UPROPERTY(EditAnywhere, Category="Aedir|Wounds")
	float PieceBleedSeconds = 45.f;

	// How fast the running blood leaves the stump (cm/s, a range) and how much it scatters.
	UPROPERTY(EditAnywhere, Category="Aedir|Wounds")
	float StumpDropSpeedMin = 25.f;

	UPROPERTY(EditAnywhere, Category="Aedir|Wounds")
	float StumpDropSpeedMax = 80.f;

	UPROPERTY(EditAnywhere, Category="Aedir|Wounds")
	float StumpDropScatter = 18.f;

	// With a limb off, the wounds tick this often (seconds) so the running blood is smooth.
	UPROPERTY(EditAnywhere, Category="Aedir|Wounds")
	float StumpTickSeconds = 0.04f;

	// A wound (a cut or a stab at least ArteryLeastDeepShare of the way to the bone and ArteryLeastSeverity bad) that reaches
	// one of Arteries lets it out in jets, one with each beat of the heart, for ArterySpurtSeconds at most and while it bleeds,
	// weakening over the last ArteryFadeShare of that time. A limb cut off jets the same from its stump.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery")
	TArray<FAedirArtery> Arteries;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery", meta=(ClampMin="0", ClampMax="1"))
	float ArteryLeastDeepShare = 0.45f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery", meta=(ClampMin="0", ClampMax="1"))
	float ArteryLeastSeverity = 0.3f;

	// Every deep cut spurts with the heart, also away from the arteries: from GraveSpurtLeastDeepShare of the way to the
	// bone, as strong as GraveSpurtFlowMinMax of a great artery's jet (X at that depth, Y at the bone), and a cut hardly
	// bad gives GraveSpurtLeastSeverityShare of that. A stab does from GraveStabSeverity's X up. A shallower one only runs.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery", meta=(ClampMin="0", ClampMax="1"))
	float GraveSpurtLeastDeepShare = 0.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery", meta=(ClampMin="0"))
	FVector2D GraveSpurtFlowMinMax = FVector2D(0.5f, 0.9f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery", meta=(ClampMin="0", ClampMax="1"))
	float GraveSpurtLeastSeverityShare = 0.6f;

	// The hands come to a wound a moment late, and until then it spurts freely to see. So that nobody dies sooner for it,
	// the body loses only this share of the blood for a wound's first seconds (1 = all of it).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0", ClampMax="1"))
	float BleedFirstShare = 0.75f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Bleeding", meta=(ClampMin="0", Units="s"))
	float BleedFirstSeconds = 1.5f;

	// A stab, whose depth is not told apart, reaches an artery from this badness up.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery", meta=(ClampMin="0", ClampMax="1"))
	float ArteryStabLeastSeverity = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery", meta=(ClampMin="1", Units="s"))
	float ArterySpurtSeconds = 75.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery", meta=(ClampMin="0.01", ClampMax="1"))
	float ArteryFadeShare = 0.35f;

	// The jet itself. It leaves at up to ArteryJetSpeedMinMax.Y (cm/s; blood under a heart's pressure leaves at some 3 to 5 m/s)
	// at the top of a beat and falls to .X between two, in up to ArteryDropsPerSecondMinMax drops a second, between
	// ArteryDropSizeMinMax large (of a dripped drop's sizes), ArteryJetSpreadDegrees wide and wavering ArteryJetWaverDegrees
	// from beat to beat.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery", meta=(ClampMin="0"))
	FVector2D ArteryJetSpeedMinMax = FVector2D(60.f, 420.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery", meta=(ClampMin="0"))
	FVector2D ArteryDropsPerSecondMinMax = FVector2D(40.f, 3200.f);

	// Far from the eye fewer of them are thrown, from all of them at ArteryFarCmMinMax.X to ArteryFarDropsShare at .Y.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery")
	FVector2D ArteryFarCmMinMax = FVector2D(700.f, 2000.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery", meta=(ClampMin="0", ClampMax="1"))
	float ArteryFarDropsShare = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery", meta=(ClampMin="0", ClampMax="1"))
	FVector2D ArteryDropSizeMinMax = FVector2D(0.22f, 0.4f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery", meta=(ClampMin="0", ClampMax="60", Units="deg"))
	float ArteryJetSpreadDegrees = 3.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery", meta=(ClampMin="0", ClampMax="60", Units="deg"))
	float ArteryJetWaverDegrees = 7.f;

	// The stream breaks up as it leaves: it goes out in strings of drops close behind each other, each lasting ArteryStringSecondsMinMax
	// with a gap of ArteryStringGapSecondsMinMax after it, every one its own way within ArteryJetSpreadDegrees and up to
	// ArteryStringSpeedShare faster or slower than the next. A string winds by ArteryStringWaveDegrees and is
	// ArteryStringSpreadDegrees wide, its ends thinner than its middle; ArteryLooseShare of the drops fly by themselves round
	// them, also in the gaps. With both times at 0 the drops leave evenly.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery")
	FVector2D ArteryStringSecondsMinMax = FVector2D(0.012f, 0.04f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery")
	FVector2D ArteryStringGapSecondsMinMax = FVector2D(0.01f, 0.03f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery", meta=(ClampMin="0", ClampMax="1"))
	float ArteryStringSpeedShare = 0.08f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery", meta=(ClampMin="0", ClampMax="30", Units="deg"))
	float ArteryStringWaveDegrees = 1.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery", meta=(ClampMin="0", ClampMax="30", Units="deg"))
	float ArteryStringSpreadDegrees = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery", meta=(ClampMin="0", ClampMax="1"))
	float ArteryLooseShare = 0.18f;

	// How a beat goes: up to its top in ArteryRiseShare of it, then falling away, ArteryFallPower the quicker.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery", meta=(ClampMin="0.01", ClampMax="0.9"))
	float ArteryRiseShare = 0.1f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery", meta=(ClampMin="0.5"))
	float ArteryFallPower = 2.5f;

	// The jet's strength against the blood left: none at ArteryBloodShareMinMax.X of it, all of it from .Y up.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery", meta=(ClampMin="0", ClampMax="1"))
	FVector2D ArteryBloodShareMinMax = FVector2D(0.05f, 0.7f);

	// Pressed on, it is held back to a seep between the fingers: ArterySeepDropsPerSecond at up to ArterySeepSpeed, ways
	// apart up to ArterySeepSpreadDegrees. A hand that presses it by ArteryPressedShare or more holds the jet back whole.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery", meta=(ClampMin="0.01", ClampMax="1"))
	float ArteryPressedShare = 0.5f;

	// However hard it is pressed this share of the jet still pulses out between the fingers, each beat through a few gaps
	// ArteryPressedSideDegrees off the way it would go, ArteryPressedSpreadDegrees wide and ArteryPressedSpeedShare as fast.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery", meta=(ClampMin="0", ClampMax="1"))
	float ArteryPressedLeastOpen = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery", meta=(ClampMin="0", ClampMax="85", Units="deg"))
	float ArteryPressedSideDegrees = 55.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery", meta=(ClampMin="0", ClampMax="60", Units="deg"))
	float ArteryPressedSpreadDegrees = 16.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery", meta=(ClampMin="0", ClampMax="1"))
	float ArteryPressedSpeedShare = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery", meta=(ClampMin="0"))
	float ArterySeepDropsPerSecond = 9.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery", meta=(ClampMin="0"))
	float ArterySeepSpeed = 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery", meta=(ClampMin="0", ClampMax="90", Units="deg"))
	float ArterySeepSpreadDegrees = 60.f;

	// How much a stump's jet gives of the greatest arteries': a thigh, an upper arm or the neck (X), a forearm, a shin, a hand
	// or a foot (Y).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Artery")
	FVector2D StumpJetFlow = FVector2D(1.f, 0.65f);

	// The heart, the one that is heard and that drives the jets: from HeartBpmMinMax's least beats a minute, sound and
	// rested, to its most, as the health falls from HeartHurtFromHealthShare to none, or HeartTiredShare of the way as the
	// stamina runs out, whichever is more.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Heart")
	FVector2D HeartBpmMinMax = FVector2D(64.f, 120.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Heart", meta=(ClampMin="0.05", ClampMax="1"))
	float HeartHurtFromHealthShare = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Heart", meta=(ClampMin="0", ClampMax="1"))
	float HeartTiredShare = 0.7f;

	// Where a limb cut off at this joint ended on the body, and the way it went on from there. The bone itself is hidden and
	// tells of no place.
	bool GetStumpEnd(FName Bone, FVector& OutAt, FVector& OutWay) const;

	// Where the cut end of the last limb cut off is, and the way it looks: on the piece, or on the body (the stump). False
	// with none.
	bool GetLastCutEnd(bool bPiece, FVector& OutAt, FVector& OutWay) const;

	// How fast the heart beats now, and when it last began a beat (world time; below 0 if it has not).
	float GetHeartBpm() const;
	double GetLastHeartBeat() const;
	// How hard a beat drives the blood, 0 to 1, Phase (0 to 1) of the way through it.
	static float GetBeatPressure(float Phase, float RiseShare, float FallPower);

	// A body not yet wounded opens its skin for a moment PrewarmAfterSecondsMinMax after it comes into the world (the
	// muscle and bones brought in, the open skins put on, the skin's shape read for finding cuts on it) and closes it
	// again PrewarmOpenSeconds later, so the first cut on it does not pay for all of that at once.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds")
	bool bPrewarmLayers = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds")
	FVector2D PrewarmAfterSecondsMinMax = FVector2D(1.f, 3.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds", meta=(ClampMin="0"))
	float PrewarmOpenSeconds = 0.3f;

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// Time gone by at once, as while waiting: every wound ages by it and bleeds as it would have (no drops are thrown), in
	// steps of PassTimeStepSeconds. Server only.
	void PassTime(float Seconds);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds", meta=(ClampMin="1", Units="s"))
	float PassTimeStepSeconds = 30.f;

	// Pure helpers used by the wound model and by tests.
	static EAedirWoundType ClassifyWound(EAedirDamageType DamageType);
	static bool ShouldCreateWound(EAedirDamageType DamageType, float EnergyJoules, float ArmorProtection);
	static float ComputeSeverity(EAedirDamageType DamageType, float EnergyJoules, float ArmorProtection);
	static float GetClotSeconds(EAedirWoundType Type, float Severity);
	static float GetHealSeconds(EAedirWoundType Type, float Severity);
	// Scale: how many times as fast this wound bleeds for its depth and the vessels under it (GetBleedScale).
	static float ComputeBleedRate(EAedirWoundType Type, float Severity, float AgeSeconds, float Scale = 1.f);
	// What makes a wound grave: one that will kill if left, which a hand goes to and the body bends over. A cut this deep into
	// the muscle on its way to the bone (at the great vessels and in the neck and the belly, GraveVitalBones, a shallower one
	// already), or a stab this bad (X anywhere, Y there). A cut through the skin alone, a split and a bruise never are, however
	// they bleed.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Grave", meta=(ClampMin="0", ClampMax="1"))
	float GraveCutDeepShare = 0.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Grave", meta=(ClampMin="0", ClampMax="1"))
	float GraveVitalCutDeepShare = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Grave")
	FVector2D GraveStabSeverity = FVector2D(0.55f, 0.35f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Grave")
	TArray<FName> GraveVitalBones = { TEXT("neck_01"), TEXT("neck_02"), TEXT("spine_01"), TEXT("spine_02"), TEXT("pelvis") };

	// It stays grave until it has clotted, but at least this long (s): opened again, it starts anew.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Grave", meta=(ClampMin="0", Units="s"))
	float GraveLeastSeconds = 60.f;

	// Whether a wound is grave now. The one answer for the hand that goes to it and the body that bends over it: it does not
	// change with the hands pressed on it nor with how fast it bleeds, only once, when it has closed. The wound the body is
	// dying of (UAedirBalanceComponent::GetMortalWoundId) always is. A lost limb is no wound of this list: ask GetStumpEnd.
	bool IsGraveWound(const FAedirWound& Wound) const;

	// The same by its numbers alone.
	bool IsGrave(EAedirWoundType Type, FName Bone, float Severity, float DeepShare, bool bToBone, float AgeSeconds) const;

	// How many times as fast as its kind and severity alone a wound bleeds: a cut more the deeper it goes and over the great
	// vessels; anything else 1.
	float GetBleedScale(const FAedirWound& Wound) const;

	// How much blood a cut lets out onto the skin now (mL a second, CutFlowSkinMuscleBoneMlPerMinute); none from any other wound.
	float GetCutFlowMlPerSecond(const FAedirWound& Wound, float AgeSeconds) const;

	// How much of a wound's bleeding the hands pressed on it leave (1 less the balance component's GetWoundPressShare: one
	// hand clutching it, or both pressing it hard); 1 without a balance component.
	float GetPressKept(const FAedirWound& Wound) const;
	mutable TWeakObjectPtr<const UAedirBalanceComponent> PressBalance;

	// How far blood runs down the skin from a wound at the most (cm).
	float GetFullRunCm(const FAedirWound& Wound) const;
	static float ComputeAge01(EAedirWoundType Type, float Severity, float AgeSeconds);
	// How a bruise of this age (s) looks: 0 fresh, 1 at its darkest, 2 turned yellow, and how much of it is left (1 to 0).
	float GetBruiseStage(float AgeSeconds, float& Left) const;
	// How long a bruise lasts, in seconds.
	float GetBruiseLifeSeconds() const;

	// Server only. Returns true when a wound was opened or merged into an existing one. A blunt blow only wears the place:
	// see the blunt settings. SpeedCmPerSec is how fast it came, below 0 when not known (then as fast as a hard blow).
	bool AddWound(FName Bone, const FVector& WorldLocation, const FVector& WorldNormal, EAedirDamageType DamageType, float EnergyJoules, float ArmorProtection, const FVector& SprayDirection, float SpeedCmPerSec = -1.f);

	// Server only. An edge drawn over the skin opens it where it touches: a shallow cut of this severity, laid beside the
	// last one along the way the edge went (merged only within SliceMergeCm), its blood thrown by how fast the edge went.
	bool AddSlice(FName Bone, const FVector& WorldLocation, const FVector& WorldNormal, float Severity, const FVector& SprayDirection, float SpeedCmPerSec);

	// Cuts laid along an edge's way merge only this near each other, so the cut runs on as a line.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds", meta=(ClampMin="0.5", Units="cm"))
	float SliceMergeCm = 1.5f;



	// How much a place has taken from blunt blows lately, in joules.
	float GetBluntWear(FName Bone) const;

	UFUNCTION(BlueprintPure, Category="Aedir|Wounds")
	int32 GetWoundCount() const;

	UFUNCTION(BlueprintPure, Category="Aedir|Wounds")
	float GetTotalBleedRate() const;

	UFUNCTION(BlueprintPure, Category="Aedir|Wounds")
	bool IsBleeding() const;

	// Server only. A cut hard enough on a bone laid bare by an earlier one parts the limb at the joint above it; AtOnce needs
	// no bare bone. Says whether it did.
	bool TrySever(FName HitBone, const FVector& PlanePoint, const FVector& PlaneNormal, const FVector& Push, float EnergyJoules, float ArmorProtection, bool bAtOnce = false);
	bool IsSevered(FName Bone) const { return SeveredBones.Contains(Bone); }
	bool HasSevered() const { return !SeveredBones.IsEmpty(); }
	// Server only. Every limb cut off is whole on the body again, and the pieces cut off are gone. Says how many came back.
	int32 RestoreSevered();

	// Server only. A blow hard enough breaks a bone of a limb, and only what lies from there out goes limp: the hand or the
	// foot (1), from the forearm or the shin (2), the whole limb from the upper arm or the thigh (3). A hand that hangs lets
	// go of what it held; a leg broken above the ankle will not carry the body. A break further in counts over one further
	// out. Says whether it broke further in than it was.
	bool BreakLimb(EAedirLimb Limb, int32 Level = 3);
	// How far in the limb is broken: 0 whole, 1 the hand or foot, 2 the forearm or shin, 3 the upper arm or thigh.
	int32 GetBreakLevel(EAedirLimb Limb) const { return (BrokenLimbs >> (2 * static_cast<int32>(Limb))) & 3; }
	bool IsLimbBroken(EAedirLimb Limb) const { return GetBreakLevel(Limb) > 0; }
	// How far in a break on this bone of a limb reaches (1 to 3 as above), or 0 for a bone that is not of a limb.
	static int32 GetBoneBreakLevel(FName Bone);

	// Whether the arm on that side is of no use to raise, guard or strike with: gone, or broken from the forearm in.
	bool HasUselessArm(bool bLeft) const { return HasLostArm(bLeft) || GetBreakLevel(bLeft ? EAedirLimb::LeftArm : EAedirLimb::RightArm) >= 2; }
	// Whether the hand on that side can hold nothing: gone, or broken anywhere from the hand in.
	bool HasUselessHand(bool bLeft) const { return HasLostArm(bLeft) || IsLimbBroken(bLeft ? EAedirLimb::LeftArm : EAedirLimb::RightArm); }

	// Whether the arm on that side is gone, at the shoulder, the elbow or the wrist.
	bool HasLostArm(bool bLeft) const
	{
		const TCHAR* Side = bLeft ? TEXT("_l") : TEXT("_r");
		for (const FName& Bone : SeveredBones)
		{
			const FString Name = Bone.ToString();
			if (Name.EndsWith(Side) && (Name.StartsWith(TEXT("upperarm")) || Name.StartsWith(TEXT("lowerarm")) || Name.StartsWith(TEXT("hand"))))
			{
				return true;
			}
		}
		return false;
	}

	// A bandage: the worst of the open wounds stop running. Server only.
	void StopBleedingSome();

	// Every wound and bruise closed and every broken bone whole again, as if it had never been hurt; a limb cut off stays
	// off. Server only.
	void HealAll();

private:
	// The offscreen world keeps and gives back every value of a body it makes a record of.
	friend struct FAedirOffscreenBody;
	bool IsAuthoritative() const;
	bool IsDedicatedServer() const;
	USkeletalMeshComponent* GetBodyMesh() const;
	double GetWoundServerTime() const;
	float ComputeTotalBleedRate(double Now) const;
	float ComputeBloodRoomLost(double Now) const;
	uint8 AllocateWoundId();

	void UpdateBleeding(float DeltaTime);
	// Server only: blood soaking from the open wounds into the clothes over them, and washing off in water.
	void SoakClothes(float DeltaTime);
	float SoakTimer = 0.f;
	void EnsureWoundVisuals();
	void UpdateWoundVisuals(float DeltaTime);
	FAedirWoundVisual* FindVisual(uint8 Id);
	UDecalComponent* CreateWoundDecal(USkeletalMeshComponent* Mesh, const FAedirWound& Wound, UMaterialInstanceDynamic* Material, float Radius, float Roll);
	UDecalComponent* CreateRunDecal(USkeletalMeshComponent* Mesh, const FAedirWound& Wound, UMaterialInstanceDynamic* Material);

	UFUNCTION()
	void OnRep_Wounds();

	UFUNCTION(NetMulticast, Reliable)
	void MulticastSever(FName Bone, FVector PlanePoint, FVector PlaneNormal, FVector Push);

	UFUNCTION(NetMulticast, Reliable)
	void MulticastRestoreSevered(const TArray<FName>& Bones);

	UPROPERTY()
	TSet<FName> SeveredBones;

	// Where the body's own skin is hidden round each limb cut off, the newest last, at most four (the skin's material
	// knows four).
	TArray<FAedirSeverZone> SeverZones;

	// How far in each limb is broken, two bits each in the order of EAedirLimb (see GetBreakLevel).
	UPROPERTY(Replicated)
	uint8 BrokenLimbs = 0;

	// How much each place has taken from blunt blows, and when it was last worked out (server time).
	struct FAedirBluntWear
	{
		float Joules = 0.f;
		double Time = 0.0;
		// How worn it was when its skin last split, waning with it.
		float SplitAt = 0.f;
	};
	TMap<FName, FAedirBluntWear> BluntWear;

	// A place blows have been landing on lately: on which part, where on it, how much they have brought, how many there were,
	// when the last came (server time) and how far it has come.
	struct FAedirCrushSpot
	{
		FName Bone;
		FVector Offset = FVector::ZeroVector;
		float Joules = 0.f;
		int32 Blows = 0;
		double Time = 0.0;
		EAedirCrush Reached = EAedirCrush::None;
		// Its skin has burst open.
		bool bSplit = false;
	};
	TArray<FAedirCrushSpot> CrushSpots;

	// Opens a wound of this kind and badness, or makes one already there that bad (bAdd: that much worse).
	void OpenWound(FName ResolvedBone, const FVector& WorldLocation, const FVector& WorldNormal, EAedirWoundType Type, float Severity, bool bAdd, const FVector& SprayDirection, float MergeCm = -1.f);

	// Blood running from an open artery comes in beats.
	float SeverBleedPerSecond = 0.f;
	void UpdateArterialBleeding(float DeltaTime);

	// Sends out the jets of every opened artery (cuts and stumps) up to a moment a little ahead, each drop at its own time.
	void UpdateJets(float DeltaTime, const class UAedirStatsComponent* Stats, class UAedirBloodSubsystem& Blood);
	// What the artery a wound reaches gives, 0 with none; and which one lies nearest, in words.
	float FindArteryFlow(const FAedirWound& Wound, FString* OutNearest = nullptr) const;
	// Settles what jet a wound gives (its visual's ArteryFlow), once and again when it is made worse, and writes it down with
	// the reason.
	void JudgeJet(const FAedirWound& Wound, FAedirWoundVisual& Visual, float BloodShare, bool bDead) const;
	double JetSentTo = 0.0;
	TMap<FName, float> StumpJetDebt;
	int64 JetBeatLogged = -1;

	// The heart: the beats begun of late with those just ahead (world time, the oldest first), and when the next one begins.
	void RunHeart(double To);
	TArray<double, TInlineAllocator<16>> HeartBeats;
	double HeartNextBeat = -1.0;
	int64 HeartBeatCount = 0;

	UFUNCTION(NetMulticast, Unreliable)
	void MulticastWoundSpray(FVector Location, FVector Direction, float Severity, EAedirWoundType Type, FVector Outward, float Force, FName Bone, USceneComponent* Striker, FName StrikerBone, float BladeSpeed);

	// A spray waiting for the end of the frame it was asked in, so the blow's other sprays on the same place join it.
	struct FHeldSpray
	{
		uint64 Frame = 0;
		FVector Location = FVector::ZeroVector;
		FVector Direction = FVector::ZeroVector;
		FVector Outward = FVector::ZeroVector;
		float Severity = 0.f;
		float Force = 0.f;
		float BladeSpeed = -1.f;
		EAedirWoundType Type = EAedirWoundType::Cut;
		FName Bone;
		TWeakObjectPtr<USceneComponent> Striker;
		FName StrikerBone;
		int32 Joined = 1;
	};
	TArray<FHeldSpray> HeldSprays;
	// The stroke of an edge cutting now: with what, where it first cut, when it last did and how much it has thrown.
	struct FCutStroke
	{
		TWeakObjectPtr<USceneComponent> Striker;
		FVector From = FVector::ZeroVector;
		double Last = -1.0;
		float Thrown = 0.f;
		int32 Joined = 0;
	};
	FCutStroke CutStroke;
	// Holds a spray till the next tick, joined to one held this frame on the same place (the worse of the two thrown).
	void HoldSpray(const FHeldSpray& Spray);
	// Throws every held spray.
	void SendHeldSprays();

public:
	// What strikes the wounds opened next, a weapon or the body whose fist it is with the hand's bone: half of the blood
	// thrown flies off it. Nothing when it is done.
	void SetStriker(USceneComponent* Striker, FName Bone = NAME_None)
	{
		SprayStriker = Striker;
		SprayStrikerBone = Bone;
		if (Striker)
		{
			BlowStriker = Striker;
			BlowStrikerBone = Bone;
			BlowFrame = GFrameCounter;
		}
	}

	// The way the blood of a split burst by the crushing next taken flies, when it is not off the skin into what struck it
	// (a fist or a head knocked on something fixed throws it back off the thing). Zero when it is done.
	void SetCrushSprayWay(const FVector& Way) { CrushSprayWay = Way.GetSafeNormal(); }

private:
	FVector CrushSprayWay = FVector::ZeroVector;
	TWeakObjectPtr<USceneComponent> SprayStriker;
	FName SprayStrikerBone;
	// What struck the blow taken this frame and how fast it went (cm/s; below 0, not known), kept for the crushing of the
	// place it lands on, which comes after it: a split the blows burst throws its blood along the fist and off it too.
	TWeakObjectPtr<USceneComponent> BlowStriker;
	FName BlowStrikerBone;
	uint64 BlowFrame = 0;
	float BlowSpeed = -1.f;
	FVector BlowWay = FVector::ZeroVector;
	uint64 BlowWayFrame = 0;
	// How hard the blow being taken now throws its blood (0 slow, 1 fast), and how fast the edge or fist went (cm/s; below
	// 0, not known).
	float SprayForce = 1.f;
	float SprayBladeSpeed = -1.f;

	// Which way is off the skin at a wound; At is brought onto the body.
	FVector FindWoundOutward(FName Bone, const FVector& Normal, const FVector& InBlowWay, FVector& At) const;

	UPROPERTY(Transient)
	TArray<FAedirWoundVisual> Visuals;

	// Blood on the skin: drawn over the body by one material that knows where each open wound is on the body as it stands in
	// its bind pose, so the blood moves with the skin instead of sliding over it like a picture laid on.
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> SkinBlood;
	// Every wound for the skin's material, one texel across each: where it is (bind pose, radius) on the first row, how it is
	// on the second.
	UPROPERTY(Transient)
	TObjectPtr<class UTexture2D> SkinBloodData;
	bool bSkinBloodTried = false;

	// Someone else's blood on this body, or its own from a hand laid on a wound: on which bone, where in its frame, how wide.
	struct FAedirBloodMark
	{
		FName Bone;
		FVector Offset = FVector::ZeroVector;
		float RadiusCm = 0.f;
		double ShedTime = 0.0;
		uint8 Seed = 0;
	};
	TArray<FAedirBloodMark> BloodMarks;

	// How heavily a wound bleeds over the skin, 0 to 1.
	float GetHeavy(const FAedirWound& Wound) const;
	// How much blood it has let out in all by that age (mL).
	float GetShedMl(const FAedirWound& Wound, float AgeSeconds) const;
	// How far the blood lies smeared round it (cm).
	float GetSmearCm(const FAedirWound& Wound, float AgeSeconds) const;
	// What is worn over a wound: where its blood drips from (the hem, once the stain is down there), and whether this drop falls.
	bool DripThroughCloth(const FAedirWound& Wound, float AgeSeconds, FRandomStream& Random, FVector& From) const;

	// Pieces cut off, where their cut end is in their own frame and which way it faces, and how long they have run.
	struct FAedirCutPiece
	{
		TWeakObjectPtr<AActor> Piece;
		FVector LocalEnd = FVector::ZeroVector;
		FVector LocalOut = FVector::ZeroVector;
		float Seconds = 0.f;
		float Debt = 0.f;
	};
	TArray<FAedirCutPiece> CutPieces;
	float StumpDebt = 0.f;
	float DeadSeconds = 0.f;
	bool UsesSkinBlood();

	// The layers under the skin. While a cut is open the body and the face wear a copy of their skin that opens where the
	// cuts are, and the muscle is there under it, following the body; closed, all is as it was.
	struct FAedirOpenSkin
	{
		TWeakObjectPtr<USkeletalMeshComponent> Mesh;
		int32 Slot = 0;
		TWeakObjectPtr<class UMaterialInterface> Closed;
		TWeakObjectPtr<UMaterialInstanceDynamic> Open;
	};
	TArray<FAedirOpenSkin> OpenSkins;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInterface>> OpenSkinKeep;
	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> Muscle;
	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> BoneLayer;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> MuscleLook;
	// The open cuts' walls, one for each cut shown open (aedir.CutWall), in the order of the cuts told to the materials, and
	// the bone each of those cuts lies on.
	UPROPERTY(Transient)
	TArray<TObjectPtr<class UProceduralMeshComponent>> CutWalls;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> CutWallLooks;
	TArray<FName> CutBones;
	int32 ToldCutWall = -1;
	// Builds the walls of the cuts as last told to the materials, or hides them.
	void UpdateCutWalls();
	// The shortest way along the ground out from under the body from Contact (where a wound lying on it meets the ground),
	// downhill ways favoured; Out is the way taken when the body covers every way.
	void FindSeepWay(FAedirWoundVisual& Visual, const FVector& Contact, const FVector& Out, const FCollisionObjectQueryParams& Ground, const FCollisionQueryParams& GroundQuery) const;
	// Whether a dev view of the cuts is told to the materials (aedir.HideWoundLayers 4, aedir.WoundLayerView, aedir.MuscleRemap).
	bool bLayerLookSet = false;
	// The blood film's thickness last told to the skin's blood material (below 0 none told yet).
	float ToldBloodFilmCm = -1.f;
	UPROPERTY(Transient)
	TObjectPtr<class UTexture2D> CutData;
	// The cuts as the materials were last told of them.
	TArray<FLinearColor> CutTexels;
	int32 CutCount = 0;
	FVector CutMotion = FVector::ZeroVector;
	FVector CutBlade = FVector::ZeroVector;
	int32 CutLevel = 0;
	// How far off the drawn skin each cut was found, along its own way out (the bodies' shapes are not quite the skin).
	TMap<uint8, TPair<FVector, float>> CutLift;
	float LiftToSkin(const FAedirWound& Wound, const FVector& Point, const FVector& Normal);
	void UpdateOpenCuts();
	void OpenSkin(bool bOpen);
	// Opens and closes the skin of a body not yet wounded once, early (see bPrewarmLayers).
	void UpdatePrewarm(float DeltaTime);
	// Seconds until the skin is opened early (below 0, not yet set), then until it is closed again; how far along it is
	// (0 waiting, 1 open, 2 done).
	float PrewarmLeft = -1.f;
	int32 PrewarmStage = 0;
	void TellCuts(UMaterialInstanceDynamic* Look, class UTexture2D* Data) const;
	// Tells the open skins where the body's own skin is hidden round the limbs cut off.
	void TellSeverZones() const;
	// The skin on a piece cut off and on its stump is not hidden where the body's own is.
	void ShowSkinOnPiece(AActor* Piece, FName Bone);
	// The piece cut off at that bone keeps the cuts it had.
	void KeepCutsOnPiece(AActor* Piece, FName Bone);
	// Carries the blood shed since the last update down the skin the way it goes down now.
	void UpdateBloodStreams(FAedirWoundVisual& Visual, const FAedirWound& Wound, float Shed, float DeltaTime);
	// Where a wound's blood drips off the skin: under the wound while it runs down, off the edge of the part it runs round on a
	// body lying down; false while the run has not got there yet.
	bool FindDripFrom(const FAedirWoundVisual& Visual, const FAedirWound& Wound, FVector& From) const;
	void UpdateSkinBlood();

	uint8 NextWoundId = 0;
};
