#pragma once

#include "CoreMinimal.h"
#include "Weather/AedirSky.h"
#include "Widgets/SLeafWidget.h"

class UWorld;
struct FAedirUIMesh;

DECLARE_DELEGATE_OneParam(FAedirWaitConfirmed, float);

// The wait dial: a round brass wheel of the day's 24 hours over a lapis sky plate, the sun and the two moons set on it
// where they will stand at the chosen hour, the noon eclipse marked at the top. Turned by drag, wheel or keys; while the
// hours run it draws back and the pointer of the present hour runs round to the chosen one.
class SAedirWaitDial : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SAedirWaitDial)
	{}
		SLATE_ARGUMENT(TWeakObjectPtr<UWorld>, World)
		SLATE_EVENT(FAedirWaitConfirmed, OnConfirm)
		// Esc or U: leaves the dial while choosing, stops the hours while they run.
		SLATE_EVENT(FSimpleDelegate, OnCancel)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	// 0 not shown at all, 1 fully up.
	void SetShown(float InShown) { Shown = FMath::Clamp(InShown, 0.f, 1.f); }
	// From now on the dial is locked: the hours run from StartClock towards StartClock plus the chosen wait.
	void BeginSkipping(double InStartClock);
	bool IsSkipping() const { return bSkipping; }
	// The wait the dial is set to (game hours, on the dial's step).
	float GetWaitHours() const { return WaitHours; }
	void SetWaitHours(float Hours);

	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override { return FVector2D(100.f, 100.f); }
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseWheel(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;

private:
	// The game clock now (unwrapped hours) and the hour the pointer points at.
	double GetNowClock() const;
	double GetTargetClock() const;
	// Where the dial stands and how big it is for this size of widget, now.
	void GetLayout(const FVector2f& Size, FVector2f& OutCenter, float& OutRadius) const;
	// The angle of a local point round the dial's middle, clockwise from the top (radians).
	float AngleAt(const FVector2f& Local, const FVector2f& Size) const;
	void StepWait(float Steps);
	void Confirm();
	void RefreshSky(double TargetClock) const;
	// The player's hunger and thirst now and after this many hours of waiting; false with no living player body.
	bool GetNeedsAfter(float Hours, float& OutHungerNow, float& OutThirstNow, float& OutHunger, float& OutThirst) const;
	// The longest wait that keeps hunger and thirst at WaitNeedsFloor or above (a very large number when nothing limits it).
	float GetNeedsLimitHours() const;

	void PaintDial(FAedirUIMesh& Under, FAedirUIMesh& Over, const FVector2f& Center, float Radius, double NowClock, double TargetClock) const;

	TWeakObjectPtr<UWorld> World;
	FAedirWaitConfirmed ConfirmDelegate;
	FSimpleDelegate CancelDelegate;

	float Shown = 0.f;
	bool bSkipping = false;
	double StartClock = 0.0;
	// Blends the dial from its choosing place and size to its smaller one while the hours run.
	float SkipBlend = 0.f;

	// What the hand has turned it to, the hours it clicks to, and where the pointer is drawn (following the click).
	float RawWaitHours = 1.f;
	float WaitHours = 1.f;
	float ShownWaitHours = 1.f;

	bool bDragging = false;
	bool bDragMoved = false;
	float DragLastAngle = 0.f;
	float DragTurned = 0.f;

	// The sky at the pointer's hour, worked out again only when that hour moves.
	mutable FAedirSkyState Sky;
	mutable double SkyClock = -1.0e9;
	// Where each body stands on the day's ring (in hours of the sun's course): 0 the sun, 1 the day moon, 2 the night moon.
	mutable float BodyHours[3] = { 12.f, 12.f, 0.f };
};
