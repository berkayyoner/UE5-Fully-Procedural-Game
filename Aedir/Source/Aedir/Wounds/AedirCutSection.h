#pragma once

#include "CoreMinimal.h"
#include "AedirCutSection.generated.h"

class USkeletalMeshComponent;

// How the cut end of a limb looks, on the body and on the piece: the skin and the fat under it as a thin ring round the
// edge, and inside it each of the body's muscles cut across, standing or drawn back on its own, with the bone among them.
USTRUCT(BlueprintType)
struct FAedirCutSectionLook
{
	GENERATED_BODY()

	// How wide the ring of skin and fat is (cm), thinner and thicker round the edge, and how much the fat in it sinks and swells.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(Units="cm"))
	FVector2D RimCmMinMax = FVector2D(0.3f, 0.65f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="0", Units="cm"))
	float FatUnevenCm = 0.1f;

	// How far out of the cut each muscle ends (cm; below 0 drawn back into the limb), by chance for each.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(Units="cm"))
	FVector2D MuscleOutCmMinMax = FVector2D(-0.35f, 0.12f);

	// A cut muscle swells this much in its middle, and its face is this uneven by its bundles of fibres (each BundleCm wide).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="0", Units="cm"))
	float MuscleSwellCm = 0.18f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="0", Units="cm"))
	float MuscleUnevenCm = 0.12f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="0.05", Units="cm"))
	float BundleCm = 0.5f;

	// Between two muscles, and round the bone, the face sinks this deep over this width (cm), with this much of the pale
	// sheath that parts them showing there (0 none, 1 as pale as fat).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="0", Units="cm"))
	float SeamDeepCm = 0.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="0.02", Units="cm"))
	float SeamWideCm = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="0", ClampMax="1"))
	float SeamPaleShare = 0.3f;

	// The deepest and the furthest out any of the face lies (cm).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(Units="cm"))
	FVector2D FaceCmMinMax = FVector2D(-0.6f, 0.3f);

	// This share of the fat at the most is soaked with blood, in patches this wide (cm).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="0", ClampMax="1"))
	float FatBloodShare = 0.75f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="0.05", Units="cm"))
	float FatBloodCm = 1.1f;

	// A bone's cut end: the marrow fills this share of its width, sunk this deep under the hard rim (cm). An end smaller than
	// BoneMarrowLeastCm2 is hard all over.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="0", ClampMax="0.95"))
	float BoneMarrowShare = 0.66f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="0", Units="cm"))
	float BoneMarrowDeepCm = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="0"))
	float BoneMarrowLeastCm2 = 0.5f;

	// A bone that ends short of the cut, or meets it with only the tip of its rounded end, is moved out along the limb by up to
	// this much (cm), until its cut end is this share as wide as the widest it could show.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="0", Units="cm"))
	float BoneSlideMostCm = 4.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="0", ClampMax="1"))
	float BoneLeastShare = 0.6f;

	// In the neck, in front of the bone, the windpipe, the gullet behind it and an artery on either side are cut through too:
	// how wide each is, wall and all, and its wall (cm); how far the windpipe lies under the skin of the throat, how far out
	// to the sides the arteries lie, and how deep one sees into them.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers")
	FVector2D WindpipeAcrossWallCm = FVector2D(2.1f, 0.22f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers")
	FVector2D GulletAcrossWallCm = FVector2D(1.3f, 0.4f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers")
	FVector2D NeckArteryAcrossWallCm = FVector2D(0.8f, 0.13f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="0", Units="cm"))
	float WindpipeUnderSkinCm = 1.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="0", Units="cm"))
	float NeckArteryAsideCm = 2.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="0.1", Units="cm"))
	float TubeDeepCm = 2.5f;

	// How unlike in shade two muscles beside each other are (0 all alike).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="0", ClampMax="1"))
	float MuscleShadeApart = 0.8f;

	// How many times over the notches in the skin's cut edge at the shoulder, the hip and the neck are evened out.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="0"))
	int32 EdgeSmoothTimes = 10;

	// How fine the face is made: points this far apart (cm) at the least and the most, by how large the cut is, so it has
	// about MostPoints of them.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers")
	FVector2D PointsApartCmMinMax = FVector2D(0.14f, 0.45f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Wounds|Layers", meta=(ClampMin="100"))
	int32 MostPoints = 2200;
};

// Where one muscle's surface crosses the plane of the cut: a line from one point to the next, and which muscle's it is.
struct FAedirMuscleLine
{
	FVector A = FVector::ZeroVector;
	FVector B = FVector::ZeroVector;
	int32 Muscle = 0;
};

// A pipe the cut goes through, square to it: where, how wide it is, and its hollow.
struct FAedirCutTube
{
	FVector At = FVector::ZeroVector;
	double Outer = 0.0;
	double Inner = 0.0;
};

// The cut face of a limb made as a real surface.
struct FAedirCutFace
{
	TArray<FVector> Vertices;
	TArray<FVector> Normals;
	TArray<FVector2D> UV;
	// Red: 1 at the skin's cut edge, over the fat, to 0 on the muscle. Green: the shade of the muscle there.
	TArray<FColor> Colors;
	TArray<int32> Triangles;
	// How far each point lies from the skin's cut edge (cm).
	TArray<float> FromEdge;
	int32 Muscles = 0;
};

namespace AedirCutSection
{
	// Where the body's muscle model, as the body stands now, crosses the plane, in Frame (the body's size in the points).
	TArray<FAedirMuscleLine> FindMuscles(const USkeletalMeshComponent* Body, FName SeverBone, const FTransform& Frame, const FVector& BodySize, const FVector& Origin, const FVector& Normal);

	// Lines joined end to end into outlines; one left open is closed from its last point to its first.
	TArray<TArray<FVector>> JoinLines(const TArray<TPair<FVector, FVector>>& Lines);
	// The size of an outline lying on a plane that faces Normal.
	double GetLoopArea(const TArray<FVector>& Loop, const FVector& Normal);
	// Triangles filling an outline on a plane, three points each, seen from the side Normal points to.
	TArray<FVector> FillLoop(const TArray<FVector>& Loop, const FVector& Normal);
	// The outline round triangles that lie on a plane, three points each.
	TArray<TArray<FVector>> FindOutline(const TArray<FVector>& Triangles);

	// The face over Shape (triangles lying on the plane through Origin, three points each), looking the way of Out: the muscles
	// by where their surfaces cross the plane, sunk round Bone (triangles on the plane too). SkirtCm over 0 lets its edge go
	// back that far under the skin round it. Open where Tubes go in.
	FAedirCutFace Make(const TArray<FVector>& Shape, const TArray<FVector>& Bone, const TArray<FAedirMuscleLine>& Muscles, const FVector& Origin, const FVector& Out, const FAedirCutSectionLook& Look, int32 Seed, float SkirtCm, const TArray<FAedirCutTube>& Tubes = TArray<FAedirCutTube>());
}
