#include "Items/AedirItemBodyComponent.h"

#include "PhysicsEngine/BodySetup.h"

void UAedirItemBodyComponent::SetShapeBody(UBodySetup* Body)
{
	if (ShapeBody == Body)
	{
		return;
	}
	ShapeBody = Body;
	if (IsRegistered())
	{
		RecreatePhysicsState();
	}
}

UBodySetup* UAedirItemBodyComponent::GetBodySetup()
{
	return ShapeBody ? ShapeBody.Get() : Super::GetBodySetup();
}
