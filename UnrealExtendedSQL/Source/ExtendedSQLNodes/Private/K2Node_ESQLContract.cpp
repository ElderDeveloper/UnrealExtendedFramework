// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "K2Node_ESQLContract.h"

#include "ESQLWrites.h"
#include "BlueprintActionDatabaseRegistrar.h"
#include "BlueprintNodeSignature.h"
#include "BlueprintNodeSpawner.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_AssignmentStatement.h"
#include "K2Node_CallFunction.h"
#include "K2Node_TemporaryVariable.h"
#include "Json/EFJsonTypes.h"
#include "KismetCompiler.h"
#include <charconv>

namespace
{
	/** The end of the runtime functions that bind and read a pin. */
	FString Suffix(const ESQL::FDeclaredField& Field)
	{
		const FString& Type = Field.Type;
		if (Field.Pin == TEXT("localized")) return TEXT("Localized");
		if (Field.Pin == TEXT("json")) return TEXT("Json");
		if (Type == TEXT("int64")) return TEXT("Integer64");
		if (Type == TEXT("int32")) return TEXT("Integer32");
		if (Type == TEXT("double")) return TEXT("Number");
		if (Type == TEXT("bool")) return TEXT("Flag");
		if (Type == TEXT("text")) return TEXT("String");
		return TEXT("Bytes");
	}

	const ESQL::Bindings::FEntry* FindEntry(const TArray<ESQL::Bindings::FEntry>& Entries, const FString& Profile, const FString& Id)
	{
		return Entries.FindByPredicate([&](const auto& Item){ return Item.Profile.Equals(Profile) && Item.Shape.Id.Equals(Id); });
	}

	FName FieldPin(const ESQL::FDeclaredField& Field, bool bNull = false)
	{
		return FName(*((bNull ? TEXT("SQLNull_") : TEXT("SQLValue_")) + Field.Id));
	}

	FString Literal(const ESQL::FDeclaredField& Field)
	{
		const auto& Default = Field.Default.GetValue();
		if (Default.Type == EESQLType::Text) return Default.TextValue;
		if (Default.Type == EESQLType::Real)
		{
			// LexToString rounds to six decimals. The pin has to carry the declared value.
			char Text[64] = {};
			std::to_chars(Text, Text + sizeof(Text) - 1, Default.RealValue);
			return ANSI_TO_TCHAR(Text);
		}
		if (Field.Type == TEXT("bool")) return Default.IntegerValue ? TEXT("true") : TEXT("false");
		return LexToString(Default.IntegerValue);
	}

	FEdGraphPinType PinType(const ESQL::FDeclaredField& Field, bool bMany)
	{
		using Schema = UEdGraphSchema_K2;
		FEdGraphPinType Type;
		if (Field.Type == TEXT("int64")) Type.PinCategory = Schema::PC_Int64;
		else if (Field.Type == TEXT("int32")) Type.PinCategory = Schema::PC_Int;
		else if (Field.Pin == TEXT("localized")) Type.PinCategory = Schema::PC_Text;
		else if (Field.Pin == TEXT("json"))
		{
			Type.PinCategory = Schema::PC_Struct;
			Type.PinSubCategoryObject = FEFJsonValue::StaticStruct();
		}
		else if (Field.Type == TEXT("text")) Type.PinCategory = Schema::PC_String;
		else if (Field.Type == TEXT("bool")) Type.PinCategory = Schema::PC_Boolean;
		else if (Field.Type == TEXT("double"))
		{
			Type.PinCategory = Schema::PC_Real;
			Type.PinSubCategory = Schema::PC_Double;
		}
		else
		{
			Type.PinCategory = Schema::PC_Struct;
			Type.PinSubCategoryObject = FESQLBytes::StaticStruct();
		}
		if (!Field.bInput && bMany) Type.ContainerType = EPinContainerType::Array;
		return Type;
	}
}

void UK2Node_ESQLContract::Configure(const ESQL::Bindings::FEntry& Entry)
{
	ProfileId = Entry.Profile;
	ContractId = Entry.Shape.Id;
	Title = Entry.Shape.Node;
	Declaration = Entry.Json;
	InitializeProxyFromFunction(Entry.Shape.bWrite ?
		UESQLMutation::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UESQLMutation, Transaction)) :
		UESQLRead::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UESQLRead, ReadNamed)));
}

FText UK2Node_ESQLContract::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	const FString Name = Title.IsEmpty() ? FName::NameToDisplayString(ContractId.Replace(TEXT("_"), TEXT(" ")), false) : Title;
	return FText::FromString(Name + TEXT(" (") + ProfileId + TEXT(")"));
}

FText UK2Node_ESQLContract::GetMenuCategory() const
{
	return FText::FromString(TEXT("Extended SQL|Generated|") + ProfileId);
}

FBlueprintNodeSignature UK2Node_ESQLContract::GetSignature() const
{
	FBlueprintNodeSignature Result(GetClass());
	Result.AddNamedValue(TEXT("Profile"), ProfileId);
	Result.AddNamedValue(TEXT("Contract"), ContractId);
	return Result;
}

void UK2Node_ESQLContract::GetMenuActions(FBlueprintActionDatabaseRegistrar& Registrar) const
{
	if (!Registrar.IsOpenForRegistration(GetClass())) return;
	TArray<ESQL::Bindings::FEntry> Entries;
	FString Error;
	if (!ESQL::Bindings::Discover(Entries, Error))
	{
		UE_LOG(LogTemp, Warning, TEXT("The Blueprint menu has no generated SQL nodes. %s"), *Error);
		return;
	}
	for (const auto& Entry : Entries)
	{
		auto* Spawner = UBlueprintNodeSpawner::Create(GetClass());
		Spawner->CustomizeNodeDelegate = UBlueprintNodeSpawner::FCustomizeNodeDelegate::CreateLambda(
			[Entry](UEdGraphNode* Node, bool){ CastChecked<UK2Node_ESQLContract>(Node)->Configure(Entry); });
		Registrar.AddBlueprintAction(GetClass(), Spawner);
	}
}

bool UK2Node_ESQLContract::CheckBinding(const TArray<ESQL::Bindings::FEntry>& Entries, FString& Error) const
{
	ESQL::FDeclaredContract Saved;
	const auto* Current = FindEntry(Entries, ProfileId, ContractId);
	if (!Current || !ESQL::DescribeContract(Declaration, Saved) ||
		ESQL::Bindings::Signature(Current->Shape) != ESQL::Bindings::Signature(Saved))
	{
		Error = TEXT("Missing or incompatible SQL contract ") + ProfileId + TEXT("/") + ContractId;
		return false;
	}
	for (const auto& Field : Current->Shape.Fields)
	{
		const auto* Pin = FindPin(FieldPin(Field), Field.bInput ? EGPD_Input : EGPD_Output);
		if (!Pin || Pin->bOrphanedPin || Pin->PinType != PinType(Field, Saved.Cardinality == TEXT("many")) ||
			(Field.bNullable && !FindPin(FieldPin(Field, true))))
		{
			Error = TEXT("Broken SQL pin ") + ContractId + TEXT("/") + Field.Id;
			return false;
		}
	}
	return true;
}

void UK2Node_ESQLContract::AllocateDefaultPins()
{
	ESQL::FDeclaredContract Shape;
	if (!ESQL::DescribeContract(Declaration, Shape)) return;
	Super::AllocateDefaultPins();
	const auto* Schema = GetDefault<UEdGraphSchema_K2>();
	for (const FName Name : {FName(TEXT("ProfileId")), FName(TEXT("Query")), FName(TEXT("Commands")), FName(TEXT("Inputs"))})
		if (auto* Pin = FindPin(Name)) Pin->bHidden = true;
	Schema->SetPinAutogeneratedDefaultValue(FindPinChecked(TEXT("ProfileId")), ProfileId);
	if (!Shape.bWrite) Schema->SetPinAutogeneratedDefaultValue(FindPinChecked(TEXT("Query")), ContractId);
	const bool bMany = Shape.Cardinality == TEXT("many");
	CreatePin(EGPD_Output, UEdGraphSchema_K2::PC_Int, TEXT("RowCount"));
	for (const auto& Field : Shape.Fields)
	{
		const auto Direction = Field.bInput ? EGPD_Input : EGPD_Output;
		const auto Type = PinType(Field, bMany);
		auto* Pin = CreatePin(Direction, Type, FieldPin(Field));
		Pin->PinFriendlyName = FText::FromString(Field.Label());
		Pin->PinToolTip = Field.Name + TEXT(" (") + Field.Type + TEXT(")  ") + Field.Id;
		if (Field.bInput)
		{
			if (Field.Default && Field.Default->Type != EESQLType::Null)
				Schema->SetPinAutogeneratedDefaultValue(Pin, Literal(Field));
			else Schema->SetPinAutogeneratedDefaultValueBasedOnType(Pin);
		}
		if (Field.bNullable)
		{
			FEdGraphPinType Bool;
			Bool.PinCategory = UEdGraphSchema_K2::PC_Boolean;
			Bool.ContainerType = Type.ContainerType;
			auto* Null = CreatePin(Direction, Bool, FieldPin(Field, true));
			Null->PinFriendlyName = FText::FromString(Field.Label() + TEXT(" Is Null"));
			if (Field.bInput) Schema->SetPinAutogeneratedDefaultValue(Null,
				Field.Default && Field.Default->Type == EESQLType::Null ? TEXT("true") : TEXT("false"));
		}
	}
}

void UK2Node_ESQLContract::ExpandNode(FKismetCompilerContext& CompilerContext, UEdGraph* SourceGraph)
{
	TArray<ESQL::Bindings::FEntry> Entries;
	FString Error;
	if (!ESQL::Bindings::Discover(Entries, Error) || !CheckBinding(Entries, Error))
	{
		CompilerContext.MessageLog.Error(*(Error + TEXT(" on @@. Review the contract and replace incompatible nodes.")), this);
		BreakAllNodeLinks();
		return;
	}
	ExpandSplitPins(CompilerContext, SourceGraph); // The base class does this last, when the SQL pins are already gone.
	const auto& Shape = FindEntry(Entries, ProfileId, ContractId)->Shape;
	const auto* Schema = CompilerContext.GetSchema();
	auto Call = [&](const FString& Function)
	{
		auto* Node = CompilerContext.SpawnIntermediateNode<UK2Node_CallFunction>(this, SourceGraph);
		Node->SetFromFunction(UESQLContractPins::StaticClass()->FindFunctionByName(FName(*Function)));
		Node->AllocateDefaultPins();
		return Node;
	};
	bool bValid = true;
	auto Connect = [&](UEdGraphPin* From, UK2Node* Target, const TCHAR* To)
	{
		bValid &= Schema->TryCreateConnection(From, Target->FindPinChecked(To, EGPD_Input));
	};
	auto Move = [&](UEdGraphPin* Original, UK2Node* Node, const TCHAR* Name)
	{
		if (Original) bValid &= CompilerContext.MovePinLinksToIntermediate(*Original, *Node->FindPinChecked(Name)).CanSafeConnect();
	};
	// Decode a column when the query completes and keep the result. A pure reader left in the graph would run again
	// for every node that uses the pin, so a loop over the rows would decode all of them once per step.
	auto Keep = [&](UEdGraphPin* Original, UK2Node* Reader, const TCHAR* Name)
	{
		if (!Original || Original->LinkedTo.IsEmpty()) return;
		const auto& Type = Original->PinType;
		auto* Kept = CompilerContext.SpawnInternalVariable(this, Type.PinCategory, Type.PinSubCategory,
			Type.PinSubCategoryObject.Get(), Type.ContainerType, Type.PinValueType);
		bValid &= CompilerContext.MovePinLinksToIntermediate(*Original, *Kept->GetVariablePin()).CanSafeConnect();
		for (const TCHAR* Completion : {TEXT("OnSuccess"), TEXT("OnFailure")})
		{
			auto* Exec = FindPinChecked(Completion, EGPD_Output);
			auto* Assign = CompilerContext.SpawnIntermediateNode<UK2Node_AssignmentStatement>(this, SourceGraph);
			Assign->AllocateDefaultPins();
			bValid &= CompilerContext.MovePinLinksToIntermediate(*Exec, *Assign->GetThenPin()).CanSafeConnect();
			bValid &= Schema->TryCreateConnection(Exec, Assign->GetExecPin());
			bValid &= Schema->TryCreateConnection(Kept->GetVariablePin(), Assign->GetVariablePin());
			Assign->NotifyPinConnectionListChanged(Assign->GetVariablePin());
			bValid &= Schema->TryCreateConnection(Reader->FindPinChecked(Name, EGPD_Output), Assign->GetValuePin());
			Assign->NotifyPinConnectionListChanged(Assign->GetValuePin());
		}
	};
	auto* Arguments = Call(TEXT("EmptyInputs"));
	auto* Rows = FindPinChecked(TEXT("Rows"));
	auto* Count = FindPinChecked(TEXT("RowCount"));
	if (Count->LinkedTo.Num())
	{
		auto* Size = Call(TEXT("RowCount"));
		Connect(Rows, Size, TEXT("Rows"));
		Move(Count, Size, TEXT("ReturnValue"));
	}
	RemovePin(Count);
	for (const auto& Field : Shape.Fields)
	{
		auto* Pin = FindPinChecked(FieldPin(Field));
		auto* Null = Field.bNullable ? FindPinChecked(FieldPin(Field, true)) : nullptr;
		if (Field.bInput)
		{
			auto* Bind = Call(TEXT("Bind") + Suffix(Field));
			Connect(Arguments->GetReturnValuePin(), Bind, TEXT("Inputs"));
			Schema->TrySetDefaultValue(*Bind->FindPinChecked(TEXT("Name")), Field.Name);
			Move(Pin, Bind, TEXT("Value"));
			Move(Null, Bind, TEXT("bNull"));
			Arguments = Bind;
		}
		else if (Pin->LinkedTo.Num() || (Null && Null->LinkedTo.Num()))
		{
			auto* Column = Call(TEXT("Read") + Suffix(Field));
			Connect(Rows, Column, TEXT("Rows"));
			Schema->TrySetDefaultValue(*Column->FindPinChecked(TEXT("Id")), Field.Id);
			const bool bMany = Shape.Cardinality == TEXT("many");
			Keep(Pin, Column, bMany ? TEXT("Values") : TEXT("Value"));
			Keep(Null, Column, bMany ? TEXT("Nulls") : TEXT("bNull"));
		}
		if (Null) RemovePin(Null);
		RemovePin(Pin);
	}
	if (Shape.bWrite)
	{
		auto* Make = Call(TEXT("SingleCommand"));
		Connect(Arguments->GetReturnValuePin(), Make, TEXT("Inputs"));
		Schema->TrySetDefaultValue(*Make->FindPinChecked(TEXT("Name")), ContractId);
		Arguments = Make;
	}
	Connect(Arguments->GetReturnValuePin(), this, Shape.bWrite ? TEXT("Commands") : TEXT("Inputs"));
	if (!bValid) CompilerContext.MessageLog.Error(TEXT("Could not expand SQL contract pins for @@"), this);
	Super::ExpandNode(CompilerContext, SourceGraph);
}
