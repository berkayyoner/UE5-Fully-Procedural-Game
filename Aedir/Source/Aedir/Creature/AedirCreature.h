#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "AedirCreatureTypes.h"
#include "AedirCreature.generated.h"

class UAedirBalanceComponent;
class UAedirCombatComponent;
class UAedirFootstepComponent;
class UAedirGaitComponent;
class UAedirGestureComponent;
class UAedirInteractionComponent;
class UAedirClothSoilComponent;
class UAedirClothCutComponent;
class UAedirStatsComponent;
class UAedirWoundComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FAedirGroupIdChanged, FName, NewGroupId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FAedirRaceChanged, FName, NewRaceId);

UCLASS(Blueprintable)
class AEDIR_API AAedirCreature : public ACharacter
{
	GENERATED_BODY()

public:
	AAedirCreature(const FObjectInitializer& ObjectInitializer);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Aedir|Creature")
	TObjectPtr<UAedirStatsComponent> Stats;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Aedir|Creature")
	TObjectPtr<UAedirBalanceComponent> Balance;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Aedir|Creature")
	TObjectPtr<UAedirGaitComponent> Gait;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Aedir|Creature")
	TObjectPtr<UAedirInteractionComponent> Interaction;

	// The wet and the dirt of what it wears.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Aedir|Creature")
	TObjectPtr<UAedirClothSoilComponent> ClothSoil;

	// The cuts blades leave in what it wears.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Aedir|Creature")
	TObjectPtr<UAedirClothCutComponent> ClothCut;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Aedir|Creature")
	TObjectPtr<UAedirCombatComponent> Combat;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Aedir|Creature")
	TObjectPtr<UAedirFootstepComponent> Footsteps;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Aedir|Creature")
	TObjectPtr<UAedirWoundComponent> Wounds;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Aedir|Creature")
	TObjectPtr<UAedirGestureComponent> Gesture;

	// The face of the MetaHuman body, following the body's bones.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Aedir|Body")
	TObjectPtr<USkeletalMeshComponent> Face;

	// The animation that works the face's rig.
	UPROPERTY(Transient)
	TSubclassOf<UAnimInstance> FaceAnim;

	// The face (and the head it carries) takes the body's bones after physics has moved them, so the head rides on the
	// struck, bent or falling body; off, it takes them before, as the animation has them.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	bool bFaceAfterPhysics = true;

	// Undyed linen braies to the knee, worn under everything (the body's own underwear is a modern cut): put away while
	// something worn covers the thighs, as trousers do.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Aedir|Body")
	TObjectPtr<USkeletalMeshComponent> Braies;

	// Whether the braies are seen by the ray traced bounced light: seen, the body seen through a cut in them is black
	// rather than in shade (as for worn garments, AAedirCatalogItem::bWornClothInRayTracing).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Braies")
	bool bBraiesInRayTracing = false;

	// The braies' worn undyed linen (M_AedirLinen): its faded off-white, the weave's size (cm of cloth one scanned tile
	// covers) and how strongly its light and dark show, how pale it is worn at the seat and the hems, how stained, how
	// much fuzz catches the light, and how far the hems' loose threads hang (share of the frayed strip).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Braies")
	FLinearColor BraiesTint = FLinearColor(0.58f, 0.53f, 0.415f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Braies", meta=(ClampMin="1"))
	float BraiesWeaveCm = 9.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Braies", meta=(ClampMin="0"))
	float BraiesWeaveContrast = 0.55f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Braies", meta=(ClampMin="0"))
	float BraiesWear = 0.8f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Braies", meta=(ClampMin="0"))
	float BraiesStain = 0.9f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Braies", meta=(ClampMin="0", ClampMax="1"))
	float BraiesFuzz = 0.55f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Braies", meta=(ClampMin="0", ClampMax="1"))
	float BraiesFray = 0.8f;
	// How much nearer the eye the linen below the band is drawn than it lies (cm), so the thigh swung high into the groin,
	// a few millimetres through the cloth there, stays hidden under it; the outline is the same.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Braies", meta=(ClampMin="0", ClampMax="3"))
	float BraiesNearerCm = 1.f;
	// Up to what height of the body as made (cm) the linen is drawn nearer: under the band bare, under the crotch with a
	// shirt hanging over the seat.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Braies")
	float BraiesNearerTopCm = 103.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Braies")
	float BraiesNearerUnderShirtTopCm = 82.f;

	// The braies, for the clothes' cloth turned on or off with the rest.
	USkeletalMeshComponent* GetBraies() const { return Braies; }

	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing=OnRep_GroupId, Category="Aedir|Groups")
	FName GroupId;

	UPROPERTY(BlueprintAssignable, Category="Aedir|Groups")
	FAedirGroupIdChanged OnGroupIdChanged;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, ReplicatedUsing=OnRep_RaceId, Category="Aedir|Creature")
	FName RaceId;

	UPROPERTY(BlueprintAssignable, Category="Aedir|Creature")
	FAedirRaceChanged OnRaceChanged;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Replicated, Category="Aedir|Creature")
	float CarriedWeight = 0.f;

	virtual void BeginPlay() override;
	// Every body is the plain MetaHuman man, also where a blueprint made before him still carries the mannequin.
	void UseManBody();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	uint8 BodyMaskBit = 0;

	// Shows the braies, or puts them away under what is worn over them.
	void UpdateBraies();
	FTimerHandle BraiesTimer;
	// Dresses the braies in the linen, its amounts from the tunables above.
	void ApplyBraiesLook();
	// With aedir.CordLog on: how far the bow's cord hangs and swings off where it is skinned, a line every tenth of a second.
	void LogBraiesCord();
	FTimerHandle BraiesCordTimer;
	// For the cord log: each simulated point's way back to the knot over the cord as made (the next point on it) and that
	// way's length as made, to tell how far the cord has stretched.
	TArray<int32> BraiesCordWay;
	TArray<float> BraiesCordMade;

	// The collision mask the body and what it holds share, so its own weapon and fists pass through it.
	uint8 GetBodyMaskBit() const { return BodyMaskBit; }

	// What makes this body look like nobody else: its own height and build around what its strength gives, and its skin.
	float GetAppearanceBulk() const { return AppearanceBulk; }
	float AppearanceHeight = 1.f;
	float AppearanceBulk = 1.f;
	FLinearColor SkinTint = FLinearColor::White;
	void ApplyAppearance();
	// The collision mask of what the hands hold.
	uint8 GetHeldMaskBit() const;
	bool bArmsPassEachOther = false;
	void ApplyBodyMask();
	// While a hand is pressed to a wound, both arms and what they hold pass each other: the weapon arm brought across the
	// body goes by the holding hand instead of driving it off the wound and round behind the back.
	void SetArmsPassEachOther(bool bPass);

	UFUNCTION(Server, Reliable, BlueprintCallable, Category="Aedir|Groups")
	void SetGroupId(FName NewGroupId);

	// Server only. Applies the race's stats through the stats component and stores the race id.
	UFUNCTION(Server, Reliable, BlueprintCallable, Category="Aedir|Creature")
	void SetRace(FName NewRaceId);

	UFUNCTION(BlueprintPure, Category="Aedir|Creature")
	FText GetRaceDisplayName() const;

	UFUNCTION(BlueprintPure, Category="Aedir|Creature")
	EAedirRelation GetRelationTo(const AAedirCreature* Other) const;

	UFUNCTION(BlueprintPure, Category="Aedir|Creature")
	bool IsEnemyOf(const AAedirCreature* Other) const;
	// One of the same side: a blow from a friend pushes but does not hurt, and starts no fight.
	bool IsFriendOf(const AAedirCreature* Other) const;

	UFUNCTION(BlueprintCallable, Category="Aedir|Creature")
	float ReceiveCreatureDamage(float Amount, EAedirHarm Harm = EAedirHarm::Blow);

	UFUNCTION(BlueprintPure, Category="Aedir|Creature")
	float GetCarriedWeight() const;

	UFUNCTION(BlueprintCallable, Category="Aedir|Creature")
	void SetCarriedWeight(float NewCarriedWeight);

	UFUNCTION(BlueprintPure, Category="Aedir|Creature")
	float GetCarryCapacity() const;

	UFUNCTION(BlueprintCallable, Category="Aedir|Movement")
	void MoveLocal(FVector2D Input);

	// For creatures nobody plays: walks towards a place, around walls and drops, turning the body.
	void WalkTowards(const FVector& Goal, float DeltaSeconds, float TurnDegreesPerSecond);
	void TurnBodyTo(float Yaw, float DeltaSeconds, float TurnDegreesPerSecond);

	// True while it is working its way round something on a way it found for itself.
	bool IsFollowingWay() const { return !WayPoints.IsEmpty() || WaySearch.IsValid(); }

private:
	// Stuck on the way somewhere: goes off to one side for a moment.
	FVector WalkCheckLocation = FVector::ZeroVector;
	float WalkCheckTimer = 0.f;
	float WalkDetourSeconds = 0.f;
	float WalkDetourYaw = 0.f;

	// Where the straight line does not go, the next place on a way round.
	FVector SteerAlongWay(const FVector& Goal, float DeltaSeconds);
	TSharedPtr<class FAedirWayFinder> WaySearch;
	TArray<FVector> WayPoints;
	FVector WayGoal = FVector::ZeroVector;
	float WayCheckTimer = 0.f;

public:
	// How wide the capsule that carries the body about is (cm): as deep as a man's chest, so two fighters can stand within a
	// fist's reach of each other's head.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	float CapsuleRadiusCm = 19.f;

	// The body and the face are always drawn at their first detail step, with every bone, so what is worn over them follows
	// them at any distance and any character detail setting.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Body")
	bool bFullBodyDetail = true;

	UFUNCTION(BlueprintCallable, Category="Aedir|Movement")
	void SetWantsToRun(bool bWantsToRun);

	UFUNCTION(BlueprintCallable, Category="Aedir|Movement")
	void SetWantsToCrouch(bool bWantsToCrouch);

	UFUNCTION(BlueprintCallable, Category="Aedir|Movement")
	void StartJump();

	UFUNCTION(BlueprintCallable, Category="Aedir|Movement")
	void StopJump();

	UFUNCTION(BlueprintCallable, Category="Aedir|Movement")
	void SetWantsFightStance(bool bWantsFightStance);

	UFUNCTION(BlueprintPure, Category="Aedir|Movement")
	bool IsRunning() const;

	UFUNCTION(BlueprintPure, Category="Aedir|Movement")
	bool IsInFightStance() const;

	UFUNCTION()
	void ApplySizeScale(float NewSizeScale);

	// The body's shape from its strength: the body mesh is built thin (strength at its least) and carries a morph target
	// to the strong body; its weight is the strength share, moved by this body's own build (AppearanceBulk, 0.92 to 1.08)
	// times AppearanceBulkMorphShare. The face and everything worn over the body take the same weight where their meshes
	// carry the morph too (call again when a piece is put on). Without the morph on the body mesh the bones are thickened
	// instead (UAedirStatsComponent::GetBulkScale).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Creature|Body")
	FName StrengthMorphName = TEXT("Strength");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Creature|Body", meta=(ClampMin="0"))
	float AppearanceBulkMorphShare = 2.5f;

	void ApplyStrengthShape();

private:
	UFUNCTION()
	void OnRep_GroupId();

	UFUNCTION()
	void OnRep_RaceId();
};
