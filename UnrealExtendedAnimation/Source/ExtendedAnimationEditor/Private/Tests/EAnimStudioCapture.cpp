// Copyright Moon Punch Games. All Rights Reserved.

#include "Studio/SEAnimStudio.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "Layout/Children.h"
#include "EAnimProgram.h"
#include "EAnimRecords.h"
#include "Materials/MaterialInterface.h"
#include "Studio/EAnimStudioAtlas.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Crc.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "RHI.h"
#include "Rendering/EAnimSurfaceComponent.h"
#include "Widgets/SWindow.h"

namespace EAnimStudioCapture
{
	constexpr int32 Width = 1440;
	constexpr int32 Height = 900;
	constexpr const TCHAR* Screens[] = {
		TEXT("rig"), TEXT("bank"), TEXT("parts"), TEXT("graph"), TEXT("rules"),
		TEXT("layers"), TEXT("mask"), TEXT("time"), TEXT("ik"), TEXT("scene"),
		TEXT("net"), TEXT("physics"), TEXT("face"), TEXT("cloth"), TEXT("profile"),
		TEXT("crowd"), TEXT("replay"), TEXT("render"), TEXT("valid"), TEXT("settings")
	};

	// Measure arranged widgets after painting, in client pixels relative to
	// the captured widget. No requested sizes or reference values enter here.
	static bool SaveBounds(const TSharedRef<SWidget>& Root,const FString& Filename)
	{
		const auto& Geometry=Root->GetCachedGeometry();
		const auto Origin=Geometry.LocalToAbsolute(FVector2D::ZeroVector);
		TArray<FString> Fields;
		TSet<FName> Seen;
		bool bValid=true;
		auto Measure=[&](auto&& Visit,const TSharedRef<SWidget>& Widget)->void
		{
			if (!Widget->GetVisibility().IsVisible()) return;
			const FName Tag=Widget->GetTag();
			if (!Tag.IsNone())
			{
				FString Key=Tag.ToString();
				if (Key.RemoveFromStart(TEXT("EAnimStudio.")))
				{
					const auto& G=Widget->GetCachedGeometry();
					const FVector2D TL=G.LocalToAbsolute(FVector2D::ZeroVector)-Origin;
					const FVector2D BR=G.LocalToAbsolute(G.GetLocalSize())-Origin;
					const int32 Left=FMath::RoundToInt(TL.X), Top=FMath::RoundToInt(TL.Y);
					const int32 Right=FMath::RoundToInt(BR.X), Bottom=FMath::RoundToInt(BR.Y);
					if (Seen.Contains(Tag) || Left<0 || Top<0 || Right>Width || Bottom>Height || Right<=Left || Bottom<=Top)
						bValid=false;
					Seen.Add(Tag);
					Fields.Add(FString::Printf(TEXT("\"%s\":[%d,%d,%d,%d]"),*Key,Left,Top,Right,Bottom));
				}
			}
			FChildren* Children=Widget->GetChildren();
			if (Children)
				for (int32 I=0; I<Children->Num(); ++I) Visit(Visit,Children->GetChildAt(I));
		};
		Measure(Measure,Root);
		for (FName Required : TArray<FName>{"EAnimStudio.Header","EAnimStudio.Toolbar","EAnimStudio.Navigation",
			"EAnimStudio.Workspace","EAnimStudio.Details","EAnimStudio.Footer"})
			if (!Seen.Contains(Required)) return false;
		const FString Bounds=TEXT("{")+FString::Join(Fields,TEXT(","))+TEXT("}");
		return bValid && FFileHelper::SaveStringToFile(Bounds,*Filename,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	}

	class FCaptureScreens final : public IAutomationLatentCommand
	{
	public:
		FCaptureScreens(FAutomationTestBase& InTest, const FString& InDirectory)
			: Test(InTest), Directory(InDirectory), Studio(SNew(SEAnimStudio).Testing(true)),
			  Window(SNew(SWindow)
				.Title(FText::FromString(TEXT("Extended Animation capture")))
				.ClientSize(FVector2D(Width, Height))
				.AdjustInitialSizeAndPositionForDPIScale(false)
				.SaneWindowPlacement(false)
				.LayoutBorder(FMargin(0))
				.UserResizeBorder(FMargin(0))
				.SizingRule(ESizingRule::FixedSize)
				.CreateTitleBar(false)
				.FocusWhenFirstShown(false)
				[Studio])
		{
			auto* Program = NewObject<UEAnimMotionProgram>(GetTransientPackage(), NAME_None, RF_Transient);
			FString Error;
			if (!EAnimEditor::FillExample(*Program,*NewObject<UEAnimRigBinding>(),*NewObject<UEAnimMotionBank>(),*NewObject<UEAnimPart>(),true,Error))
				Test.AddError(Error);
			Program->Quality = NewObject<UEAnimQualityProfile>();
			Studio->Document()->Open(Program);
			FSlateApplication::Get().AddWindow(Window);
		}

		virtual ~FCaptureScreens() override
		{
			if (FSlateApplication::IsInitialized())
			{
				FSlateApplication::Get().RequestDestroyWindow(Window);
			}
		}

		virtual bool Update() override
		{
			const double Now = GetCurrentRunTime();
			if (bAtlas && AtlasPart->Sections[0].Material->IsCompiling())
			{
				if (Now > ShaderDeadline) return Fail(TEXT("Atlas material did not compile in 120s"));
				return false;
			}
			const TCHAR* Id = Screens[Index];
			if (!bSent)
			{
				const auto Doc = Studio->Document();
				Doc->Navigate(Id);
				if (bAtlas)
				{
					if (Doc->List == "Joints") Doc->Select("Joints","hand_r");
					if (Doc->List == "Rules") Doc->Select("Rules","Evade");
					if (Doc->List == "Layers") Doc->Select("Layers","Melee action");
					if (Doc->List == "Roles" && Doc->Screen != "rig") Doc->Select("Roles","Receiver");
					if (Doc->Screen == "rig" && (Doc->Id != "hand_r" || !Doc->Rig ||
						Doc->Preview->InspectJoint != Doc->Rig->FindJoint("hand_r")))
						return Fail(TEXT("Expected the first socket-bearing role and its joint"));
					if (Doc->List == "States") Doc->Select("States", "Strike");
					if (Doc->List == "Takes") Doc->Select("Takes", "Sword_Strike");
					if (!Doc->bValid) return Fail(Doc->Status);
					if (Doc->Screen=="mask" && (!Doc->Rig || !Doc->Rig->Joints.IsValidIndex(Doc->Joint) ||
						Doc->Joint==0 || Doc->Preview->InspectJoint!=Doc->Joint))
						return Fail(TEXT("No initial mask branch selected"));
					if (!Doc->Preview->bBindPose) Doc->Preview->Scrub(Doc->Preview->Program ? .64 : .14);
					if (Doc->Screen=="cloth" && !Doc->Preview->Garments.Contains(Doc->Preview->ActiveGarment))
						return Fail(TEXT("Selected garment has no solver output"));
					if (Doc->Preview->bShowRoles && (!FMath::IsNearlyEqual(Doc->Preview->Span,.8) || Doc->Preview->SceneOwner!="Receiver"))
						return Fail(TEXT("Wrong scene clock or owner after grab"));
					if (Doc->Screen=="physics" && (!Doc->Preview->HasImpactSequence() ||
						Doc->Preview->ImpactSequence->Sweep <= Doc->Preview->Seconds ||
						Doc->Preview->ImpactSequence->Hit > Doc->Preview->Seconds))
						return Fail(TEXT("Physics did not sample a recorded impact"));
					if (Doc->Screen=="face" && (Doc->Preview->HasImpactSequence() || !FMath::IsNearlyEqual(Doc->Preview->Span,1.6)))
						return Fail(TEXT("Scene or physics clock leaked into the program"));
					if (Doc->Preview->bShowRoles && Doc->Preview->Participants.Num()!=2)
						return Fail(Doc->Preview->Report);
				}
				SettledAt = Now + (Doc->Screen=="cloth" ? 1.5 : .45);
				bSent = true;
				return false;
			}
			const auto* Diagnostic = Studio->Document()->Preview->PreviewMaterial.Get();
			if (Diagnostic && Diagnostic->IsCompiling())
			{
				if (Now > SettledAt + 120.) return Fail(TEXT("Preview material did not compile in 120s"));
				return false;
			}
			if (Now < SettledAt) return false;
			TArray<FColor> Pixels;
			FIntVector Size;
			if (!FSlateApplication::Get().TakeScreenshot(Studio,Pixels,Size) || Size.X != Width || Size.Y != Height)
				return Fail(TEXT("Could not read the Slate surface at the reference size"));
			if (bAtlas && (Studio->Document()->Screen=="rig" || Studio->Document()->Screen=="parts"))
			{
				// The first draw can precede render-thread material publication.
				// Check for the actual baked armor rather than accepting a grey fallback.
				int32 Copper=0;
				for (int32 Y=224;Y<749;++Y)
					for (int32 X=208;X<509;++X)
					{
						const auto& Color=Pixels[Y*Width+X];
						if (Color.R>90 && Color.R>Color.G*1.5 && Color.R>Color.B*1.6) ++Copper;
					}
				if (Copper<30)
				{
					if (Now < SettledAt+6.) return false;
					return Fail(TEXT("The paused armor preview never received its material"));
				}
			}
			if (bAtlas && Studio->Document()->Screen=="scene")
			{
				// Both armored participants must be present, with the alternate
				// accent confined to the second actor even when socket IDs differ.
				int32 Copper[2]={};
				for (int32 Y=223;Y<571;++Y)
					for (int32 X=208;X<509;++X)
					{
						const auto& Color=Pixels[Y*Width+X];
						if (Color.R>90 && Color.R>Color.G*1.5 && Color.R>Color.B*1.6) ++Copper[X>=359 ? 1 : 0];
					}
				if (Copper[0]<30 || Copper[1]>Copper[0]/4)
					return Fail(FString::Printf(TEXT("Indistinct Atlas role accents (%d and %d orange pixels)"),Copper[0],Copper[1]));
			}
			if (bAtlas && Studio->Document()->Screen=="cloth")
			{
				// Reject the default shader fallback on the paused solver surface.
				int32 Painted=0;
				for (int32 Y=228;Y<540;++Y)
					for (int32 X=204;X<500;++X)
					{
						const auto& Color=Pixels[Y*Width+X];
						if (Color.R>120 && Color.R>Color.G*1.65 && Color.G>Color.B*1.2) ++Painted;
					}
				if (Painted<1800) return Fail(FString::Printf(TEXT("Unpainted Atlas garment (%d orange pixels)"),Painted));
			}
			const uint32 Checksum = FCrc::MemCrc32(Pixels.GetData(), Pixels.Num()*sizeof(FColor));
			if (Checksums.Contains(Checksum) || !Pixels.ContainsByPredicate([](const FColor& P){ return P.R>150 && P.G>150 && P.B>150; }))
				return Fail(TEXT("Repeated or unpainted screen"));
			TArray64<uint8> Encoded;
			FImageUtils::PNGCompressImageArray(Width, Height, Pixels, Encoded);
			const FString Filename = Directory / (FString(Id) + TEXT(".png"));
			if (Encoded.IsEmpty() || !FFileHelper::SaveArrayToFile(Encoded, *Filename))
			{
				return Fail(FString::Printf(TEXT("Could not write %s"), *Filename));
			}
			if (!SaveBounds(Studio,Directory / (FString(Id)+TEXT(".bounds.json"))))
				return Fail(FString::Printf(TEXT("Invalid or unavailable panel geometry for %s"),Id));
			Test.AddInfo(FString::Printf(TEXT("Captured %s"), *Filename));
			Checksums.Add(Checksum);
			bSent = false;
			if (++Index < int32(UE_ARRAY_COUNT(Screens))) return false;
			if (bAtlas) return true;

			// Keep the original asset comparison intact, then exercise the same
			// native editor against the public Atlas starter in a second pass.
			Index = 0;
			bAtlas = true;
			Directory = FPaths::ProjectSavedDir() / TEXT("ExtendedAnimation/AtlasCaptures");
			if (!IFileManager::Get().MakeDirectory(*Directory, true)) return Fail(TEXT("Cannot create Atlas capture folder"));
			Atlas.Reset(NewObject<UEAnimMotionProgram>(GetTransientPackage(),
				FindObject<UObject>(GetTransientPackage(),TEXT("MP_Vanguard"))
					? MakeUniqueObjectName(GetTransientPackage(),UEAnimMotionProgram::StaticClass(),TEXT("MP_Vanguard")) : FName("MP_Vanguard"), RF_Transient));
			FString Error;
			if (!EAnimStudio::CreateAtlas(*Atlas,Error)) return Fail(Error);
			AtlasPart.Reset(Atlas->Bank->Parts[0].Part.Get());
			if (!AtlasPart || AtlasPart->Sections.IsEmpty() || !AtlasPart->Sections[0].Material)
				return Fail(TEXT("Missing Atlas armor or material"));
			Studio->Document()->Open(Atlas.Get());
			ShaderDeadline = Now + 120.;
			return false;
		}

	private:
		bool Fail(const FString& Message)
		{
			Test.AddError(FString::Printf(TEXT("Extended Animation capture [%s] %s"), Screens[Index], *Message));
			return true;
		}

		FAutomationTestBase& Test;
		FString Directory;
		TSharedRef<SEAnimStudio> Studio;
		TSharedRef<SWindow> Window;
		TSet<uint32> Checksums;
		int32 Index = 0;
		TStrongObjectPtr<UEAnimMotionProgram> Atlas;
		TStrongObjectPtr<UEAnimPart> AtlasPart;
		double ShaderDeadline = 0.;
		bool bAtlas = false;
		bool bSent = false;
		double SettledAt = 0.;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimStudioAtlasTest, "UnrealExtendedAnimation.Editor.Studio.Atlas",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEAnimStudioAtlasTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UEAnimMotionProgram> Program(NewObject<UEAnimMotionProgram>(GetTransientPackage(),NAME_None,RF_Transient));
	FString Message;
	if (!EAnimStudio::CreateAtlas(*Program,Message)) { AddError(Message); return false; }
	auto* Bank = Program->Bank.Get();
	if (!TestNotNull(TEXT("Bank"),Bank) || !TestNotNull(TEXT("Rig"),Bank->Rig.Get())) return false;
	TestEqual(TEXT("Combat, walk, paired scene and bracing takes"),Bank->Takes.Num(),9);
	TestEqual(TEXT("Articulated joints"),Bank->Rig->Joints.Num(),19);
	TestTrue(TEXT("Articulated visor"),Bank->Rig->FindJoint("visor")!=INDEX_NONE);
	TestEqual(TEXT("Facial tracks"),Program->Channels.Num(),4);
	if (!TestEqual(TEXT("Armor slot"),Bank->Parts.Num(),1)) return false;
	// The bank links its parts softly, so keep this one alive for the whole test.
	const TStrongObjectPtr<UEAnimPart> Linked(Bank->Parts[0].Part.Get());
	auto* Armor = Linked.Get();
	if (!TestNotNull(TEXT("Linked armor"),Armor)) return false;
	TestEqual(TEXT("Armor sections"),Armor->Sections.Num(),4);
	TestTrue(TEXT("Armor validates against its rig"),Armor->Validate(*Bank->Rig,Message));
	TestFalse(TEXT("Refuse replacing an existing program"),EAnimStudio::CreateAtlas(*Program,Message));
	TestTrue(TEXT("Existing bank unchanged"),Program->Bank.Get()==Bank);
	FEAnimPreview Preview;
	if (!TestTrue(TEXT("Compile the authored motion program"),Preview.Compile(Program.Get(),NAME_None))) return false;
	double BraceTime = 0.;
	const auto* Brace = Preview.ImpactSource(BraceTime);
	if (!TestTrue(TEXT("Authored impact stance"),Brace && Brace->Id=="Impact_Brace" && FMath::IsNearlyEqual(BraceTime,.30,.001))) return false;
	Preview.bInspectBodies = true;
	Preview.RecordImpact("pelvis",35.f,false);
	if (!TestTrue(TEXT("Chaos sampled the bracing take"),Preview.HasImpactSequence() &&
		Preview.ImpactSequence->StanceTake == Brace->Id)) return false;
	const int32 Pelvis = Bank->Rig->FindJoint("pelvis");
	if (!TestTrue(TEXT("Pelvis included in the impact pose"),Preview.ImpactSequence->Frames[0].Bones.IsValidIndex(Pelvis))) return false;
	const auto BraceHeight = Preview.ImpactSequence->Frames[0].Bones[Pelvis].GetLocation().Z;
	Preview.bUseImpactMarker = false;
	Preview.RecordImpact("pelvis",35.f,false);
	TestTrue(TEXT("Bind override resamples the original stance"),Preview.HasImpactSequence() &&
		Preview.ImpactSequence->StanceTake.IsNone() && Preview.ImpactSequence->Frames[0].Bones[Pelvis].GetLocation().Z > BraceHeight+10.);
	{
		// Every joint between two bodies must hold while the armor falls, or two shapes overlap.
		TMap<FName,int32> Shapes;
		for (const auto& Body : Program->Bodies) ++Shapes.FindOrAdd(FName(*StaticEnum<EEAnimShape>()->GetNameStringByValue(int64(Body.Shape))));
		TestTrue(TEXT("Box pelvis, sphere head and capsule limbs"),Shapes.FindRef("Box") == 1 && Shapes.FindRef("Sphere") == 1 && Shapes.FindRef("Capsule") == 9);
		const auto& Joints = Bank->Rig->Joints;
		for (const bool bFull : {false,true})
		{
			Preview.RecordImpact("spine_03",35.f,bFull);
			if (!TestTrue(TEXT("The armor simulates"),Preview.HasImpactSequence())) return false;
			const auto& Frames = Preview.ImpactSequence->Frames;
			double Slack = 0., Fastest = 0.;
			for (const auto& Frame : Frames)
			{
				for (const FName Bone : {FName("lowerarm_r"),FName("hand_r"),FName("lowerarm_l"),FName("hand_l"),FName("calf_r"),FName("foot_r"),FName("calf_l"),FName("foot_l")})
				{
					const int32 J = Bank->Rig->FindJoint(Bone), Parent = Joints[J].Parent;
					Slack = FMath::Max(Slack,FMath::Abs(FVector::Distance(Frame.Bones[J].GetLocation(),Frame.Bones[Parent].GetLocation())-Joints[J].Rest.GetLocation().Length()));
				}
				if (Frame.Speed) Fastest = FMath::Max(Fastest,Frame.Speed->X);
			}
			const int32 Last = Preview.ImpactSequence->Sample(Preview.ImpactSequence->Sweep)-1;
			const double Drop = Frames[0].Bones[Pelvis].GetLocation().Z-Frames[Last].Bones[Pelvis].GetLocation().Z;
			AddInfo(FString::Printf(TEXT("%s: joint slack %.2f cm, torso peak %.0f cm/s, pelvis drop %.1f cm"),bFull ? TEXT("Full") : TEXT("Partial"),Slack,Fastest,Drop));
			TestTrue(TEXT("Limbs stay connected"),Slack < 3.);
			TestTrue(TEXT("Nothing is thrown apart"),Fastest < 1500.);
			TestTrue(TEXT("Only a full takeover drops the pelvis"),bFull ? Drop > 40. : FMath::Abs(Drop) < .1);
		}
	}
	Preview.bInspectBodies = false;
	Preview.ImpactSequence.Reset();
	Preview.Scrub(.64);
	{
		// The sample's holds, window and layer modes, as its own rules see them.
		const auto& Player = Preview.Player;
		const auto Rule = [&](FName Id){ return Player.GetProgram()->Rules.FindByPredicate([Id](const auto& R){ return R.Id == Id; }); };
		TestTrue(TEXT("The strike can be evaded at impact"),Player.Check(*Rule("Evade")) == EEAnimGate::Open);
		Preview.Scrub(.55);
		TestTrue(TEXT("Its hold comes first"),Player.Check(*Rule("Evade")) == EEAnimGate::Hold);
		Preview.Scrub(.8);
		TestTrue(TEXT("Its window closes before the strike ends"),Player.CurrentState() == "Strike" && Player.Check(*Rule("Evade")) == EEAnimGate::Late);
		Preview.Scrub(.64);
		TestTrue(TEXT("No arm is locked at rest"),Player.Fenced().CountSetBits() == 0);
		const auto Free = Preview.Pose;
		const int32 Wrist = Bank->Rig->FindJoint("hand_r"), Elbow = Bank->Rig->FindJoint("lowerarm_r"), Shoulder = Bank->Rig->FindJoint("upperarm_r"), Torso = Bank->Rig->FindJoint("spine_03");
		const auto Bent = [&](const TArray<FTransform>& Bones){ return Bones[Elbow].GetRelativeTransform(Bones[Torso]); };
		const auto Raise = [&](FName Input){ Preview.Commands.Reset(); Preview.Commands.Add({0.,"Aim input",1.f}); if (!Input.IsNone()) Preview.Commands.Add({0.,Input,1.f}); Preview.Scrub(.64); };
		Raise(NAME_None);
		const auto Aimed = Bent(Preview.Pose);
		Raise("Grip target");
		const auto Gripped = Bent(Preview.Pose);
		Raise("Final hand");
		const auto Locked = Bent(Preview.Pose);
		TestTrue(TEXT("The lock fences the right arm"),Player.Fenced().CountSetBits() == 3 && Player.Fenced()[Shoulder] && Player.Fenced()[Elbow] && Player.Fenced()[Wrist]);
		TestFalse(TEXT("The grip correction moves the aimed arm"),Aimed.Equals(Gripped,.01));
		TestTrue(TEXT("The correction stops short of the lock"),
			FVector::Distance(Gripped.GetLocation(),Locked.GetLocation()) < FVector::Distance(Aimed.GetLocation(),Locked.GetLocation()));
		Preview.Commands.Reset();
		Preview.Scrub(.64);
		for (int32 J = 0; J < Free.Num(); ++J)
			if (!Free[J].Equals(Preview.Pose[J],1.e-4)) { AddError(TEXT("Lowering the inputs restores the combat pose")); break; }
	}
	TestEqual(TEXT("Baked strike at impact"), Preview.Player.CurrentState(),FName("Strike"));
	TestTrue(TEXT("Page keys use the strike's local time"),FMath::IsNearlyEqual(Preview.SourceTime("Sword_Strike"),.14,.01));
	TestEqual(TEXT("Combat, stance, forward motion, aim, grip and lock run in parallel"),Preview.Player.GetTracks().Num(),6);
	const int32 Foot=Bank->Rig->FindJoint("foot_l");
	if (!TestTrue(TEXT("Sampled foot"),Preview.Pose.IsValidIndex(Foot))) return false;
	const FVector Planted=Preview.Pose[Foot].GetLocation();
	TestTrue(TEXT("Strike uses the planted stance"),FMath::Abs(Planted.Z-8.)<1.5 && Planted.X>20.);
	FEAnimSurfaceFrame Impact;
	TestTrue(TEXT("Build the animated armor frame"),Preview.Player.BuildSurfaceFrame(Impact));
	TestEqual(TEXT("Morph bound to the armor shape"),Impact.MorphId,Armor->Shape);
	TestTrue(TEXT("Baked expression at impact"),FMath::IsNearlyEqual(Impact.Morph,.62f,.005f));
	TestTrue(TEXT("Face shape has vertex deltas"),Armor->Vertices.ContainsByPredicate(
		[](const auto& Vertex){return !Vertex.Delta.IsNearlyZero();}));
	const int32 Hand=Bank->Rig->FindJoint("hand_l");
	const int32 Jaw=Bank->Rig->FindJoint("jaw");
	if (Hand==INDEX_NONE || Jaw==INDEX_NONE || !Preview.Pose.IsValidIndex(Hand)) return false;
	const auto StrikeHand=Preview.Pose[Hand];
	Preview.bFrameFace=true;
	Preview.Evaluate();
	TestTrue(TEXT("Solo face retains active channels"),Preview.IsolatingFace());
	TestFalse(TEXT("Attack no longer obscures the face"),Preview.Pose[Hand].Equals(StrikeHand));
	TArray<FTransform> Rest;
	for (const auto& Joint : Bank->Rig->Joints) Rest.Add(Joint.Rest);
	Preview.Player.GetFace()->Pose(Rest);
	TArray<FTransform> Expected;
	FEAnimMotion::BuildComponentPose(*Bank->Rig,Rest,Expected);
	TestTrue(TEXT("Jaw retains sampled rotation"),Preview.Pose[Jaw].Equals(Expected[Jaw]));
	Preview.bSoloFace=false;
	Preview.Evaluate();
	TestTrue(TEXT("Full motion restored"),Preview.Pose[Hand].Equals(StrikeHand));
	Preview.bFrameFace=false;
	if (!GUsingNullRHI)
	{
		auto* BaseFinish=Armor->Sections[0].Material.Get();
		const FName SectionKey=Armor->Sections[0].Id;
		FLinearColor Tint;
		float FinishRoughness=0.f;
		if (!TestTrue(TEXT("Accent exposed by armor material"),BaseFinish &&
			BaseFinish->GetVectorParameterValue(FMaterialParameterInfo(TEXT("EAnim Accent")),Tint))) return false;
		Preview.SetFinish("Armor",SectionKey,BaseFinish,FLinearColor::Blue,.73f);
		auto* Variant=Preview.ResolveFinish("Armor",SectionKey,BaseFinish);
		if (!TestTrue(TEXT("Local variant is a separate material"),Variant && Variant!=BaseFinish)) return false;
		TestTrue(TEXT("Section accent reaches the material"),Variant->GetVectorParameterValue(FMaterialParameterInfo(TEXT("EAnim Accent")),Tint) && Tint.Equals(FLinearColor::Blue));
		TestTrue(TEXT("Section roughness reaches the material"),Variant->GetScalarParameterValue(FMaterialParameterInfo(TEXT("EAnim Roughness")),FinishRoughness) && FMath::IsNearlyEqual(FinishRoughness,.73f));
		TestTrue(TEXT("Other sections retain their materials"),Preview.ResolveFinish("Armor",Armor->Sections[1].Id,BaseFinish)==BaseFinish);
		Preview.ResetFinish("Armor",SectionKey);
		TestTrue(TEXT("Reset restores source material"),Preview.ResolveFinish("Armor",SectionKey,BaseFinish)==BaseFinish && Armor->Sections[0].Material==BaseFinish);
	}
	const FVector2f OriginalUV=Armor->Vertices[0].UV;
	const TArray<float> Upper=Preview.Player.Weights("Upper body");
	UEAnimPart* Weighted=EAnimEditor::MakeMaskPreview(*Armor,Upper,Armor->Sections[0].Material);
	if (!TestNotNull(TEXT("Mask preview surface"),Weighted)) return false;
	TestTrue(TEXT("Mask preview does not modify original UVs"),Weighted!=Armor && Armor->Vertices[0].UV==OriginalUV);
	TestTrue(TEXT("Mask preview retains vertex ordering"),Weighted->Vertices.Num()==Armor->Vertices.Num());
	TestTrue(TEXT("Legs outside the mask"),Weighted->Vertices.ContainsByPredicate(
		[](const auto& Vertex){return Vertex.UV.X<.01f;}));
	TestTrue(TEXT("Arms inside the mask"),Weighted->Vertices.ContainsByPredicate(
		[](const auto& Vertex){return Vertex.UV.X>.99f;}));
	TestTrue(TEXT("Mask shading retains the armor trim"),Weighted->Vertices.ContainsByPredicate(
		[](const auto& Vertex){return Vertex.UV.Y>.55f;}));
	TestFalse(TEXT("Reject incomplete joint masks"),EAnimEditor::MakeMaskPreview(*Armor,{},nullptr)!=nullptr);

	const FEAnimFabric* Fabric = Preview.Garments.Find("Cape");
	if (!TestNotNull(TEXT("Cape solver"),Fabric)) return false;
	TestEqual(TEXT("All garment controls integrated"),Fabric->Current.Num(),48);
	const auto& Cape = Program->Garments[0];
	TestEqual(TEXT("Four shoulder anchors"),Cape.Pins.Num(),4);
	Preview.bFrameCloth=true;
	Preview.ActiveGarment="Cape";
	Preview.Wind=0.f;
	Preview.Scrub(.64);
	if (!TestTrue(TEXT("Cloth preview isolates the reference body"),Preview.IsolatingCloth())) return false;
	const auto Calm=Preview.Garments.FindChecked("Cape").Current;
	if (Calm.Num()!=Cape.Rest.Num() || Calm.IsEmpty()) return false;
	Preview.Wind=.24f;
	Preview.Scrub(.64);
	const auto Breezy=Preview.Garments.FindChecked("Cape").Current;
	if (!TestTrue(TEXT("Applied wind changes the free hem"),Breezy.Num()==Calm.Num() && Breezy.Last().X<Calm.Last().X-.1)) return false;
	for (const auto& Pin : Cape.Pins)
		TestTrue(TEXT("Wind preserves pinned anchors"),Breezy[Pin.Vertex].Equals(Calm[Pin.Vertex],.001));
	Preview.Scrub(.64);
	TestTrue(TEXT("Seeking twice reproduces the same fabric"),Preview.Garments.FindChecked("Cape").Current.Last().Equals(Breezy.Last(),.001));
	Preview.bSoloCloth=false;
	Preview.Scrub(.64);
	TestTrue(TEXT("Animated cloth returns to the program"),Preview.Pose[Hand].Equals(StrikeHand));
	Preview.bFrameCloth=false;
	Preview.ActiveGarment=NAME_None;
	Preview.bShowRoles=true;
	if (!TestEqual(TEXT("Handoff roles"),Program->Roles.Num(),2)) return false;
	TestTrue(TEXT("Handoff occurs at the authored grab"), FMath::IsNearlyEqual(Program->Roles[0].Beat,.45));
	Preview.Scrub(.44);
	TestEqual(TEXT("Both actors admitted"),Preview.Participants.Num(),2);
	TestEqual(TEXT("Owner before transfer"),Preview.SceneOwner,FName("Giver"));
	Preview.Scrub(Program->Roles[0].Beat);
	if (!TestTrue(TEXT("Both role sockets"),Preview.AttachmentSockets.Contains("Giver") && Preview.AttachmentSockets.Contains("Receiver"))) return false;
	TestTrue(TEXT("Both hands meet at the transfer"),Preview.AttachmentSockets["Giver"].Equals(Preview.AttachmentSockets["Receiver"],.1));
	Preview.Scrub(.64);
	TestEqual(TEXT("Owner after transfer"),Preview.SceneOwner,FName("Receiver"));
	TArray<FEAnimSurfaceFrame> Frames;
	TestTrue(TEXT("Handoff poses reach the viewport"),Preview.BuildRoleFrames(Frames));
	TestEqual(TEXT("One frame per participant"),Frames.Num(),2);
	Preview.bShowRoles=false;
	Preview.Scrub(.91);
	TestEqual(TEXT("Recovery after impact"), Preview.Player.CurrentState(),FName("Recover"));
	Preview.Scrub(.12);
	TestEqual(TEXT("Rewind resets the state"), Preview.Player.CurrentState(),FName("Guard"));

	auto* Attack = Program->Cues.FindByPredicate([](const auto& Item){ return Item.Id == "Attack"; });
	auto* Grip = Program->Cues.FindByPredicate([](const auto& Item){ return Item.Id == "Grip"; });
	if (!TestNotNull(TEXT("Attack trigger"),Attack) || !TestNotNull(TEXT("Grip window"),Grip)) return false;
	TestTrue(TEXT("Authored cues default to enabled"),Attack->bEnabled && Grip->bEnabled);
	Attack->bEnabled = false;
	if (!TestTrue(TEXT("Compile muted trigger"),Preview.Compile(Program.Get(),NAME_None))) return false;
	Preview.Scrub(.64);
	TestEqual(TEXT("Disabled trigger cannot start an attack"),Preview.Player.CurrentState(),FName("Guard"));
	Attack->bEnabled = true;
	Grip->bEnabled = false;
	if (!TestTrue(TEXT("Compile muted window"),Preview.Compile(Program.Get(),NAME_None))) return false;
	Preview.Scrub(.64);
	TestEqual(TEXT("Re-enabled trigger starts the attack"),Preview.Player.CurrentState(),FName("Strike"));
	TestFalse(TEXT("Disabled window cannot hold its claim"),Preview.Player.Claims.Contains("Upper body"));
	Grip->bEnabled = true;
	if (!TestTrue(TEXT("Restore authored cues"),Preview.Compile(Program.Get(),NAME_None))) return false;
	Preview.Scrub(.64);
	TestTrue(TEXT("Restored claim"),Preview.Player.Claims.Contains("Upper body"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimStudioCaptureTest, "UnrealExtendedAnimation.Editor.StudioCapture",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FEAnimStudioCaptureTest::RunTest(const FString& Parameters)
{
	if (!FParse::Param(FCommandLine::Get(), TEXT("EAnimStudioCapture")) || GUsingNullRHI)
	{
		AddInfo(TEXT("Capture skipped. Pass -EAnimStudioCapture with a renderer to capture the editor."));
		return true;
	}
	if (!TestTrue(TEXT("Slate initialized"), FSlateApplication::IsInitialized())) return false;
	const FString Folder = FPaths::ProjectSavedDir() / TEXT("ExtendedAnimation/StudioCaptures");
	if (!TestTrue(TEXT("Create studio capture folder"), IFileManager::Get().MakeDirectory(*Folder, true))) return false;
	AddCommand(new EAnimStudioCapture::FCaptureScreens(*this, Folder));
	return true;
}

#endif
