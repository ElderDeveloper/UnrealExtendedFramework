// Copyright Moon Punch Games. All Rights Reserved.

#include "Motion/EAnimMotion.h"
#include "Motion/EAnimPages.h"
#include "Modules/ModuleManager.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, TrialAuthor)

#include "TrialAuthorCommandlet.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/Skeleton.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/SkeletalMesh.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "MeshDescriptionBuilder.h"
#include "Rendering/SkeletalMeshModel.h"
#include "SkeletalMeshAttributes.h"
#include "SkinnedAssetCompiler.h"
#include "UObject/SavePackage.h"
#include "EAnimProgram.h"
#include "Rendering/EAnimGarmentSurface.h"

namespace TrialFixture
{
	template<class T>
	T* Create(FName Name)
	{
		UPackage* Package = CreatePackage(*(FString(TEXT("/Game/Trial/")) + Name.ToString()));
		return NewObject<T>(Package,Name,RF_Public | RF_Standalone | RF_Transactional);
	}
	bool Save(UObject* Object)
	{
		FAssetRegistryModule::AssetCreated(Object);
		UPackage* P = Object->GetPackage();
		const FString File = FPackageName::LongPackageNameToFilename(P->GetName(),FPackageName::GetAssetPackageExtension());
		FSavePackageArgs Args;
		Args.TopLevelFlags = RF_Public | RF_Standalone;
		return UPackage::SavePackage(P,Object,*File,Args);
	}

	static UMaterial* MakeMask()
	{
		auto* Material = Create<UMaterial>(TEXT("ToolMask"));
		Material->BlendMode = BLEND_Masked;
		Material->OpacityMaskClipValue = .14f;
		Material->bUsedWithSkeletalMesh = true;
		auto* UV = NewObject<UMaterialExpressionTextureCoordinate>(Material);
		Material->GetExpressionCollection().AddExpression(UV);
		auto& Mask = Material->GetEditorOnlyData()->OpacityMask;
		Mask.Expression = UV;
		Mask.SetMask(1,1,0,0,0);
		Material->PostEditChange();
		return Material;
	}
}

static bool AuthorPanel(UEAnimMotionBank& Bank, UEAnimPart& Part, FString& Error)
{
	auto* Wardrobe = TrialFixture::Create<UEAnimMotionProgram>(TEXT("Wardrobe"));
	Wardrobe->Bank = &Bank;
	auto& G = Wardrobe->Garments.AddDefaulted_GetRef();
	G.Id = TEXT("back_panel");
	G.Driver = TEXT("spine");
	G.Rest = {FVector(-12,-19,44),FVector(-12,19,44),FVector(-12,-19,-8),FVector(-12,19,-8)};
	G.Seams = {FIntPoint(0,1),FIntPoint(0,2),FIntPoint(1,3),FIntPoint(2,3),FIntPoint(1,2),FIntPoint(0,3)};
	G.Triangles = {FIntVector(0,1,2),FIntVector(1,3,2)};
	G.Colliders.Emplace(0,0,8,14);
	for (int32 I : {0,1})
	{
		auto& Pin = G.Pins.AddDefaulted_GetRef();
		Pin.Driver = G.Driver;
		Pin.Vertex = I;
		Pin.Offset = G.Rest[I];
	}
	if (!FEAnimGarmentSurface::Bake(G,Part,0,Error)) return false;
	int32 Mapped=0;
	// All split copies of a torso corner share a weight. Other parts of the fixture stay fully skinned.
	for (int32 I=0; I<Part.Vertices.Num(); ++I)
	{
		const auto& V = Part.Vertices[I];
		const bool Corner = V.GetJoint(0)==1 && V.Position.X==-12 && FMath::Abs(V.Position.Y)==19;
		G.RenderMap[I].Blend = Corner ? .45f : 0.f;
		Mapped += int32(Corner);
	}
	if (!Mapped) { Error=TEXT("No fixture back-panel vertices found."); return false; }
	return Wardrobe->PopulateFromBank() && Wardrobe->Validate().IsSuccess() && TrialFixture::Save(Wardrobe);
}

static bool CreateSamples()
{
	if (FString(FApp::GetProjectName()) != TEXT("AnimationTrial") || !FParse::Param(FCommandLine::Get(),TEXT("CreateTrialContent")))
	{
		UE_LOG(LogTemp,Error,TEXT("Requires an isolated AnimationTrial project and -CreateTrialContent."));
		return false;
	}
	if (FPaths::DirectoryExists(FPaths::ProjectContentDir() / TEXT("Trial")))
	{
		UE_LOG(LogTemp,Error,TEXT("Generate samples once in a clean trial project."));
		return false;
	}
	using namespace TrialFixture;
	auto* Rig = Create<UEAnimRigBinding>(TEXT("Binding"));
	auto* Bank = Create<UEAnimMotionBank>(TEXT("Actions"));
	auto* Part = Create<UEAnimPart>(TEXT("Part"));
	auto* Program = Create<UEAnimMotionProgram>(TEXT("Player"));
	TArray<TArray<FTransform>> Originals;
	FString Error;
	if (!FEAnimMotion::MakeFixture(*Rig,*Bank,true,Error,&Originals) || !FEAnimMotion::MakeFixturePart(*Rig,*Part,Error))
	{
		UE_LOG(LogTemp,Error,TEXT("%s"),*Error);
		return false;
	}
	auto* Mask = MakeMask();
	Part->Sections[1].Material = Mask;
	auto& Slot = Bank->Parts.AddDefaulted_GetRef();
	Slot.Id = TEXT("body");
	Slot.Part = Part;
	Program->Bank = Bank;
	if (!Program->PopulateFromBank() || !Program->Validate().IsSuccess() ||
		!Save(Mask) || !Save(Rig) || !Save(Part) || !Save(Bank) || !Save(Program)) return false;

	if (!AuthorPanel(*Bank,*Part,Error))
	{
		UE_LOG(LogTemp,Error,TEXT("Garment authoring failed %s"),*Error);
		return false;
	}
	auto* Pages = Create<UEAnimPageSet>(TEXT("Pages"));
	TArray<UEAnimMotionPage*> Payloads;
	auto MakePage = [&](FName Take, int32 Index)
	{
		const FName Name(*FString::Printf(TEXT("Page_%s_%02d"), *Take.ToString(), Index));
		auto* Page = Create<UEAnimMotionPage>(Name);
		Payloads.Add(Page);
		return Page;
	};
	if (!Pages->Build(Bank, MakePage, Error) || !Pages->Validate(Error)) return false;
	for (auto* Page : Payloads) if (!Save(Page)) return false;
	if (!Save(Pages)) return false;

	auto* Mesh = Create<USkeletalMesh>(TEXT("Character"));
	auto* Skeleton = Create<USkeleton>(TEXT("Bones"));
	Mesh->SetSkeleton(Skeleton);
	Mesh->PreEditChange(nullptr);
	Mesh->GetImportedModel()->LODModels.Add(new FSkeletalMeshLODModel());
	auto& LOD = Mesh->AddLODInfo();
	// UE defaults to a 50% skeletal reduction, even for manually authored LOD zero.
	LOD.ReductionSettings.NumOfTrianglesPercentage = 1.f;
	LOD.ReductionSettings.NumOfVertPercentage = 1.f;
	auto& Settings = LOD.BuildSettings;
	Settings.bRecomputeNormals = false;
	Settings.bRecomputeTangents = false;
	Mesh->SetImportedBounds(FBoxSphereBounds(FBox(FVector(-120,-120,-10),FVector(120,120,220))));
	FMeshDescription* Description = Mesh->CreateMeshDescription(0);
	if (!Description) return false;
	FSkeletalMeshAttributes Attributes(*Description);
	Attributes.Register();
	FMeshDescriptionBuilder Builder;
	Builder.SetMeshDescription(Description);
	Builder.SetNumUVLayers(1);
	{
		FReferenceSkeletonModifier Modifier(Mesh->GetRefSkeleton(),Skeleton);
		for (const auto& Joint : Rig->Joints)
		{
			Modifier.Add(FMeshBoneInfo(Joint.Id, Joint.Id.ToString(),Joint.Parent), Joint.Rest);
			const FBoneID ID = Attributes.CreateBone();
			Attributes.GetBoneNames()[ID] = Joint.Id;
			Attributes.GetBonePoses()[ID] = Joint.Rest;
			Attributes.GetBoneParentIndices()[ID] = Joint.Parent;
		}
	}
	if (!Skeleton->RecreateBoneTree(Mesh)) return false;
	Mesh->CalculateInvRefMatrices();
	auto Weights = Attributes.GetVertexSkinWeights();
	TArray<FVertexID> Vertices;
	for (const auto& V : Part->Vertices)
	{
		const FVertexID Id = Builder.AppendVertex(FVector(V.Position));
		const UE::AnimationCore::FBoneWeight Single(V.Joints.X,1.f);
		Weights.Set(Id,MakeArrayView(&Single,1));
		Vertices.Add(Id);
	}
	for (const auto& Section : Part->Sections)
	{
		const FPolygonGroupID Group = Builder.AppendPolygonGroup(Section.Id);
		Mesh->GetMaterials().Emplace(Section.Material ? Section.Material.Get() : UMaterial::GetDefaultMaterial(MD_Surface),
			true,false,Section.Id,Section.Id);
		for (int32 T = 0; T < Section.NumTriangles; ++T)
		{
			FVertexInstanceID Corner[3];
			for (int32 I = 0; I < 3; ++I)
			{
				const int32 K = Part->Indices[Section.FirstIndex + 3*T + I];
				const auto& V = Part->Vertices[K];
				Corner[I] = Builder.AppendInstance(Vertices[K]);
				Builder.SetInstanceTangentSpace(Corner[I], FVector(V.Normal), FVector(V.Tangent), V.TangentSign);
				Builder.SetInstanceUV(Corner[I],FVector2D(V.UV));
			}
			Builder.AppendTriangle(Corner[0],Corner[1],Corner[2],Group);
		}
	}
	if (!Mesh->CommitMeshDescription(0)) return false;
	Mesh->PostEditChange();
	USkinnedAsset* Assets[] = {Mesh};
	FSkinnedAssetCompilingManager::Get().FinishCompilation(Assets);
	int32 Faces = 0;
	for (const auto& Section : Mesh->GetImportedModel()->LODModels[0].Sections) Faces += Section.NumTriangles;
	if (Faces != Part->Indices.Num() / 3)
	{
		UE_LOG(LogTemp,Error,TEXT("Native mesh changed triangle count to %d"), Faces);
		return false;
	}
	if (!Save(Skeleton) || !Save(Mesh)) return false;
	for (int32 Take = 0; Take < Originals.Num(); ++Take)
	{
		auto* Sequence = Create<UAnimSequence>(Take ? TEXT("Reach") : TEXT("Move"));
		Sequence->SetSkeleton(Skeleton);
		auto& Controller = Sequence->GetController();
		Controller.OpenBracket(FText::FromString(TEXT("Source samples")),false);
		Controller.InitializeModel();
		Controller.SetFrameRate(FFrameRate(60,1),false);
		Controller.SetNumberOfFrames(FFrameNumber(60),false);
		for (int32 J = 0; J < Rig->Joints.Num(); ++J)
		{
			const FName Bone = Rig->Joints[J].Id;
			TArray<FVector3f> Positions, Scales;
			TArray<FQuat4f> Rotations;
			for (int32 K = 0; K <= 60; ++K)
			{
				const FTransform& Tr = Originals[Take][K * Rig->Joints.Num() + J];
				Positions.Emplace(Tr.GetTranslation());
				Rotations.Emplace(Tr.GetRotation());
				Scales.Emplace(Tr.GetScale3D());
			}
			if (!Controller.AddBoneCurve(Bone,false) || !Controller.SetBoneTrackKeys(Bone,Positions,Rotations,Scales,false))
			{
				Controller.CloseBracket(false);
				return false;
			}
		}
		Controller.NotifyPopulated();
		Controller.CloseBracket(false);
		if (!Save(Sequence)) return false;
	}
	return true;
}

int32 UTrialAuthorCommandlet::Main(const FString& Params)
{
	return CreateSamples() ? 0 : 1;
}
