#include "Physics/AedirPhysicsControl.h"

#include "PhysicsControlRecord.h"
#include "PhysicsEngine/ConstraintInstance.h"
#include "PhysicsEngine/PhysicsSettings.h"
#include "Engine/World.h"

namespace
{
	// How long the last physics step was: the frame (no longer than physics takes one), cut in as many substeps as it takes.
	float AedirPhysicsStepSeconds(const UWorld* World)
	{
		const UPhysicsSettings* Settings = UPhysicsSettings::Get();
		float Seconds = World ? World->GetDeltaSeconds() : 1.f / 60.f;
		Seconds = FMath::Min(Seconds, FMath::Max(Settings->MaxPhysicsDeltaTime, 0.001f));
		if (Settings->bSubstepping)
		{
			const int32 Steps = FMath::Clamp(FMath::CeilToInt(Seconds / FMath::Max(Settings->MaxSubstepDeltaTime, 0.001f)), 1, FMath::Max(Settings->MaxSubsteps, 1));
			Seconds /= static_cast<float>(Steps);
		}
		return FMath::Max(Seconds, 0.0001f);
	}
}

bool UAedirPhysicsControl::GetControlForce(FName Name, FVector& OutForce, FVector& OutTorque) const
{
	OutForce = FVector::ZeroVector;
	OutTorque = FVector::ZeroVector;
	const FPhysicsControlRecord* Record = FindControlRecord(Name);
	if (!Record || !Record->ConstraintInstance.IsValid())
	{
		return false;
	}
	// Chaos hands back the push of the last physics step (an impulse, kg cm/s), not a force: over that step's length it is the
	// force. Read raw it grew with the step, four times over from 240 to 60 frames a second.
	Record->ConstraintInstance->GetConstraintForce(OutForce, OutTorque);
	const float Step = AedirPhysicsStepSeconds(GetWorld());
	OutForce /= Step;
	OutTorque /= Step;
	return true;
}
