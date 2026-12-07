// (c) 2026 Kentron Cowboys. All rights reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

    #include "TheNoteBridge.h"

// The bridge from prose to the level: every beat of the scenario's document has exactly one note, every note naming the
// document names a beat it has, and a scenario note standing for no beat is an orphan.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTheNoteBridgeTest, "TheNotes.Bridge.BeatsAndNotesOneToOne", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTheNoteBridgeTest::RunTest(const FString& Parameters)
{
    const FString Doc = TEXT("Docs/Levels/Depot.md");
    const FString Text = TEXT("# Depot\n\n- **[G1]** The first wave\n- [G2] Crates\n\nSee [the map](Depot.json).\n");
    const auto MakeNote = [](const TCHAR* Code, const TCHAR* Source)
    {
        FTheNoteRecord Record;
        Record.Id = FGuid::NewGuid();
        Record.Code = Code;
        Record.Title = Code;
        Record.Source = Source;
        return Record;
    };

    TestEqual(TEXT("a beat is a line starting with its code in brackets; a link is not one"), FTheNoteBridge::BeatsOf(Text).Num(), 2);

    int32 Beats = 0;
    TArray<FTheNoteRecord> Clean = {MakeNote(TEXT("G1"), TEXT("Docs/Levels/Depot.md#G1")), MakeNote(TEXT("G2"), TEXT("docs\\levels\\depot.md#G2"))};
    TestEqual(TEXT("one note a beat, whatever the path's case and slashes: clean"), FTheNoteBridge::Check(Doc, Text, Clean, Beats).Num(), 0);

    TArray<FTheNoteRecord> Broken = {MakeNote(TEXT("G1"), TEXT("Docs/Levels/Depot.md#G1")), MakeNote(TEXT("Gx"), TEXT("Docs/Levels/Depot.md#G1")), MakeNote(TEXT("Gz"), TEXT("Docs/Levels/Depot.md#G5")), MakeNote(TEXT("P7"), TEXT("")),
        MakeNote(TEXT("O1"), TEXT("Docs/Other.md#O1"))};
    const TArray<FString> Problems = FTheNoteBridge::Check(Doc, Text + TEXT("- **[G1]** again\n"), Broken, Beats);
    const auto Says = [&Problems](const TCHAR* What) { return Problems.ContainsByPredicate([What](const FString& Each) { return Each.Contains(What); }); };
    TestTrue(TEXT("a beat with no note"), Says(TEXT("[G2] (line 4) has no note")));
    TestTrue(TEXT("a beat with two notes"), Says(TEXT("[G1] has 2 notes")));
    TestTrue(TEXT("a beat named twice"), Says(TEXT("[G1] is named twice")));
    TestTrue(TEXT("a note of a beat the document does not have"), Says(TEXT("stands for [G5]")));
    TestTrue(TEXT("an orphan"), Says(TEXT("P7 \"P7\" stands for no beat")));
    TestEqual(TEXT("a note of another document is not this one's business"), Problems.Num(), 5);
    return true;
}

#endif
