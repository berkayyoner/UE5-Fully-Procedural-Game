#include "Player/AedirOrbitCamera.h"
#include "Aedir.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Character.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Physics/AedirFrameMath.h"

static TAutoConsoleVariable<int32> CVarAedirOrbitCameraLog(TEXT("aedir.OrbitCameraLog"), 0, TEXT("Logs every frame the photo camera is shown: how far it is in, where it is from the body and off the ground, and how far the view turned and moved since the last frame, and which creatures its sight check leaves out (2: why, for each creature)."));

UAedirOrbitCameraComponent::UAedirOrbitCameraComponent()
{
	// While the world is paused the game does not move the camera on, so this does it itself.
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	PrimaryComponentTick.bTickEvenWhenPaused = true;
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
}

void UAedirOrbitCameraComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	const UWorld* World = GetWorld();
	APlayerController* Controller = GetViewController();
	if (World && World->IsPaused() && Controller && (bWanted || IsShown()))
	{
		Controller->UpdateCameraManager(FMath::Min(static_cast<float>(FApp::GetDeltaTime()), 0.1f));
	}
	if (World && World->IsPaused() && bMeasureStill && GFrameCounter > PauseFrame)
	{
		bMeasureStill = false;
		float BoneCm = 0.f;
		float ClothCm = 0.f;
		FString Who;
		MeasureMoved(BoneCm, ClothCm, Who);
		UE_LOG(LogAedir, Log, TEXT("[OrbitFreeze] first still frame: the rest of the frame Z was pressed in moved the bones %.3f cm, the cloth %.3f cm at most"), BoneCm, ClothCm);
	}
	// The first frames after the world goes on again, logged: the game's step must be an ordinary one.
	if (World && !World->IsPaused() && FramesSinceResume < 12)
	{
		if (CVarAedirOrbitCameraLog.GetValueOnGameThread() != 0)
		{
			float BoneCm = 0.f;
			float ClothCm = 0.f;
			FString Who;
			MeasureMoved(BoneCm, ClothCm, Who);
			const float Step = FMath::Max(World->GetDeltaSeconds(), 1e-4f);
			UE_LOG(LogAedir, Log, TEXT("[OrbitFreeze] frame %d after the world went on: game step %.4f s, real %.4f s | fastest bone %.0f cm/s, cloth %.0f cm/s (%s)"),
				FramesSinceResume + 1, World->GetDeltaSeconds(), FApp::GetDeltaTime(), BoneCm / Step, ClothCm / Step, *Who);
		}
		++FramesSinceResume;
	}
	if (!bWanted && !IsShown())
	{
		SetComponentTickEnabled(false);
	}
}

void UAedirOrbitCameraComponent::Toggle()
{
	bWanted = !bWanted;
	// It flies off from where the view is, or from where it had got to on its way home.
	if (bWanted)
	{
		bStartFromView = true;
	}
	SetFrozen(bWanted);
	if (bWanted)
	{
		SetComponentTickEnabled(true);
	}
}

void UAedirOrbitCameraComponent::AddTurn(float YawInput, float PitchInput)
{
	if (!bWanted)
	{
		return;
	}
	TargetLook.Yaw = FRotator::NormalizeAxis(TargetLook.Yaw + YawInput * DegreesPerInput);
	TargetLook.Pitch = FMath::Clamp(TargetLook.Pitch + PitchInput * DegreesPerInput, PitchMinMax.X, PitchMinMax.Y);
}

void UAedirOrbitCameraComponent::AddSpeed(float Notches)
{
	if (bWanted && Notches != 0.f)
	{
		FlySpeedCm = FMath::Clamp(FlySpeedCm * FMath::Pow(WheelSpeedScale, Notches), static_cast<float>(FlySpeedMinMaxCm.X), static_cast<float>(FlySpeedMinMaxCm.Y));
	}
}

FVector UAedirOrbitCameraComponent::WantedFlight(bool& bOutFast) const
{
	bOutFast = false;
	const APlayerController* Controller = GetViewController();
	if (!Controller)
	{
		return FVector::ZeroVector;
	}
	const auto Key = [Controller](const FKey& Each) { return Controller->IsInputKeyDown(Each); };
	const auto Way = [](bool bPlus, bool bMinus) { return (bPlus ? 1.0 : 0.0) - (bMinus ? 1.0 : 0.0); };
	bOutFast = Key(EKeys::LeftShift);
	return FVector(Way(Key(EKeys::W), Key(EKeys::S)), Way(Key(EKeys::D), Key(EKeys::A)),
		Way(Key(EKeys::SpaceBar) || Key(EKeys::E), Key(EKeys::LeftControl) || Key(EKeys::Q)));
}

FVector UAedirOrbitCameraComponent::FindPivot() const
{
	const AActor* Owner = GetOwner();
	if (!Owner)
	{
		return FVector::ZeroVector;
	}
	FVector Point = Owner->GetActorLocation();
	if (const ACharacter* Character = Cast<ACharacter>(Owner))
	{
		const USkeletalMeshComponent* Body = Character->GetMesh();
		if (Body && Body->GetBoneIndex(PivotBoneName) != INDEX_NONE)
		{
			Point = Body->GetBoneLocation(PivotBoneName, EBoneSpaces::WorldSpace);
		}
	}
	return Point + FVector::UpVector * PivotRaiseCm;
}

UAedirOrbitCameraComponent::FOrbitPlace UAedirOrbitCameraComponent::PlaceOf(const FVector& From, const FRotator& Rotation, const FVector& Around) const
{
	FOrbitPlace Out;
	const FVector ToPivot = Around - From;
	Out.DistanceCm = ToPivot.Size();
	// Right on the pivot the way to it is the way the view looks.
	Out.Aim = Out.DistanceCm > 1.0 ? ToPivot.Rotation() : FRotator(Rotation.Pitch, Rotation.Yaw, 0.0);
	Out.Aim.Roll = 0.0;
	Out.AimOff = (Rotation - Out.Aim).GetNormalized();
	return Out;
}

FVector UAedirOrbitCameraComponent::LocationOf(const FOrbitPlace& Of, const FVector& Around) const
{
	return Around - Of.Aim.Vector() * Of.DistanceCm;
}

FVector UAedirOrbitCameraComponent::GlideTo(const FVector& From, const FVector& To, bool bGroundOnly) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return To;
	}
	// Bodies and what they carry are flown through; the ground, walls, trees and furniture are not.
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirFreeCamera), false, GetOwner());
	FCollisionResponseParams Responses;
	Responses.CollisionResponse.SetResponse(ECC_Pawn, ECR_Ignore);
	Responses.CollisionResponse.SetResponse(ECC_PhysicsBody, ECR_Ignore);
	const FCollisionShape Ball = FCollisionShape::MakeSphere(WallProbeRadiusCm);
	FVector At = From;
	FVector Left = To - From;
	// A few slides are enough for the corner of a floor and two walls.
	for (int32 Slide = 0; Slide < 4 && !Left.IsNearlyZero(0.01); ++Slide)
	{
		FHitResult Hit;
		if (!World->SweepSingleByChannel(Hit, At, At + Left, FQuat::Identity, ECC_Camera, Ball, Params, Responses))
		{
			return At + Left;
		}
		if (Hit.bStartPenetrating)
		{
			// Already in something (the body's own view may start against a wall): out of it first, then on.
			At += Hit.Normal * (Hit.PenetrationDepth + 0.5);
			if (bGroundOnly && Hit.Normal.Z < 0.5)
			{
				return To;
			}
			continue;
		}
		if (bGroundOnly && Hit.ImpactNormal.Z < 0.5)
		{
			return To;
		}
		// Up to just short of it, and the rest of the way along it.
		At = Hit.Location + Hit.Normal * 0.1;
		Left = FVector::VectorPlaneProject(Left * (1.0 - Hit.Time), Hit.Normal);
	}
	return At;
}

void UAedirOrbitCameraComponent::SetFrozen(bool bFrozen)
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() != NM_Standalone)
	{
		return;
	}
	// A pause someone else holds (a menu, the console) is left to them; only one of its own is lifted again. Lifted, the
	// world goes on from the frame it stopped on: the paused time never counts as game time.
	if (bFrozen && bFreezeWorld && !UGameplayStatics::IsGamePaused(World))
	{
		bPausedWorld = UGameplayStatics::SetGamePaused(World, true);
		// Paused, the renderer stops gathering its frames into one picture, as the view is taken to stand still; the view goes
		// round here, and without it every leaf, hair and rain streak shows raw and grainy.
		bCameraMovedWhenPaused = World->bIsCameraMoveableWhenPaused;
		World->bIsCameraMoveableWhenPaused = true;
		UE_CLOG(CVarAedirOrbitCameraLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[OrbitFreeze] world paused %d at game time %.3f"), bPausedWorld ? 1 : 0, World->GetTimeSeconds());
		if (CVarAedirOrbitCameraLog.GetValueOnGameThread() != 0)
		{
			float BoneCm = 0.f;
			float ClothCm = 0.f;
			FString Who;
			MeasureMoved(BoneCm, ClothCm, Who);
			bMeasureStill = true;
			PauseFrame = GFrameCounter;
		}
	}
	else if (!bFrozen && bPausedWorld)
	{
		if (CVarAedirOrbitCameraLog.GetValueOnGameThread() != 0)
		{
			float BoneCm = 0.f;
			float ClothCm = 0.f;
			FString Who;
			MeasureMoved(BoneCm, ClothCm, Who);
			UE_LOG(LogAedir, Log, TEXT("[OrbitFreeze] world goes on at game time %.3f: since the first still frame the bones moved %.3f cm, the cloth %.3f cm at most, %d bodies and %d cloths looked at"),
				World->GetTimeSeconds(), BoneCm, ClothCm, LastBonePlaces.Num(), LastClothPlaces.Num());
		}
		World->bIsCameraMoveableWhenPaused = bCameraMovedWhenPaused;
		UGameplayStatics::SetGamePaused(World, false);
		bPausedWorld = false;
		FramesSinceResume = 0;
	}
}

void UAedirOrbitCameraComponent::MeasureMoved(float& OutBoneCm, float& OutClothCm, FString& OutWho)
{
	OutBoneCm = 0.f;
	OutClothCm = 0.f;
	FString BoneWho;
	FString ClothWho;
	const auto Compare = [](TMap<TWeakObjectPtr<USkeletalMeshComponent>, TArray<FVector>>& Last, USkeletalMeshComponent* Mesh, TArray<FVector>&& Now, float& InOutCm, FString& OutName)
	{
		if (const TArray<FVector>* Was = Last.Find(Mesh); Was && Was->Num() == Now.Num())
		{
			for (int32 Index = 0; Index < Now.Num(); ++Index)
			{
				const float Gone = static_cast<float>(FVector::Dist((*Was)[Index], Now[Index]));
				if (Gone > InOutCm)
				{
					InOutCm = Gone;
					OutName = FString::Printf(TEXT("%s %s %d"), *GetNameSafe(Mesh->GetOwner()), *Mesh->GetName(), Index);
				}
			}
		}
		Last.Add(Mesh, MoveTemp(Now));
	};
	for (TActorIterator<ACharacter> It(GetWorld()); It; ++It)
	{
		TArray<USkeletalMeshComponent*> Meshes;
		It->GetComponents<USkeletalMeshComponent>(Meshes, true);
		TArray<AActor*> Carried;
		It->GetAttachedActors(Carried, true, true);
		for (const AActor* Thing : Carried)
		{
			TArray<USkeletalMeshComponent*> More;
			Thing->GetComponents<USkeletalMeshComponent>(More, true);
			Meshes.Append(More);
		}
		for (USkeletalMeshComponent* Mesh : Meshes)
		{
			if (Mesh == It->GetMesh())
			{
				TArray<FVector> Bones;
				for (int32 Bone = 0; Bone < Mesh->GetNumBones(); ++Bone)
				{
					Bones.Add(Mesh->GetBoneTransform(Bone).GetLocation());
				}
				Compare(LastBonePlaces, Mesh, MoveTemp(Bones), OutBoneCm, BoneWho);
			}
			TArray<FVector> Points;
			for (const TPair<int32, FClothSimulData>& Entry : Mesh->GetCurrentClothingData_GameThread())
			{
				for (const FVector3f& At : Entry.Value.Positions)
				{
					Points.Add(Entry.Value.Transform.TransformPosition(FVector(At)));
				}
			}
			if (!Points.IsEmpty())
			{
				Compare(LastClothPlaces, Mesh, MoveTemp(Points), OutClothCm, ClothWho);
			}
		}
	}
	OutWho = BoneWho + TEXT(" / ") + ClothWho;
}

void UAedirOrbitCameraComponent::ApplyToView(FMinimalViewInfo& InOutView)
{
	if (!bWanted && BlendShare <= 0.f)
	{
		return;
	}
	// Asked twice in one frame, it shows the same.
	if (LastViewFrame == GFrameCounter)
	{
		InOutView.Location = LastShownLocation;
		InOutView.Rotation = LastShownRotation;
		return;
	}
	const bool bFirstFrame = LastViewFrame + 1 != GFrameCounter;
	LastViewFrame = GFrameCounter;
	// Time may run slow while it is up; the camera goes by the real time of the frame.
	const float Dt = FMath::Min(static_cast<float>(FApp::GetDeltaTime()), 0.1f);

	const FVector Pivot = FindPivot();
	if (bStartFromView)
	{
		bStartFromView = false;
		// Caught on its way home it flies off from there, else from the body's own view.
		const bool bOnWay = BlendShare > 0.f && !bFirstFrame;
		Location = bOnWay ? LastShownLocation : InOutView.Location;
		Look = bOnWay ? LastShownRotation : InOutView.Rotation;
		TargetLook = FRotator(FMath::Clamp(FRotator::NormalizeAxis(Look.Pitch), PitchMinMax.X, PitchMinMax.Y), Look.Yaw, 0.0);
		Velocity = FVector::ZeroVector;
		BlendShare = 1.f;
	}
	else if (bWanted)
	{
		Look = AedirFrame::Ease(Look, TargetLook, Dt, TurnFollowSpeed);
		bool bFast = false;
		const FVector Way = WantedFlight(bFast);
		const FRotationMatrix Axes(Look);
		const FVector Wanted = (Axes.GetUnitAxis(EAxis::X) * Way.X + Axes.GetUnitAxis(EAxis::Y) * Way.Y + FVector::UpVector * Way.Z).GetClampedToMaxSize(1.0) * FlySpeedCm * (bFast ? FastScale : 1.f);
		// The way gone while the speed eases to the wanted one, exact at any length of frame.
		const FVector Before = Velocity;
		Velocity = AedirFrame::Ease(Velocity, Wanted, Dt, MoveFollowSpeed);
		FVector To = Location + Wanted * Dt + (Before - Velocity) / FMath::Max(MoveFollowSpeed, 0.5f);
		// Never farther from the body than allowed; a start farther off than that is let be, but goes no farther.
		const double Farthest = FMath::Max<double>(MaxDistanceCm, FVector::Dist(Location, Pivot));
		To = Pivot + (To - Pivot).GetClampedToMaxSize(Farthest);
		Location = GlideTo(Location, To, false);
	}
	if (!bWanted)
	{
		BlendShare = FMath::Clamp(BlendShare - Dt / FMath::Max(BlendOutSeconds, 0.05f), 0.f, 1.f);
		if (BlendShare <= 0.f)
		{
			// Home: the body's own view, untouched, and everyone in it again.
			ShowAll();
			return;
		}
	}
	UpdateUnseen(Dt);

	// On the way home the place round the body is eased, never the straight line, which could go through it.
	const FOrbitPlace Shown = PlaceOf(Location, Look, Pivot);
	const FOrbitPlace Home = PlaceOf(InOutView.Location, InOutView.Rotation, Pivot);
	const float W = FMath::SmoothStep(0.f, 1.f, BlendShare);
	// The way round from the body's view to the free one is taken the short way when the turn begins and kept from then on:
	// with the two half a turn apart, the short way flips from one side to the other as the body sways, and the view
	// would be thrown across in one frame.
	const auto KeepWay = [](const FRotator& Raw, const FRotator& Last)
	{
		const auto Near = [](double Value, double Previous) { return Value + 360.0 * FMath::RoundToDouble((Previous - Value) / 360.0); };
		return FRotator(Near(Raw.Pitch, Last.Pitch), Near(Raw.Yaw, Last.Yaw), Near(Raw.Roll, Last.Roll));
	};
	const FRotator RawAimWay = (Shown.Aim - Home.Aim).GetNormalized();
	const FRotator RawOffWay = (Shown.AimOff - Home.AimOff).GetNormalized();
	AimWay = bWanted || bFirstFrame ? RawAimWay : KeepWay(RawAimWay, AimWay);
	OffWay = bWanted || bFirstFrame ? RawOffWay : KeepWay(RawOffWay, OffWay);
	if (bWanted)
	{
		InOutView.Location = Location;
		InOutView.Rotation = Look;
	}
	else
	{
		FOrbitPlace Mixed;
		Mixed.Aim = (Home.Aim + AimWay * W).GetNormalized();
		Mixed.DistanceCm = FMath::Lerp(Home.DistanceCm, Shown.DistanceCm, static_cast<double>(W));
		Mixed.AimOff = (Home.AimOff + OffWay * W).GetNormalized();
		// Over the ground on the way too, not through it.
		InOutView.Location = GlideTo(LastShownLocation, LocationOf(Mixed, Pivot), true);
		InOutView.Rotation = (Mixed.Aim + Mixed.AimOff).GetNormalized();
	}

	if (CVarAedirOrbitCameraLog.GetValueOnGameThread() != 0)
	{
		const float Turned = bFirstFrame ? 0.f : FMath::RadiansToDegrees(static_cast<float>(InOutView.Rotation.Quaternion().AngularDistance(LastShownRotation.Quaternion())));
		const float Moved = bFirstFrame ? 0.f : static_cast<float>(FVector::Dist(InOutView.Location, LastShownLocation));
		FHitResult Under;
		const FCollisionQueryParams GroundParams(SCENE_QUERY_STAT(AedirFreeCameraGround), false, GetOwner());
		const bool bGround = GetWorld()->LineTraceSingleByObjectType(Under, InOutView.Location, InOutView.Location - FVector::UpVector * 2000.0, FCollisionObjectQueryParams(ECC_WorldStatic), GroundParams);
		UE_LOG(LogAedir, Log, TEXT("[OrbitCam] t %.3f dt %.4f wanted %d share %.3f speed %.0f of %.0f from body %.1f off ground %.1f | turned %.3f deg moved %.2f cm | at %.1f %.1f %.1f rot %.2f %.2f %.2f"),
			GetWorld()->GetRealTimeSeconds(), Dt, bWanted ? 1 : 0, BlendShare, Velocity.Size(), FlySpeedCm, FVector::Dist(InOutView.Location, Pivot), bGround ? Under.Distance : -1.f,
			Turned, Moved, InOutView.Location.X, InOutView.Location.Y, InOutView.Location.Z, InOutView.Rotation.Pitch, InOutView.Rotation.Yaw, InOutView.Rotation.Roll);
	}
	LastShownLocation = InOutView.Location;
	LastShownRotation = InOutView.Rotation;
}

bool UAedirOrbitCameraComponent::IsLeftOut(const AActor* Creature) const
{
	return Creature && LeftOut.Contains(TWeakObjectPtr<AActor>(const_cast<AActor*>(Creature)));
}

void UAedirOrbitCameraComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ShowAll();
	SetFrozen(false);
	Super::EndPlay(EndPlayReason);
}

APlayerController* UAedirOrbitCameraComponent::GetViewController() const
{
	const APawn* Owner = Cast<APawn>(GetOwner());
	APlayerController* Controller = Owner ? Cast<APlayerController>(Owner->GetController()) : nullptr;
	return Controller && Controller->IsLocalController() ? Controller : nullptr;
}

bool UAedirOrbitCameraComponent::EyesSee(const ACharacter* Other, const FVector& Eye, const FVector& LookWay, const FCollisionQueryParams& BaseParams, FString* OutWhy) const
{
	const UWorld* World = GetWorld();
	if (!World || !Other)
	{
		return false;
	}
	const USkeletalMeshComponent* Body = Other->GetMesh();
	TArray<FVector, TInlineAllocator<4>> Points;
	for (const FName& Bone : SightPointBones)
	{
		if (Body && Body->GetBoneIndex(Bone) != INDEX_NONE)
		{
			Points.Add(Body->GetBoneLocation(Bone, EBoneSpaces::WorldSpace));
		}
	}
	if (Points.IsEmpty())
	{
		Points.Add(Other->GetActorLocation());
	}
	// What it carries and what hangs on it do not stand in the way of seeing it.
	FCollisionQueryParams Params = BaseParams;
	Params.AddIgnoredActor(Other);
	TArray<AActor*> Carried;
	Other->GetAttachedActors(Carried, true, true);
	Params.AddIgnoredActors(Carried);
	const float CosHalf = FMath::Cos(FMath::DegreesToRadians(FMath::Min(SightFieldDegrees, 360.f) * 0.5f));
	for (const FVector& Point : Points)
	{
		if (FVector::DistSquared(Point, Eye) < FMath::Square(static_cast<double>(SightNearCm)))
		{
			if (OutWhy)
			{
				*OutWhy += TEXT(" near");
			}
			return true;
		}
		const FVector Way = (Point - Eye).GetSafeNormal2D();
		if (SightFieldDegrees < 360.f && !Way.IsNearlyZero() && FVector::DotProduct(Way, LookWay) < CosHalf)
		{
			if (OutWhy)
			{
				*OutWhy += FString::Printf(TEXT(" outside the field (%.0f deg off)"), FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Way, LookWay), -1.0, 1.0))));
			}
			continue;
		}
		FHitResult Hit;
		if (!World->LineTraceSingleByChannel(Hit, Eye, Point, ECC_Visibility, Params))
		{
			if (OutWhy)
			{
				*OutWhy += TEXT(" clear");
			}
			return true;
		}
		if (OutWhy)
		{
			*OutWhy += FString::Printf(TEXT(" blocked by %s"), *GetNameSafe(Hit.GetActor()));
		}
	}
	return false;
}

void UAedirOrbitCameraComponent::UpdateUnseen(float Dt)
{
	UWorld* World = GetWorld();
	const ACharacter* Owner = Cast<ACharacter>(GetOwner());
	APlayerController* Controller = GetViewController();
	if (!World || !Owner || !Controller)
	{
		return;
	}
	// Asked a few times a second by the real clock; the first time the view flies off, at once.
	const bool bFirst = !bSightStarted;
	bSightStarted = true;
	const float Interval = 1.f / FMath::Max(SightChecksPerSecond, 1.f);
	SightClock -= Dt;
	if (SightClock > 0.f && !bFirst)
	{
		return;
	}
	SightClock = FMath::Max(SightClock + Interval, 0.f);

	const USkeletalMeshComponent* OwnBody = Owner->GetMesh();
	const FVector Eye = OwnBody && OwnBody->GetBoneIndex(EyeBoneName) != INDEX_NONE ? OwnBody->GetBoneLocation(EyeBoneName, EBoneSpaces::WorldSpace) : Owner->GetPawnViewLocation();
	// The eyes look where the player was looking as the camera came out: the body's own view goes on under this one.
	const FVector LookWay = FRotator(0.0, Owner->GetControlRotation().Yaw, 0.0).Vector();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirOrbitSight), false, Owner);
	TArray<AActor*> OwnCarried;
	Owner->GetAttachedActors(OwnCarried, true, true);
	Params.AddIgnoredActors(OwnCarried);

	const double Now = World->GetRealTimeSeconds();
	const bool bLogEach = CVarAedirOrbitCameraLog.GetValueOnGameThread() > 1;
	UE_CLOG(bLogEach, LogAedir, Log, TEXT("[OrbitSight] t %.3f eye %.0f %.0f %.0f looking %.0f deg"), Now, Eye.X, Eye.Y, Eye.Z, Owner->GetControlRotation().Yaw);
	TSet<TWeakObjectPtr<AActor>> NowOut;
	int32 Seen = 0;
	int32 Checked = 0;
	for (TActorIterator<ACharacter> It(World); It; ++It)
	{
		ACharacter* Other = *It;
		if (Other == Owner || !IsValid(Other))
		{
			continue;
		}
		++Checked;
		FString Why;
		const bool bSees = !bHideUnseen || EyesSee(Other, Eye, LookWay, Params, bLogEach ? &Why : nullptr);
		UE_CLOG(bLogEach, LogAedir, Log, TEXT("[OrbitSight] t %.3f %s at %.0f cm: %s%s"), World->GetRealTimeSeconds(), *GetNameSafe(Other), FVector::Dist(Other->GetActorLocation(), Eye), bSees ? TEXT("seen") : TEXT("not seen"), *Why);
		if (bSees)
		{
			LastSeenSeconds.Add(Other, Now);
			++Seen;
			continue;
		}
		const double* Last = LastSeenSeconds.Find(Other);
		const bool bWasOut = LeftOut.Contains(Other);
		if (bWasOut || !Last || Now - *Last > HideAfterSeconds)
		{
			NowOut.Add(Other);
		}
	}

	const bool bLog = CVarAedirOrbitCameraLog.GetValueOnGameThread() != 0;
	for (const TWeakObjectPtr<AActor>& Each : NowOut)
	{
		UE_CLOG(bLog && !LeftOut.Contains(Each), LogAedir, Log, TEXT("[OrbitSight] t %.3f %s left out (the eyes do not see it)"), Now, *GetNameSafe(Each.Get()));
	}
	for (const TWeakObjectPtr<AActor>& Each : LeftOut)
	{
		UE_CLOG(bLog && !NowOut.Contains(Each), LogAedir, Log, TEXT("[OrbitSight] t %.3f %s shown again (seen)"), Now, *GetNameSafe(Each.Get()));
	}
	UE_CLOG(bLog, LogAedir, Log, TEXT("[OrbitSight] t %.3f checked %d seen %d left out %d"), Now, Checked, Seen, NowOut.Num());
	LeftOut = MoveTemp(NowOut);

	// Hidden in this player's view only, so nothing the game itself does with them is touched; what each carries goes too.
	for (const TWeakObjectPtr<AActor>& Each : HiddenActors)
	{
		Controller->HiddenActors.Remove(Each.Get());
	}
	HiddenActors.Reset();
	for (const TWeakObjectPtr<AActor>& Each : LeftOut)
	{
		AActor* Creature = Each.Get();
		if (!Creature)
		{
			continue;
		}
		TArray<AActor*> Carried;
		Creature->GetAttachedActors(Carried, true, true);
		Carried.Add(Creature);
		for (AActor* Actor : Carried)
		{
			Controller->HiddenActors.AddUnique(Actor);
			HiddenActors.Add(Actor);
		}
	}
}

void UAedirOrbitCameraComponent::ShowAll()
{
	if (APlayerController* Controller = GetViewController())
	{
		for (const TWeakObjectPtr<AActor>& Each : HiddenActors)
		{
			Controller->HiddenActors.Remove(Each.Get());
		}
	}
	UE_CLOG(CVarAedirOrbitCameraLog.GetValueOnGameThread() != 0 && !LeftOut.IsEmpty(), LogAedir, Log, TEXT("[OrbitSight] all %d shown again, the orbit is home"), LeftOut.Num());
	HiddenActors.Reset();
	LeftOut.Reset();
	LastSeenSeconds.Reset();
	SightClock = 0.f;
	bSightStarted = false;
}
