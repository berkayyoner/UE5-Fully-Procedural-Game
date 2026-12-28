#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Combat/AedirCombatTypes.h"
#include "Items/AedirClothCut.h"
#include "Items/AedirItemTypes.h"
#include "Wounds/AedirWoundTypes.h"
#include "AedirItemActor.generated.h"

class AAedirCreature;
class UMaterialInterface;
class UStaticMeshComponent;

// Whether people find their way round a loose thing.
UENUM(BlueprintType)
enum class EAedirNavObstacle : uint8
{
	Auto,
	Always,
	Never
};

UCLASS(Blueprintable)
class AEDIR_API AAedirItemActor : public AActor
{
	GENERATED_BODY()

public:
	AAedirItemActor();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Aedir|Item")
	TObjectPtr<UStaticMeshComponent> Mesh;

	// A blade's scabbard, sheathing it while it hangs on the belt; the catalog builds it.
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> Sheath;

	// Lying loose, a thing rests on the whole of its shown model, not only on the slim box it is swung and held by: a mace's
	// head or a sword's guard keeps it off the ground instead of sinking into it. Solid to the world alone, and only while
	// the thing lies loose.
	UPROPERTY(Transient)
	TObjectPtr<class UBoxComponent> RestBox;

	// Fits the resting box round a model shown for this thing.
	void FitRestBox(const UStaticMeshComponent* Model);
	void SetRestBoxSolid(bool bSolid);

	// Whether people find their way round this thing where it lies at rest: by its size and weight, always, or never.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Item|Way")
	EAedirNavObstacle NavObstacle = EAedirNavObstacle::Auto;

	// By size and weight a thing is in the way when it is at least this high, at least this wide on its longer level side and
	// at least this heavy: anything less is stepped over or pushed aside in passing.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Item|Way", meta=(ClampMin="0"))
	float NavLeastHeightCm = 40.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Item|Way", meta=(ClampMin="0"))
	float NavLeastWidthCm = 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Item|Way", meta=(ClampMin="0"))
	float NavLeastWeightKg = 15.f;

	// Too large and heavy, as it lies now, to be stepped over or pushed aside (or set to count always or never).
	bool StandsInTheWay() const;

	// Cuts the walkable ground round this thing or gives it back; not at rest while it moves, is dragged or is carried.
	void UpdateNavObstacle(bool bAtRest);

	// The things at rest that people have to walk round now (of every world; the walker takes those of its own).
	static const TArray<TWeakObjectPtr<AAedirItemActor>>& GetInTheWay();

	// Whether a body of the given radius walking from one spot on the ground to another runs into this thing. One who already
	// stands against it may still walk away from it.
	bool BlocksWalk(const FVector& FeetFrom, const FVector& FeetTo, float BodyRadiusCm) const;

	UFUNCTION()
	void HandleMeshSleep(UPrimitiveComponent* SleepingComponent, FName BoneName);

	UFUNCTION()
	void HandleMeshWake(UPrimitiveComponent* WakingComponent, FName BoneName);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Item")
	FText ItemName;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Item")
	EAedirItemClass ItemClass = EAedirItemClass::Unusable;

	// Mass in kg, also applied as the mesh mass override.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Item")
	float Weight = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Item")
	bool bTwoHanded = false;

	// Struck loose by a limb swinging through it (a kick, a stride), a thing is thrown by no more than a blow of a limb of
	// BodyPushLimbMassKg at BodyPushMaxSpeedCm would throw it: the limb's weight against its own, never as if the limb
	// were a wall driven through it. A light thing goes further than a heavy one.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Item|Struck")
	float BodyPushMaxSpeedCm = 450.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Item|Struck", meta=(ClampMin="0.1"))
	float BodyPushLimbMassKg = 3.5f;

	// A limb slower than this at the touch is not swinging: a thrown thing bouncing off a body keeps its own speed.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Item|Struck")
	float BodyPushLimbLeastSpeedCm = 120.f;

	// A thrown thing flying this share of the meeting limb's speed or more is past being kicked: it flies on.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Item|Struck", meta=(ClampMin="0"))
	float BodyPushFlyingShare = 0.5f;

	// Loose in the air a thing is slowed only by the air: this little linear damping, never as if flying through water.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Item", meta=(ClampMin="0"))
	float AirLinearDamping = 0.02f;

	// Hold offset relative to the hand bone. The item bounds center is placed at the translation of this transform.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Item|Hold")
	FTransform HeldTransform;

	// Item-specific offset applied before the waist slot transform.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Item|Hold")
	FTransform WaistTransform;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Item")
	float PoisonDamage = 10.f;

	// Damage dealt per swing while this item is held.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Item")
	float Damage = 0.f;

	// Length in cm from the hand to the striking tip. 0 means a short object, treated as 12 cm.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Item")
	float WeaponLength = 0.f;

	// Spears, staves and the like: held with the lower hand beside the waist.
	bool bPolearm = false;

	// Spears, staves and big objects are too long to hang from a belt.
	bool FitsOnBelt() const { return ItemClass != EAedirItemClass::Object && !bPolearm; }

	// Food, drink and potions go to the mouth. Drinks and potions are held upright and tipped there.
	bool bDrinkable = false;
	bool IsConsumable() const { return ItemClass == EAedirItemClass::Food || ItemClass == EAedirItemClass::Poison; }

	// Grip point along the long axis of the item, used when the item is held in the closed hand.
	float GripLocalCm = 0.f;
	float GripSpanCm = 13.f;
	// How far below the grip point the end of the pommel is.
	float GetPommelBelowGripCm() const;

	// The hollow of a closed hand: this share of the way from the wrist to the knuckles and this far off the back of the hand.
	static constexpr float HandGripPalmShare = 0.62f;
	static constexpr float HandGripPalmDepthCm = 3.2f;

	// A small thing with no handle (a loaf, an apple, a lump of coal) lies in the palm instead of being closed on like a
	// grip: its face on the skin of the palm, this far out from the bone of the hand, and the fingers bent round it only as
	// far as it lets them: PalmHoldCurlBase, less PalmHoldCurlPerThickCm for every cm of its half thickness and
	// PalmHoldCurlPerLongCm for every cm it reaches along the fingers from its middle, within PalmHoldCurlMinMax (1 is a
	// full fist round a handle). Measured with HoldGap, the finger tips then come to within about a centimetre of it.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Item|Hold")
	float PalmHoldSkinCm = 1.6f;

	// No longer or wider than twice this, and no thicker than this, is small enough to lie in the palm.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Item|Hold")
	float PalmHoldMostHalfCm = 12.5f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Item|Hold")
	float PalmHoldCurlBase = 1.7f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Item|Hold")
	float PalmHoldCurlPerThickCm = 0.16f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Item|Hold")
	float PalmHoldCurlPerLongCm = 0.14f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Item|Hold")
	FVector2D PalmHoldCurlMinMax = FVector2D(0.1, 1.0);

	// Held in the palm (see PalmHoldSkinCm), not closed on by a handle.
	bool IsPalmHeld() const;
	// How far the fingers close on it, 1 a full fist round a handle.
	float GetHoldCurl() const;
	// Half the thickness of what is shown of it along each of its own axes, in cm. Measured once, its model being made.
	FVector GetShownHalfSizeCm() const;

private:
	mutable TOptional<FVector> ShownHalfSizeCm;

public:

	// How far above GripLocalCm the hand it is attached to holds the item. Set while half-swording, where the upper hand carries it.
	UPROPERTY(Replicated)
	float HeldGripShiftCm = 0.f;
	bool bUseHandGrip = false;
	bool bHangsDiagonal = false;

	// Where the hand closes on the item in the world.
	FVector GetGripWorld() const;

	// Held, a weapon is of this kind of thing, which nothing in the game but other held weapons and the world stops: two
	// weapons meet each other, steel on steel, while each passes its holder's body (and every body, where the physics
	// passes them) as before.
	static constexpr ECollisionChannel HeldWeaponChannel = ECC_Vehicle;

	// A flat piece worn on the arm, gripped by the bar behind its boss when held.
	bool IsShield() const;

	// Held, the item passes the body of the one holding it for a while, as while it is drawn up out of the belt.
	void SetPassesOwnBody(bool bPasses);
	// Held, its collision and its weld into the hand are set again from the console variables, after they were changed.
	void RefreshHeldPhysics();

	// Welds it to the hand again if it is held and clear but the hand's body lost it (see WeldToHand).
	void KeepWeldedToHand();
	// Stuck in a body: passes through flesh until it is pulled out.
	void SetLodged(bool bNewLodged);
	// Bitten into something fixed (a trunk): passes through the world, held where it bit by the arm, until it is clear of it.
	void SetInFixed(bool bNewInFixed);
	bool IsInFixed() const { return bInFixed; }

	// How the item injures: blunt force, cutting edge or point.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Item")
	EAedirDamageType DamageType = EAedirDamageType::Blunt;

	// Intrinsic scale of the root mesh. It is kept when the item is attached to a hand, a waist slot or a body bone.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Item|Hold")
	FVector BodyScale = FVector::OneVector;

	// The scale the root is put at: BodyScale, or one once it collides as its model (whose body is made in cm).
	FVector GetRootScale() const;

	// Armor only. Body zone that the worn armor protects.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Item|Armor")
	EAedirBodyZone ArmorZone = EAedirBodyZone::Torso;

	// Armor only. Damage reduction for ArmorZone while worn, range 0..0.9.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Item|Armor")
	float ArmorProtection = 0.f;

	// What the armour is made of, the bones it covers and whether it leaves the face bare (an open helmet).
	EAedirArmorMaterial ArmorMaterial = EAedirArmorMaterial::Soft;
	TArray<FName> ArmorBones;
	bool bOpenFace = false;

	// How much of a blow of this kind the armour takes where it lands, or nothing where it does not cover.
	FAedirArmorHit GetArmorAt(FName Bone, const FVector& Point, EAedirDamageType Type, const AActor* Wearer) const;

	// How battered the armour is, 0 to 1: every hard blow on metal bends it in a little, and bent it takes less of the next.
	float ArmorWear = 0.f;
	void TakeArmorBlow(float EnergyJoules);

	// Armor only. Manny bone that the armor is attached to while worn.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Item|Armor")
	FName ArmorAttachBone = NAME_None;

	// Where a worn piece sits on its bone and how it is turned there.
	FTransform WornTransform = FTransform::Identity;

	// Blood soaked into the item, kept with it wherever it goes until it is washed out (clothes only).
	UPROPERTY(ReplicatedUsing=OnRep_Stains)
	TArray<FAedirBloodStain> Stains;

	// Server only. Blood from a wound soaks in at Where (the wearer's bind pose): the stain of that wound grows towards
	// Amount and is fresh again; a stain from another wound close by is soaked into instead of starting a new one.
	// RunCm: how far down the cloth it creeps. Blood splashed on from outside (WoundId 0) never pushes out a wound's own stain.
	void SoakBlood(const FVector& Where, float Radius, float Amount, uint8 WoundId, float Now, float RunCm = 0.f);

	// Server only. Washes this share of every stain out; what is left is too faint to keep goes.
	void WashBlood(float Share);

	// Whether it takes blood: cloth does, armour of metal or a weapon does not.
	bool TakesBlood() const;

	// Where blades went through it, kept with it wherever it goes (clothes only).
	UPROPERTY(ReplicatedUsing=OnRep_Stains)
	TArray<FAedirClothCut> ClothCuts;

	// Server only. A blade went through it: the cut of the same wound grows to the new one's length, any other is added.
	void CutCloth(const FAedirClothCut& Cut);

	// The stains are drawn anew (they changed, or they dry).
	virtual void RefreshStains() {}

	// Set on the server while the item is worn. Worn items are not pickable.
	UPROPERTY(ReplicatedUsing=OnRep_Worn, BlueprintReadOnly, Category="Aedir|Item")
	bool bWorn = false;

	// How the item looks once it is on the body, and how it looks again once taken off.
	virtual void ApplyWornLook() {}
	virtual void ClearWornLook() {}

	// Server only. No longer worn; the caller decides where it goes next.
	void TakeOff();

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Item")
	TObjectPtr<UMaterialInterface> HighlightOverlayMaterial;

	UPROPERTY(ReplicatedUsing=OnRep_Holder, BlueprintReadOnly, Category="Aedir|Item")
	TObjectPtr<AAedirCreature> Holder;

	UPROPERTY(Replicated, BlueprintReadOnly, Category="Aedir|Item")
	EAedirHand HeldHand = EAedirHand::Right;

	UPROPERTY(Replicated, BlueprintReadOnly, Category="Aedir|Item")
	bool bHolstered = false;

	// Set while the item sits in a creature's backpack: hidden, without collision and attached to nothing but the body.
	UPROPERTY(ReplicatedUsing=OnRep_Stowed, BlueprintReadOnly, Category="Aedir|Item")
	bool bStowed = false;

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// Server only. Poison damages the user; every use is reported through OnUsed.
	UFUNCTION(BlueprintNativeEvent, Category="Aedir|Item")
	void Use(AAedirCreature* User);
	virtual void Use_Implementation(AAedirCreature* User);

	UFUNCTION(BlueprintImplementableEvent, Category="Aedir|Item")
	void OnUsed(AAedirCreature* User);

	// Server only.
	void AttachToCreatureHand(AAedirCreature* Creature, EAedirHand Hand, float GripShiftCm = 0.f);

	// Takes it into the hand from where it is, then lets the handle slide into the grip, as when it is drawn from the belt.
	void SettleIntoCreatureHand(AAedirCreature* Creature, EAedirHand Hand);

	// Server only. Hangs the item from a point on the waist bone, rotated as given, pivoting at PivotCm along its long axis.
	// It keeps swinging on that pivot with the movement of the body.
	void AttachToWaist(AAedirCreature* Creature, FName BoneName, const FVector& SlotOnBone, const FQuat& RotationOnBone, float PivotCm);

	virtual void Tick(float DeltaSeconds) override;

private:
	UFUNCTION()
	void HandleMeshHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit);

	// The grip being settled into, from the hold it was taken with.
	FTransform SettleFrom = FTransform::Identity;
	FTransform SettleTo = FTransform::Identity;
	float SettleAlpha = 1.f;

public:

	// Server only.
	void Detach(const FVector& ThrowVelocity);

	// Let go of at speed a moment ago, and so still in its flight.
	bool WasThrownFlying() const;

	// Server only. A big object in both hands hangs on neither of them: it follows the body and the hands stay on its surface.
	void AttachCarried(AAedirCreature* Creature);

	// Takes the item in a hand exactly where the hand touches it, for big objects with no handle.
	void AttachToHandInPlace(AAedirCreature* Creature, EAedirHand Hand);

	// True for a short while after this creature let go of the item, so a dropped item does not count as hitting it.
	bool WasJustReleasedBy(const AActor* Creature) const;

	// A weapon of steel (not a wooden club, staff, cudgel or stick).
	bool IsSteelWeapon() const;

	// How long since a hand last let go of it (a very long time if none ever held it).
	double GetSecondsSinceReleased() const;

	// Loose steel losing more than DropSoundLeastSpeedCm at once as it comes down rings, loudest from DropSoundFullSpeedCm,
	// at most once every DropSoundEverySeconds.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Item", meta=(ClampMin="0", Units="cm/s"))
	float DropSoundLeastSpeedCm = 80.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Item", meta=(ClampMin="1", Units="cm/s"))
	float DropSoundFullSpeedCm = 600.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Item", meta=(ClampMin="0", Units="s"))
	float DropSoundEverySeconds = 0.15f;

	// Within this long of touching a body it makes no ring: lying on one, or slid along one, is flesh and cloth, not ground.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Item", meta=(ClampMin="0", Units="s"))
	float DropSoundBodyQuietSeconds = 0.3f;

	// Let fall, it is listened to this long for the knocks of coming down.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Item", meta=(ClampMin="0", Units="s"))
	float DropSoundWatchSeconds = 4.f;

	// Loose and landing, thrown or let fall, it knocks dust off what it strikes by the energy it loses there: none below the
	// first number (J), the most from the second.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Item|Fx")
	FVector2D LandingDustJoulesMinMax = FVector2D(4.f, 60.f);
private:
	void WatchDropSound();
	// Losing LostSpeed (cm/s) at once against Hit, it puffs dust there by its weight.
	void KnockLandingDust(const FHitResult& Hit, float LostSpeed, const TCHAR* What);
	double LastDropSoundTime = -1.0;
	double LastBodyTouchTime = -1.0;
	double DropWatchUntil = 0.0;
	FVector DropWatchVelocity = FVector::ZeroVector;
	FVector StepStartVelocity = FVector::ZeroVector;
	FVector EarlierStepVelocity = FVector::ZeroVector;
	FTimerHandle DropWatchTimer;
public:

	// Server only. Hides the item and keeps it with the creature without any bone attachment.
	void AttachToBackpack(AAedirCreature* Creature);

	// Server only. Attaches the item to ArmorAttachBone and marks it worn.
	void AttachToWornBone(AAedirCreature* Creature);

	// Client-local visual only.
	void SetHighlighted(bool bNewHighlighted);

	// How far the sides of a big object lie from its middle.
	float GetHoldRadiusCm() const;

	FVector GetBoundsCenterWorld() const;

	UFUNCTION(BlueprintPure, Category="Aedir|Item")
	bool IsHeld() const;

	UFUNCTION(BlueprintPure, Category="Aedir|Item")
	bool IsUsable() const;

	UFUNCTION(BlueprintPure, Category="Aedir|Item")
	float GetDamage() const;

	UFUNCTION(BlueprintPure, Category="Aedir|Item")
	float GetWeaponLength() const;

	// A weapon on a haft (an axe, a mace, a pole): its body a thin round box, its weight in a head.
	bool IsHafted() const;

	// The cross of a blade: the box of it in the item's own frame (cm, no scale), measured from the shape it collides as near
	// the grip. Its half size is zero for a blade with none.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Aedir|Item|Guard")
	FVector GuardCenterCm = FVector::ZeroVector;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Aedir|Item|Guard")
	FVector GuardHalfSizeCm = FVector::ZeroVector;
	// A piece of a blade's shape within this of its grip and this many times as wide as the blade is taken as its cross.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Item|Guard", meta=(ClampMin="0"))
	float GuardNearGripCm = 22.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Item|Guard", meta=(ClampMin="1"))
	float GuardLeastWidthShare = 1.5f;
	bool HasGuard() const { return GuardHalfSizeCm.Y > 0.f; }
	// The cross in the world: its middle, the blade's way out of it, and the way across it; false for a blade without one.
	bool GetGuardWorld(FVector& Center, FVector& Along, FVector& Across, FVector& HalfSize) const;
	// Takes the cross from boxes of the shape it collides as, in its own frame and in cm.
	void MeasureGuard(const TArray<FBox>& Pieces);

	// Which way the flat of a blade or an axe head faces, in the world; zero for a round haft that has no flat.
	FVector GetFlatNormalWorld() const;
	// The same in the item's own frame.
	FVector GetFlatAxisLocal() const;

	UFUNCTION(BlueprintPure, Category="Aedir|Item")
	EAedirDamageType GetDamageType() const;

	static bool IsPickable(const AAedirItemActor* Item);

	// Marks the items laid out by the start of a test level: the people there do not go for them on their own.
	static const FName ArmouryTag;

	// How the held item is turned in the hand: as it is made, an axe or a hammer turned over on its haft to strike with its
	// back, a blade reversed so it comes out by the little finger, or a sword held by its blade to strike with its hilt.
	enum class EGripTurn : uint8 { Normal, Back, Reversed, Murder };
	EGripTurn GetGripTurn() const { return GripTurn; }

	// The hand holds it so that what it strikes with comes out by the little finger, not the thumb: the arm points the hand
	// the other way round for it.
	bool IsAimedReversed() const { return GripTurn == EGripTurn::Reversed || GripTurn == EGripTurn::Murder; }

	// Turns the weapon held in this creature's hand to its next way of holding: a hafted one over on its haft, a blade
	// reversed, or held by the blade while half-swording. Returns the new way.
	EGripTurn TurnInHand(AAedirCreature* Creature, bool bHalfSword);
private:
	UFUNCTION()
	void OnRep_Holder();

	UFUNCTION()
	void OnRep_Stains();

	UFUNCTION()
	void OnRep_Stowed();

	UFUNCTION()
	void OnRep_Worn()
	{
		if (bWorn)
		{
			ApplyWornLook();
		}
		else
		{
			ClearWornLook();
		}
	}

	void ApplyStowed(bool bNewStowed);

	void AttachToBone(AAedirCreature* Creature, FName BoneName, const FTransform& HoldOffset);
	void SetFreePhysics(bool bFree);

	// Solid in the hand of a creature, pushing what it meets, but not against the body that holds it.
	void ApplyHeldCollision(const AAedirCreature* Creature);
	bool bHeldCollision = false;
	void WeldToHand();
	void UnweldFromHand();
	// Just before the physics steps: when the hand's body (or the item's own, for its resting box) has been resized since the
	// item was made part of it, the welded shapes have come out carrying a scale; they are then welded anew.
	void MendWelds();
	FDelegateHandle MendWeldsHandle;
	FVector HandScaleSeen = FVector::ZeroVector;
	FVector RestScaleSeen = FVector::ZeroVector;
	TEnumAsByte<ECollisionResponse> FreePawnResponse = ECR_Block;

	bool bPassesOwnBody = false;
	bool bLodged = false;
	bool bInFixed = false;
	TEnumAsByte<ECollisionResponse> FixedStaticResponse = ECR_Block;
	TEnumAsByte<ECollisionResponse> FixedDynamicResponse = ECR_Block;
	void ApplyItemMass();
	FTransform ComputeHoldTransform(const FTransform& HoldOffset) const;
	FTransform ComputeHandGrip(const AAedirCreature* Creature, EAedirHand Hand) const;
	mutable bool bFlatAxisKnown = false;
	mutable bool bHasFlat = false;
	mutable FVector FlatAxisLocal = FVector::ZeroVector;

	EGripTurn GripTurn = EGripTurn::Normal;
	float MadeGripLocalCm = 0.f;
	float MadeWeaponLength = 0.f;
	void ResetGripTurn();
	// Turns what the item looks like half a turn about its length; the item itself, as the hand holds it, stays as it is.
	void TurnLookOnHaft();

	// Hanging from the belt.
	FVector HangSlot = FVector::ZeroVector;
	FQuat HangRotation = FQuat::Identity;
	float HangPivotCm = 0.f;
	FVector HangSwing = FVector::ZeroVector;
	FVector HangSwingSpeed = FVector::ZeroVector;
	FVector HangPreviousBone = FVector::ZeroVector;
	FVector HangPreviousVelocity = FVector::ZeroVector;
	float HangContactHold = 0.f;
	bool bHangTracking = false;
	void UpdateHangContact(const FTransform& BoneWorld, float DeltaSeconds);

	TWeakObjectPtr<const AActor> LastHolder;
	double LastReleaseTime = -1000.0;
	float LastReleaseSpeed = 0.f;
	FVector GetStaticBoundsCenter() const;

private:
	// The scabbard left on the belt while its blade is out of it.
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> BeltSheath;

	void LeaveSheathOnBelt();
	void TakeSheathBack();
};
