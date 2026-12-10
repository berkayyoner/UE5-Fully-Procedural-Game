#pragma once

#include "CoreMinimal.h"
#include "Components/StaticMeshComponent.h"
#include "AedirItemBodyComponent.generated.h"

class UBodySetup;

// An item's root body. It shows a plain shape, and collides either as that shape or, once one is given, as a body of many
// convex pieces taken from the item's own model, so the guard, the hook or the rim of a thing touch and catch as drawn.
UCLASS(ClassGroup=(Aedir), meta=(BlueprintSpawnableComponent))
class AEDIR_API UAedirItemBodyComponent : public UStaticMeshComponent
{
	GENERATED_BODY()

public:
	// The body it collides as from now on; null gives it back its plain shape. Given one, it is held at a scale of one in the
	// world from then on (the body is made in cm), its attached parts left where they are.
	void SetShapeBody(UBodySetup* Body);

	bool HasShapeBody() const { return ShapeBody != nullptr; }

	virtual UBodySetup* GetBodySetup() override;
	virtual FBoxSphereBounds CalcBounds(const FTransform& LocalToWorld) const override;

	// The box round what it collides as, in its own frame and in cm (its scale taken in).
	FBox GetLocalBox() const;

private:
	UPROPERTY(Transient)
	TObjectPtr<UBodySetup> ShapeBody;
};
