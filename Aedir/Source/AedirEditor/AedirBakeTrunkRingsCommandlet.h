#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "AedirBakeTrunkRingsCommandlet.generated.h"

UCLASS()
class UAedirBakeTrunkRingsCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UAedirBakeTrunkRingsCommandlet();

	// -Root= the folder of tree models (the meadow's spruces by default), -Step= cm between rings (25), -Top= cm of trunk
	// measured (400), -Ways= the ways round each ring is measured (16).
	virtual int32 Main(const FString& Params) override;

	/** Measures the trunk of every tree model under Root from its source mesh and writes the rings into
	 *  Source/Aedir/Graphics/AedirTrunkRingsBaked.inl, which the game reads in place of the models. Returns true when at
	 *  least one model was measured and the table was written. */
	static bool BakeTrunkRings(const FString& Root, float StepCm, float TopCm, int32 Ways);
};
