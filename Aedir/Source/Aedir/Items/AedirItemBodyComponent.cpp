#include "Items/AedirItemBodyComponent.h"

#include "PhysicsEngine/BodySetup.h"

void UAedirItemBodyComponent::SetShapeBody(UBodySetup* Body)
{
	if (ShapeBody == Body)
	{
		return;
	}
	ShapeBody = Body;
	// Shaped, the body is in centimetres and carries no scale of its own whatever holds it: physics takes no stretched or
	// shrunk convex piece against the ground's triangles. What hangs off it stays where it is in the world.
	TArray<TPair<USceneComponent*, FTransform>> Kept;
	for (USceneComponent* Child : GetAttachChildren())
	{
		if (Child)
		{
			Kept.Emplace(Child, Child->GetComponentTransform());
		}
	}
	if (ShapeBody)
	{
		SetAbsolute(IsUsingAbsoluteLocation(), IsUsingAbsoluteRotation(), true);
		SetWorldScale3D(FVector::OneVector);
	}
	else
	{
		SetAbsolute(IsUsingAbsoluteLocation(), IsUsingAbsoluteRotation(), false);
	}
	for (const TPair<USceneComponent*, FTransform>& Child : Kept)
	{
		Child.Key->SetWorldTransform(Child.Value);
	}
	if (IsRegistered())
	{
		RecreatePhysicsState();
		UpdateBounds();
	}
}

UBodySetup* UAedirItemBodyComponent::GetBodySetup()
{
	return ShapeBody ? ShapeBody.Get() : Super::GetBodySetup();
}

FBox UAedirItemBodyComponent::GetLocalBox() const
{
	if (ShapeBody)
	{
		return ShapeBody->AggGeom.CalcAABB(FTransform::Identity);
	}
	const UStaticMesh* Shape = GetStaticMesh();
	if (!Shape)
	{
		return FBox(FVector::ZeroVector, FVector::ZeroVector);
	}
	const FBox Box = Shape->GetBoundingBox();
	const FVector Scale = GetComponentScale();
	return FBox(Box.Min * Scale, Box.Max * Scale);
}

FBoxSphereBounds UAedirItemBodyComponent::CalcBounds(const FTransform& LocalToWorld) const
{
	// Shaped, the hidden box it was made from says nothing of its size: the pieces do.
	if (ShapeBody)
	{
		return FBoxSphereBounds(ShapeBody->AggGeom.CalcAABB(LocalToWorld));
	}
	return Super::CalcBounds(LocalToWorld);
}
