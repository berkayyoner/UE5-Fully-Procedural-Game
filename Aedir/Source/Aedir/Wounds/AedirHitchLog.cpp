#include "Wounds/AedirHitchLog.h"

#include "Aedir.h"
#include "DynamicRHI.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"
#include "Misc/CoreDelegates.h"
#include "RenderTimer.h"

namespace
{
	struct FAedirHitchStep
	{
		const TCHAR* Name = nullptr;
		double Ms = 0.0;
		int32 Count = 0;
	};

	TArray<FAedirHitchStep> GHitchSteps;
	FString GHitchMarks;
	double GHitchLastEnd = 0.0;
	uint64 GHitchFrame = 0;
	// How many more frames after the last hit are told.
	int32 GHitchTellLeft = 0;
	bool GHitchOn = false;
	FDelegateHandle GHitchEndFrame;

	// Frames after a hit told along with it, and a frame this long (ms) told even with no hit.
	constexpr int32 HitchTellFrames = 24;
	constexpr double HitchLongFrameMs = 30.0;

	void HitchEndFrame()
	{
		const double Now = FPlatformTime::Seconds();
		const double FrameMs = GHitchLastEnd > 0.0 ? (Now - GHitchLastEnd) * 1000.0 : 0.0;
		GHitchLastEnd = Now;
		++GHitchFrame;
		const bool bMarked = !GHitchMarks.IsEmpty();
		GHitchTellLeft = bMarked ? HitchTellFrames : FMath::Max(GHitchTellLeft - 1, 0);
		static const IConsoleVariable* Mode = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitchLog"));
		const bool bEvery = Mode && Mode->GetInt() >= 2;
		if (bEvery || GHitchTellLeft > 0 || FrameMs >= HitchLongFrameMs)
		{
			GHitchSteps.Sort([](const FAedirHitchStep& A, const FAedirHitchStep& B) { return A.Ms > B.Ms; });
			double Sum = 0.0;
			FString Steps;
			for (const FAedirHitchStep& Step : GHitchSteps)
			{
				Sum += Step.Ms;
				Steps += FString::Printf(TEXT(" %s %.2f x%d;"), Step.Name, Step.Ms, Step.Count);
			}
			UE_LOG(LogAedir, Display, TEXT("[Hitch] frame %llu: %.1f ms (dt %.1f, game %.1f, render %.1f, gpu %.1f), wound work %.2f ms%s%s%s"), GHitchFrame, FrameMs,
				FApp::GetDeltaTime() * 1000.0, FPlatformTime::ToMilliseconds(GGameThreadTime), FPlatformTime::ToMilliseconds(GRenderThreadTime),
				FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()), Sum, bMarked ? *(TEXT(" | hit:") + GHitchMarks) : TEXT(""), Steps.IsEmpty() ? TEXT("") : TEXT(" |"), *Steps);
		}
		GHitchSteps.Reset();
		GHitchMarks.Reset();
	}

	void HitchChanged(IConsoleVariable* Variable)
	{
		GHitchOn = Variable && Variable->GetInt() > 0;
		if (GHitchOn && !GHitchEndFrame.IsValid())
		{
			GHitchLastEnd = 0.0;
			GHitchEndFrame = FCoreDelegates::OnEndFrame.AddStatic(&HitchEndFrame);
		}
		else if (!GHitchOn && GHitchEndFrame.IsValid())
		{
			FCoreDelegates::OnEndFrame.Remove(GHitchEndFrame);
			GHitchEndFrame.Reset();
		}
	}

	TAutoConsoleVariable<int32> CVarAedirHitchLog(TEXT("aedir.HitchLog"), 0,
		TEXT("Time the work wounds do: 1 tells each frame with a hit and the frames after it, and any frame over 30 ms; 2 tells every frame."),
		FConsoleVariableDelegate::CreateStatic(&HitchChanged));
}

namespace AedirHitch
{
	bool IsOn()
	{
		return GHitchOn && IsInGameThread();
	}

	void Add(const TCHAR* Name, double Ms, int32 Count)
	{
		if (!IsOn())
		{
			return;
		}
		FAedirHitchStep* Step = GHitchSteps.FindByPredicate([Name](const FAedirHitchStep& Each) { return Each.Name == Name; });
		if (!Step)
		{
			Step = &GHitchSteps.AddDefaulted_GetRef();
			Step->Name = Name;
		}
		Step->Ms += Ms;
		Step->Count += Count;
	}

	void Mark(const TCHAR* What)
	{
		if (IsOn())
		{
			GHitchMarks += TEXT(" ");
			GHitchMarks += What;
		}
	}
}
