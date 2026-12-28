#pragma once

#include "CoreMinimal.h"

// Easing and pulls that come out the same at any frame rate: a step of Dt goes the share of the way that many short steps
// of the same speed would go together (1 - e^(-Speed Dt)), never past the mark however long the frame.
namespace AedirFrame
{
	inline float Share(float Speed, float Dt)
	{
		return Speed <= 0.f ? 1.f : Dt <= 0.f ? 0.f : 1.f - FMath::Exp(-Speed * Dt);
	}

	inline float Ease(float From, float To, float Dt, float Speed)
	{
		return From + (To - From) * Share(Speed, Dt);
	}

	inline FVector Ease(const FVector& From, const FVector& To, float Dt, float Speed)
	{
		return From + (To - From) * Share(Speed, Dt);
	}

	// Turned the short way round.
	inline FRotator Ease(const FRotator& From, const FRotator& To, float Dt, float Speed)
	{
		return (From + (To - From).GetNormalized() * Share(Speed, Dt)).GetNormalized();
	}
}
