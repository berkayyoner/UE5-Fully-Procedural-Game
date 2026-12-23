#pragma once

#include "CoreMinimal.h"

class AActor;
class USkeletalMeshComponent;

// Cuts a limb off a skinned body: the piece is rebuilt from the vertices of the moment, cut along the plane of the blow with a real cap, and falls on its own.
namespace AedirSever
{
	// The joint a blow on this bone would part, or none for what cannot come off.
	AEDIR_API FName FindSeverBone(FName HitBone);
	// How much energy a cut takes at that joint.
	AEDIR_API float GetSeverJoules(FName SeverBone);
	// The bone in it stands BoneProudCm out of the flesh at both ends of the cut.
	AEDIR_API AActor* CutLimb(USkeletalMeshComponent* Body, FName SeverBone, const FVector& PlanePoint, const FVector& PlaneNormal, const FVector& Push, float BoneProudCm = 0.25f);
	// Whether this is part of what was left on the body where that limb came off.
	AEDIR_API bool IsStumpOf(const class USceneComponent* Part, FName SeverBone);
	// The limb cut off at that joint is whole on the body again: shown on it and on what it wears, its stump gone.
	AEDIR_API void RestoreLimb(USkeletalMeshComponent* Body, FName SeverBone);
}
