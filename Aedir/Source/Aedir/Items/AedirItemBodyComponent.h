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
	// The body it collides as from now on; null gives it back its plain shape.
	void SetShapeBody(UBodySetup* Body);

	bool HasShapeBody() const { return ShapeBody != nullptr; }

	virtual UBodySetup* GetBodySetup() override;

private:
	UPROPERTY(Transient)
	TObjectPtr<UBodySetup> ShapeBody;
};
