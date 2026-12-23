#pragma once

#include "CoreMinimal.h"
#include "Engine/NetSerialization.h"
#include "Wounds/AedirWoundTypes.h"
#include "AedirClothCut.generated.h"

// A slit or a hole a blade left in a piece of clothing, kept on it wherever it goes: where it is in the bind pose of the
// body that wore it (the clothes are skinned to that pose), the way it runs along the cloth, the way out of the body there,
// half its length and half how far it gapes (cm), and whether a point made it (a round hole, its half length the radius).
USTRUCT()
struct AEDIR_API FAedirClothCut
{
	GENERATED_BODY()

	UPROPERTY()
	FVector_NetQuantize10 Where = FVector::ZeroVector;

	UPROPERTY()
	FVector_NetQuantizeNormal Along = FVector::ForwardVector;

	UPROPERTY()
	FVector_NetQuantizeNormal Normal = FVector::UpVector;

	UPROPERTY()
	float HalfLengthCm = 0.f;

	UPROPERTY()
	float HalfWidthCm = 0.f;

	UPROPERTY()
	bool bStab = false;

	// The wound under it, while worn by the one wounded, so the same wound made longer lengthens the same slit.
	UPROPERTY()
	uint8 WoundId = 0;

	UPROPERTY()
	uint8 Seed = 0;
};

class UMaterialInterface;
class UMaterialInstanceDynamic;
class UTexture2D;

// The Marks texture the clothing materials read their blood and cuts from (cloth_marks.py).
namespace AedirClothMarks
{
	// As many stains and cuts as one garment's materials draw.
	constexpr int32 Slots = 64;
	constexpr int32 CutSlots = 32;

	// Whether a material is one of the clothing materials that draw them.
	AEDIR_API bool Draws(UMaterialInterface* Material);

	// The blood and the cuts written into Data (made on first use) and handed to the look. Stains dry over
	// DrySeconds from when blood last came into them and creep RunCm down the cloth at the most.
	AEDIR_API void Draw(TObjectPtr<UTexture2D>& Data, UMaterialInstanceDynamic* Look, const TArray<FAedirBloodStain>& Stains,
		const TArray<FAedirClothCut>& Cuts, float Now, float DrySeconds, float RunCm);
}
