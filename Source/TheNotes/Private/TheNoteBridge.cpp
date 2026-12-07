// (c) 2026 Kentron Cowboys. All rights reserved.

#include "TheNoteBridge.h"

#include "Internationalization/Regex.h"

namespace TheNoteBridgeLocal
{
FString Normalized(const FString& Path)
{
    FString Out = Path.Replace(TEXT("\\"), TEXT("/")).ToLower();
    Out.RemoveFromStart(TEXT("./"));
    return Out;
}

FString NameOf(const FTheNoteRecord& Note)
{
    return FString::Printf(TEXT("%s \"%s\""), Note.Code.IsEmpty() ? *Note.Id.ToString() : *Note.Code, *Note.Title);
}
}

TArray<FTheNoteBridge::FBeat> FTheNoteBridge::BeatsOf(const FString& DocText)
{
    TArray<FBeat> Beats;
    TArray<FString> Lines;
    DocText.ParseIntoArrayLines(Lines, false);
    // a list mark, bold, then [CODE] not followed by '(' - a markdown link is no beat
    const FRegexPattern Pattern(TEXT("^\\s*(?:[-*+]\\s+|\\d+[.)]\\s+)?(?:\\*\\*|__)?\\[([A-Za-z][\\w-]*)\\](?:\\*\\*|__)?(?!\\()\\s*(.*)$"));
    for(int32 LineNdx = 0; LineNdx < Lines.Num(); ++LineNdx)
    {
        FRegexMatcher Matcher(Pattern, Lines[LineNdx]);
        if(Matcher.FindNext())
        {
            Beats.Add({Matcher.GetCaptureGroup(1), LineNdx + 1, Matcher.GetCaptureGroup(2).TrimStartAndEnd()});
        }
    }
    return Beats;
}

TArray<FString> FTheNoteBridge::Check(const FString& Doc, const FString& DocText, const TArray<FTheNoteRecord>& Notes, int32& OutBeats)
{
    using namespace TheNoteBridgeLocal;
    TArray<FString> Problems;
    const TArray<FBeat> Beats = BeatsOf(DocText);
    OutBeats = Beats.Num();

    TMap<FString, int32> LineOf;
    for(const FBeat& Beat : Beats)
    {
        if(const int32* First = LineOf.Find(Beat.Code))
        {
            Problems.Add(FString::Printf(TEXT("beat [%s] is named twice in %s (lines %d and %d)"), *Beat.Code, *Doc, *First, Beat.Line));
            continue;
        }
        LineOf.Add(Beat.Code, Beat.Line);
    }

    const FString DocKey = Normalized(Doc);
    TArray<const FTheNoteRecord*> OfDoc;
    for(const FTheNoteRecord& Note : Notes)
    {
        FString File, Anchor;
        if(!Note.Source.Split(TEXT("#"), &File, &Anchor))
        {
            File = Note.Source;
        }
        if(!Note.Source.IsEmpty() && Normalized(File) == DocKey)
        {
            OfDoc.Add(&Note);
        }
    }

    for(const FBeat& Beat : Beats)
    {
        if(LineOf[Beat.Code] != Beat.Line)
        {
            continue;
        }
        TArray<FString> Standing;
        for(const FTheNoteRecord* Note : OfDoc)
        {
            FString Anchor;
            Note->Source.Split(TEXT("#"), nullptr, &Anchor);
            if(Anchor == Beat.Code)
            {
                Standing.Add(NameOf(*Note));
            }
        }
        if(Standing.Num() == 0)
        {
            Problems.Add(FString::Printf(TEXT("beat [%s] (line %d) has no note: \"%s\""), *Beat.Code, Beat.Line, *Beat.Text));
        }
        else if(Standing.Num() > 1)
        {
            Problems.Add(FString::Printf(TEXT("beat [%s] has %d notes: %s"), *Beat.Code, Standing.Num(), *FString::Join(Standing, TEXT(", "))));
        }
    }
    for(const FTheNoteRecord* Note : OfDoc)
    {
        FString Anchor;
        Note->Source.Split(TEXT("#"), nullptr, &Anchor);
        if(!LineOf.Contains(Anchor))
        {
            Problems.Add(FString::Printf(TEXT("note %s stands for [%s], which %s does not have"), *NameOf(*Note), *Anchor, *Doc));
        }
    }
    for(const FTheNoteRecord& Note : Notes)
    {
        if(Note.Source.IsEmpty() && !Note.IsPath())
        {
            Problems.Add(FString::Printf(TEXT("note %s stands for no beat (no source)"), *NameOf(Note)));
        }
    }
    return Problems;
}
