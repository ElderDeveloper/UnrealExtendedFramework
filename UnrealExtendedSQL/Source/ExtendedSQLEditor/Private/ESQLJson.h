// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/** JSON documents as text. Unreal's own parser turns numbers into doubles, drops duplicate members, compares names without case
 * and forgets the order and the spaces. This reader only finds the places in the text, and an edit changes nothing else.
 * The rules and the messages are those of Tools/esql_json.py. Tools/json_cases.json keeps both and the HTML editor alike. */
namespace ESQL::JsonText
{
	enum class EKind : uint8 { Object, Array, String, Number, Boolean, Null };
	/** "object", "array", "string", "number", "boolean", "null". */
	const TCHAR* KindName(EKind Kind);
	const TArray<FString>& KindNames();

	/** One step into a document: the name of a member, or an index. */
	struct FStep
	{
		FString Name;
		int32 Index = INDEX_NONE;

		FStep(const FString& In) : Name(In) {}
		FStep(const TCHAR* In) : Name(In) {}
		FStep(int32 In) : Index(In) {}
		bool operator==(const FStep& Other) const { return Index == Other.Index && Name.Equals(Other.Name, ESearchCase::CaseSensitive); }
	};
	using FPath = TArray<FStep>;
	/** A path as SQLite writes it: $.stats[0]."two words". */
	FString PathText(const FPath& Path);

	/** One value. The numbers are places in the text and in the list of nodes, which has the order of the text. */
	struct FNode
	{
		int32 Start = 0, End = 0;
		/** The key with its quotes, for a member of an object. */
		int32 KeyStart = INDEX_NONE, KeyEnd = INDEX_NONE;
		int32 Parent = INDEX_NONE, Next = INDEX_NONE, First = INDEX_NONE, Last = INDEX_NONE;
		/** The number of entries, and the place in the parent. */
		int32 Count = 0, Index = 0;
		EKind Kind = EKind::Null;

		bool IsContainer() const { return Kind == EKind::Object || Kind == EKind::Array; }
		int32 Begin() const { return KeyStart == INDEX_NONE ? Start : KeyStart; }
	};

	class FDocument
	{
	public:
		/** False with a sentence for people, "Line 1, column 8: Duplicate JSON member". The document then keeps its old content. */
		bool Read(const FString& InText, FString& Error);

		const FString& GetText() const { return Text; }
		const TArray<FNode>& GetNodes() const { return Nodes; }
		const FNode& Node(int32 Index) const { return Nodes[Index]; }
		FString Raw(int32 Index) const { return Text.Mid(Nodes[Index].Start, Nodes[Index].End - Nodes[Index].Start); }
		/** The decoded name of a member. */
		FString Key(int32 Index) const;
		/** The decoded text of a string. */
		FString Words(int32 Index) const;
		FPath Path(int32 Index) const;
		/** INDEX_NONE when the document has no such place. */
		int32 Find(const FPath& Path) const;
		int32 Child(int32 Container, const FStep& Step) const;

		// Each edit returns the new text. Everything it does not touch keeps its bytes.
		FString Replaced(int32 Index, const FString& NewRaw) const;
		FString Renamed(int32 Index, const FString& NewKey) const;
		FString Added(int32 Container, const FString& NewKey, const FString& NewRaw) const;
		/** An entry of an array is repeated behind itself, a member at the end under a new name. */
		FString Copied(int32 Index, const FString& NewKey) const;
		FString Removed(int32 Index) const;
		/** Changes places with the next entry of the array. */
		FString Moved(int32 Index) const;
		/** Indented by two spaces, or without any. Every token stays as it is written. */
		FString Formatted(bool bIndent) const;

	private:
		FString Text;
		TArray<FNode> Nodes;

		FString Inserted(int32 After, const FString& New) const;
	};

	/** A string token, with the escapes that JSON.stringify and json.dumps write. With bVisible also every character that
	 * a text field would lose or hide. */
	FString Quote(const FString& Words, bool bVisible = false);
	/** Reads what stands between two quotes. */
	bool Unquote(const FString& Inside, FString& Words);
	/** True for a text that an input field cannot hold without a change. bLine for a field of one line. */
	bool NeedsEscapes(const FString& Words, bool bLine);
	/** The size in UTF-8. */
	int32 Bytes(const FString& Text);
	/** False with a reason for a text that is no JSON number, or none that a 64-bit floating point number holds exactly. */
	bool IsNumber(const FString& Token, FString& Error);
	constexpr int32 MaxBytes = 1024 * 1024;
	constexpr int32 MaxDepth = 64;
}
