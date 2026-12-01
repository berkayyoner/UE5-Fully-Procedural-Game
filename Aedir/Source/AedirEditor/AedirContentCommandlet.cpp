#include "AedirContentCommandlet.h"

#include "AedirEditor.h"
#include "AedirTestMapBuilder.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "UObject/SavePackage.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Items/AedirCatalogItem.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Npc/AedirNpc.h"
#include "Npc/AedirTrainingDummy.h"
#include "Editor.h"
#include "Engine/StaticMesh.h"
#include "PhysicsEngine/BodySetup.h"
#include "StaticMeshEditorSubsystem.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkinnedAssetCommon.h"
#include "Engine/Texture.h"
#include "Engine/Texture2D.h"
#include "Factories/SoundFactory.h"
#include "HAL/FileManager.h"
#include "Sound/SoundWave.h"
#include "Materials/MaterialExpressionTextureSample.h"
#include "Engine/World.h"
#include "FileHelpers.h"
#include "Game/AedirMenuGameMode.h"
#include "GameFramework/WorldSettings.h"
#include "MaterialEditingLibrary.h"
#include "MaterialShared.h"
#include "RHIGlobals.h"
#include "RenderingThread.h"
#include "Misc/PackageName.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionAppendVector.h"
#include "Materials/MaterialExpressionCameraPositionWS.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionDistance.h"
#include "Materials/MaterialExpressionDivide.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionLength.h"
#include "Materials/MaterialExpressionLinearInterpolate.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionMax.h"
#include "Materials/MaterialExpressionNoise.h"
#include "Materials/MaterialExpressionNormalize.h"
#include "Materials/MaterialExpressionOneMinus.h"
#include "Materials/MaterialExpressionSaturate.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSubtract.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace
{
	const TCHAR* const ContentFolder = TEXT("/Game/Aedir/Materials/");

	template <typename TExpression>
	TExpression* ContentNode(UMaterial* Material, int32 X, int32 Y)
	{
		return Cast<TExpression>(UMaterialEditingLibrary::CreateMaterialExpression(Material, TExpression::StaticClass(), X, Y));
	}

	UMaterialExpressionTextureSampleParameter2D* ContentTexture(UMaterial* Material, const TCHAR* Name, const TCHAR* Default, EMaterialSamplerType Sampler, int32 Y)
	{
		UMaterialExpressionTextureSampleParameter2D* Node = ContentNode<UMaterialExpressionTextureSampleParameter2D>(Material, -500, Y);
		Node->ParameterName = Name;
		Node->Texture = LoadObject<UTexture>(nullptr, Default);
		Node->SamplerType = Sampler;
		return Node;
	}

	// A package already on disk is saved again as it was rather than as rebuilt, so the old file goes before the new one is made.
	UPackage* ContentFreshPackage(const FString& PackageName)
	{
		const FString File = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
		if (IFileManager::Get().FileExists(*File))
		{
			IFileManager::Get().Delete(*File, false, true);
		}
		return CreatePackage(*PackageName);
	}

	UMaterial* ContentNewMaterial(const TCHAR* Name, TArray<UPackage*>& ToSave)
	{
		const FString PackageName = FString(ContentFolder) + Name;
		UPackage* Package = ContentFreshPackage(PackageName);
		UMaterial* Material = NewObject<UMaterial>(Package, Name, RF_Public | RF_Standalone | RF_Transactional);
		ToSave.Add(Package);
		return Material;
	}

	// Everything scanned has its base colour, its normals and its roughness in the red of a third map, its metal in the green.
	void ContentBuildScanned(TArray<UPackage*>& ToSave)
	{
		UMaterial* Material = ContentNewMaterial(TEXT("M_AedirScanned"), ToSave);
		Material->bUsedWithNanite = true;
		Material->bUsedWithStaticLighting = true;
		Material->bUsedWithSkeletalMesh = true;
		UMaterialExpressionTextureSampleParameter2D* Base = ContentTexture(Material, TEXT("BaseColor"), TEXT("/Engine/EngineMaterials/DefaultWhiteGrid.DefaultWhiteGrid"), SAMPLERTYPE_Color, -300);
		UMaterialExpressionTextureSampleParameter2D* Normal = ContentTexture(Material, TEXT("Normal"), TEXT("/Engine/EngineMaterials/DefaultNormal.DefaultNormal"), SAMPLERTYPE_Normal, 0);
		UMaterialExpressionTextureSampleParameter2D* Masks = ContentTexture(Material, TEXT("Masks"), TEXT("/Engine/EngineMaterials/DefaultWhiteGrid.DefaultWhiteGrid"), SAMPLERTYPE_Color, 300);
		UMaterialEditingLibrary::ConnectMaterialProperty(Base, TEXT("RGB"), MP_BaseColor);
		UMaterialEditingLibrary::ConnectMaterialProperty(Normal, TEXT("RGB"), MP_Normal);
		UMaterialEditingLibrary::ConnectMaterialProperty(Masks, TEXT("R"), MP_Roughness);
		UMaterialExpressionScalarParameter* MetalScale = ContentNode<UMaterialExpressionScalarParameter>(Material, -300, 450);
		MetalScale->ParameterName = TEXT("MetalScale");
		MetalScale->DefaultValue = 1.f;
		UMaterialExpressionMultiply* Metal = ContentNode<UMaterialExpressionMultiply>(Material, -150, 400);
		UMaterialEditingLibrary::ConnectMaterialExpressions(Masks, TEXT("G"), Metal, TEXT("A"));
		UMaterialEditingLibrary::ConnectMaterialExpressions(MetalScale, TEXT(""), Metal, TEXT("B"));
		UMaterialEditingLibrary::ConnectMaterialProperty(Metal, TEXT(""), MP_Metallic);
		UMaterialEditingLibrary::RecompileMaterial(Material);
		Material->MarkPackageDirty();
		UE_LOG(LogAedirEditor, Display, TEXT("Built M_AedirScanned."));
	}

	// A sole pressed in the ground, whose colour and strength the game sets: dust, mud, blood or water.
	// The game mirrors it for the left foot.
	UTexture2D* ContentBuildFootprintTexture(TArray<UPackage*>& ToSave, TArray<float>& OutPress)
	{
		constexpr int32 Width = 128;
		constexpr int32 Height = 256;
		// A bare right foot's print, toes at the top and the inner side on the left, across from its middle and down from the
		// toe end in shares of its length (26 of the 28 cm the print covers, 12 across): a round heel, the outer edge of the
		// foot running up from it, the ball broad across the front (wider than the heel, by half again, its inner side
		// further forward), and the five toes on their own just before it, the big one large and the four others in a row of
		// small pads close together, each further back. The arch on the inner side does not touch the ground. Each part is a
		// shape whose distance from its edge is known; the sole is them run softly into each other, and it presses in
		// deepest under the heel, the ball and the toes, softly at its edge.
		// A heel as narrow as the ball was round, and a ball laid straight across, made a fan and read as a duck's foot.
		constexpr float FootLengthCm = 26.f;
		constexpr float PrintWidthCm = 12.f;
		constexpr float PrintLengthCm = 28.f;
		constexpr float EdgeSoftCm = 0.7f;
		const auto Ellipse = [](const FVector2f& At, const FVector2f& Middle, const FVector2f& Radius, float Turn)
		{
			const FVector2f Off = At - Middle;
			const float Cos = FMath::Cos(Turn);
			const float Sin = FMath::Sin(Turn);
			const FVector2f Scaled((Off.X * Cos + Off.Y * Sin) / Radius.X, (-Off.X * Sin + Off.Y * Cos) / Radius.Y);
			return (Scaled.Size() - 1.f) * FMath::Min(Radius.X, Radius.Y);
		};
		// Round at both ends, as wide as RadiusFrom at From and RadiusTo at To.
		const auto Capsule = [](const FVector2f& At, const FVector2f& From, const FVector2f& To, float RadiusFrom, float RadiusTo)
		{
			const FVector2f Along = To - From;
			const float Share = FMath::Clamp(FVector2f::DotProduct(At - From, Along) / FMath::Max(Along.SizeSquared(), KINDA_SMALL_NUMBER), 0.f, 1.f);
			return (At - (From + Along * Share)).Size() - FMath::Lerp(RadiusFrom, RadiusTo, Share);
		};
		const auto SoftMin = [](float A, float B, float Soft)
		{
			const float H = FMath::Max(Soft - FMath::Abs(A - B), 0.f) / Soft;
			return FMath::Min(A, B) - H * H * Soft * 0.25f;
		};
		struct FToe
		{
			FVector2f Middle;
			FVector2f Radius;
			float Turn;
			float Press;
		};
		static const FToe Toes[] = {
			{ { -0.080f, 0.098f }, { 0.060f, 0.078f }, -0.12f, 1.f },
			{ { -0.003f, 0.118f }, { 0.037f, 0.047f }, -0.05f, 0.8f },
			{ { 0.054f, 0.140f }, { 0.035f, 0.043f }, 0.05f, 0.75f },
			{ { 0.103f, 0.170f }, { 0.033f, 0.040f }, 0.18f, 0.7f },
			{ { 0.144f, 0.209f }, { 0.030f, 0.036f }, 0.3f, 0.65f },
		};

		TArray<uint8> Pixels;
		Pixels.SetNumZeroed(Width * Height);
		OutPress.SetNumZeroed(Width * Height);
		FRandomStream Random(7);
		for (int32 Y = 0; Y < Height; ++Y)
		{
			for (int32 X = 0; X < Width; ++X)
			{
				// Where this texel is on the foot, in shares of its length.
				const FVector2f At(((X + 0.5f) / Width - 0.5f) * PrintWidthCm / FootLengthCm, ((Y + 0.5f) / Height * PrintLengthCm - (PrintLengthCm - FootLengthCm) * 0.5f) / FootLengthCm);
				const float HeelEdge = Ellipse(At, { 0.018f, 0.85f }, { 0.12f, 0.142f }, 0.f);
				const float OuterEdge = Capsule(At, { 0.068f, 0.74f }, { 0.105f, 0.42f }, 0.08f, 0.07f);
				const float BallEdge = Capsule(At, { -0.088f, 0.282f }, { 0.112f, 0.33f }, 0.098f, 0.074f);
				float Nearest = SoftMin(SoftMin(HeelEdge, OuterEdge, 0.12f), BallEdge, 0.16f);
				float ToePress = 0.f;
				for (const FToe& Toe : Toes)
				{
					const float ToeEdge = Ellipse(At, Toe.Middle, Toe.Radius, Toe.Turn);
					if (ToeEdge < Nearest)
					{
						Nearest = ToeEdge;
						ToePress = Toe.Press;
					}
				}
				if (Nearest >= 0.f)
				{
					continue;
				}
				const float Edge = FMath::SmoothStep(0.f, EdgeSoftCm / FootLengthCm, -Nearest);
				const float Heel = FMath::Max(1.f - FVector2f((At.X - 0.02f) / 0.11f, (At.Y - 0.87f) / 0.11f).Size(), 0.f);
				const float Ball = FMath::Max(1.f - FVector2f((At.X + 0.07f) / 0.11f, (At.Y - 0.29f) / 0.08f).Size(), 0.f);
				const float Press = Edge * (0.55f + 0.45f * FMath::Max3(Heel, Ball, ToePress));
				const float Grain = Random.FRandRange(0.88f, 1.f);
				Pixels[Y * Width + X] = static_cast<uint8>(FMath::Clamp(Press * Grain, 0.f, 1.f) * 255.f);
				OutPress[Y * Width + X] = FMath::Clamp(Press * Grain, 0.f, 1.f);
			}
		}

		const FString PackageName = FString(ContentFolder) + TEXT("T_Footprint");
		UPackage* Package = ContentFreshPackage(PackageName);
		UTexture2D* Texture = NewObject<UTexture2D>(Package, TEXT("T_Footprint"), RF_Public | RF_Standalone | RF_Transactional);
		Texture->Source.Init(Width, Height, 1, 1, TSF_G8, Pixels.GetData());
		Texture->SRGB = false;
		Texture->CompressionSettings = TC_Grayscale;
		Texture->AddressX = TA_Clamp;
		Texture->AddressY = TA_Clamp;
		Texture->PostEditChange();
		Texture->MarkPackageDirty();
		ToSave.Add(Package);
		return Texture;
	}

	// How the ground lies where the sole pressed into it, as a normal map: the print sunk FootprintDentCm deep, its walls
	// softened over FootprintWallCm, so the light catches the far wall and the near one lies in shadow. Same size and
	// layout as the sole's own texture, toes at the top.
	UTexture2D* ContentBuildFootprintNormal(TArray<UPackage*>& ToSave, const TArray<float>& Press)
	{
		constexpr int32 Width = 128;
		constexpr int32 Height = 256;
		constexpr float PrintWidthCm = 12.f;
		constexpr float PrintLengthCm = 28.f;
		constexpr float FootprintDentCm = 2.5f;
		constexpr float FootprintWallCm = 0.5f;
		const float TexelX = PrintWidthCm / Width;
		const float TexelY = PrintLengthCm / Height;
		// The pressed share blurred out over the wall, twice each way, then sunk: deeper where it pressed harder.
		TArray<float> Depth = Press;
		TArray<float> Pass;
		Pass.SetNumZeroed(Width * Height);
		const int32 RadiusX = FMath::Max(FMath::RoundToInt(FootprintWallCm / TexelX), 1);
		const int32 RadiusY = FMath::Max(FMath::RoundToInt(FootprintWallCm / TexelY), 1);
		for (int32 Round = 0; Round < 2; ++Round)
		{
			for (int32 Y = 0; Y < Height; ++Y)
			{
				for (int32 X = 0; X < Width; ++X)
				{
					float Sum = 0.f;
					for (int32 D = -RadiusX; D <= RadiusX; ++D)
					{
						Sum += Depth[Y * Width + FMath::Clamp(X + D, 0, Width - 1)];
					}
					Pass[Y * Width + X] = Sum / (2 * RadiusX + 1);
				}
			}
			for (int32 Y = 0; Y < Height; ++Y)
			{
				for (int32 X = 0; X < Width; ++X)
				{
					float Sum = 0.f;
					for (int32 D = -RadiusY; D <= RadiusY; ++D)
					{
						Sum += Pass[FMath::Clamp(Y + D, 0, Height - 1) * Width + X];
					}
					Depth[Y * Width + X] = Sum / (2 * RadiusY + 1);
				}
			}
		}
		TArray<uint8> Pixels;
		Pixels.SetNumZeroed(Width * Height * 4);
		for (int32 Y = 0; Y < Height; ++Y)
		{
			for (int32 X = 0; X < Width; ++X)
			{
				// The ground's height, down into the print, and how it slopes along U (across) and V (down from the toes).
				const auto HeightAt = [&](int32 AtX, int32 AtY) { return -Depth[FMath::Clamp(AtY, 0, Height - 1) * Width + FMath::Clamp(AtX, 0, Width - 1)] * FootprintDentCm; };
				const float SlopeU = (HeightAt(X + 1, Y) - HeightAt(X - 1, Y)) / (2.f * TexelX);
				const float SlopeV = (HeightAt(X, Y + 1) - HeightAt(X, Y - 1)) / (2.f * TexelY);
				const FVector3f Normal = FVector3f(-SlopeU, -SlopeV, 1.f).GetSafeNormal();
				uint8* Texel = &Pixels[(Y * Width + X) * 4];
				Texel[0] = static_cast<uint8>(FMath::Clamp(Normal.Z * 0.5f + 0.5f, 0.f, 1.f) * 255.f);
				Texel[1] = static_cast<uint8>(FMath::Clamp(Normal.Y * 0.5f + 0.5f, 0.f, 1.f) * 255.f);
				Texel[2] = static_cast<uint8>(FMath::Clamp(Normal.X * 0.5f + 0.5f, 0.f, 1.f) * 255.f);
				Texel[3] = 255;
			}
		}
		const FString PackageName = FString(ContentFolder) + TEXT("T_FootprintNormal");
		UPackage* Package = ContentFreshPackage(PackageName);
		UTexture2D* Texture = NewObject<UTexture2D>(Package, TEXT("T_FootprintNormal"), RF_Public | RF_Standalone | RF_Transactional);
		Texture->Source.Init(Width, Height, 1, 1, TSF_BGRA8, Pixels.GetData());
		Texture->SRGB = false;
		Texture->CompressionSettings = TC_Normalmap;
		Texture->AddressX = TA_Clamp;
		Texture->AddressY = TA_Clamp;
		Texture->PostEditChange();
		Texture->MarkPackageDirty();
		ToSave.Add(Package);
		return Texture;
	}

	void ContentBuildFootprint(TArray<UPackage*>& ToSave)
	{
		TArray<float> Press;
		UTexture2D* Sole = ContentBuildFootprintTexture(ToSave, Press);
		UTexture2D* Dent = ContentBuildFootprintNormal(ToSave, Press);
		UMaterial* Material = ContentNewMaterial(TEXT("M_Footprint"), ToSave);
		Material->MaterialDomain = MD_DeferredDecal;
		Material->BlendMode = BLEND_Translucent;

		// A decal's own U runs along its length (here the way the foot points, from the heel to the toes) and its V across (to
		// the walker's right), the other way round from the drawing of the sole: its U across and its V down from the toes.
		// Read straight, the sole was laid on its side, its length squeezed into the print's width and its width drawn out
		// along it, a hoof's or a duck's shape. It is read turned: across from the decal's V, down it from the decal's U.
		// Mirror 1 turns the right foot's print into a left one.
		UMaterialExpressionTextureCoordinate* Coord = ContentNode<UMaterialExpressionTextureCoordinate>(Material, -1200, 0);
		UMaterialExpressionComponentMask* U = ContentNode<UMaterialExpressionComponentMask>(Material, -1000, -60);
		U->R = true;
		U->G = false;
		U->B = false;
		U->A = false;
		UMaterialEditingLibrary::ConnectMaterialExpressions(Coord, TEXT(""), U, TEXT(""));
		UMaterialExpressionComponentMask* V = ContentNode<UMaterialExpressionComponentMask>(Material, -1000, 60);
		V->R = false;
		V->G = true;
		V->B = false;
		V->A = false;
		UMaterialEditingLibrary::ConnectMaterialExpressions(Coord, TEXT(""), V, TEXT(""));
		UMaterialExpressionScalarParameter* Mirror = ContentNode<UMaterialExpressionScalarParameter>(Material, -1000, -200);
		Mirror->ParameterName = TEXT("Mirror");
		Mirror->DefaultValue = 0.f;
		UMaterialExpressionOneMinus* Flipped = ContentNode<UMaterialExpressionOneMinus>(Material, -850, -120);
		UMaterialEditingLibrary::ConnectMaterialExpressions(V, TEXT(""), Flipped, TEXT(""));
		UMaterialExpressionLinearInterpolate* Across = ContentNode<UMaterialExpressionLinearInterpolate>(Material, -700, -100);
		UMaterialEditingLibrary::ConnectMaterialExpressions(V, TEXT(""), Across, TEXT("A"));
		UMaterialEditingLibrary::ConnectMaterialExpressions(Flipped, TEXT(""), Across, TEXT("B"));
		UMaterialEditingLibrary::ConnectMaterialExpressions(Mirror, TEXT(""), Across, TEXT("Alpha"));
		UMaterialExpressionOneMinus* Down = ContentNode<UMaterialExpressionOneMinus>(Material, -850, 60);
		UMaterialEditingLibrary::ConnectMaterialExpressions(U, TEXT(""), Down, TEXT(""));
		UMaterialExpressionAppendVector* Uv = ContentNode<UMaterialExpressionAppendVector>(Material, -550, 0);
		UMaterialEditingLibrary::ConnectMaterialExpressions(Across, TEXT(""), Uv, TEXT("A"));
		UMaterialEditingLibrary::ConnectMaterialExpressions(Down, TEXT(""), Uv, TEXT("B"));
		UMaterialExpressionTextureSample* Sample = ContentNode<UMaterialExpressionTextureSample>(Material, -400, 0);
		Sample->Texture = Sole;
		Sample->SamplerType = SAMPLERTYPE_LinearGrayscale;
		UMaterialEditingLibrary::ConnectMaterialExpressions(Uv, TEXT(""), Sample, TEXT("UVs"));

		UMaterialExpressionScalarParameter* Strength = ContentNode<UMaterialExpressionScalarParameter>(Material, -200, 200);
		Strength->ParameterName = TEXT("Strength");
		Strength->DefaultValue = 0.6f;
		// Depth 1 is a print pressed fully into soft ground, 0 none (stone); the game sets it for the ground. A dent shows
		// however faint the colour is: the print is laid on as strongly as its depth asks (DentShare of it), at the least.
		UMaterialExpressionScalarParameter* Depth = ContentNode<UMaterialExpressionScalarParameter>(Material, -400, 400);
		Depth->ParameterName = TEXT("Depth");
		Depth->DefaultValue = 1.f;
		UMaterialExpressionConstant* DentShare = ContentNode<UMaterialExpressionConstant>(Material, -400, 500);
		DentShare->R = 0.8f;
		UMaterialExpressionMultiply* DentOpacity = ContentNode<UMaterialExpressionMultiply>(Material, -250, 450);
		UMaterialEditingLibrary::ConnectMaterialExpressions(Depth, TEXT(""), DentOpacity, TEXT("A"));
		UMaterialEditingLibrary::ConnectMaterialExpressions(DentShare, TEXT(""), DentOpacity, TEXT("B"));
		UMaterialExpressionMax* Laid = ContentNode<UMaterialExpressionMax>(Material, -100, 300);
		UMaterialEditingLibrary::ConnectMaterialExpressions(Strength, TEXT(""), Laid, TEXT("A"));
		UMaterialEditingLibrary::ConnectMaterialExpressions(DentOpacity, TEXT(""), Laid, TEXT("B"));
		UMaterialExpressionMultiply* Opacity = ContentNode<UMaterialExpressionMultiply>(Material, 0, 100);
		UMaterialEditingLibrary::ConnectMaterialExpressions(Sample, TEXT("R"), Opacity, TEXT("A"));
		UMaterialEditingLibrary::ConnectMaterialExpressions(Laid, TEXT(""), Opacity, TEXT("B"));
		UMaterialEditingLibrary::ConnectMaterialProperty(Opacity, TEXT(""), MP_Opacity);

		// The dent: the normal map read at the same place and turned as the sole is: the decal's first slope is along it
		// towards the toes (the map's slope down from them, turned round), its second across to the right (the map's slope
		// across, the other way for a mirrored print), both as steep as the depth has them.
		UMaterialExpressionTextureSample* DentSample = ContentNode<UMaterialExpressionTextureSample>(Material, -400, 650);
		DentSample->Texture = Dent;
		DentSample->SamplerType = SAMPLERTYPE_Normal;
		UMaterialEditingLibrary::ConnectMaterialExpressions(Uv, TEXT(""), DentSample, TEXT("UVs"));
		UMaterialExpressionConstant* MinusTwo = ContentNode<UMaterialExpressionConstant>(Material, -550, 800);
		MinusTwo->R = -2.f;
		UMaterialExpressionMultiply* MirrorTwice = ContentNode<UMaterialExpressionMultiply>(Material, -400, 850);
		UMaterialEditingLibrary::ConnectMaterialExpressions(Mirror, TEXT(""), MirrorTwice, TEXT("A"));
		UMaterialEditingLibrary::ConnectMaterialExpressions(MinusTwo, TEXT(""), MirrorTwice, TEXT("B"));
		UMaterialExpressionConstant* One = ContentNode<UMaterialExpressionConstant>(Material, -400, 950);
		One->R = 1.f;
		UMaterialExpressionAdd* MirrorSign = ContentNode<UMaterialExpressionAdd>(Material, -250, 900);
		UMaterialEditingLibrary::ConnectMaterialExpressions(MirrorTwice, TEXT(""), MirrorSign, TEXT("A"));
		UMaterialEditingLibrary::ConnectMaterialExpressions(One, TEXT(""), MirrorSign, TEXT("B"));
		UMaterialExpressionMultiply* SlopeAcross = ContentNode<UMaterialExpressionMultiply>(Material, -100, 650);
		UMaterialEditingLibrary::ConnectMaterialExpressions(DentSample, TEXT("R"), SlopeAcross, TEXT("A"));
		UMaterialEditingLibrary::ConnectMaterialExpressions(MirrorSign, TEXT(""), SlopeAcross, TEXT("B"));
		UMaterialExpressionConstant* MinusOne = ContentNode<UMaterialExpressionConstant>(Material, -250, 600);
		MinusOne->R = -1.f;
		UMaterialExpressionMultiply* SlopeAlong = ContentNode<UMaterialExpressionMultiply>(Material, -100, 560);
		UMaterialEditingLibrary::ConnectMaterialExpressions(DentSample, TEXT("G"), SlopeAlong, TEXT("A"));
		UMaterialEditingLibrary::ConnectMaterialExpressions(MinusOne, TEXT(""), SlopeAlong, TEXT("B"));
		UMaterialExpressionAppendVector* Slopes = ContentNode<UMaterialExpressionAppendVector>(Material, 50, 700);
		UMaterialEditingLibrary::ConnectMaterialExpressions(SlopeAlong, TEXT(""), Slopes, TEXT("A"));
		UMaterialEditingLibrary::ConnectMaterialExpressions(SlopeAcross, TEXT(""), Slopes, TEXT("B"));
		// Laid over the ground's own normal by a translucent decal, a slope shows only as steep as half of it: it is made the
		// steeper for that, so the walls of the print catch the light and its floor lies in their shadow.
		UMaterialExpressionConstant* Steepen = ContentNode<UMaterialExpressionConstant>(Material, 50, 850);
		Steepen->R = 1.6f;
		UMaterialExpressionMultiply* DeepSlope = ContentNode<UMaterialExpressionMultiply>(Material, 120, 800);
		UMaterialEditingLibrary::ConnectMaterialExpressions(Depth, TEXT(""), DeepSlope, TEXT("A"));
		UMaterialEditingLibrary::ConnectMaterialExpressions(Steepen, TEXT(""), DeepSlope, TEXT("B"));
		UMaterialExpressionMultiply* Steep = ContentNode<UMaterialExpressionMultiply>(Material, 200, 700);
		UMaterialEditingLibrary::ConnectMaterialExpressions(Slopes, TEXT(""), Steep, TEXT("A"));
		UMaterialEditingLibrary::ConnectMaterialExpressions(DeepSlope, TEXT(""), Steep, TEXT("B"));
		UMaterialExpressionAppendVector* Whole = ContentNode<UMaterialExpressionAppendVector>(Material, 350, 700);
		UMaterialEditingLibrary::ConnectMaterialExpressions(Steep, TEXT(""), Whole, TEXT("A"));
		UMaterialEditingLibrary::ConnectMaterialExpressions(DentSample, TEXT("B"), Whole, TEXT("B"));
		UMaterialExpressionNormalize* DentNormal = ContentNode<UMaterialExpressionNormalize>(Material, 500, 700);
		UMaterialEditingLibrary::ConnectMaterialExpressions(Whole, TEXT(""), DentNormal, TEXT(""));
		UMaterialEditingLibrary::ConnectMaterialProperty(DentNormal, TEXT(""), MP_Normal);

		UMaterialExpressionVectorParameter* Color = ContentNode<UMaterialExpressionVectorParameter>(Material, 250, 0);
		Color->ParameterName = TEXT("Color");
		Color->DefaultValue = FLinearColor(0.08f, 0.06f, 0.04f);
		UMaterialEditingLibrary::ConnectMaterialProperty(Color, TEXT(""), MP_BaseColor);

		UMaterialExpressionScalarParameter* Roughness = ContentNode<UMaterialExpressionScalarParameter>(Material, 250, 150);
		Roughness->ParameterName = TEXT("Roughness");
		Roughness->DefaultValue = 0.9f;
		UMaterialEditingLibrary::ConnectMaterialProperty(Roughness, TEXT(""), MP_Roughness);

		UMaterialEditingLibrary::RecompileMaterial(Material);
		Material->MarkPackageDirty();
		UE_LOG(LogAedirEditor, Display, TEXT("Built M_Footprint."));
	}

	// A drop or a flake: a soft spot on a plane, stretched by the game as far as it likes. Colour and strength are set by the game.
	void ContentBuildPrecip(TArray<UPackage*>& ToSave)
	{
		UMaterial* Material = ContentNewMaterial(TEXT("M_AedirPrecip"), ToSave);
		Material->BlendMode = BLEND_Translucent;
		Material->SetShadingModel(MSM_Unlit);
		Material->TwoSided = true;
		Material->bUsedWithInstancedStaticMeshes = true;

		UMaterialExpressionTextureCoordinate* Coord = ContentNode<UMaterialExpressionTextureCoordinate>(Material, -1000, 0);
		UMaterialExpressionConstant* Half = ContentNode<UMaterialExpressionConstant>(Material, -1000, 200);
		Half->R = 0.5f;
		UMaterialExpressionSubtract* Centered = ContentNode<UMaterialExpressionSubtract>(Material, -800, 100);
		UMaterialEditingLibrary::ConnectMaterialExpressions(Coord, TEXT(""), Centered, TEXT("A"));
		UMaterialEditingLibrary::ConnectMaterialExpressions(Half, TEXT(""), Centered, TEXT("B"));
		UMaterialExpressionConstant* Grow = ContentNode<UMaterialExpressionConstant>(Material, -800, 300);
		Grow->R = 2.f;
		UMaterialExpressionMultiply* Scaled = ContentNode<UMaterialExpressionMultiply>(Material, -600, 200);
		UMaterialEditingLibrary::ConnectMaterialExpressions(Centered, TEXT(""), Scaled, TEXT("A"));
		UMaterialEditingLibrary::ConnectMaterialExpressions(Grow, TEXT(""), Scaled, TEXT("B"));
		UMaterialExpressionLength* Length = ContentNode<UMaterialExpressionLength>(Material, -400, 200);
		UMaterialEditingLibrary::ConnectMaterialExpressions(Scaled, TEXT(""), Length, TEXT(""));
		UMaterialExpressionOneMinus* Inside = ContentNode<UMaterialExpressionOneMinus>(Material, -250, 200);
		UMaterialEditingLibrary::ConnectMaterialExpressions(Length, TEXT(""), Inside, TEXT(""));
		UMaterialExpressionSaturate* Shape = ContentNode<UMaterialExpressionSaturate>(Material, -100, 200);
		UMaterialEditingLibrary::ConnectMaterialExpressions(Inside, TEXT(""), Shape, TEXT(""));
		UMaterialExpressionScalarParameter* Strength = ContentNode<UMaterialExpressionScalarParameter>(Material, -100, 350);
		Strength->ParameterName = TEXT("Strength");
		Strength->DefaultValue = 0.5f;
		UMaterialExpressionMultiply* Opacity = ContentNode<UMaterialExpressionMultiply>(Material, 100, 250);
		UMaterialEditingLibrary::ConnectMaterialExpressions(Shape, TEXT(""), Opacity, TEXT("A"));
		UMaterialEditingLibrary::ConnectMaterialExpressions(Strength, TEXT(""), Opacity, TEXT("B"));
		UMaterialEditingLibrary::ConnectMaterialProperty(Opacity, TEXT(""), MP_Opacity);
		UMaterialExpressionVectorParameter* Color = ContentNode<UMaterialExpressionVectorParameter>(Material, 100, 0);
		Color->ParameterName = TEXT("Color");
		Color->DefaultValue = FLinearColor(0.6f, 0.65f, 0.7f);
		UMaterialEditingLibrary::ConnectMaterialProperty(Color, TEXT(""), MP_EmissiveColor);
		UMaterialEditingLibrary::RecompileMaterial(Material);
		Material->MarkPackageDirty();
		UE_LOG(LogAedirEditor, Display, TEXT("Built M_AedirPrecip."));
	}

	// A lightning channel: light added to the sky, bright down the middle of a strip and fading out to either side, whole along
	// its length so strips laid end to end read as one line. Colour and strength are set by the game.
	void ContentBuildBolt(TArray<UPackage*>& ToSave)
	{
		UMaterial* Material = ContentNewMaterial(TEXT("M_AedirBolt"), ToSave);
		Material->BlendMode = BLEND_Additive;
		Material->SetShadingModel(MSM_Unlit);
		Material->TwoSided = true;
		Material->bUsedWithInstancedStaticMeshes = true;

		UMaterialExpressionTextureCoordinate* Coord = ContentNode<UMaterialExpressionTextureCoordinate>(Material, -1200, 0);
		UMaterialExpressionComponentMask* Across = ContentNode<UMaterialExpressionComponentMask>(Material, -1000, 0);
		Across->R = false;
		Across->G = true;
		Across->B = false;
		Across->A = false;
		UMaterialEditingLibrary::ConnectMaterialExpressions(Coord, TEXT(""), Across, TEXT(""));
		UMaterialExpressionConstant* Half = ContentNode<UMaterialExpressionConstant>(Material, -1000, 200);
		Half->R = 0.5f;
		UMaterialExpressionSubtract* Centered = ContentNode<UMaterialExpressionSubtract>(Material, -800, 100);
		UMaterialEditingLibrary::ConnectMaterialExpressions(Across, TEXT(""), Centered, TEXT("A"));
		UMaterialEditingLibrary::ConnectMaterialExpressions(Half, TEXT(""), Centered, TEXT("B"));
		UMaterialExpressionConstant* Grow = ContentNode<UMaterialExpressionConstant>(Material, -800, 300);
		Grow->R = 2.f;
		UMaterialExpressionMultiply* Scaled = ContentNode<UMaterialExpressionMultiply>(Material, -600, 200);
		UMaterialEditingLibrary::ConnectMaterialExpressions(Centered, TEXT(""), Scaled, TEXT("A"));
		UMaterialEditingLibrary::ConnectMaterialExpressions(Grow, TEXT(""), Scaled, TEXT("B"));
		UMaterialExpressionLength* Off = ContentNode<UMaterialExpressionLength>(Material, -400, 200);
		UMaterialEditingLibrary::ConnectMaterialExpressions(Scaled, TEXT(""), Off, TEXT(""));
		UMaterialExpressionOneMinus* Inside = ContentNode<UMaterialExpressionOneMinus>(Material, -250, 200);
		UMaterialEditingLibrary::ConnectMaterialExpressions(Off, TEXT(""), Inside, TEXT(""));
		UMaterialExpressionSaturate* Shape = ContentNode<UMaterialExpressionSaturate>(Material, -100, 200);
		UMaterialEditingLibrary::ConnectMaterialExpressions(Inside, TEXT(""), Shape, TEXT(""));
		// Cubed: a thin hot core and a soft glow round it.
		UMaterialExpressionMultiply* Square = ContentNode<UMaterialExpressionMultiply>(Material, 50, 200);
		UMaterialEditingLibrary::ConnectMaterialExpressions(Shape, TEXT(""), Square, TEXT("A"));
		UMaterialEditingLibrary::ConnectMaterialExpressions(Shape, TEXT(""), Square, TEXT("B"));
		UMaterialExpressionMultiply* Cube = ContentNode<UMaterialExpressionMultiply>(Material, 200, 200);
		UMaterialEditingLibrary::ConnectMaterialExpressions(Square, TEXT(""), Cube, TEXT("A"));
		UMaterialEditingLibrary::ConnectMaterialExpressions(Shape, TEXT(""), Cube, TEXT("B"));
		UMaterialExpressionScalarParameter* Strength = ContentNode<UMaterialExpressionScalarParameter>(Material, 200, 350);
		Strength->ParameterName = TEXT("Strength");
		Strength->DefaultValue = 1.f;
		UMaterialExpressionMultiply* Lit = ContentNode<UMaterialExpressionMultiply>(Material, 350, 250);
		UMaterialEditingLibrary::ConnectMaterialExpressions(Cube, TEXT(""), Lit, TEXT("A"));
		UMaterialEditingLibrary::ConnectMaterialExpressions(Strength, TEXT(""), Lit, TEXT("B"));
		UMaterialExpressionVectorParameter* Color = ContentNode<UMaterialExpressionVectorParameter>(Material, 350, 0);
		Color->ParameterName = TEXT("Color");
		Color->DefaultValue = FLinearColor(20.f, 22.f, 30.f);
		UMaterialExpressionMultiply* Glow = ContentNode<UMaterialExpressionMultiply>(Material, 500, 100);
		UMaterialEditingLibrary::ConnectMaterialExpressions(Color, TEXT(""), Glow, TEXT("A"));
		UMaterialEditingLibrary::ConnectMaterialExpressions(Lit, TEXT(""), Glow, TEXT("B"));
		UMaterialEditingLibrary::ConnectMaterialProperty(Glow, TEXT(""), MP_EmissiveColor);
		UMaterialEditingLibrary::RecompileMaterial(Material);
		Material->MarkPackageDirty();
		UE_LOG(LogAedirEditor, Display, TEXT("Built M_AedirBolt."));
	}

	// Rain on everything round the viewer, laid as two decals from above: one darkens what it falls on as water soaks it, the
	// other makes it shine, more in some patches than others. Both fade out towards the edge of the box round the eye.
	UMaterialExpression* ContentWetFade(UMaterial* Material)
	{
		UMaterialExpressionWorldPosition* World = ContentNode<UMaterialExpressionWorldPosition>(Material, -1200, 400);
		UMaterialExpressionCameraPositionWS* Eye = ContentNode<UMaterialExpressionCameraPositionWS>(Material, -1200, 520);
		UMaterialExpressionDistance* Off = ContentNode<UMaterialExpressionDistance>(Material, -1000, 450);
		UMaterialEditingLibrary::ConnectMaterialExpressions(World, TEXT(""), Off, TEXT("A"));
		UMaterialEditingLibrary::ConnectMaterialExpressions(Eye, TEXT(""), Off, TEXT("B"));
		UMaterialExpressionScalarParameter* Reach = ContentNode<UMaterialExpressionScalarParameter>(Material, -1000, 600);
		Reach->ParameterName = TEXT("ReachCm");
		Reach->DefaultValue = 12000.f;
		UMaterialExpressionDivide* Share = ContentNode<UMaterialExpressionDivide>(Material, -800, 500);
		UMaterialEditingLibrary::ConnectMaterialExpressions(Off, TEXT(""), Share, TEXT("A"));
		UMaterialEditingLibrary::ConnectMaterialExpressions(Reach, TEXT(""), Share, TEXT("B"));
		UMaterialExpressionOneMinus* Near = ContentNode<UMaterialExpressionOneMinus>(Material, -650, 500);
		UMaterialEditingLibrary::ConnectMaterialExpressions(Share, TEXT(""), Near, TEXT(""));
		UMaterialExpressionMultiply* Steep = ContentNode<UMaterialExpressionMultiply>(Material, -500, 500);
		UMaterialEditingLibrary::ConnectMaterialExpressions(Near, TEXT(""), Steep, TEXT("A"));
		UMaterialExpressionConstant* Four = ContentNode<UMaterialExpressionConstant>(Material, -650, 620);
		Four->R = 4.f;
		UMaterialEditingLibrary::ConnectMaterialExpressions(Four, TEXT(""), Steep, TEXT("B"));
		UMaterialExpressionSaturate* Fade = ContentNode<UMaterialExpressionSaturate>(Material, -350, 500);
		UMaterialEditingLibrary::ConnectMaterialExpressions(Steep, TEXT(""), Fade, TEXT(""));
		UMaterialExpressionScalarParameter* Strength = ContentNode<UMaterialExpressionScalarParameter>(Material, -350, 650);
		Strength->ParameterName = TEXT("Strength");
		Strength->DefaultValue = 0.f;
		UMaterialExpressionMultiply* Amount = ContentNode<UMaterialExpressionMultiply>(Material, -200, 550);
		UMaterialEditingLibrary::ConnectMaterialExpressions(Fade, TEXT(""), Amount, TEXT("A"));
		UMaterialEditingLibrary::ConnectMaterialExpressions(Strength, TEXT(""), Amount, TEXT("B"));
		return Amount;
	}

	void ContentBuildWet(TArray<UPackage*>& ToSave)
	{
		{
			UMaterial* Material = ContentNewMaterial(TEXT("M_AedirWetDarken"), ToSave);
			Material->MaterialDomain = MD_DeferredDecal;
			Material->BlendMode = BLEND_Translucent;
			UMaterialExpressionVectorParameter* Soaked = ContentNode<UMaterialExpressionVectorParameter>(Material, -200, 0);
			Soaked->ParameterName = TEXT("Color");
			Soaked->DefaultValue = FLinearColor(0.f, 0.f, 0.f);
			UMaterialEditingLibrary::ConnectMaterialProperty(Soaked, TEXT(""), MP_BaseColor);
			UMaterialEditingLibrary::ConnectMaterialProperty(ContentWetFade(Material), TEXT(""), MP_Opacity);
			UMaterialEditingLibrary::RecompileMaterial(Material);
			Material->MarkPackageDirty();
		}
		{
			UMaterial* Material = ContentNewMaterial(TEXT("M_AedirWetGloss"), ToSave);
			Material->MaterialDomain = MD_DeferredDecal;
			Material->BlendMode = BLEND_Translucent;
			UMaterialExpressionScalarParameter* Shine = ContentNode<UMaterialExpressionScalarParameter>(Material, -200, 0);
			Shine->ParameterName = TEXT("Roughness");
			Shine->DefaultValue = 0.08f;
			UMaterialEditingLibrary::ConnectMaterialProperty(Shine, TEXT(""), MP_Roughness);
			// Patches a few metres across where the water lies thicker.
			UMaterialExpressionNoise* Patches = ContentNode<UMaterialExpressionNoise>(Material, -500, 250);
			Patches->Scale = 0.004f;
			Patches->Levels = 3;
			Patches->OutputMin = 0.f;
			Patches->OutputMax = 1.f;
			UMaterialExpressionConstant* Least = ContentNode<UMaterialExpressionConstant>(Material, -500, 150);
			Least->R = 0.55f;
			UMaterialExpressionConstant* Most = ContentNode<UMaterialExpressionConstant>(Material, -500, 200);
			Most->R = 1.f;
			UMaterialExpressionLinearInterpolate* Lying = ContentNode<UMaterialExpressionLinearInterpolate>(Material, -300, 200);
			UMaterialEditingLibrary::ConnectMaterialExpressions(Least, TEXT(""), Lying, TEXT("A"));
			UMaterialEditingLibrary::ConnectMaterialExpressions(Most, TEXT(""), Lying, TEXT("B"));
			UMaterialEditingLibrary::ConnectMaterialExpressions(Patches, TEXT(""), Lying, TEXT("Alpha"));
			UMaterialExpressionMultiply* Opacity = ContentNode<UMaterialExpressionMultiply>(Material, 0, 300);
			UMaterialEditingLibrary::ConnectMaterialExpressions(Lying, TEXT(""), Opacity, TEXT("A"));
			UMaterialEditingLibrary::ConnectMaterialExpressions(ContentWetFade(Material), TEXT(""), Opacity, TEXT("B"));
			UMaterialEditingLibrary::ConnectMaterialProperty(Opacity, TEXT(""), MP_Opacity);
			UMaterialEditingLibrary::RecompileMaterial(Material);
			Material->MarkPackageDirty();
		}
		UE_LOG(LogAedirEditor, Display, TEXT("Built M_AedirWetDarken and M_AedirWetGloss."));
	}

	// The inside of a cut.
	void ContentBuildFlesh(TArray<UPackage*>& ToSave)
	{
		UMaterial* Material = ContentNewMaterial(TEXT("M_AedirFlesh"), ToSave);
		Material->TwoSided = true;
		UMaterialExpressionTextureCoordinate* Coord = ContentNode<UMaterialExpressionTextureCoordinate>(Material, -900, 0);
		UMaterialExpressionConstant* Flat = ContentNode<UMaterialExpressionConstant>(Material, -900, 150);
		UMaterialExpressionAppendVector* Position = ContentNode<UMaterialExpressionAppendVector>(Material, -750, 50);
		UMaterialEditingLibrary::ConnectMaterialExpressions(Coord, TEXT(""), Position, TEXT("A"));
		UMaterialEditingLibrary::ConnectMaterialExpressions(Flat, TEXT(""), Position, TEXT("B"));
		UMaterialExpressionNoise* Marbling = ContentNode<UMaterialExpressionNoise>(Material, -600, 0);
		Marbling->Scale = 6.f;
		UMaterialEditingLibrary::ConnectMaterialExpressions(Position, TEXT(""), Marbling, TEXT("Position"));
		UMaterialExpressionVectorParameter* Dark = ContentNode<UMaterialExpressionVectorParameter>(Material, -600, 200);
		Dark->ParameterName = TEXT("Dark");
		Dark->DefaultValue = FLinearColor(0.16f, 0.008f, 0.008f);
		UMaterialExpressionVectorParameter* Pale = ContentNode<UMaterialExpressionVectorParameter>(Material, -600, 400);
		Pale->ParameterName = TEXT("Pale");
		Pale->DefaultValue = FLinearColor(0.42f, 0.06f, 0.05f);
		UMaterialExpressionLinearInterpolate* Mix = ContentNode<UMaterialExpressionLinearInterpolate>(Material, -300, 200);
		UMaterialEditingLibrary::ConnectMaterialExpressions(Dark, TEXT(""), Mix, TEXT("A"));
		UMaterialEditingLibrary::ConnectMaterialExpressions(Pale, TEXT(""), Mix, TEXT("B"));
		UMaterialEditingLibrary::ConnectMaterialExpressions(Marbling, TEXT(""), Mix, TEXT("Alpha"));
		UMaterialEditingLibrary::ConnectMaterialProperty(Mix, TEXT(""), MP_BaseColor);
		UMaterialExpressionConstant* Wet = ContentNode<UMaterialExpressionConstant>(Material, -300, 400);
		Wet->R = 0.28f;
		UMaterialEditingLibrary::ConnectMaterialProperty(Wet, TEXT(""), MP_Roughness);
		UMaterialEditingLibrary::RecompileMaterial(Material);
		Material->MarkPackageDirty();
		UE_LOG(LogAedirEditor, Display, TEXT("Built M_AedirFlesh."));
	}

	void ContentBuildMenuMap()
	{
		const FString MapPath = TEXT("/Game/Aedir/Maps/Lvl_MainMenu");
		UPackage* Package = CreatePackage(*MapPath);
		UWorld* World = UWorld::CreateWorld(EWorldType::Editor, false, TEXT("Lvl_MainMenu"), Package);
		if (!World)
		{
			UE_LOG(LogAedirEditor, Error, TEXT("Could not create the menu world."));
			return;
		}
		World->SetFlags(RF_Public | RF_Standalone);
		if (AWorldSettings* Settings = World->GetWorldSettings())
		{
			Settings->DefaultGameMode = AAedirMenuGameMode::StaticClass();
		}
		const bool bSaved = UEditorLoadingAndSavingUtils::SaveMap(World, MapPath);
		UE_LOG(LogAedirEditor, Display, TEXT("Menu map saved: %d"), bSaved ? 1 : 0);
	}

	// Slicing reads the skinned vertices of the body on the CPU.
	void ContentOpenMesh(const TCHAR* Path, TArray<UPackage*>& ToSave)
	{
		USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, Path);
		if (!Mesh)
		{
			UE_LOG(LogAedirEditor, Warning, TEXT("Mesh %s not found."), Path);
			return;
		}
		bool bChanged = false;
		for (int32 Lod = 0; Lod < Mesh->GetLODNum(); ++Lod)
		{
			if (FSkeletalMeshLODInfo* Info = Mesh->GetLODInfo(Lod); Info && !Info->bAllowCPUAccess)
			{
				Info->bAllowCPUAccess = true;
				bChanged = true;
			}
		}
		if (bChanged)
		{
			Mesh->PostEditChange();
			Mesh->MarkPackageDirty();
			ToSave.Add(Mesh->GetOutermost());
			UE_LOG(LogAedirEditor, Display, TEXT("%s can now be read on the CPU."), Path);
		}
	}
}

namespace
{
	// Scanned props came in without collision, so bodies and items went through tables and barrels. Each gets a few convex
	// hulls around its shape: the legs and top of a table, not one box around it all.
	constexpr int32 ContentPropHulls = 8;
	constexpr int32 ContentPropHullVerts = 16;
	constexpr int32 ContentPropHullPrecision = 100000;

	void ContentBuildPropCollision(TArray<UPackage*>& ToSave)
	{
		IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
		Registry.SearchAllAssets(true);
		TArray<FAssetData> Assets;
		Registry.ScanPathsSynchronous({ TEXT("/Game/Megascans") }, true);
		Registry.GetAssetsByPath(FName(TEXT("/Game/Megascans/3D_Assets")), Assets, true);
		FModuleManager::Get().LoadModuleChecked(TEXT("StaticMeshEditor"));
		UStaticMeshEditorSubsystem* MeshEditor = GEditor ? GEditor->GetEditorSubsystem<UStaticMeshEditorSubsystem>() : nullptr;
		if (!MeshEditor)
		{
			UE_LOG(LogAedirEditor, Error, TEXT("No static mesh editor to build collision with."));
			return;
		}
		int32 Built = 0;
		for (const FAssetData& Asset : Assets)
		{
			if (Asset.AssetClassPath.GetAssetName() != FName(TEXT("StaticMesh")))
			{
				continue;
			}
			UStaticMesh* Mesh = Cast<UStaticMesh>(Asset.GetAsset());
			if (!Mesh || !MeshEditor)
			{
				continue;
			}
			// A mesh told to use its full shape as its simple one has nothing to block with once Nanite holds that shape.
			UBodySetup* Body = Mesh->GetBodySetup();
			const bool bComplexOnly = Body && Body->CollisionTraceFlag == CTF_UseComplexAsSimple;
			UE_LOG(LogAedirEditor, Display, TEXT("Prop %s: %d simple shapes, trace flag %d"), *Mesh->GetName(), MeshEditor->GetSimpleCollisionCount(Mesh), Body ? static_cast<int32>(Body->CollisionTraceFlag.GetValue()) : -1);
			if (MeshEditor->GetSimpleCollisionCount(Mesh) > 0 && !bComplexOnly)
			{
				continue;
			}
			if (Body)
			{
				Body->CollisionTraceFlag = CTF_UseDefault;
			}
			if (MeshEditor->SetConvexDecompositionCollisions(Mesh, ContentPropHulls, ContentPropHullVerts, ContentPropHullPrecision))
			{
				Mesh->MarkPackageDirty();
				ToSave.AddUnique(Mesh->GetOutermost());
				++Built;
			}
		}
		UE_LOG(LogAedirEditor, Display, TEXT("Gave %d of %d scanned assets collision."), Built, Assets.Num());
	}
}

namespace
{
	// Sounds made by Scripts/MakeWeatherSounds.py, brought in as sound waves. One whose name says Loop plays on and on.
	void ContentImportSounds(const FString& Source, TArray<UPackage*>& ToSave)
	{
		TArray<FString> Files;
		IFileManager::Get().FindFiles(Files, *(Source / TEXT("*.wav")), true, false);
		for (const FString& File : Files)
		{
			const FString AssetName = FString(TEXT("S_")) + FPaths::GetBaseFilename(File);
			UPackage* Package = CreatePackage(*(FString(TEXT("/Game/Aedir/Sounds/")) + AssetName));
			USoundFactory* Factory = NewObject<USoundFactory>();
			Factory->AddToRoot();
			bool bCanceled = false;
			USoundWave* Sound = Cast<USoundWave>(UFactory::StaticImportObject(USoundWave::StaticClass(), Package, FName(*AssetName), RF_Public | RF_Standalone, bCanceled, *(Source / File), nullptr, Factory));
			Factory->RemoveFromRoot();
			if (!Sound)
			{
				UE_LOG(LogAedirEditor, Error, TEXT("Could not import %s"), *File);
				continue;
			}
			Sound->bLooping = File.Contains(TEXT("Loop"));
			Sound->MarkPackageDirty();
			ToSave.Add(Package);
			UE_LOG(LogAedirEditor, Display, TEXT("Imported %s"), *Sound->GetPathName());
		}
	}
}

namespace
{
	// A Blueprint for each class the game spawns people and things from, so they can be opened, changed and extended in the
	// editor. One that is already there is kept as it is, with whatever was done to it.
	void ContentMakeBlueprints()
	{
		const TPair<UClass*, const TCHAR*> Made[] = {
			{ AAedirNpc::StaticClass(), TEXT("BP_AedirNpc") },
			{ AAedirCatalogItem::StaticClass(), TEXT("BP_AedirItem") },
			{ AAedirTrainingDummy::StaticClass(), TEXT("BP_AedirTrainingDummy") },
		};
		TArray<UPackage*> ToSave;
		for (const TPair<UClass*, const TCHAR*>& One : Made)
		{
			const FString PackageName = FString::Printf(TEXT("/Game/Aedir/Blueprints/%s"), One.Value);
			if (FPackageName::DoesPackageExist(PackageName))
			{
				continue;
			}
			UPackage* Package = CreatePackage(*PackageName);
			if (UBlueprint* Blueprint = FKismetEditorUtilities::CreateBlueprint(One.Key, Package, One.Value, BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass()))
			{
				FAssetRegistryModule::AssetCreated(Blueprint);
				FKismetEditorUtilities::CompileBlueprint(Blueprint);
				ToSave.Add(Package);
				UE_LOG(LogAedirEditor, Display, TEXT("Made %s from %s."), One.Value, *One.Key->GetName());
			}
		}
		if (!ToSave.IsEmpty())
		{
			UEditorLoadingAndSavingUtils::SavePackages(ToSave, false);
		}
	}
}

namespace
{
	// The pauldrons came as one model of both shoulders. Each is cut out into a model of its own, with the triangles on its
	// side of the middle across, so each can be worn on its own arm: shoulder_a has the half towards the low end of its longest axis.
	void ContentSplitPauldrons(TArray<UPackage*>& ToSave)
	{
		const TCHAR* const Folder = TEXT("/Game/Aedir/Fab/RustyShoulders");
		UStaticMesh* Whole = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("%s/shoulder.shoulder"), Folder));
		const FMeshDescription* Source = Whole ? Whole->GetMeshDescription(0) : nullptr;
		if (!Source)
		{
			UE_LOG(LogAedirEditor, Error, TEXT("No pauldron model to split."));
			return;
		}
		const FBox Bounds = Whole->GetBoundingBox();
		// Cut across the longest way, the one from shoulder to shoulder.
		const FVector Size = Bounds.GetSize();
		const int32 Axis = Size.X >= Size.Y && Size.X >= Size.Z ? 0 : Size.Y >= Size.Z ? 1 : 2;
		const double Middle = Bounds.GetCenter()[Axis];
		UE_LOG(LogAedirEditor, Display, TEXT("Pauldrons: %s, cut at %.2f along axis %d."), *Bounds.ToString(), Middle, Axis);
		for (int32 Half = 0; Half < 2; ++Half)
		{
			const FString Name = Half == 0 ? TEXT("shoulder_a") : TEXT("shoulder_b");
			const FString PackageName = FString::Printf(TEXT("%s/%s"), Folder, *Name);
			UPackage* Package = CreatePackage(*PackageName);
			UStaticMesh* Part = DuplicateObject<UStaticMesh>(Whole, Package, *Name);
			FMeshDescription* Description = Part ? Part->GetMeshDescription(0) : nullptr;
			if (!Description)
			{
				continue;
			}
			FStaticMeshConstAttributes Attributes(*Description);
			const TVertexAttributesConstRef<FVector3f> Positions = Attributes.GetVertexPositions();
			TArray<FTriangleID> Others;
			for (const FTriangleID Triangle : Description->Triangles().GetElementIDs())
			{
				double Sum = 0.0;
				for (const FVertexID Vertex : Description->GetTriangleVertices(Triangle))
				{
					Sum += Positions[Vertex][Axis];
				}
				if ((Sum / 3.0 < Middle) != (Half == 0))
				{
					Others.Add(Triangle);
				}
			}
			TArray<FEdgeID> OrphanEdges;
			TArray<FVertexInstanceID> OrphanInstances;
			TArray<FPolygonGroupID> OrphanGroups;
			TArray<FVertexID> OrphanVertices;
			for (const FTriangleID Triangle : Others)
			{
				Description->DeleteTriangle(Triangle, &OrphanEdges, &OrphanInstances, nullptr);
			}
			for (const FVertexInstanceID Instance : OrphanInstances)
			{
				Description->DeleteVertexInstance(Instance, &OrphanVertices);
			}
			for (const FEdgeID Edge : OrphanEdges)
			{
				Description->DeleteEdge(Edge, &OrphanVertices);
			}
			for (const FVertexID Vertex : OrphanVertices)
			{
				if (Description->IsVertexValid(Vertex) && Description->IsVertexOrphaned(Vertex))
				{
					Description->DeleteVertex(Vertex);
				}
			}
			FElementIDRemappings Remappings;
			Description->Compact(Remappings);
			Part->CommitMeshDescription(0);
			Part->Build(false);
			Part->MarkPackageDirty();
			FAssetRegistryModule::AssetCreated(Part);
			ToSave.Add(Package);
			UE_LOG(LogAedirEditor, Display, TEXT("Pauldron %s: %d triangles, %s."), *Name, Description->Triangles().Num(), *Part->GetBoundingBox().ToString());
		}
	}
}

UAedirContentCommandlet::UAedirContentCommandlet()
{
	IsEditor = true;
	LogToConsole = true;
	ShowErrorCount = true;
}

int32 UAedirContentCommandlet::Main(const FString& Params)
{
	TArray<UPackage*> ToSave;
	// -Only=Precip builds that one alone and leaves everything else as it is.
	FString Only;
	if (FParse::Value(*Params, TEXT("Only="), Only) && Only == TEXT("Precip"))
	{
		ContentBuildPrecip(ToSave);
		return UEditorLoadingAndSavingUtils::SavePackages(ToSave, false) ? 0 : 1;
	}
	if (Only == TEXT("Bolt"))
	{
		ContentBuildBolt(ToSave);
		return UEditorLoadingAndSavingUtils::SavePackages(ToSave, false) ? 0 : 1;
	}
	if (Only == TEXT("Wet"))
	{
		ContentBuildWet(ToSave);
		return UEditorLoadingAndSavingUtils::SavePackages(ToSave, false) ? 0 : 1;
	}
	if (Only == TEXT("Pauldrons"))
	{
		ContentSplitPauldrons(ToSave);
		return !ToSave.IsEmpty() && UEditorLoadingAndSavingUtils::SavePackages(ToSave, false) ? 0 : 1;
	}
	if (Only == TEXT("GroundHeight"))
	{
		AedirTestMap::FixLandscapeDisplacement(ToSave);
		return !ToSave.IsEmpty() && UEditorLoadingAndSavingUtils::SavePackages(ToSave, false) ? 0 : 1;
	}
	if (Only == TEXT("Blueprints") || Only == TEXT("TestMap"))
	{
		ContentMakeBlueprints();
	}
	if (Only == TEXT("Blueprints"))
	{
		return 0;
	}
	if (Only == TEXT("TestMap"))
	{
		AedirTestMap::BuildLandscapeMaterial(ToSave);
		const bool bMaterialSaved = UEditorLoadingAndSavingUtils::SavePackages(ToSave, false);
		AedirTestMap::BuildLevel();
		return bMaterialSaved ? 0 : 1;
	}
	if (Only == TEXT("Sounds"))
	{
		FString Source;
		FParse::Value(*Params, TEXT("Source="), Source);
		ContentImportSounds(Source, ToSave);
		return !ToSave.IsEmpty() && UEditorLoadingAndSavingUtils::SavePackages(ToSave, false) ? 0 : 1;
	}
	if (Only == TEXT("Footprint"))
	{
		ContentBuildFootprint(ToSave);
		return UEditorLoadingAndSavingUtils::SavePackages(ToSave, false) ? 0 : 1;
	}
	if (Only == TEXT("Collision"))
	{
		ContentBuildPropCollision(ToSave);
		return ToSave.IsEmpty() || UEditorLoadingAndSavingUtils::SavePackages(ToSave, false) ? 0 : 1;
	}
	ContentBuildPropCollision(ToSave);
	ContentBuildPrecip(ToSave);
	ContentBuildBolt(ToSave);
	ContentBuildWet(ToSave);
	ContentBuildScanned(ToSave);
	ContentBuildFootprint(ToSave);
	ContentBuildFlesh(ToSave);
	ContentOpenMesh(TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple"), ToSave);
	ContentOpenMesh(TEXT("/Game/Characters/Mannequins/Meshes/SKM_Quinn_Simple.SKM_Quinn_Simple"), ToSave);
	if (!UEditorLoadingAndSavingUtils::SavePackages(ToSave, false))
	{
		UE_LOG(LogAedirEditor, Error, TEXT("Saving the content failed."));
		return 1;
	}
	if (!FPackageName::DoesPackageExist(TEXT("/Game/Aedir/Maps/Lvl_MainMenu")))
	{
		ContentBuildMenuMap();
	}
	return 0;
}
