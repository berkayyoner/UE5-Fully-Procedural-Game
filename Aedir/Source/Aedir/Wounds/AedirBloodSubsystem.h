#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Math/RandomStream.h"
#include "Subsystems/WorldSubsystem.h"
#include "Wounds/AedirWoundTypes.h"
#include "AedirBloodSubsystem.generated.h"

class UDecalComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class USceneComponent;
class UProceduralMeshComponent;
class UMeshComponent;
class UTexture2D;

// The blood on a blade or a weapon's head: smears along it where it struck, in its own frame, each drying and wearing off.
USTRUCT()
struct FAedirWeaponBlood
{
	GENERATED_BODY()

	UPROPERTY()
	TWeakObjectPtr<UMeshComponent> Weapon;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> Look;

	UPROPERTY()
	TObjectPtr<UTexture2D> Data;

	// Where each lies, how far along the weapon to either side (cm), when it came there, and its number.
	struct FSmear
	{
		FVector At = FVector::ZeroVector;
		float HalfCm = 0.f;
		double Time = 0.0;
		float Seed = 0.f;
	};
	TArray<FSmear> Smears;
	double Drawn = -1.0;
};

// A drop of blood in the air: where it is, how fast it goes, how big it is (its radius, cm), how long it has flown and may
// fly, whether it is mist (a fine speck that hangs a moment and is gone, landing nowhere) and whether it leaves a mark
// where it lands.
struct FAedirFlyingDrop
{
	FVector At = FVector::ZeroVector;
	FVector Velocity = FVector::ZeroVector;
	float Radius = 0.2f;
	float Age = 0.f;
	float Life = 4.f;
	bool bMist = false;
	bool bMarks = true;
	// How much larger than its own size the stain it leaves is drawn.
	float StainScale = 1.f;
	// One of the many small even drops of a spray or a jet: where it lands it joins the spatter there.
	bool bFine = false;
	// One of a jet: drawn as a short bead.
	bool bJet = false;
	// Its way is looked along ahead of it, DropTraceSeconds at a time: how old it is where that ends, and where that is. What
	// lies in its way is known by then: how old it is when it gets there, where, and whether it leaves a stain on it.
	float Looked = 0.f;
	FVector LookedTo = FVector::ZeroVector;
	bool bLands = false;
	bool bStains = false;
	float LandsAge = 0.f;
	FVector LandsAt = FVector::ZeroVector;
	FVector LandsNormal = FVector::UpVector;
	// Whose blood it is: it lands on other bodies in its way, not on this one. None: it is not looked for on bodies.
	TWeakObjectPtr<AActor> Source;
	// Where it left from, for the log of how far it flew.
	FVector From = FVector::ZeroVector;
};

// A patch of fine spatter on the ground, a wall or a thing: one decal in which one more small spot shows for each drop that
// landed there.
struct FAedirSpatter
{
	TWeakObjectPtr<UDecalComponent> Decal;
	FVector Normal = FVector::UpVector;
	int32 Drops = 0;
	int32 Shown = 0;
	// What came down on it since it was full (mL), and where last: it goes to the pool there now and then, not drop by drop.
	float OverMl = 0.f;
	FVector OverAt = FVector::ZeroVector;
};

// A pool on the ground: how much blood is in it (mL), how many drops made it, when the first of them landed, and its lobes
// (where on the ground round the decal's middle each lies, cm, and the blood in it, mL).
struct FAedirPool
{
	float Ml = 0.f;
	int32 Drops = 1;
	float First = 0.f;
	// How wide the stain it grew from was (cm, half): it is drawn as a pool only once its blood covers as much.
	float StainHalf = 0.f;
	bool bShown = false;
	TArray<FVector3f> Lobes;
};

// Every drop of blood in the air, drawn as one mesh: each drop drawn out along the way it flies, round at its front and
// pointed behind, the faster the longer; the mist apart in a see-through section of its own.
UCLASS()
class AAedirBloodFlight : public AActor
{
	GENERATED_BODY()

public:
	AAedirBloodFlight();

	// Draws the drops as they are now; StretchSeconds is how far back along its way each is drawn (its streak), TailShare
	// how long its pointed tail is at rest against its radius, MostStretch the longest it is drawn against its radius near the
	// eye (X) and far from it (Y), going from the one to the other between FarCm.X and FarCm.Y off the eye.
	// A drop is drawn as thick as it is in the world, however far off; with LeastPixels over 0 never under that many pixels
	// across as seen from Eye (PixelCm: how big a pixel is a centimetre off the eye).
	// The beads of a jet are drawn at most JetMostStretch times their radius long instead.
	void Draw(const TArray<FAedirFlyingDrop>& Drops, UMaterialInterface* DropLook, UMaterialInterface* MistLook, float StretchSeconds, float TailShare, const FVector2D& MostStretch,
		const FVector2D& JetMostStretch, const FVector2D& FarCm, const FVector& Eye, float PixelCm, float LeastPixels);

private:
	UPROPERTY(VisibleAnywhere, Category="Aedir|Blood")
	TObjectPtr<UProceduralMeshComponent> Mesh;

	// How many drops each section has room for now (drops and mist): grown by doubling, so a frame only updates what is there.
	int32 Room[2] = { 0, 0 };
};

// A drop of a spray that has yet to leave: when, and off what, the struck body or the thing that struck it, as that moves.
struct FAedirSprayDrop
{
	double At = 0.0;
	TWeakObjectPtr<USceneComponent> Off;
	FName Bone;
	FVector Local = FVector::ZeroVector;
	FVector Velocity = FVector::ZeroVector;
	float Size = 1.f;
	bool bMist = false;
	bool bMarks = true;
	float StainScale = 1.f;
	// Flung off the weapon as it goes on with its swing: it leaves as fast and the way the place on the weapon it sits on
	// is going when it lets go, followed for that from where it was the frame before.
	bool bCastOff = false;
	// A drop of an artery's jet: its velocity turns with what it leaves, and it leaves at its own moment, not at the frame's:
	// what it has flown since is made up for, so the jet is as even at any frame rate.
	bool bJet = false;
	// Whose blood it is, as FAedirFlyingDrop::Source.
	TWeakObjectPtr<AActor> Source;
	FVector LastWorld = FVector::ZeroVector;
	double LastTime = -1.0;
	// How far above the ground under it the spray left (cm), for how far a drop of it may be thrown.
	float FallCm = 120.f;
};

UCLASS()
class AEDIR_API UAedirBloodSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	// The most drops in the air at once; the oldest goes when a new one needs room.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood", meta=(ClampMin="1"))
	int32 MaxDrops = 6000;

	// How many drops a cut throws out, along the way the blow went, a stab, and a split of a fist's or a blunt weapon's blow
	// (or one landing on a bleeding wound): few enough off a blade that they are seen as drops on their arcs, and more off a
	// fist, whose blow throws them with less behind them.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood")
	FIntPoint CutDropsMinMax = FIntPoint(450, 800);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood")
	FIntPoint PunctureDropsMinMax = FIntPoint(60, 110);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood")
	FIntPoint SplitDropsMinMax = FIntPoint(200, 320);

	// Each drop of a cut's spray leaves a stain this many times as large as its own size would (between the least and the
	// most, many near the least and a few near the most): fewer drops leave the ground as bloody as the many did.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood")
	FVector2D CutStainScaleMinMax = FVector2D(1.4f, 3.2f);

	// Drops thrown by a blow are mostly a millimetre or so across (blood spatter from a blow measures 1 to 4 mm, finer in a
	// mist): each drop of a spray is this big (radius, cm) between the least and the most, many small and few large (its
	// share of the way up is a random number raised to DropSizeSkew).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Drops")
	FVector2D DropRadiusMinMaxCm = FVector2D(0.08f, 0.11f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Drops", meta=(ClampMin="1"))
	float DropSizeSkew = 1.f;

	// A few large drops in every spray, this share of its drops, this big (radius, cm), a little slower than the rest.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Drops", meta=(ClampMin="0", ClampMax="1"))
	float LargeDropShare = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Drops")
	FVector2D LargeDropRadiusMinMaxCm = FVector2D(0.3f, 0.55f);

	// A drop told only its size share (0 to 1) is this big at the least and at the most (radius, cm).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Drops")
	FVector2D SizedDropRadiusMinMaxCm = FVector2D(0.08f, 0.3f);

	// The fine mist a blow throws with its drops: this many specks per spray at full force, this big (radius, cm), hanging
	// this long (s), slowed by the air this much (share of their speed lost each second). The mist alone is see-through.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Mist")
	FIntPoint MistSpecksMinMax = FIntPoint(120, 220);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Mist")
	FVector2D MistRadiusMinMaxCm = FVector2D(0.008f, 0.02f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Mist")
	FVector2D MistLifeMinMaxSeconds = FVector2D(0.2f, 0.55f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Mist", meta=(ClampMin="0"))
	float MistDragPerSecond = 5.f;

	// How a drop is drawn in the air: a drop in flight is round, seen drawn out only as the eye or a camera blurs it, back
	// along its way as far as it goes in this long (s, about one frame: the drops' mesh gives the upscaler no motion of its
	// own, so a drop drawn round where it is this frame alone is smoothed away as it moves); its short tail this long
	// against its radius when it hardly moves, at most this many times its radius in all. Far from the eye a drop is a hair's
	// width on the screen and is seen only by its streak, never by being drawn larger: from the first to the second of
	// DropFarStreakCmMinMax off the eye the most it is drawn out goes up to DropFarMostStretch.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Drops", meta=(ClampMin="0"))
	float DropStretchSeconds = 0.03f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Drops", meta=(ClampMin="0"))
	float DropTailShare = 1.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Drops", meta=(ClampMin="1"))
	float DropMostStretch = 16.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Drops", meta=(ClampMin="1"))
	float DropFarMostStretch = 90.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Drops")
	FVector2D DropFarStreakCmMinMax = FVector2D(150.f, 400.f);

	// A jet is made of strings of beads close behind each other, which show its way by themselves: each bead is drawn at most
	// this many times its radius long, near the eye (X) and far from it (Y), or the jet reads as straight lines of rain.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Drops")
	FVector2D JetMostStretchNearFar = FVector2D(6.f, 12.f);

	// The least a drop in the air is drawn across, in pixels. At 0 every drop is drawn at its true size in the world at any
	// distance and shrinks with it as any real thing does; over 0 a far drop is drawn larger than it is (at 1.8 a drop of two
	// millimetres twenty metres off was drawn four centimetres across).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Drops", meta=(ClampMin="0"))
	float DropLeastPixels = 0.f;


	// A drop that has not landed by then is gone (s); the air slows a drop this much (share of its speed each second).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Drops", meta=(ClampMin="0.1"))
	float DropLifeSeconds = 4.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Drops", meta=(ClampMin="0"))
	float DropDragPerSecond = 0.05f;

	// Where a drop lands it leaves a stain: as wide as the drop spreads (a share of its radius, from a slow drop to one
	// landing at StainFastCmPerSec or faster), drawn out along the way it came by how flat it came in (the length is the
	// width over the sine of the angle it struck at, at most StainMostStretch times), with a tail on its far end the flatter
	// it came, up to StainTailShare of its width.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Stains")
	FVector2D StainSpreadMinMax = FVector2D(4.f, 7.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Stains", meta=(ClampMin="1", Units="cm/s"))
	float StainFastCmPerSec = 600.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Stains", meta=(ClampMin="1"))
	float StainMostStretch = 5.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Stains", meta=(ClampMin="0"))
	float StainTailShare = 1.2f;

	// Blood on the ground and on walls is wet and bright when it lands and dries dark and dull over this many game hours.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Stains", meta=(ClampMin="0.01"))
	float StainDryGameHours = 1.5f;

	// How far a stain on the ground reaches either way off it (cm): the ground drawn can lie a few centimetres off where a
	// drop's trace finds it (the landscape's own unevenness as drawn), and a stain shallower than that is not drawn at all.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood")
	float GroundStainDepthCm = 6.f;

	// Blood dripping on blood pools: a drop that lands on level ground within PoolRadiusCm of blood already lying there joins
	// it as one pool (blood within PoolLobeJoinCm of its edge counts). A pool is the union of lobes, one where drops kept
	// landing: a drop within PoolLobeInsideShare of a lobe's radius feeds it, one further out starts a new lobe (at most
	// PoolMostLobes, then the nearest is fed). Each lobe is as wide
	// as its blood lies PoolThicknessCm deep, and they run together where they meet (PoolLobeMergeShare of the smaller's
	// radius); the pool reaches PoolDepthCm either way off the ground so it lies over the bottom of the grass too. A drop
	// falling into a pool throws a small satellite stain PoolSatelliteCmMinMax past its edge, PoolSatelliteChance of the
	// time. On ground steeper than PoolLevelDegrees blood runs down it as a thin trail (PoolTrailWideCm wide), stepping
	// PoolTrailStepCm at a time down the ground until it reaches level ground or PoolRunMaxCm, and gathers there as a pool.
	UPROPERTY(EditAnywhere, Category="Aedir|Blood")
	float PoolRadiusCm = 5.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood", meta=(ClampMin="0"))
	float PoolLobeJoinCm = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood", meta=(ClampMin="0", ClampMax="2"))
	float PoolLobeInsideShare = 0.9f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood", meta=(ClampMin="1", ClampMax="12"))
	int32 PoolMostLobes = 12;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood", meta=(ClampMin="0", ClampMax="2"))
	float PoolLobeMergeShare = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood", meta=(ClampMin="0", ClampMax="1"))
	float PoolSatelliteChance = 0.12f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood")
	FVector2D PoolSatelliteCmMinMax = FVector2D(1.f, 5.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood", meta=(ClampMin="0.05"))
	float PoolTrailWideCm = 0.7f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood", meta=(ClampMin="1"))
	float PoolTrailStepCm = 5.f;

	UPROPERTY(EditAnywhere, Category="Aedir|Blood")
	float PoolRunMaxCm = 150.f;

	// Blood runs downhill only from this much landing at once (mL), and as far as PoolRunCmPerMl for each mL of it, at most
	// PoolRunMaxCm: a fine drop soaks in where it lands.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood", meta=(ClampMin="0"))
	float PoolRunLeastMl = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood", meta=(ClampMin="1"))
	float PoolRunCmPerMl = 100.f;

	UPROPERTY(EditAnywhere, Category="Aedir|Blood")
	float PoolLevelDegrees = 12.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood")
	float PoolThicknessCm = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood")
	float PoolDepthCm = 10.f;

	// The drops of a spray leave the wound this share as fast as a cut's or a stab's full speed: at the full speed they flew
	// twice as far as blood does. Measured from the chest: half the speed lands them half as far (half of them within 130 cm
	// instead of 239, nine in ten within 186 instead of 398).
	UPROPERTY(EditAnywhere, Category="Aedir|Blood", meta=(ClampMin="0.05", ClampMax="1"))
	float SpraySpeedShare = 0.3f;

	// How far to the sides of their way the drops of a spray go (degrees), and how wide they fan out across the way the blow
	// went and the skin faced (degrees to either side): a spray leaves a cut as a flat fan, not a bundle.
	UPROPERTY(EditAnywhere, Category="Aedir|Blood", meta=(ClampMin="0", ClampMax="60"))
	float SprayConeDegrees = 8.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood", meta=(ClampMin="0", ClampMax="80"))
	float SprayFanDegrees = 35.f;

	// A spray leaves over this long (s), not all in one moment: SprayFromWeaponShare of its drops off the weapon, the fist or
	// the thing that struck, along SprayWeaponSpreadCm of it to either side of where it struck, the rest out of the wound.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood", meta=(ClampMin="0"))
	float SprayOverSeconds = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood", meta=(ClampMin="0", ClampMax="1"))
	float SprayFromWeaponShare = 0.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood", meta=(ClampMin="0"))
	float SprayWeaponSpreadCm = 8.f;

	// With the blade's speed known, a spray's drops leave at a share of it in this range (the large ones a little slower),
	// never faster than SprayMostSpeedCm (cm/s): a fast cut throws its blood far along the way it went.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood")
	FVector2D SprayBladeSpeedShareMinMax = FVector2D(0.2f, 0.5f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood", meta=(ClampMin="0"))
	float SprayMostSpeedCm = 500.f;

	// No drop of a spray, nor one flung off what struck, lands further than this from where it left (cm, along the ground
	// from the height it left at): one thrown faster is slowed to land there.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood", meta=(ClampMin="10", Units="cm"))
	float SprayMostReachCm = 130.f;

	// Blood flung off what struck as it goes on with its swing or is pulled back: this many drops off a blade's cut at a full
	// blow, CastOffBluntDropsMinMax off a fist's knuckles, a mace's head or a stab, fewer at a slow one, letting go over
	// CastOffSeconds (the most of them early), each as fast as the place it sits on is going by a share in
	// CastOffSpeedShareMinMax, scattered up to CastOffScatterCmPerSec. Its line through the air follows the swing's arc.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood")
	FIntPoint CastOffDropsMinMax = FIntPoint(50, 90);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood")
	FIntPoint CastOffBluntDropsMinMax = FIntPoint(10, 24);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood", meta=(ClampMin="0"))
	float CastOffSeconds = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood")
	FVector2D CastOffSpeedShareMinMax = FVector2D(0.6f, 1.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood", meta=(ClampMin="0"))
	float CastOffScatterCmPerSec = 40.f;

	// Along how much of the weapon from where it struck the cast-off sits (cm, to either side), and of the knuckles for a fist.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood", meta=(ClampMin="0"))
	float CastOffAlongCm = 28.f;

	// Blood flung off a swung blade lands as far as this (cm): the swing carries it further than a wound throws it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood", meta=(ClampMin="10", Units="cm"))
	float CastOffMostReachCm = 260.f;

	// Of a spray's drops this share comes back off the skin at the one who struck, this fast (cm/s), up to this far to the sides
	// (degrees).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|OnBodies", meta=(ClampMin="0", ClampMax="1"))
	float BackSpatterShare = 0.18f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|OnBodies")
	FVector2D BackSpatterSpeedMinMax = FVector2D(140.f, 380.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|OnBodies", meta=(ClampMin="0", ClampMax="90"))
	float BackSpatterDegrees = 32.f;

	// A drop landing on another body marks its skin or its clothes this many times its own radius; at most BodyTracesMost drops a
	// frame are looked for on bodies.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|OnBodies", meta=(ClampMin="0"))
	float BodyMarkSpread = 3.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|OnBodies", meta=(ClampMin="0"))
	int32 BodyTracesMost = 200;

	// Blood on what struck: smeared this far along it to either side of where it hit (cm, the slightest to the worst wound), this
	// wide (cm); drying over WeaponBloodDrySeconds and worn off after WeaponBloodWearSeconds; at most WeaponSmearsMost smears.
	// This many drops go on falling off it for WeaponDripSeconds.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|OnWeapons")
	FVector2D WeaponSmearHalfCmMinMax = FVector2D(3.f, 16.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|OnWeapons", meta=(ClampMin="0.1", Units="cm"))
	float WeaponSmearWideCm = 3.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|OnWeapons", meta=(ClampMin="1", Units="s"))
	float WeaponBloodDrySeconds = 150.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|OnWeapons", meta=(ClampMin="1", Units="s"))
	float WeaponBloodWearSeconds = 900.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|OnWeapons", meta=(ClampMin="1", ClampMax="16"))
	int32 WeaponSmearsMost = 8;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|OnWeapons")
	FIntPoint WeaponDripsMinMax = FIntPoint(4, 14);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|OnWeapons", meta=(ClampMin="0", Units="s"))
	float WeaponDripSeconds = 4.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood", meta=(ClampMin="0"))
	float CastOffKnuckleCm = 3.f;

	// The drops out of a cut leave from all along it, up to this far to either side of where it was struck (cm), not from
	// one point where they would crowd together.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood", meta=(ClampMin="0"))
	float SprayStartSpreadCm = 2.5f;

	// The burst off the skin as a wound opens: how many drops, for the slightest and the worst, how fast they leave (cm/s),
	// how far to the sides (degrees), how big (radius, cm) and how long they are seen (s). They mark nothing.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Burst")
	FIntPoint BurstDropsMinMax = FIntPoint(16, 50);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Burst")
	FVector2D BurstSpeedMinMax = FVector2D(25.f, 130.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Burst", meta=(ClampMin="0", ClampMax="90"))
	float BurstConeDegrees = 35.f;

	// The burst goes this share off the skin (back at what struck: the back-spatter) and the rest the way the spray goes.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Burst", meta=(ClampMin="0", ClampMax="1"))
	float BurstSkinShare = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Burst")
	FVector2D BurstDropRadiusMinMaxCm = FVector2D(0.05f, 0.1f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Burst")
	FVector2D BurstLifeMinMaxSeconds = FVector2D(0.12f, 0.3f);

	// The most stains lying about at once: past it the oldest is taken up and laid down again where the new one lands.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Stains", meta=(ClampMin="1"))
	int32 MaxSplats = 700;

	// Where the small even drops of a spray or a jet land (up to SpatterDropMostCm, radius) they make a spread spatter, not a
	// stain each: in every place some SpatterPatchCm to either side one more small spot shows for each drop, up to
	// SpatterMostDrops, the oldest of SpatterMostPatches giving its place up. What lands on a full one on level ground runs
	// together into a pool that grows drop by drop.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Spatter", meta=(ClampMin="0", Units="cm"))
	float SpatterDropMostCm = 0.17f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Spatter", meta=(ClampMin="2", Units="cm"))
	float SpatterPatchCm = 18.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Spatter", meta=(ClampMin="1"))
	int32 SpatterMostDrops = 400;

	// How much of the blood landing on a full one lies there as a pool; the rest soaks in and spreads thin.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Spatter", meta=(ClampMin="0", ClampMax="1"))
	float SpatterPoolShare = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Spatter", meta=(ClampMin="1"))
	int32 SpatterMostPatches = 260;

	// How far ahead along a drop's way what it will hit is looked for (s): in this long its arc bends off the straight line looked
	// along by about a centimetre.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Spatter", meta=(ClampMin="0.01", Units="s"))
	float DropTraceSeconds = 0.09f;

	// How often the spots a patch shows are told to it, and what came down on a full one goes to the pool on it (s).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Spatter", meta=(ClampMin="0", Units="s"))
	float SpatterTellSeconds = 0.1f;

	int32 GetSplatCount() const { return Splats.Num(); }
	int32 GetFlyingCount() const { return Flying.Num(); }
	// Three game days at Skyrim's pace, where a day passes in 72 real minutes.
	static constexpr float SplatLifetime = 3.f * 72.f * 60.f;

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	// A drop of blood thrown from Location; Size (0 to 1) how big it is between SizedDropRadiusMinMaxCm.
	void SpawnDrop(const FVector& Location, const FVector& Velocity, float Size = 1.f);

	// A drop of a jet out of an artery, leaving a body's place (in its bone's frame, its velocity too) at a moment to come.
	void SpawnJetDrop(USceneComponent* Body, FName Bone, const FVector& Local, const FVector& LocalVelocity, double At, float Size);
	// Outward: off the skin there.
	// Force (0 to 1): how much of the blood a blow throws out, and how fast, by how hard it came.
	// Body and BodyBone: what bleeds; Striker: the weapon, or the body with StrikerBone its fist, that struck it. Without them
	// the drops leave from where they are told.
	// BladeSpeed: how fast the edge or fist went through (cm/s), which the drops' speed is taken from; below 0, not known.
	void SpawnSpray(const FVector& Location, const FVector& Direction, float Severity, EAedirWoundType Type, const FVector& Outward, float Force = 1.f,
		USceneComponent* Body = nullptr, FName BodyBone = NAME_None, USceneComponent* Striker = nullptr, FName StrikerBone = NAME_None, float BladeSpeed = -1.f);
	// Blood on the weapon that opened a wound at Location, by how bad the wound is.
	void BloodyWeapon(UMeshComponent* Weapon, const FVector& Location, float Severity);

	// A stain where blood landed: Radius (cm) as wide as it spread; Velocity how it came, which draws it out along its way
	// and gives it a tail by how flat it came (none, a round spot).
	// DropMl: how much blood landed (mL); below 0 as much as a drop a third as wide as the stain.
	void SpawnSplat(const FVector& Location, const FVector& Normal, float Radius, const FVector& Velocity = FVector::ZeroVector, float DropMl = -1.f);
	bool IsBloodAt(const FVector& Location, float RadiusCm);
	// How many splats lie within RadiusCm of the place (each counted by its own size too): one drop is one, a pool many.
	int32 CountBloodAt(const FVector& Location, float RadiusCm) const;
	// Blood that seeps straight from a wound lying on the ground onto it (mL), at the place on the ground: it joins the pool
	// lying there or starts one, or runs downhill on a slope.
	void SeepOnGround(const FVector& Location, const FVector& Normal, float Ml);
	// Time gone by at once, as while waiting: every stain and pool on the ground is that much older, drier, and nearer its
	// fading (gone, if its life is past).
	void PassTime(float Seconds);

private:
	// The offscreen world lays blood it kept as records back on the ground, aged by the time since it was shed.
	friend class UAedirOffscreenSubsystem;
	void Throw(const FVector& Location, const FVector& Velocity, float Radius, bool bMist, bool bMarks, float Life = -1.f, float StainScale = 1.f, AActor* Source = nullptr, bool bJet = false);
	// Looks along the way of every drop that comes to the end of what was looked along, many at once.
	void LookAhead(float DeltaTime);
	// Tells the spatter patches what landed on them since the last time.
	void TellSpatters();
	// The blood on weapons drawn as it dries and wears off.
	void DrawWeapons();

	UPROPERTY(Transient)
	TArray<FAedirWeaponBlood> WeaponBlood;

	void Fly(float DeltaTime);
	UMaterialInterface* GetDropMaterial();
	UMaterialInterface* GetMistMaterial();
	void PruneSplats();
	// One more small drop lands: a spot more in the spatter there. False with no look for it.
	bool AddSpatter(const FVector& Location, const FVector& Normal, const FVector& Velocity, float DropMl);
	TArray<FAedirSpatter> Spatters;
	double SpattersTold = -1.0;
	// Which of the drops in the air gives its place up next when there are too many.
	int32 NextGone = 0;
	// The spatter's look is ready to be drawn: until then nothing wears it, or a pale stand-in is seen.
	bool bSpatterReady = false;
	// A drop landing on level ground within reach of blood already lying there joins it as one pool; false if none is near.
	bool JoinPool(const FVector& Location, float DropMl);
	// Blood landing on a slope: runs down the ground as a trail to where it levels out and gathers there; false if the
	// ground could not be followed.
	bool RunDownhill(const FVector& Location, const FVector& Normal, float Ml);
	// Draws a pool's lobes into its own material and fits its decal round them.
	void DrawPool(UDecalComponent* Decal, struct FAedirPool& Pool);

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> SplatMaterial;

	UPROPERTY(Transient)
	TObjectPtr<AAedirBloodFlight> Flight;

	TArray<FAedirSprayDrop> Waiting;
	TArray<FAedirFlyingDrop> Flying;
	// What wounds draw with (the blood and wound materials, the muscle and bones under the skin and their looks), loaded in
	// the background as the world begins and kept, so the first cut on a body does not wait for them to load.
	TSharedPtr<struct FStreamableHandle> WoundAssets;
	TArray<TWeakObjectPtr<UDecalComponent>> Splats;
	TMap<TWeakObjectPtr<UDecalComponent>, FAedirPool> Pools;
	// Trails running down slopes, by the decal: where each starts, so blood landing at its head runs on in it.
	TMap<TWeakObjectPtr<UDecalComponent>, FVector> Trails;
	// Set while a pool throws a satellite stain or a trail is laid, which must not join a pool nor run; and while blood
	// gathers at a trail's foot, which must not run on.
	bool bThrowingSatellite = false;
	bool bGathering = false;
	FRandomStream Random;
};
