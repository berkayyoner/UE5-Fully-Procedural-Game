#pragma once

#include "CoreMinimal.h"
#include "Combat/AedirCombatTypes.h"
#include "Components/ActorComponent.h"
#include "Math/RandomStream.h"
#include "Wounds/AedirSever.h"
#include "Wounds/AedirWoundTypes.h"
#include "AedirWoundComponent.generated.h"

class UDecalComponent;
class UMaterialInstanceDynamic;
class USkeletalMeshComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FAedirWounded, EAedirWoundType, Type, FName, Bone, float, Severity);
// A place blows have landed on again and again has newly come this far: on which part, where it is now in the world.
DECLARE_MULTICAST_DELEGATE_ThreeParams(FAedirCrushReached, FName /*Bone*/, const FVector& /*WorldLocation*/, EAedirCrush /*Stage*/);

// Client-side visual state of one wound. Never replicated.
USTRUCT()
struct FAedirWoundVisual
{
	GENERATED_BODY()

	uint8 Id = 0;
	FRandomStream Random;
	float DripTimer = 0.f;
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
	// The one fresh blood runs down now.
	int32 RunningStream = 0;
	// A new way down the skin waits to have held this long before blood starts a stream down it (a body falling turns
	// through every way at once), with the blood shed meanwhile.
	FVector3f NewWay = FVector3f::ZeroVector;
	float NewWaySeconds = 0.f;
	float NewWayShed = 0.f;
};

UCLASS(ClassGroup=(Aedir), meta=(BlueprintSpawnableComponent))
class AEDIR_API UAedirWoundComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UAedirWoundComponent();

	UPROPERTY(BlueprintAssignable, Category="Aedir|Wounds")
	FAedirWounded OnWounded;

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

	// How much blood a blow throws out and how far goes with how fast it came: a blow at the first of
	// WoundSpraySpeedMinMax (cm/s) or slower throws WoundSpraySlowShare of the drops at that share of their speed, one at
	// the second or faster all of them as far as ever.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blood")
	FVector2D WoundSpraySpeedMinMax = FVector2D(200.f, 900.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blood", meta=(ClampMin="0", ClampMax="1"))
	float WoundSpraySlowShare = 0.25f;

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
	float MuscleGapeShare = 0.85f;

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

	// The flesh inside a deep cut lies under the skin, in the body's shadow: it is given this much light of its own, as a
	// share of a lit surface's, from night (min) to full day (max), so it reads as red wet flesh and not a black hole.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="0", ClampMax="2"))
	FVector2D CutInsideLightMinMax = FVector2D(0.1f, 0.7f);

	// A limb cut off at a joint shows its bone cut with the flesh, standing only this far out of it, on the body and on the
	// piece.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="0", ClampMax="5", Units="cm"))
	float BoneProudCm = 0.25f;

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

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// Pure helpers used by the wound model and by tests.
	static EAedirWoundType ClassifyWound(EAedirDamageType DamageType);
	static bool ShouldCreateWound(EAedirDamageType DamageType, float EnergyJoules, float ArmorProtection);
	static float ComputeSeverity(EAedirDamageType DamageType, float EnergyJoules, float ArmorProtection);
	static float GetClotSeconds(EAedirWoundType Type, float Severity);
	static float GetHealSeconds(EAedirWoundType Type, float Severity);
	static float ComputeBleedRate(EAedirWoundType Type, float Severity, float AgeSeconds);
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

	// A cut laid along an edge's way throws only this share of the blood a cut of its own would.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Blood", meta=(ClampMin="0", ClampMax="1"))
	float SliceSprayShare = 0.1f;
	float SprayShareNow = 1.f;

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
	float PulseTimer = 0.f;
	void UpdateArterialBleeding(float DeltaTime);

	UFUNCTION(NetMulticast, Unreliable)
	void MulticastWoundSpray(FVector Location, FVector Direction, float Severity, EAedirWoundType Type, FVector Outward, float Force, FName Bone, USceneComponent* Striker, FName StrikerBone);

public:
	// What strikes the wounds opened next, a weapon or the body whose fist it is with the hand's bone: half of the blood
	// thrown flies off it. Nothing when it is done.
	void SetStriker(USceneComponent* Striker, FName Bone = NAME_None)
	{
		SprayStriker = Striker;
		SprayStrikerBone = Bone;
	}

private:
	TWeakObjectPtr<USceneComponent> SprayStriker;
	FName SprayStrikerBone;
	// How hard the blow being taken now throws its blood (0 slow, 1 fast).
	float SprayForce = 1.f;

	// Which way is off the skin at a wound; At is brought onto the body.
	FVector FindWoundOutward(FName Bone, const FVector& Normal, const FVector& BlowWay, FVector& At) const;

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
	void TellCuts(UMaterialInstanceDynamic* Look, class UTexture2D* Data) const;
	// Tells the open skins where the body's own skin is hidden round the limbs cut off.
	void TellSeverZones() const;
	// The skin on a piece cut off and on its stump is not hidden where the body's own is.
	void ShowSkinOnPiece(AActor* Piece, FName Bone);
	// The piece cut off at that bone keeps the cuts it had.
	void KeepCutsOnPiece(AActor* Piece, FName Bone);
	// Carries the blood shed since the last update down the skin the way it goes down now.
	void UpdateBloodStreams(FAedirWoundVisual& Visual, const FAedirWound& Wound, float Shed, float DeltaTime);
	void UpdateSkinBlood();

	uint8 NextWoundId = 0;
};
