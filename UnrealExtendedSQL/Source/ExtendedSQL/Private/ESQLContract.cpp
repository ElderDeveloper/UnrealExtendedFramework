// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLContract.h"
#include "ESQLFunctionsInternal.h"
#include "ESQLContractPins.h"

#include "ESQLFormat.h"
#include "Json/EFJsonLibrary.h"

namespace ESQL
{
namespace
{
	using FValues = TArray<TSharedPtr<FJsonValue>>;

	FESQLResult InvalidContract(const FString& Message)
	{
		return FESQLResult::Error(EESQLStatus::SchemaMismatch, Message);
	}

	bool StringField(const FJsonObject& Object, const TCHAR* Key, FString& Value)
	{
		return Object.HasTypedField<EJson::String>(Key) && Object.TryGetStringField(Key, Value)
			&& Value.Len() == FCString::Strlen(*Value);
	}

	bool ParseDefault(const FJsonValue& Json, FContractField& Field)
	{
		FESQLValue Value;
		if (Json.Type == EJson::String && Field.Storage == EESQLType::Text)
			Value = FESQLValue::Text(Json.AsString());
		else if (Json.Type == EJson::Boolean && Field.Type == TEXT("bool"))
			Value = FESQLValue::Integer(Json.AsBool() ? 1 : 0);
		else if (Json.Type == EJson::Number && Field.Storage == EESQLType::Real)
			Value = FESQLValue::Real(Json.AsNumber());
		else if (Json.Type == EJson::Number && Field.Storage == EESQLType::Integer)
		{
			// JSON numbers arrive as doubles. Larger integers must be bound by the caller.
			const double Number = Json.AsNumber();
			if (!(FMath::Abs(Number) <= 9007199254740991.0) || static_cast<int64>(Number) != Number) return false;
			Value = FESQLValue::Integer(static_cast<int64>(Number));
		}
		else if (Json.Type != EJson::Null) return false;
		if (!Field.Accepts(Value)) return false;
		Field.Default = MoveTemp(Value);
		return true;
	}

	bool ParseFields(const FJsonObject& Root, bool bInputs, TSet<FString>& PinIds, TArray<FContractField>& Out)
	{
		const FValues* Fields = nullptr;
		TSet<FString> Names;
		if (!Root.TryGetArrayField(bInputs ? TEXT("parameters") : TEXT("columns"), Fields)) return false;
		for (const TSharedPtr<FJsonValue>& Value : *Fields)
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(Object) || !Object->IsValid()) return false;
			const FJsonObject& Json = **Object;
			FContractField Field;
			FString PinId;
			if (!StringField(Json, TEXT("id"), PinId) || !Format::ValidName(PinId) || PinIds.Contains(PinId)
				|| !StringField(Json, bInputs ? TEXT("name") : TEXT("alias"), Field.Name)
				|| !Format::ValidName(Field.Name) || Names.Contains(Field.Name)
				|| !StringField(Json, TEXT("type"), Field.Type)
				|| !Format::ReadLimit(Json, TEXT("max_bytes"), Field.MaxBytes)
				|| Json.HasField(TEXT("from"))) return false;
			PinIds.Add(PinId);
			Field.PinId = MoveTemp(PinId);
			Names.Add(Field.Name);
			Field.bNullable = Field.Type.RemoveFromEnd(TEXT("?"));
			if (Field.Type.Equals(TEXT("int64")) || Field.Type.Equals(TEXT("int32")) || Field.Type.Equals(TEXT("bool")))
				Field.Storage = EESQLType::Integer;
			else if (Field.Type.Equals(TEXT("text"))) Field.Storage = EESQLType::Text;
			else if (Field.Type.Equals(TEXT("bytes"))) Field.Storage = EESQLType::Blob;
			else if (Field.Type.Equals(TEXT("double"))) Field.Storage = EESQLType::Real;
			else return false;
			if (const TSharedPtr<FJsonValue> Default = Json.TryGetField(TEXT("default")))
			{
				if (!bInputs || !ParseDefault(*Default, Field)) return false;
			}
			Out.Add(MoveTemp(Field));
		}
		return true;
	}
}

bool DescribeContract(const FString& Json, FDeclaredContract& Out)
{
	FEFJsonObject Parsed;
	if (!UEFJsonLibrary::ParseJsonObject(Json, Parsed) || !Parsed.IsValid()) return false;
	const auto& Object = *Parsed.Object;
	FDeclaredContract Shape;
	FString Mode;
	int32 Version = 0;
	if (!StringField(Object, TEXT("id"), Shape.Id) || !Format::ValidName(Shape.Id) ||
		!Format::ReadLimit(Object, TEXT("version"), Version) ||
		!StringField(Object, TEXT("mode"), Mode) || (!Mode.Equals(TEXT("read")) && !Mode.Equals(TEXT("write"))))
		return false;
	Shape.bWrite = Mode.Equals(TEXT("write"));
	TSet<FString> Ids;
	TArray<FContractField> Inputs, Outputs;
	if (!ParseFields(Object, true, Ids, Inputs) ||
		(Object.HasField(TEXT("columns")) && !ParseFields(Object, false, Ids, Outputs))) return false;
	if (Outputs.IsEmpty() && !Shape.bWrite) return false;
	if (!Outputs.IsEmpty() && (!StringField(Object, TEXT("cardinality"), Shape.Cardinality) ||
		!(Shape.Cardinality.Equals(TEXT("one")) || Shape.Cardinality.Equals(TEXT("many")) ||
		  Shape.Cardinality.Equals(TEXT("optional")) || (Shape.Cardinality.Equals(TEXT("scalar")) && Outputs.Num() == 1))))
		return false;
	StringField(Object, TEXT("node"), Shape.Node);
	for (const auto& Field : Inputs)
		Shape.Fields.Add({Field.PinId, Field.Name, Field.Type, true, Field.bNullable, Field.Default});
	for (int32 I = 0; I < Outputs.Num(); ++I)
	{
		const auto& Field = Outputs[I];
		auto& Pin = Shape.Fields.Add_GetRef({Field.PinId, Field.Name, Field.Type, false, Field.bNullable, {}});
		const FJsonObject& Column = *Object.GetArrayField(TEXT("columns"))[I]->AsObject();
		StringField(Column, TEXT("member"), Pin.Member);
		if (Column.HasField(TEXT("pin")) && (!StringField(Column, TEXT("pin"), Pin.Pin) || Field.Storage != EESQLType::Text ||
			!(Pin.Pin.Equals(TEXT("localized")) || Pin.Pin.Equals(TEXT("json"))))) return false;
	}
	Out = MoveTemp(Shape);
	return true;
}

bool FContractField::Accepts(const FESQLValue& Value) const
{
	if (Value.Type == EESQLType::Null) return bNullable;
	if (Value.Type != Storage) return false;
	switch (Storage)
	{
	case EESQLType::Integer:
		if (Type == TEXT("int32")) return Value.IntegerValue >= MIN_int32 && Value.IntegerValue <= MAX_int32;
		return Type != TEXT("bool") || Value.IntegerValue == 0 || Value.IntegerValue == 1;
	case EESQLType::Real:
		return FMath::IsFinite(Value.RealValue);
	case EESQLType::Text:
		return Value.TextValue.Len() <= MaxBytes && Value.TextValue.Len() == FCString::Strlen(*Value.TextValue)
			&& (MaxBytes == MAX_int32 || FTCHARToUTF8(*Value.TextValue).Length() <= MaxBytes);
	case EESQLType::Blob:
		return Value.BlobValue.Num() <= MaxBytes;
	default:
		return false;
	}
}

FESQLResult FContract::Load(sqlite3* Db, const FESQLLimits& Limits, bool bAuthority,
	const FString& Sql, const FString& ContractJson)
{
	FEFJsonObject Parsed;
	if (!UEFJsonLibrary::ParseJsonObject(ContractJson, Parsed) || !Parsed.IsValid())
		return InvalidContract(TEXT("Invalid contract JSON."));
	const FJsonObject& Root = *Parsed.Object;
	int32 Version = 0;
	FString Mode;
	if (!StringField(Root, TEXT("id"), Id) || !Format::ValidName(Id)
		|| !Format::ReadLimit(Root, TEXT("version"), Version)
		|| !StringField(Root, TEXT("mode"), Mode) || !(Mode.Equals(TEXT("read")) || Mode.Equals(TEXT("write"))))
		return InvalidContract(TEXT("Expected a read or write contract with a positive version and a snake_case id."));
	SchemaVersion = Version;
	StringField(Root, TEXT("gameplay_source"), SourceRevision);
	bWrite = Mode.Equals(TEXT("write"));
	if (bWrite && !bAuthority)
		return FESQLResult::Error(EESQLStatus::AccessDenied, TEXT("Commands require an authority session."));
	if (Root.HasField(TEXT("runs_on")))
	{
		FString Target;
		if (!StringField(Root, TEXT("runs_on"), Target) || !Target.Equals(TEXT("server")) || !bAuthority)
			return FESQLResult::Error(EESQLStatus::AccessDenied, TEXT("The requested target is unavailable."));
	}

	TSet<FString> PinIds;
	if (!ParseFields(Root, true, PinIds, Parameters))
		return InvalidContract(TEXT("Invalid parameter ids, names, types or defaults."));
	FESQLResult Prepared = Execution::Describe(Db, Sql, bWrite, Limits, Statements);
	if (!Prepared.IsSuccess()) return Prepared;
	if (Statements.ContainsByPredicate([](const auto& L) { return L.bUsesCall; }))
	{
		TSet<FString> Declared;
		if (Root.HasField(TEXT("calculations")))
		{
			const FValues* Names = nullptr;
			if (!Root.TryGetArrayField(TEXT("calculations"), Names) || Names->Num() > 128)
				return InvalidContract(TEXT("Expected a bounded calculation list."));
			for (const auto& Value : *Names)
			{
				FString Key;
				if (!Value || !Value->TryGetString(Key) || !Format::ValidName(Key) || Declared.Contains(Key))
					return InvalidContract(TEXT("Expected unique calculation IDs."));
				Declared.Add(Key);
			}
		}
		auto Allowed = MakeShared<TSet<FString>>(Declared);
		for (const auto& Layout : Statements)
		{
			if (!Layout.bUsesCall) continue;
			const auto Check = Functions::Validate(Layout.Sql, Declared, *Allowed);
			if (!Check.IsSuccess()) return Check;
		}
		Calculations = Allowed;
	}
	TSet<FString> Used;
	for (const Execution::FLayout& Layout : Statements)
	{
		for (const FString& Name : Layout.Parameters)
		{
			if (!Parameters.ContainsByPredicate([&](const FContractField& Input) { return Input.Name.Equals(Name); }))
				return InvalidContract(TEXT("Undeclared SQL parameter."));
			Used.Add(Name);
		}
	}
	if (Used.Num() != Parameters.Num()) return InvalidContract(TEXT("A contract parameter is unused."));

	const FJsonObject* Budget = nullptr;
	FString Class = bWrite ? TEXT("command") : TEXT("interaction");
	if (Root.HasField(TEXT("budget")))
	{
		const TSharedPtr<FJsonObject>* Object = nullptr;
		if (!Root.TryGetObjectField(TEXT("budget"), Object) || !StringField(**Object, TEXT("class"), Class))
			return InvalidContract(TEXT("Missing budget class."));
		Budget = Object->Get();
		for (const auto& Pair : Budget->Values)
		{
			const FStringView Key = MakeStringView(Pair.Key);
			if (!Key.Equals(TEXT("class")) && !Key.Equals(TEXT("max_rows")) &&
				!Key.Equals(TEXT("max_steps")) && !Key.Equals(TEXT("fixtures")))
				return InvalidContract(TEXT("Unknown budget option: ") + FString(Key));
		}
		const FValues* Fixtures = nullptr;
		if (Budget->HasField(TEXT("fixtures")) &&
			(!Budget->TryGetArrayField(TEXT("fixtures"), Fixtures) ||
			 Fixtures->ContainsByPredicate([](const auto& Item){ return !Item || Item->Type != EJson::Object; })))
			return InvalidContract(TEXT("Expected fixture parameter maps."));
		if (Class.Equals(TEXT("frame")) && (!Fixtures || Fixtures->IsEmpty()))
			return InvalidContract(TEXT("Frame queries require a fixture."));
	}
	if (bWrite)
	{
		MaxSteps = Limits.MaxCommandSteps;
		MaxRows = Limits.MaxRows;
		if (Budget && (!Class.Equals(TEXT("command")) || !Format::ReadLimit(*Budget, TEXT("max_steps"), MaxSteps)
			|| !Format::ReadLimit(*Budget, TEXT("max_rows"), MaxRows)))
			return InvalidContract(TEXT("Invalid command budget."));
		const FValues* Expected = nullptr;
		const FValues* Reasons = nullptr;
		if (!Root.TryGetArrayField(TEXT("expect_rows"), Expected) || Expected->Num() != Statements.Num()
			|| (Root.HasField(TEXT("refused_as")) && (!Root.TryGetArrayField(TEXT("refused_as"), Reasons)
				|| Reasons->Num() != Statements.Num())))
			return InvalidContract(TEXT("Specify one affected-row check and optional reason per statement."));
		for (int32 Index = 0; Index < Statements.Num(); ++Index)
		{
			const TSharedPtr<FJsonValue>& Check = (*Expected)[Index];
			if (Index + 1 < Statements.Num() && !Statements[Index].Columns.IsEmpty())
				return InvalidContract(TEXT("Only the final command statement may return rows."));
			const bool bMinimum = Check->Type == EJson::Object;
			AtLeast.Add(bMinimum);
			const auto Value = bMinimum && Check->AsObject()->Values.Num() == 1
				? Check->AsObject()->TryGetField(TEXT("min")) : Check;
			const double Number = Value && Value->Type == EJson::Number ? Value->AsNumber() : -1;
			if (!(Number >= 0 && Number <= MAX_int32) || static_cast<int32>(Number) != Number)
				return InvalidContract(TEXT("Expected a nonnegative affected-row count."));
			ExpectedRows.Add(static_cast<int32>(Number));
			if (Reasons)
			{
				if ((*Reasons)[Index]->Type != EJson::String || (*Reasons)[Index]->AsString().IsEmpty())
					return InvalidContract(TEXT("Invalid refusal code."));
				Refusals.Add((*Reasons)[Index]->AsString());
			}
		}
		if (Statements.Last().Columns.IsEmpty())
		{
			const FValues* Outputs = nullptr;
			if (Root.HasField(TEXT("columns")) && (!Root.TryGetArrayField(TEXT("columns"), Outputs) || Outputs->Num()))
				return InvalidContract(TEXT("Declared command outputs require RETURNING."));
			return {};
		}
	}
	else
	{
		bFrame = Class.Equals(TEXT("frame"));
		bBackground = Class.Equals(TEXT("background"));
		if (!bFrame && !Class.Equals(TEXT("interaction")) && !bBackground)
			return InvalidContract(TEXT("Unknown read budget class."));
		MaxRows = bFrame ? 100 : Limits.MaxRows;
		MaxSteps = bFrame ? 1500 : Limits.MaxReadSteps;
		if (Budget && (!Format::ReadLimit(*Budget, TEXT("max_rows"), MaxRows) ||
			!Format::ReadLimit(*Budget, TEXT("max_steps"), MaxSteps)))
			return InvalidContract(TEXT("Expected positive row and step limits."));
		if (bFrame && (MaxRows > 100 || MaxSteps > 1500 || Statements[0].bUsesJson))
			return InvalidContract(TEXT("Frame queries allow 100 rows, 1500 steps and no JSON functions."));
		MaxSteps = FMath::Min(MaxSteps, Limits.MaxReadSteps);
	}
	MaxRows = FMath::Min(MaxRows, Limits.MaxRows);
	FString Cardinality;
	if (!StringField(Root, TEXT("cardinality"), Cardinality)) return InvalidContract(TEXT("Missing read cardinality."));
	if (Cardinality.Equals(TEXT("one")) || Cardinality.Equals(TEXT("scalar"))) MinRows = MaxRows = 1;
	else if (Cardinality.Equals(TEXT("optional"))) MaxRows = 1;
	else if (!Cardinality.Equals(TEXT("many"))) return InvalidContract(TEXT("Invalid read cardinality."));
	const TArray<FString>& Names = Statements.Last().Columns;
	if (!ParseFields(Root, false, PinIds, Columns) || Columns.Num() != Names.Num()
		|| (Cardinality.Equals(TEXT("scalar")) && Columns.Num() != 1))
		return InvalidContract(TEXT("Invalid result columns."));
	for (int32 Index = 0; Index < Names.Num(); ++Index)
	{
		if (!Columns[Index].Name.Equals(Names[Index]))
			return InvalidContract(FString::Printf(TEXT("Expected column %s at position %d."), *Columns[Index].Name, Index + 1));
	}
	return {};
}

FESQLResult FContract::Bind(TMap<FString, FESQLValue>& Inputs, FESQLCommand& Out) const
{
	if (bWrite) Out.MaxSteps = MaxSteps;
	for (const auto& Pair : Inputs)
	{
		if (!Format::ValidName(Pair.Key)) return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Invalid parameter name."));
	}
	for (const FContractField& Parameter : Parameters)
	{
		if (!Inputs.Contains(Parameter.Name) && Parameter.Default.IsSet()) Inputs.Add(Parameter.Name, Parameter.Default.GetValue());
		const FESQLValue* Value = Inputs.Find(Parameter.Name);
		if (!Value || !Parameter.Accepts(*Value))
			return FESQLResult::Error(EESQLStatus::InvalidArgument,
				FString::Printf(TEXT("Expected %s for %s."), *Parameter.Type, *Parameter.Name));
	}
	if (Inputs.Num() != Parameters.Num()) return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Unexpected parameter."));
	for (int32 Index = 0; Index < Statements.Num(); ++Index)
	{
		const Execution::FLayout& Layout = Statements[Index];
		FESQLStatement& Statement = Out.Statements.AddDefaulted_GetRef();
		Statement.Sql = Layout.Sql;
		Statement.Calculations = Calculations;
		for (const FString& Key : Layout.Parameters) Statement.Parameters.Add(Key, Inputs.FindChecked(Key));
		if (bWrite)
		{
			Statement.ExpectedChanges = ExpectedRows[Index];
			Statement.bAtLeast = AtLeast[Index];
			if (!Refusals.IsEmpty()) Statement.RefusalReason = Refusals[Index];
		}
	}
	return {};
}

FESQLResult FContract::ValidateRows(const FESQLResult& Result) const
{
	if (Result.Rows.Num() < MinRows || Result.Columns.Num() != Columns.Num())
		return InvalidContract(TEXT("Unexpected number of rows or columns."));
	for (int32 Index = 0; Index < Columns.Num(); ++Index)
	{
		const FContractField& Field = Columns[Index];
		if (!Field.Name.Equals(Result.Columns[Index])) return InvalidContract(TEXT("Result alias changed."));
		for (const TArray<FESQLValue>& Row : Result.Rows)
		{
			if (!Field.Accepts(Row[Index]))
				return InvalidContract(FString::Printf(TEXT("Expected %s in column %s."), *Field.Type, *Field.Name));
		}
	}
	return {};
}
}
