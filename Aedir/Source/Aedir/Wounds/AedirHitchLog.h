#pragma once

#include "CoreMinimal.h"
#include "HAL/PlatformTime.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

// Dev timing of the work a wound does (aedir.HitchLog): each step's time is added up for the frame it falls in, and at the
// end of a frame with a hit in it, and of the frames after it, one line tells the frame's length, the game, render and GPU
// times and what each step took.
namespace AedirHitch
{
	// Whether the steps are timed now.
	AEDIR_API bool IsOn();
	// Adds this long (ms) to the step this frame; Name must outlive the frame (a literal).
	AEDIR_API void Add(const TCHAR* Name, double Ms, int32 Count = 1);
	// Something a wound is made of happened this frame: this frame and those after it are told.
	AEDIR_API void Mark(const TCHAR* What);

	// Times the scope it stands in as one step, when the log is on.
	struct FScope
	{
		explicit FScope(const TCHAR* InName)
			: Name(IsOn() ? InName : nullptr)
			, Start(Name ? FPlatformTime::Seconds() : 0.0)
		{
		}

		~FScope()
		{
			if (Name)
			{
				Add(Name, (FPlatformTime::Seconds() - Start) * 1000.0);
			}
		}

		const TCHAR* Name;
		double Start;
	};
}

// The same step is a named scope in Unreal Insights too (-trace=cpu), which costs nothing while no trace runs.
#define AEDIR_HITCH_SCOPE(Name) TRACE_CPUPROFILER_EVENT_SCOPE_STR("Aedir " Name); AedirHitch::FScope PREPROCESSOR_JOIN(AedirHitchScope, __LINE__)(TEXT(Name))
