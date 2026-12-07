// (c) 2026 Kentron Cowboys. All rights reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

    #include "TheNoteCodes.h"

// Two branches each added a note and both took P84; the merge holds both, one more has no code yet, and a person
// wrote his own code on another. The older holder keeps a repeated code, the rest take numbers above the highest,
// oldest first, and a code written by hand stays.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTheNoteCodesPlanTest, "TheNotes.Codes.RepeatedCodeAfterMergeIsRenumbered", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTheNoteCodesPlanTest::RunTest(const FString& Parameters)
{
    const FDateTime Base(2026, 12, 1);
    const auto MakeNote = [&Base](const TCHAR* Code, const int32 Minutes)
    {
        FTheNoteRecord Record;
        Record.Id = FGuid::NewGuid();
        Record.Code = Code;
        Record.CreatedAt = Base + FTimespan::FromMinutes(Minutes);
        return Record;
    };
    TArray<FTheNoteRecord> Notes;
    Notes.Add(MakeNote(TEXT("P83"), 0));
    Notes.Add(MakeNote(TEXT("P84"), 20)); // the later branch's
    Notes.Add(MakeNote(TEXT("P84"), 10)); // the earlier branch's
    Notes.Add(MakeNote(TEXT(""), 5));
    Notes.Add(MakeNote(TEXT("Boss"), 1)); // written by hand

    TArray<const FTheNoteRecord*> View;
    for(const FTheNoteRecord& Note : Notes)
    {
        View.Add(&Note);
    }
    const TArray<TPair<int32, FString>> Plan = FTheNoteCodes::Plan(View, TEXT("P"));
    for(const TPair<int32, FString>& Entry : Plan)
    {
        Notes[Entry.Key].Code = Entry.Value;
    }

    TestEqual(TEXT("two notes are given codes"), Plan.Num(), 2);
    TestEqual(TEXT("the older holder keeps the code"), Notes[2].Code, FString(TEXT("P84")));
    TestEqual(TEXT("the uncoded note, older than the later holder, takes the next number"), Notes[3].Code, FString(TEXT("P85")));
    TestEqual(TEXT("the later holder takes a fresh number"), Notes[1].Code, FString(TEXT("P86")));
    TestEqual(TEXT("a code written by hand stays"), Notes[4].Code, FString(TEXT("Boss")));
    TestEqual(TEXT("planned again, nothing moves"), FTheNoteCodes::Plan(View, TEXT("P")).Num(), 0);
    TestEqual(TEXT("the next code is one above the highest"), FTheNoteCodes::Next(View, TEXT("P")), FString(TEXT("P87")));
    TestEqual(TEXT("a kind with no prefix gives no codes"), FTheNoteCodes::Plan(View, TEXT("")).Num(), 0);
    return true;
}

#endif
