#pragma once

#include "CoreMinimal.h"
#include "PhysicsControlComponent.h"
#include "AedirPhysicsControl.generated.h"

UCLASS()
class AEDIR_API UAedirPhysicsControl : public UPhysicsControlComponent
{
	GENERATED_BODY()

public:
	// The force and the turning force the control named is pushing its body with this step, in the world, in the physics'
	// own units (kg cm/s^2 and kg cm^2/s^2). False if there is no such control or it is not in the physics yet.
	bool GetControlForce(FName Name, FVector& OutForce, FVector& OutTorque) const;
};
