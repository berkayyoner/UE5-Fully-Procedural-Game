#pragma once

#include "CoreMinimal.h"
#include "ProceduralMeshComponent.h"
#include "AedirStumpSkin.generated.h"

// The body's own skin round a stump, copied when the limb came off (hiding the limb's bones draws the body's skin there out
// to a point far off). It moves as the body's skin under it would: each point with the body's bones that moved it, the
// limb's bones taken as fixed to the bone the limb hung from; so it stays on the body as the chest and shoulder move, with
// no crack between it and the skin round it.
UCLASS()
class AEDIR_API UAedirStumpSkinComponent : public UProceduralMeshComponent
{
	GENERATED_BODY()

public:
	UAedirStumpSkinComponent(const FObjectInitializer& ObjectInitializer);

	// One part of the copy as it stood at the cut, in the body's own frame (unscaled): the points, their normals and
	// tangents, and for each point up to four of the body's bones (their index) and how much each moves it.
	struct FPart
	{
		TArray<FVector> Points;
		TArray<FVector> Normals;
		TArray<FVector> Tangents;
		TArray<FIntVector4> Bones;
		TArray<FVector4f> Weights;
	};

	// Starts following Body: Parts are the mesh's sections in order, BonesAtCut the body's bones (its own frame) at the cut.
	void Follow(USkeletalMeshComponent* InBody, TArray<FPart>&& InParts, const TArray<FTransform>& InBonesAtCut);

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	TWeakObjectPtr<USkeletalMeshComponent> Body;
	TArray<FPart> Parts;
	TArray<FTransform> BonesAtCut;
	TArray<FVector> MovedPoints;
	TArray<FVector> MovedNormals;
	TArray<FProcMeshTangent> MovedTangents;
};
