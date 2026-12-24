// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimRecords.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "EAnimProgram.h"
#include "Motion/EAnimMotion.h"
#include "Motion/EAnimPages.h"
#include "ScopedTransaction.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "ExtendedAnimationRecords"
namespace EAnimEditor
{
	static FNameProperty* Identifier(FArrayProperty* Array)
	{
		auto* Struct = Array ? CastField<FStructProperty>(Array->Inner) : nullptr;
		return Struct ? FindFProperty<FNameProperty>(Struct->Struct, TEXT("Id")) : nullptr;
	}

	TArray<FName> Lists(UObject* Asset)
	{
		TArray<FName> Result;
		for (TFieldIterator<FArrayProperty> It(Asset->GetClass()); It; ++It)
		{
			if (It->HasAnyPropertyFlags(CPF_Edit) && !It->HasAnyPropertyFlags(CPF_EditConst) && Identifier(*It))
			{
				Result.Add(It->GetFName());
			}
		}
		return Result;
	}

	TArray<FName> Ids(UObject* Asset, FName List)
	{
		TArray<FName> Result;
		auto* Array = FindFProperty<FArrayProperty>(Asset->GetClass(), List);
		if (auto* Id = Identifier(Array))
		{
			FScriptArrayHelper Values(Array, Array->ContainerPtrToValuePtr<void>(Asset));
			for (int32 i = 0; i < Values.Num(); ++i)
			{
				Result.Add(Id->GetPropertyValue_InContainer(Values.GetRawPtr(i)));
			}
		}
		return Result;
	}

	// Name references are typed by their target list. Identical spellings in unrelated lists are legal.
	static void VisitReferences(UEAnimMotionProgram& P, FName List, TFunctionRef<void(FName&, const TCHAR*, FName, bool)> Visit)
	{
		if (List == "States")
		{
			Visit(P.Entry, TEXT("Program"), TEXT("Entry"), false);
			for (auto& G : P.Groups) Visit(G.Entry, TEXT("Groups"), G.Id, false);
			for (auto& R : P.Rules)
			{
				Visit(R.From, TEXT("Rules"), R.Id, false);
				Visit(R.To, TEXT("Rules"), R.Id, false);
			}
			for (auto& C : P.Cues) Visit(C.State, TEXT("Cues"), C.Id, false);
			for (auto& R : P.Roles) Visit(R.State, TEXT("Roles"), R.Id, true);
		}
		if (List == "Layers") for (auto& S : P.States) Visit(S.Layer, TEXT("States"), S.Id, true);
		if (List == "Groups") for (auto& S : P.States) Visit(S.Group, TEXT("States"), S.Id, true);
		if (List == "Takes") for (auto& S : P.States) Visit(S.Clip, TEXT("States"), S.Id, true);
		if (List == "Masks") for (auto& L : P.Layers) Visit(L.Mask, TEXT("Layers"), L.Id, true);
		if (List == "Inputs") for (auto& R : P.Rules) Visit(R.Guard, TEXT("Rules"), R.Id, true);
		if (List == "Bodies") for (auto& B : P.Bodies) Visit(B.Parent, TEXT("Bodies"), B.Id, true);
	}

	FLinks Links(UObject* Asset, FName List, FName Id)
	{
		FLinks Out;
		if (Id.IsNone()) return Out;
		if (auto* Program = Cast<UEAnimMotionProgram>(Asset))
		{
			Out.Programs.Add(Program);
			if (List == "Roles")
			{
				const auto* Role = Program->Roles.FindByPredicate([Id](const auto& R){ return R.Id == Id; });
				if (Role && Role->bRequired) Out.Blocker = TEXT("Rebind the required role or clear Required before removing it.");
			}
		}
		if (auto* Rig = Cast<UEAnimRigBinding>(Asset); Rig && List == "Roles")
		{
			const auto* Role = Rig->Roles.FindByPredicate([Id](const auto& R){ return R.Id == Id; });
			if (Role && Role->bRequired) Out.Blocker = TEXT("Rebind the required role or clear Required before removing it.");
		}
		if (auto* Bank = Cast<UEAnimMotionBank>(Asset); Bank && List == "Takes")
		{
			auto& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
			if (Registry.IsLoadingAssets())
			{
				Out.Blocker = TEXT("Wait for asset discovery to finish before changing take links.");
				return Out;
			}
			TArray<FName> Packages;
			Registry.GetReferencers(Bank->GetOutermost()->GetFName(), Packages);
			for (FName Package : Packages)
			{
				TArray<FAssetData> Assets;
				Registry.GetAssetsByPackageName(Package, Assets);
				for (const auto& Data : Assets)
				{
					if (Data.AssetClassPath == UEAnimMotionProgram::StaticClass()->GetClassPathName() && !Data.GetAsset())
					{
						Out.Blocker = FString::Printf(TEXT("Cannot load dependent program %s"), *Data.GetObjectPathString());
						return Out;
					}
				}
			}
			for (TObjectIterator<UEAnimMotionProgram> It; It; ++It)
			{
				if (It->Bank == Bank && It->IsAsset() && !It->GetPackage()->HasAnyPackageFlags(PKG_PlayInEditor))
				{
					Out.Programs.Add(*It);
				}
			}
		}
		for (auto* P : Out.Programs)
		{
			VisitReferences(*P, List, [&](FName& Value, const TCHAR* Collection, FName Owner, bool bRequired)
			{
				if (Value != Id) return;
				Out.Descriptions.AddUnique(P->GetName() / Collection / Owner.ToString());
				Out.bNeedsReplacement |= bRequired;
			});
		}
		return Out;
	}

	static FName Unique(const TArray<FName>& All, FName Base)
	{
		for (int32 i = 1; ; ++i)
		{
			const FName Candidate(*FString::Printf(TEXT("%s_%d"), *Base.ToString(), i));
			if (!All.Contains(Candidate)) return Candidate;
		}
	}

	FName Change(UObject* Asset, FName List, FName Id, EChange Edit, FName NewName, const FLinks* References)
	{
		const auto All = Ids(Asset, List);
		const int32 Index = All.IndexOfByKey(Id);
		auto* Array = FindFProperty<FArrayProperty>(Asset->GetClass(), List);
		auto* Key = Identifier(Array);
		if (!Key || (Edit != EChange::Add && Index == INDEX_NONE)) return Id;
		if (Edit == EChange::Rename && (NewName.IsNone() || All.Contains(NewName))) return Id;
		if (Edit == EChange::Remove || Edit == EChange::Rename)
		{
			if (!References || !References->Blocker.IsEmpty()) return Id;
			if (Edit == EChange::Remove && (References->bNeedsReplacement || !NewName.IsNone())
				&& (NewName == Id || !All.Contains(NewName))) return Id;
		}
		const int32 Other = Index + (Edit == EChange::Earlier ? -1 : 1);
		if ((Edit == EChange::Earlier || Edit == EChange::Later) && !All.IsValidIndex(Other)) return Id;

		const FScopedTransaction Tx(LOCTEXT("Edit", "Edit animation records"));
		Asset->Modify();
		FScriptArrayHelper Values(Array, Array->ContainerPtrToValuePtr<void>(Asset));
		FName Result = Id;
		if (Edit == EChange::Add || Edit == EChange::Duplicate)
		{
			Result = Unique(All, Edit == EChange::Add ? List : Id);
			const int32 Added = Values.AddValue();
			if (Edit == EChange::Duplicate) Array->Inner->CopyCompleteValue(Values.GetRawPtr(Added), Values.GetRawPtr(Index));
			Key->SetPropertyValue_InContainer(Values.GetRawPtr(Added), Result);
			if (auto* P = Cast<UEAnimMotionProgram>(Asset); P && List == "States" && P->States.Num() == 1)
			{
				P->Entry = Result;
			}
		}
		else if (Edit == EChange::Remove || Edit == EChange::Rename)
		{
			for (auto* P : References->Programs)
			{
				bool bTouched = false;
				VisitReferences(*P, List, [&](FName& Value, const TCHAR*, FName Owner, bool bRequired)
				{
					if (Value == Id && !NewName.IsNone())
					{
						if (!bTouched && P != Asset) { P->SetFlags(RF_Transactional); P->Modify(); }
						bTouched = true;
						Value = NewName;
					}
				});
				if (List == "States" && NewName.IsNone())
				{
					P->Rules.RemoveAll([Id](const auto& R){ return R.From == Id || R.To == Id; });
					P->Cues.RemoveAll([Id](const auto& C){ return C.State == Id; });
					if (P->Entry == Id) P->Entry = All.Num() > 1 ? All[Index == 0 ? 1 : 0] : NAME_None;
					for (auto& G : P->Groups) if (G.Entry == Id) G.Entry = NAME_None;
				}
				if (bTouched && P != Asset) P->PostEditChange();
			}
			if (Edit == EChange::Remove)
			{
				Values.RemoveValues(Index);
				Result = Values.Num() ? Key->GetPropertyValue_InContainer(Values.GetRawPtr(FMath::Min(Index, Values.Num()-1))) : NAME_None;
			}
			else
			{
				Key->SetPropertyValue_InContainer(Values.GetRawPtr(Index), NewName);
				Result = NewName;
			}
		}
		else Values.SwapValues(Index, Other);
		Asset->PostEditChange();
		return Result;
	}

	FName Connect(UEAnimMotionProgram& Program, FName From, FName To)
	{
		const TArray<FName> States = Ids(&Program, TEXT("States"));
		if (!States.Contains(From) || !States.Contains(To)) return NAME_None;
		const FScopedTransaction Tx(LOCTEXT("Connect", "Add transition"));
		Program.Modify();
		const FName Id = Unique(Ids(&Program, TEXT("Rules")), TEXT("Transition"));
		auto& Rule = Program.Rules.AddDefaulted_GetRef();
		Rule.Id = Id;
		Rule.From = From;
		Rule.To = To;
		Rule.Trigger = Id;
		Program.PostEditChange();
		return Id;
	}

	FName TriggerAt(UEAnimMotionProgram& Program, FName RuleId, double Seconds)
	{
		auto* Rule = Program.Rules.FindByPredicate([RuleId](const auto& R){ return R.Id == RuleId; });
		if (!Rule || Rule->Trigger.IsNone()) return NAME_None;
		const FScopedTransaction Tx(LOCTEXT("AddTrigger", "Add timeline trigger"));
		Program.Modify();
		const FName Id = Unique(Ids(&Program, TEXT("Cues")), Rule->Trigger);
		auto& Cue = Program.Cues.AddDefaulted_GetRef();
		Cue.Id = Id;
		Cue.State = Rule->From;
		Cue.Time = FMath::Max(0., Seconds);
		Cue.Trigger = Rule->Trigger;
		Program.PostEditChange();
		return Id;
	}

	bool Paint(UEAnimMotionProgram& Program, FName Mask, int32 Joint, float Weight, bool bFeather, bool bMirror)
	{
		auto* M = Program.Masks.FindByPredicate([Mask](const auto& V){ return V.Id == Mask; });
		auto* Rig = Program.Bank ? Program.Bank->Rig.Get() : nullptr;
		if (!M || !Rig || !Rig->Joints.IsValidIndex(Joint)) return false;
		const FScopedTransaction Tx(LOCTEXT("Paint", "Paint joint mask"));
		Program.Modify();
		const auto Original = M->Weights;
		for (int32 i = Joint; i < Rig->Joints.Num(); ++i)
		{
			int32 Ancestor = i;
			int32 Distance = 0;
			while (Ancestor > Joint && Ancestor <= i && Distance < Rig->Joints.Num())
			{
				Ancestor = Rig->Joints[Ancestor].Parent;
				++Distance;
			}
			if (Ancestor != Joint) continue;
			const auto& Bone = Rig->Joints[i];
			if (bMirror)
			{
				if (Rig->Joints.IsValidIndex(Bone.Mirror) && Rig->Joints[Bone.Mirror].Mirror == i)
					M->Weights.Add(Rig->Joints[Bone.Mirror].Id, Original.FindRef(Bone.Id));
			}
			else M->Weights.Add(Bone.Id, FMath::Clamp(Weight * (bFeather ? 1.f / (1 + Distance) : 1.f), 0.f, 1.f));
		}
		Program.PostEditChange();
		return true;
	}

	TConstArrayView<UClass*> AssetClasses()
	{
		static UClass* Classes[] = {UEAnimRigBinding::StaticClass(), UEAnimMotionBank::StaticClass(), UEAnimMotionProgram::StaticClass(),
			UEAnimQualityProfile::StaticClass(), UEAnimPart::StaticClass(), UEAnimPageSet::StaticClass(), UEAnimMotionPage::StaticClass()};
		return Classes;
	}

	bool Validate(UObject* Asset, FString& Message)
	{
		if (auto* Page = Cast<UEAnimMotionPage>(Asset)) return Page->Validate(Message);
		if (auto* Set = Cast<UEAnimPageSet>(Asset)) return Set->Validate(Message);
		if (auto* Rig = Cast<UEAnimRigBinding>(Asset)) return Rig->Validate(Message);
		if (auto* Bank = Cast<UEAnimMotionBank>(Asset))
		{
			if (!Bank->Rig)
			{
				Message = TEXT("Assign a rig to this bank.");
				return false;
			}
			return Bank->Validate(*Bank->Rig, Message);
		}
		if (auto* Part = Cast<UEAnimPart>(Asset))
		{
			if (!Part->Rig)
			{
				Message = TEXT("Assign a rig to this part.");
				return false;
			}
			return Part->Validate(*Part->Rig, Message);
		}
		FEFResult Result;
		if (auto* Program = Cast<UEAnimMotionProgram>(Asset)) Result = Program->Validate();
		else if (auto* Profile = Cast<UEAnimQualityProfile>(Asset)) Result = Profile->Validate();
		else
		{
			Message = TEXT("Reimport the part to validate its source geometry.");
			return false;
		}
		Message = Result.ToString();
		return Result.bSuccess;
	}

	UObject* FindIssue(UObject* Asset, const FString& Message, FName& List, FName& Id)
	{
		List = Id = NAME_None;
		if (!Asset) return nullptr;
		auto* P = Cast<UEAnimMotionProgram>(Asset);
		auto* Bank = P ? P->Bank.Get() : Cast<UEAnimMotionBank>(Asset);
		auto* Rig = Bank ? Bank->Rig.Get() : Cast<UEAnimRigBinding>(Asset);
		if (auto* Part = Cast<UEAnimPart>(Asset)) Rig = Part->Rig;
		FString Error;
		if (Rig && !Rig->Validate(Error)) Asset = Rig;
		else if (Bank && !Validate(Bank,Error)) Asset = Bank;
		else if (P && P->Quality && !P->Quality->Validate().bSuccess) Asset = P->Quality;
		// Match complete IDs only. A joint may have the same ID as an invalid role.
		if (Asset == Rig)
		{
			for (const auto& Role : Rig->Roles)
				if (Message.Contains(FString::Printf(TEXT("Role '%s'"),*Role.Id.ToString())))
				{
					List = "Roles";
					Id = Role.Id;
					return Rig;
				}
		}
		int32 Earliest = MAX_int32;
		for (FName Collection : Lists(Asset))
			for (FName Key : Ids(Asset,Collection))
			{
				const FString Name = Key.ToString();
				int32 Position = Message.Find(TEXT("'") + Name + TEXT("'"));
				if (Position == INDEX_NONE) Position = Message.Find(Name + TEXT(": "));
				if (Position == INDEX_NONE || Position >= Earliest) continue;
				if (Position && (FChar::IsAlnum(Message[Position-1]) || Message[Position-1] == '_')) continue;
				List = Collection;
				Id = Key;
				Earliest = Position;
			}
		return Asset;
	}

	bool RebindPin(UEAnimMotionProgram& Program, FName Garment, int32 Pin, FName Driver)
	{
		auto* G = Program.Garments.FindByPredicate([Garment](const auto& Row){ return Row.Id == Garment; });
		auto* Rig = Program.Bank ? Program.Bank->Rig.Get() : nullptr;
		if (!G || !G->Pins.IsValidIndex(Pin) || !Rig || !G->Rest.IsValidIndex(G->Pins[Pin].Vertex)) return false;
		const int32 Bone = Rig->FindJoint(Driver);
		const int32 Frame = Rig->FindJoint(G->Driver);
		if (Frame < 0 && !G->Driver.IsNone()) return false;
		TArray<FTransform> Local, Pose;
		for (const auto& J : Rig->Joints) Local.Add(J.Rest);
		if (Bone < 0 || !FEAnimMotion::BuildComponentPose(*Rig,Local,Pose) ||
			Pose[Bone].GetScale3D().GetAbsMin() <= UE_SMALL_NUMBER) return false;
		const FScopedTransaction Tx(LOCTEXT("BindPin","Bind cloth pin to joint"));
		Program.Modify();
		auto& Binding = G->Pins[Pin];
		Binding.Driver = Driver;
		const auto& Rest = G->Rest[Binding.Vertex];
		Binding.Offset = Pose[Bone].InverseTransformPosition(Frame < 0 ? Rest : Pose[Frame].TransformPosition(Rest));
		Program.PostEditChange();
		return true;
	}

	bool UpgradeSource(UEAnimMotionProgram& Program,FString& Message)
	{
		using P = UEAnimMotionProgram;
		// The v0 test schema used the first state as entry and same-name clips by default.
		// Never stamp a version over an opaque cooked payload or an unknown delta convention.
		if (Program.GetOutermost()->HasAnyPackageFlags(PKG_Cooked | PKG_FilterEditorOnly))
		{
			Message = TEXT("Open the source program, then rebuild and cook its content together.");
			return false;
		}
		if (Program.Version == P::CurrentVersion)
		{
			Message = TEXT("Program is already current.");
			return false;
		}
		if (Program.Version != 0 || (Program.Capabilities != 0 && Program.Capabilities != P::CapabilityVersion) ||
			(Program.Deadlines != 0 && Program.Deadlines != P::DeadlineVersion) ||
			(Program.LocalDelta != 0 && Program.LocalDelta != P::DeltaVersion))
		{
			Message = TEXT("Unsupported source schema. Restore its matching plugin and content.");
			return false;
		}
		TStrongObjectPtr<P> Draft(DuplicateObject(&Program,GetTransientPackage()));
		Draft->Version = P::CurrentVersion;
		Draft->Capabilities = P::CapabilityVersion;
		Draft->Deadlines = P::DeadlineVersion;
		Draft->LocalDelta = P::DeltaVersion;
		if (Draft->Entry.IsNone() && Draft->States.Num()) Draft->Entry = Draft->States[0].Id;
		for (auto& State : Draft->States) if (State.Clip.IsNone()) State.Clip = State.Id;
		if (!Validate(Draft.Get(),Message)) return false;
		const FScopedTransaction Tx(LOCTEXT("Upgrade","Upgrade animation program source"));
		Program.Modify();
		Program.Version = Draft->Version;
		Program.Capabilities = Draft->Capabilities;
		Program.Deadlines = Draft->Deadlines;
		Program.LocalDelta = Draft->LocalDelta;
		Program.Entry = Draft->Entry;
		Program.States = MoveTemp(Draft->States);
		Program.PostEditChange();
		Message = TEXT("Program upgraded. Review the diff before saving. Undo restores the original source.");
		return true;
	}

	bool FillStarter(UEAnimMotionProgram& Program)
	{
		if (Program.States.Num() || !Program.Bank || Program.Bank->Takes.IsEmpty()) return false;
		const FScopedTransaction Tx(LOCTEXT("Starter", "Build starter motion program"));
		Program.Modify();
		if (!Program.PopulateFromBank()) return false;
		for (int32 i = 0; i < Program.States.Num() && Program.States.Num() > 1; ++i)
		{
			auto& Rule = Program.Rules.AddDefaulted_GetRef();
			Rule.From = Program.States[i].Id;
			Rule.To = Program.States[(i + 1) % Program.States.Num()].Id;
			Rule.Id = *FString::Printf(TEXT("Next_%d"), i+1);
			Rule.Trigger = TEXT("Next");
		}
		Program.PostEditChange();
		return true;
	}
}
#undef LOCTEXT_NAMESPACE
