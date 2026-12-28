#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "AedirDoor.generated.h"

class UBoxComponent;
class UPhysicsConstraintComponent;
class UStaticMesh;
class UStaticMeshComponent;

// A door on its hinge. The leaf is a real body held to its post by a hinge that lets it swing only between shut and open.
// The player's hand takes the handle and pushes or pulls it round (see UAedirInteractionComponent); let go of, it stays where
// it is. The people of the village swing it with Open, Close and Toggle, by a spring that lets go of it once it is there.
// Let go of nearly shut it slides to and falls on its latch. The latch gives to a body pushing from the side the door opens away
// from; from the other side it takes the handle. Whoever walks into the leaf pushes it round, a crash throws it open, and it stops
// for anybody in its way. Only a locked door holds.
UCLASS()
class AEDIR_API AAedirDoor : public AActor
{
	GENERATED_BODY()

public:
	AAedirDoor();

	// Set before the door is finished spawning. The actor stands at the foot of the hinge; the shut leaf runs along its X from
	// there, WidthCm long and HeightCm high, and swings open towards its +Y when OpenSign is 1 (towards -Y when -1). It is
	// made up of planks and ledges to that size.
	void Configure(float InWidthCm, float InHeightCm, float InThicknessCm, float InOpenSign);

	// The planks of a leaf: upright boards side by side with three ledges across the side that Inward (+1 or -1 along Y) faces,
	// handed over one by one with their places about the leaf's middle, X along its width and Z up.
	static void ForEachPlank(float InWidthCm, float InHeightCm, float InThicknessCm, float Inward, int32 Seed, TFunctionRef<void(UStaticMesh*, const FTransform&)> Add);
	// The two iron handles of a leaf, one on each face, about the leaf's middle as above.
	static void ForEachPull(float InWidthCm, float InHeightCm, float InThicknessCm, TFunctionRef<void(UStaticMesh*, const FTransform&)> Add);
	static UMaterialInterface* PullMaterial(UObject* Outer);

	// The maps the village's sawn timber wears.
	static const TCHAR* const TimberFolder;
	static UMaterialInterface* PlankMaterial(UObject* Outer);

	UFUNCTION(BlueprintCallable, Category="Aedir|Door")
	void Open();

	UFUNCTION(BlueprintCallable, Category="Aedir|Door")
	void Close();

	UFUNCTION(BlueprintCallable, Category="Aedir|Door")
	void Toggle();

	// Whether it has been told to stand open (it may still be swinging there).
	UFUNCTION(BlueprintPure, Category="Aedir|Door")
	bool IsOpen() const { return bOpen; }

	// How far it stands open now (degrees from shut).
	UFUNCTION(BlueprintPure, Category="Aedir|Door")
	float GetOpenDegrees() const;

	// Whether it has fallen shut on its latch: it holds against whoever walks into it until it is opened.
	UFUNCTION(BlueprintPure, Category="Aedir|Door")
	bool IsLatched() const { return bLatched; }

	// The middle of the leaf, where a hand takes it.
	FVector GetHandlePoint() const;

	// The leaf as a body, for a hand to be joined to.
	UPrimitiveComponent* GetLeaf() const;

	// Which face of the leaf this place is before: 1 the one that opens first, -1 the other; and how far out from the leaf's middle (cm).
	float GetFace(const FVector& World) const;
	float GetOutCm(const FVector& World, float Face) const;

	// Where the wrist of a hand on the handle of this face is, in the leaf's own frame and in the world.
	FVector GetGripLocal(float Face) const;
	FVector GetGripWorld(float Face) const;
	UStaticMeshComponent* GetPull(float Face) const { return Pulls[Face < 0.f ? 0 : 1]; }

	// The way this place on the leaf goes as the door opens: level, one long.
	FVector GetOpeningWay(const FVector& World) const;

	// A hand on the handle: it lifts the latch, and nothing but hands moves the door until the last one lets go.
	void TakeHandle();
	void LetGoOfHandle();
	bool IsHandOn() const { return HandsOn > 0; }
	// Before a dev command sets somebody down elsewhere: their limbs are dragged there in one frame, and would fling a door on the way.
	static void LetBodiesPass(const UWorld* World, float Seconds);

	// Whether the player's hand takes doors by the handle and bodies push them (aedir.DoorByHand); else one press swings them.
	static bool IsByHand();

	// Locked, a shut door gives to nothing.
	UFUNCTION(BlueprintCallable, Category="Aedir|Door")
	void SetLocked(bool bNowLocked) { bLocked = bNowLocked; }

	UFUNCTION(BlueprintPure, Category="Aedir|Door")
	bool IsLocked() const { return bLocked; }

	// This frame's pull of a hand: the speed it would have the handle go the opening way (cm/s, less than 0 to shut it), the most it
	// can put into that (N), and how long it takes to bring the door to it (s).
	void PullByHand(float SpeedCm, float ForceN, float FollowSeconds);

	// Level, square to the shut door, towards the side it swings open to: into the house.
	FVector GetInward() const { return Post->GetRightVector() * OpenSign; }

	// The door a person could swing now: near enough, and before them. Null when there is none.
	static AAedirDoor* FindUsable(const AActor* User);

	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	// Lets the leaf fall on its latch, or lifts the latch so that it swings freely.
	void SetLatched(bool bNowLatched);

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USceneComponent> Post;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UBoxComponent> Leaf;

	UPROPERTY(VisibleAnywhere)
	TArray<TObjectPtr<UStaticMeshComponent>> Planks;

	// The iron handles: the outer face's, then the inner one's (the face it opens towards).
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Pulls[2];

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UPhysicsConstraintComponent> Hinge;

	float WidthCm = 100.f;
	float HeightCm = 200.f;
	float ThicknessCm = 6.f;
	float OpenSign = 1.f;
	bool bOpen = false;
	bool bLatched = false;
	// Being swung by the spring to where it was told; else only hands, bodies and the hinge's own friction move it.
	bool bDriven = false;
	int32 HandsOn = 0;
	// Let go of nearly shut: it slides to, though it was still going the other way.
	bool bSlidingTo = false;
	// Bodies and people pass through the leaf for this long yet (LetBodiesPass).
	float PassLeft = 0.f;
	UPROPERTY(EditAnywhere, Category="Aedir|Door")
	bool bLocked = false;

	// What bodies on their feet push the leaf with at this moment: the turning they would have it take (rad/s, more than 0 to
	// open), how hard (Nm), and whether one of them crashes into it.
	struct FBodyPush
	{
		float Turning = 0.f;
		float Nm = 0.f;
		bool bCrash = false;
	};
	FBodyPush FindBodyPush(float DeltaSeconds) const;
	// Whether somebody on their feet stands where the leaf would be, turned on by this much (radians, more than 0 opening).
	const AActor* FindInWay(float Turn) const;
	// How the leaf turns to a weight about its hinge (kg cm2).
	float GetInertia() const;

	// Something lying, falling or thrown strikes the leaf: on its latch it does not move by itself.
	UFUNCTION()
	void HandleLeafHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComponent, FVector NormalImpulse, const FHitResult& Hit);
	float StruckTurning = 0.f;
	// People on their feet are moved round by the rules above, never struck by the loose leaf itself; what lies or falls still meets it.
	void SetMeets(bool bLimbs, bool bPeople);
	bool FindLimbsMeet() const;
	bool bMeetsLimbs = true;
	bool bMeetsPeople = true;
	float CrashLeft = 0.f;
	// The one press of aedir.DoorByHand 0: a spring to open or shut.
	void SwingBySpring(float DeltaSeconds);
	void LogSwing(float DeltaSeconds, float Spin);
	float StruckForceN = 0.f;
	float HandSpeedCm = 0.f;
	float HandForceN = 0.f;
	float HandFollowSeconds = 0.f;
	float LogLeft = 0.f;
	float LastLoggedDegrees = -1.f;

	static TArray<TWeakObjectPtr<AAedirDoor>> AllDoors;
};
