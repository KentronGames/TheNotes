// (c) 2026 Kentron Cowboys. All rights reserved.

#include "TheNoteCodes.h"

#include "TheNotesSettings.h"

FString FTheNoteCodes::PrefixOf(const FName Kind)
{
    const FTheNoteKind* Found = UTheNotesSettings::FindKind(Kind);
    return Found ? Found->CodePrefix : FString();
}

int32 FTheNoteCodes::NumberOf(const FString& Code, const FString& Prefix)
{
    if(Prefix.IsEmpty() || !Code.StartsWith(Prefix, ESearchCase::CaseSensitive) || Code.Len() == Prefix.Len())
    {
        return 0;
    }
    const FString Digits = Code.Mid(Prefix.Len());
    return Digits.IsNumeric() ? FCString::Atoi(*Digits) : 0;
}

FString FTheNoteCodes::Next(const TArray<const FTheNoteRecord*>& Notes, const FString& Prefix)
{
    int32 Highest = 0;
    for(const FTheNoteRecord* Note : Notes)
    {
        Highest = FMath::Max(Highest, NumberOf(Note->Code, Prefix));
    }
    return FString::Printf(TEXT("%s%d"), *Prefix, Highest + 1);
}

TArray<TPair<int32, FString>> FTheNoteCodes::Plan(const TArray<const FTheNoteRecord*>& Notes, const FString& Prefix)
{
    TArray<TPair<int32, FString>> Result;
    if(Prefix.IsEmpty())
    {
        return Result;
    }

    // The oldest first, so the codes read in the order the notes were put down.
    const auto Older = [&Notes](const int32 A, const int32 B)
    {
        const FTheNoteRecord& First = *Notes[A];
        const FTheNoteRecord& Second = *Notes[B];
        return First.CreatedAt != Second.CreatedAt ? First.CreatedAt < Second.CreatedAt : First.Id < Second.Id;
    };

    int32 Highest = 0;
    TMap<FString, TArray<int32>> Holders;
    TArray<int32> Missing;
    for(int32 NoteNdx = 0; NoteNdx < Notes.Num(); ++NoteNdx)
    {
        const FString& Code = Notes[NoteNdx]->Code;
        if(Code.IsEmpty())
        {
            Missing.Add(NoteNdx);
            continue;
        }
        Highest = FMath::Max(Highest, NumberOf(Code, Prefix));
        Holders.FindOrAdd(Code).Add(NoteNdx);
    }
    for(TPair<FString, TArray<int32>>& Holder : Holders)
    {
        if(Holder.Value.Num() > 1)
        {
            Holder.Value.Sort(Older);
            Missing.Append(Holder.Value.GetData() + 1, Holder.Value.Num() - 1);
        }
    }
    Missing.Sort(Older);

    for(const int32 NoteNdx : Missing)
    {
        Result.Emplace(NoteNdx, FString::Printf(TEXT("%s%d"), *Prefix, ++Highest));
    }
    return Result;
}
