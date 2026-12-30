// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEffectFunctions.h"
#include "ESGEffectState.h"
#include "Misc/ScopeRWLock.h"

namespace ESGEffects
{
struct FNative
{
	Effects::FFunction Function = nullptr;
	TMap<FString,bool> Outputs; // Name and whether it is a whole number.
};
static FRWLock NativeLock;
static TMap<FString,FNative>& Natives()
{
	static TMap<FString,FNative> Table;
	return Table;
}
static TMap<FString,Effects::FComponent>& Parts()
{
	static TMap<FString,Effects::FComponent> Table;
	return Table;
}
static FString NativeKey(const FString& Name, int32 Version) { return Name + TEXT("/") + LexToString(Version); }

bool HasFunction(const FString& Name, int32 Version)
{
	FReadScopeLock Lock(NativeLock);
	return Natives().Contains(NativeKey(Name,Version));
}
bool GivesOutput(const FString& Name, int32 Version, const FString& Out)
{
	FReadScopeLock Lock(NativeLock);
	const auto* Entry = Natives().Find(NativeKey(Name,Version));
	return Entry && (Out.IsEmpty() ? Entry->Outputs.Num() == 1 : Entry->Outputs.Contains(Out));
}
bool CallFunction(const FString& Name, int32 Version, const FJsonObject& With, const FJsonObject& Settings, const FString& Out, double& Value)
{
	FNative Entry;
	{
		FReadScopeLock Lock(NativeLock);
		if (const auto* Found = Natives().Find(NativeKey(Name,Version))) Entry = *Found;
	}
	FJsonObject Results;
	if (!Entry.Function || !Entry.Function(With,Settings,Results) || Results.Values.Num() != Entry.Outputs.Num()) return false;
	// A result that breaks the declaration is no result at all.
	for (const auto& Pair : Entry.Outputs)
		if (FMath::Abs(Num(Results,Pair.Key,1.e101)) > 1.e100 || (Pair.Value && Int(Results,Pair.Key,MIN_int64) == MIN_int64)) return false;
	Value = Num(Results,Out.IsEmpty() ? Entry.Outputs.CreateConstIterator().Key() : Out);
	return true;
}

FString CheckComponents(const FJsonObject& D)
{
	if (!D.HasField(TEXT("components"))) return {};
	const auto& List = Arr(D,TEXT("components"));
	if (List.IsEmpty() || List.Num() > 8) return TEXT("components");
	TSet<FString> Keys;
	for (int32 I=0; I<List.Num(); ++I)
	{
		const FString Path = TEXT("components/") + LexToString(I);
		if (List[I]->Type != EJson::Object) return Path;
		const auto& Entry = *List[I]->AsObject();
		const FString Name = Str(Entry,TEXT("component")), Key = Str(Entry,TEXT("key"),Name);
		if (!Id(Name) || !Id(Key) || Keys.Contains(Key) || !OptionalFields(Entry,EJson::Object,{TEXT("settings")})) return Path;
		for (const auto& Pair : Entry.Values) if (!Listed(TEXT("component key settings"),FString(*Pair.Key))) return Path + TEXT("/") + FString(*Pair.Key);
		Keys.Add(Key);
		Effects::FComponent Part;
		{
			FReadScopeLock Lock(NativeLock);
			const auto* Found = Parts().Find(Name);
			if (!Found) return Path + TEXT("/component");
			Part = *Found;
		}
		static const FJsonObject Nothing{};
		const auto* Settings = Obj(Entry,TEXT("settings"));
		if (Part.Check && !Part.Check(Settings ? *Settings : Nothing)) return Path + TEXT("/settings");
	}
	return {};
}

int32 ComponentAge(const FJsonObject& M)
{
	const auto* Saved = Obj(M,TEXT("components"));
	if (!Saved) return 0;
	int32 Age = 0;
	for (const auto& Pair : Saved->Values)
	{
		const auto& Entry = *Pair.Value->AsObject();
		const auto* State = Obj(Entry,TEXT("state"));
		Effects::FComponent Part;
		{
			FReadScopeLock Lock(NativeLock);
			const auto* Found = Parts().Find(Str(Entry,TEXT("component"),FString(*Pair.Key)));
			if (!Found) return -1;
			Part = *Found;
		}
		if (Int(Entry,TEXT("version")) == Part.Version) continue;
		if (!State || !Part.Migrate || !Part.Migrate(int32(Int(Entry,TEXT("version"))),*Clone(*State))) return -1;
		Age = 1;
	}
	return Age;
}

// The state belongs to the member. A handler sees nothing but its settings, the occasion and that state.
void FEffects::Components(const FString& Moment, const FString& Handle, const FJsonObject* Changes)
{
	const auto Row = Hold(Handle);
	if (!Row) return;
	const auto& List = Arr(ProgramOf(*Row),TEXT("components"));
	if (List.IsEmpty()) return;
	FJsonObject Occasion;
	Occasion.SetStringField(TEXT("moment"),Moment);
	for (const TCHAR* Field : {TEXT("level"),TEXT("copies"),TEXT("stacks")}) Occasion.SetNumberField(Field,Num(*Row,Field,1));
	Occasion.SetNumberField(TEXT("ordinal"),Int(*Row,TEXT("ordinal")));
	if (Changes) Occasion.SetObjectField(Changes->HasField(TEXT("hit")) ? TEXT("blow") : TEXT("changes"),MakeShared<FJsonObject>(*Changes));
	if (Changes && Changes->HasField(TEXT("hit"))) Occasion.SetNumberField(TEXT("hit"),Num(*Changes,TEXT("hit")));
	for (const auto& V : List)
	{
		const auto& Entry = *V->AsObject();
		const FString Name = Str(Entry,TEXT("component")), Key = Str(Entry,TEXT("key"),Name);
		Effects::FComponent Part;
		{
			FReadScopeLock Lock(NativeLock);
			const auto* Found = Parts().Find(Name);
			if (!Found) continue;
			Part = *Found;
		}
		const auto* All = Obj(*Row,TEXT("components"));
		const auto* Saved = All ? Obj(*All,Key) : nullptr;
		const int32 Version = Saved ? int32(Int(*Saved,TEXT("version"))) : Part.Version;
		auto State = Saved && Obj(*Saved,TEXT("state")) ? Clone(*Obj(*Saved,TEXT("state"))) : MakeShared<FJsonObject>();
		if (Version != Part.Version && (!Part.Migrate || !Part.Migrate(Version,*State))) continue;
		static const FJsonObject Nothing{};
		const auto* Settings = Obj(Entry,TEXT("settings"));
		if (Part.Step && !Moment.IsEmpty()) Part.Step(Settings ? *Settings : Nothing,Occasion,*State);
		if (Json(*State).Len() > 4096)
		{
			EF_LOG(SQLEffects,Warning,TEXT("The state of component %s is too large and stays as it was"),*Name);
			continue;
		}
		if (Saved && Version == Part.Version && Obj(*Saved,TEXT("state")) && Json(*State).Equals(Json(*Obj(*Saved,TEXT("state"))),ESearchCase::CaseSensitive)) continue;
		if (!Member(Handle)) return;
		auto& Next = Ensure(Ensure(Edit(Handle),TEXT("components")),Key);
		if (Key != Name) Next.SetStringField(TEXT("component"),Name);
		Next.SetNumberField(TEXT("version"),Part.Version);
		Next.SetObjectField(TEXT("state"),State);
	}
}
}

namespace ESG::Effects
{
bool RegisterFunction(const FString& Name, int32 Version, FFunction Function, const TCHAR* Outputs)
{
	TArray<FString> Tokens;
	FString(Outputs).ParseIntoArrayWS(Tokens);
	ESGEffects::FNative Entry;
	Entry.Function = Function;
	for (const FString& Token : Tokens)
	{
		FString Output, Type;
		if (!Token.Split(TEXT(":"),&Output,&Type) || !Id(Output) || (Type != TEXT("number") && Type != TEXT("whole")) || Entry.Outputs.Contains(Output)) return false;
		Entry.Outputs.Add(Output,Type == TEXT("whole"));
	}
	const FString Key = ESGEffects::NativeKey(Name,Version);
	FWriteScopeLock Lock(ESGEffects::NativeLock);
	if (!Id(Name) || Version < 1 || !Function || Entry.Outputs.IsEmpty() || Entry.Outputs.Num() > 16 || ESGEffects::Natives().Contains(Key)) return false;
	ESGEffects::Natives().Add(Key,MoveTemp(Entry));
	return true;
}
void UnregisterFunction(const FString& Name, int32 Version, FFunction Function)
{
	FWriteScopeLock Lock(ESGEffects::NativeLock);
	const FString Key = ESGEffects::NativeKey(Name,Version);
	if (const auto* Entry = ESGEffects::Natives().Find(Key); Entry && Entry->Function == Function) ESGEffects::Natives().Remove(Key);
}
bool RegisterComponent(const FString& Name, const FComponent& Component)
{
	FWriteScopeLock Lock(ESGEffects::NativeLock);
	if (!Id(Name) || Component.Version < 1 || !Component.Step || ESGEffects::Parts().Contains(Name)) return false;
	ESGEffects::Parts().Add(Name,Component);
	return true;
}
void UnregisterComponent(const FString& Name)
{
	FWriteScopeLock Lock(ESGEffects::NativeLock);
	ESGEffects::Parts().Remove(Name);
}
}
