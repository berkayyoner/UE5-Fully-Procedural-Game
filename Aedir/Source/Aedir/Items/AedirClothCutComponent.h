#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Items/AedirClothCut.h"
#include "AedirClothCutComponent.generated.h"

class UTexture2D;

// Clothes are cut where a blade cuts the body under them. Every new or lengthened cut or stab wound (read from the wound
// list) leaves a slit or a hole of the same length at the same place in each soft piece worn over it, and in the braies
// when they show there; the piece keeps it wherever it goes, and the clothing materials draw it open, its edges frayed,
// the wound and its blood seen through it (cloth_marks.py).
UCLASS(ClassGroup=(Aedir), meta=(BlueprintSpawnableComponent))
class AEDIR_API UAedirClothCutComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UAedirClothCutComponent();

	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// A slit is as long as the wound under it times this.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothCut", meta=(ClampMin=0.1))
	float CutLengthShare = 1.f;

	// How far a slit gapes: the cloth falls open wider than the skin, CutWidthShare times the wound's gape, and never less
	// than CutGapeOfLength of its own half length or CutHalfWidthMinCm.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothCut", meta=(ClampMin=0))
	float CutWidthShare = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothCut", meta=(ClampMin=0, ClampMax=0.5))
	float CutGapeOfLength = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothCut", meta=(ClampMin=0.05))
	float CutHalfWidthMinCm = 0.4f;

	// A point's hole is round, this many times as wide as the hole it leaves in the skin is long.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothCut", meta=(ClampMin=0.1))
	float StabHoleShare = 1.f;

	// A piece is cut only where its cloth lies over the wound: some of it no further than OverSideCm aside from the line
	// out of the body from the wound, no further out along it than OverReachCm (the cloth's own hang) and no deeper
	// into the body than OverBackCm (cloth drawn tight over flesh that gives).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothCut", meta=(ClampMin=0.5))
	float OverSideCm = 2.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothCut", meta=(ClampMin=0))
	float OverBackCm = 2.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothCut", meta=(ClampMin=1))
	float OverReachCm = 12.f;

	// The braies soak the blood of a cut through them in a stain this many times the slit's half length round it, as much
	// as the wound is bad times BraiesSoakShare.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothCut", meta=(ClampMin=0))
	float BraiesStainShare = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothCut", meta=(ClampMin=0, ClampMax=1))
	float BraiesSoakShare = 0.9f;

	// A limb cut off cuts through what is worn over the cut line: a ring of SeverRingCuts slits round the limb where the
	// cloth crosses the line (within SeverRingBandCm of it and SeverRingMostCm of the joint), each SeverRingOverlap times
	// its share of the way round so they meet, gaping SeverCutHalfWidthCm; the part beyond goes with the limb.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothCut", meta=(ClampMin=3, ClampMax=16))
	int32 SeverRingCuts = 8;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothCut", meta=(ClampMin=0.2))
	float SeverRingBandCm = 2.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothCut", meta=(ClampMin=1))
	float SeverRingMostCm = 14.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothCut", meta=(ClampMin=1))
	float SeverRingOverlap = 1.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothCut", meta=(ClampMin=0.05))
	float SeverCutHalfWidthCm = 1.2f;

	// The cuts and the blood of the braies, which stay on the body.
	UPROPERTY(ReplicatedUsing=OnRep_Braies)
	TArray<FAedirClothCut> BraiesCuts;

	UPROPERTY(ReplicatedUsing=OnRep_Braies)
	TArray<FAedirBloodStain> BraiesStains;

	// The braies' look is drawn again with them (after their material is made anew, too).
	void DrawBraies();

private:
	UFUNCTION()
	void HandleWounded(EAedirWoundType Type, FName Bone, float Severity);

	UFUNCTION()
	void HandleSevered(FName Bone, FVector PlanePoint, FVector PlaneNormal);

	// The ring of slits a cut line (in the bind pose) leaves in a piece's cloth; none where its cloth does not cross it.
	void RingCuts(const USkinnedMeshComponent* Cloth, const FVector& Where, const FVector& Out, TArray<FAedirClothCut>& Cuts) const;

	UFUNCTION()
	void OnRep_Braies();

	// The cut a wound leaves in what is over it, in the body's bind pose; false when it leaves none.
	bool MakeCut(const FAedirWound& Wound, FAedirClothCut& Cut) const;
	bool Covers(const TArray<FName>& Bones, FName Bone) const;
	// Whether the cloth of a worn piece lies over the cut's place (its model as made, in the body's bind pose).
	bool LiesOver(const USkinnedMeshComponent* Cloth, const FAedirClothCut& Cut) const;

	// Each wound's severity and opening time when its cut was last made, so only new or lengthened wounds cut.
	TMap<uint8, TPair<uint8, float>> Seen;

	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> BraiesMarks;
	FTimerHandle BraiesDryTimer;
};
