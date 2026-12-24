// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "Window/ESQLWindow.h"
#include "Window/Screens/ESQLScreenInspectorData.h"

namespace ESQL::Window::Play
{
	FWidget ChangeTag(EESQLRowChange Kind);
	/** One line per column with both values. The columns that differ stand out. */
	FWidget BeforeAfter(const TArray<FString>& Columns, const TArray<FESQLValue>& Before, const TArray<FESQLValue>& After, const TCHAR* Left, const TCHAR* Right);

	/** The page "Compare copies": two frozen copies, A and B, and what differs between them. */
	class FCopies
	{
	public:
		explicit FCopies(FWindow& In) : W(In) {}

		void Reset();
		/** Session is null while no game runs. */
		void Capture(int32 Side, const FPlayer* Player);
		FWidget Page(const FPlayer* Player);
		FItems Details() const;
		FWidget Summary(bool bLink) const;
		FString Note() const;
		bool Act(const FString& Name, const FString& Key);
		void Pick(int32 Index) { Picked = Index; }
		void SetSql(const FString& Text);
		void ReadBoth();

	private:
		struct FCopy
		{
			TSharedPtr<FESQLInspection> View;
			FString Title;
			bool bWaiting = false;
		};
		struct FAnswer
		{
			FESQLResult Data[2];
			FString Problem;
			/** The rows that differ, by position. */
			TArray<int32> Rows;
			bool bRead = false;
		};

		FWindow& W;
		FCopy Copies[2];
		/** tables or sql */
		FString How = TEXT("tables");
		TArray<FESQLTableDifference> Tables;
		FESQLTableDifference Detail;
		FString Sql = TEXT("SELECT name FROM sqlite_schema WHERE type='table' ORDER BY name");
		FAnswer Answer;
		int32 Picked = INDEX_NONE;
		/** The game can answer after the window is gone. */
		TSharedRef<bool> Alive = MakeShared<bool>(true);

		bool HasBoth() const { return Copies[0].View && Copies[1].View; }
		void Keep(int32 Side, const TSharedPtr<FESQLInspection>& Copy, const FString& From);
		void TakeDraft(int32 Side);
		void OpenFile(int32 Side);
		void AskReport(int32 Side);
		void PickReport(const FString& What);
		void OpenReport(int32 Side);
		void CompareAll();
		void Load(const FString& Table);
		FWidget CopyCard(int32 Side, bool bGame);
		FWidget TablesCard();
		FWidget RowsCard();
		FWidget SqlCard();
		FWidget AnswerCard() const;
	};
}
