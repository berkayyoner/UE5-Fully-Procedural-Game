#pragma once

#include "CoreMinimal.h"
#include "Engine/NetSerialization.h"
#include "AedirWoundTypes.generated.h"

UENUM(BlueprintType)
enum class EAedirWoundType : uint8
{
	Bruise,
	Cut,
	Puncture,
	// Skin burst open by blunt blows landing on one place again and again: a torn, roughly round split over a bruise.
	Split
};

// How far blunt blows landing on one place again and again have crushed it.
UENUM(BlueprintType)
enum class EAedirCrush : uint8
{
	None,
	DeepBruise,
	FleshCrushed,
	BoneCrushed
};

// One procedural wound on a creature. Replicated, so keep it compact.
USTRUCT()
struct AEDIR_API FAedirWound
{
	GENERATED_BODY()

	UPROPERTY()
	uint8 Id = 0;

	UPROPERTY()
	FName Bone = NAME_None;

	// Bone-local position of the wound on the skin.
	UPROPERTY()
	FVector_NetQuantize Offset = FVector::ZeroVector;

	// Bone-local outward surface normal at the wound.
	UPROPERTY()
	FVector_NetQuantizeNormal Normal = FVector::UpVector;

	// Bone-local way a cut runs along the skin.
	UPROPERTY()
	FVector_NetQuantizeNormal Along = FVector::ForwardVector;

	UPROPERTY()
	EAedirWoundType Type = EAedirWoundType::Bruise;

	UPROPERTY()
	uint8 Severity255 = 0;

	// Server world time in seconds when the wound was opened or last reopened.
	UPROPERTY()
	float StartServerTime = 0.f;

	// How much of the blood round it has been washed off, 0 to 255; fresh blood from it brings it back.
	UPROPERTY()
	uint8 Washed255 = 0;

	// Cut through the muscle as well: the bone lies bare in it.
	UPROPERTY()
	bool bToBone = false;

	// How far a cut goes from the skin in towards the bone, 0 to 255: 0 the skin alone, more into the muscle under it, 255
	// through the muscle to the bone.
	UPROPERTY()
	uint8 Deep255 = 0;

	// A bruise's radius on the skin in millimetres: as wide as what struck touched it.
	UPROPERTY()
	uint8 BruiseMm = 0;

	// Server world time the bone was laid bare, kept by the server alone.
	double BaredTime = 0.0;

	float GetSeverity() const
	{
		return static_cast<float>(Severity255) / 255.f;
	}

	float GetDeepShare() const
	{
		return static_cast<float>(Deep255) / 255.f;
	}
};

// Blood soaked into a piece of clothing, kept on the item wherever it goes: where it is in the bind pose of the body that
// wears it (the clothes are skinned to that pose), how far it spread, how much of it there is (0 to 1) and when blood last
// came into it, from which it dries.
USTRUCT()
struct AEDIR_API FAedirBloodStain
{
	GENERATED_BODY()

	UPROPERTY()
	FVector_NetQuantize10 Where = FVector::ZeroVector;

	UPROPERTY()
	float Radius = 0.f;

	UPROPERTY()
	float Amount = 0.f;

	// World time blood last came into it; saved as seconds before the save.
	UPROPERTY()
	float ShedTime = 0.f;

	// How far down the cloth it has crept (cm).
	UPROPERTY()
	float RunCm = 0.f;

	// The wound it came from, while worn by the one bleeding, so the same wound soaks the same stain.
	UPROPERTY()
	uint8 WoundId = 0;

	UPROPERTY()
	uint8 Seed = 0;
};
