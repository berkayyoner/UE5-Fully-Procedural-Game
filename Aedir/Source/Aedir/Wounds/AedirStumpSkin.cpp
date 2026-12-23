#include "Wounds/AedirStumpSkin.h"

#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "UObject/UObjectIterator.h"
#include "Wounds/AedirHitchLog.h"

namespace
{
	// aedir.StumpSections <mask> [hides]: shows only the stump skin's sections whose bit is set, and with hides 0 draws the
	// body's own skin round the joint again; to see which part of a stump shows what.
	FAutoConsoleCommandWithWorldAndArgs AedirStumpSections(TEXT("aedir.StumpSections"), TEXT("aedir.StumpSections <mask> [hides 0/1]: show only the stump skin sections whose bit is set; hides 0 draws the body's hidden skin."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const int32 Mask = Args.IsValidIndex(0) ? FCString::Atoi(*Args[0]) : -1;
			for (TObjectIterator<UProceduralMeshComponent> It; It; ++It)
			{
				if (It->GetWorld() != World || !It->ComponentTags.Contains(FName(TEXT("AedirStump"))))
				{
					continue;
				}
				for (int32 Section = 0; Section < It->GetNumSections(); ++Section)
				{
					It->SetMeshSectionVisible(Section, (Mask & (1 << Section)) != 0);
					const UMaterialInterface* Material = It->GetMaterial(Section);
					UE_LOG(LogTemp, Display, TEXT("[StumpSkin] %s section %d (%s): %s"), *It->GetClass()->GetName(), Section, Material ? *Material->GetName() : TEXT("none"), (Mask & (1 << Section)) ? TEXT("shown") : TEXT("hidden"));
				}
				if (Args.IsValidIndex(1))
				{
					if (USkeletalMeshComponent* Body = Cast<USkeletalMeshComponent>(It->GetAttachParent()))
					{
						Body->SetScalarParameterValueOnMaterials(TEXT("SeverHides"), FCString::Atof(*Args[1]));
					}
				}
			}
		}));
	TAutoConsoleVariable<int32> CVarAedirStumpFollow(TEXT("aedir.StumpFollow"), 1, TEXT("The stump's skin follows the body's bones (1), stays as it lay at the cut (0), or follows and logs how far it moved (2)."));
}

UAedirStumpSkinComponent::UAedirStumpSkinComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	// After the body's pose for the frame is known.
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
	bUseAsyncCooking = true;
}

void UAedirStumpSkinComponent::Follow(USkeletalMeshComponent* InBody, TArray<FPart>&& InParts, const TArray<FTransform>& InBonesAtCut)
{
	Body = InBody;
	Parts = MoveTemp(InParts);
	BonesAtCut = InBonesAtCut;
	if (InBody)
	{
		AddTickPrerequisiteComponent(InBody);
	}
}

void UAedirStumpSkinComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	AEDIR_HITCH_SCOPE("StumpSkin");
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	const USkeletalMeshComponent* Owner = Body.Get();
	const int32 Mode = CVarAedirStumpFollow.GetValueOnGameThread();
	if (!Owner || Parts.IsEmpty() || Mode == 0 || !Owner->WasRecentlyRendered(0.5f))
	{
		return;
	}
	// How each bone has moved since the cut, in the body's frame.
	const TArray<FTransform>& Now = Owner->GetComponentSpaceTransforms();
	if (Now.Num() != BonesAtCut.Num())
	{
		return;
	}
	TArray<FMatrix, TInlineAllocator<64>> Moved;
	Moved.SetNumUninitialized(Now.Num());
	TBitArray<> Known(false, Now.Num());
	const auto MovedBy = [&](int32 Bone) -> const FMatrix&
	{
		if (!Known[Bone])
		{
			Moved[Bone] = BonesAtCut[Bone].ToMatrixWithScale().Inverse() * Now[Bone].ToMatrixWithScale();
			Known[Bone] = true;
		}
		return Moved[Bone];
	};
	for (int32 Section = 0; Section < Parts.Num() && Section < GetNumSections(); ++Section)
	{
		const FPart& Part = Parts[Section];
		MovedPoints.SetNumUninitialized(Part.Points.Num());
		MovedNormals.SetNumUninitialized(Part.Points.Num());
		MovedTangents.SetNum(Part.Points.Num());
		for (int32 Index = 0; Index < Part.Points.Num(); ++Index)
		{
			FVector Point = FVector::ZeroVector;
			FVector Normal = FVector::ZeroVector;
			FVector Tangent = FVector::ZeroVector;
			const FIntVector4& Bones = Part.Bones[Index];
			const FVector4f& Weights = Part.Weights[Index];
			for (int32 Influence = 0; Influence < 4; ++Influence)
			{
				const float Weight = Weights[Influence];
				const int32 Bone = Bones[Influence];
				if (Weight <= 0.f || !Now.IsValidIndex(Bone))
				{
					continue;
				}
				const FMatrix& By = MovedBy(Bone);
				Point += By.TransformPosition(Part.Points[Index]) * Weight;
				Normal += By.TransformVector(Part.Normals[Index]) * Weight;
				Tangent += By.TransformVector(Part.Tangents[Index]) * Weight;
			}
			MovedPoints[Index] = Point;
			MovedNormals[Index] = Normal.GetSafeNormal();
			MovedTangents[Index].TangentX = Tangent.GetSafeNormal();
			MovedTangents[Index].bFlipTangentY = GetProcMeshSection(Section)->ProcVertexBuffer.IsValidIndex(Index) && GetProcMeshSection(Section)->ProcVertexBuffer[Index].Tangent.bFlipTangentY;
		}
		if (Mode == 2)
		{
			double Most = 0.0;
			for (int32 Index = 0; Index < Part.Points.Num(); ++Index)
			{
				Most = FMath::Max(Most, FVector::Dist(MovedPoints[Index], Part.Points[Index]));
			}
			UE_LOG(LogTemp, Display, TEXT("[StumpSkin] section %d of %d: %d points, moved %.2f cm at most"), Section, Parts.Num(), Part.Points.Num(), Most);
		}
		UpdateMeshSection(Section, MovedPoints, MovedNormals, TArray<FVector2D>(), TArray<FColor>(), MovedTangents);
	}
}
