#pragma once

#include "CoreMinimal.h"

class AActor;
class USceneComponent;
class USkeletalMeshComponent;
struct FAedirCutSectionLook;

// Where the body's own skin is hidden after a limb came off, in the body's rest pose (cm): along Axis from Joint, from
// Behind before it to Beyond past it, within Radius of the line. Hiding the limb's bones draws the skin they move in to a point
// far off; the stump's own skin is drawn there instead.
struct FAedirSeverZone
{
	FVector Joint = FVector::ZeroVector;
	FVector Axis = FVector::ZeroVector;
	float Behind = 0.f;
	float Beyond = 0.f;
	float Radius = 0.f;
};

// Cuts a limb off a skinned body: the piece is rebuilt from the vertices of the moment, cut along the plane of the blow with a real cap, and falls on its own.
namespace AedirSever
{
	// The joint a blow on this bone would part, or none for what cannot come off.
	AEDIR_API FName FindSeverBone(FName HitBone);
	// How much energy a cut takes at that joint.
	AEDIR_API float GetSeverJoules(FName SeverBone);
	// The bone in it stands BoneProudCm out of the flesh at both ends of the cut. Zone, when given, is told where the body's
	// own skin is to be hidden. SectionLook: how both cut faces are made, or the plain one.
	AEDIR_API AActor* CutLimb(USkeletalMeshComponent* Body, FName SeverBone, const FVector& PlanePoint, const FVector& PlaneNormal, const FVector& Push, float BoneProudCm = 0.25f, FAedirSeverZone* Zone = nullptr, const FAedirCutSectionLook* SectionLook = nullptr);
	// Whether this is part of what was left on the body where that limb came off.
	AEDIR_API bool IsStumpOf(const USceneComponent* Part, FName SeverBone);
	// The limb cut off at that joint is whole on the body again: shown on it and on what it wears, its stump gone.
	AEDIR_API void RestoreLimb(USkeletalMeshComponent* Body, FName SeverBone);
}
