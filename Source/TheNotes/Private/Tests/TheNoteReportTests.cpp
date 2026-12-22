// (c) 2026 Kentron Cowboys. All rights reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

    #include "HAL/FileManager.h"
    #include "Misc/FileHelper.h"
    #include "Misc/Paths.h"

    #include "TheNoteReport.h"
    #include "TheNotesReportSubsystem.h"

namespace TheNoteReportTests
{
FTheNoteReport MakeReport()
{
    FTheNoteReport Report;
    Report.Id = FGuid::NewGuid();
    Report.Text = TEXT("\n  \u0417\u0430\u0441\u0442\u0440\u044f\u043b \u0432 \u0434\u0432\u0435\u0440\u0438 \nand \"could not\" get out");
    Report.CreatedUtc = FDateTime(2026, 12, 22, 15, 20, 33);
    Report.Level = TEXT("/Game/Maps/L_Main");
    Report.CameraLocation = FVector(100.5, -73519.79, 220.0);
    Report.CameraRotation = FRotator(-12.0, 91.5, 0.0);
    Report.CameraFieldOfView = 70.0f;
    Report.bHasPlayer = true;
    Report.PlayerLocation = FVector(1.0, 2.0, 3.0);
    Report.AddFact(TEXT("checkpoint"), TEXT("E003_2"));
    FTheNoteTrailPoint& Point = Report.Trail.AddDefaulted_GetRef();
    Point.SecondsAgo = 4.0f;
    Point.Location = FVector(7.0, 8.0, 9.0);
    return Report;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTheNoteReportJsonTest, "TheNotes.Report.JsonKeepsWhatTheEditorNeeds", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTheNoteReportJsonTest::RunTest(const FString& Parameters)
{
    const FTheNoteReport Written = TheNoteReportTests::MakeReport();
    FTheNoteReport Read;
    FString Error;
    if(!TestTrue(TEXT("reads back what it wrote"), FTheNoteReport::FromJson(Written.ToJson(), Read, Error)))
    {
        AddError(Error);
        return false;
    }
    TestTrue(TEXT("id"), Read.Id == Written.Id);
    TestEqual(TEXT("text"), Read.Text, Written.Text);
    TestEqual(TEXT("level"), Read.Level, Written.Level);
    TestTrue(TEXT("camera location"), Read.CameraLocation.Equals(Written.CameraLocation, 0.001));
    TestTrue(TEXT("camera rotation"), Read.CameraRotation.Equals(Written.CameraRotation, 0.001));
    TestTrue(TEXT("the place is the player's"), Read.GetPlace().Equals(Written.PlayerLocation, 0.001));
    TestTrue(TEXT("time"), Read.CreatedUtc == Written.CreatedUtc);
    TestTrue(TEXT("facts"), Read.Facts == Written.Facts);
    TestTrue(TEXT("trail"), Read.Trail.Num() == 1 && Read.Trail[0].Location.Equals(Written.Trail[0].Location, 0.001));
    TestEqual(TEXT("the title is the first line with words in it"), Read.GetTitle(), FString(TEXT("\u0417\u0430\u0441\u0442\u0440\u044f\u043b \u0432 \u0434\u0432\u0435\u0440\u0438")));

    TestFalse(TEXT("another json is refused"), FTheNoteReport::FromJson(TEXT("{\"version\":1}"), Read, Error));
    TestFalse(TEXT("no json is refused"), FTheNoteReport::FromJson(TEXT("not json"), Read, Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTheNoteReportNoPlayerTest, "TheNotes.Report.WithoutAPlayerThePlaceIsTheCamera", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTheNoteReportNoPlayerTest::RunTest(const FString& Parameters)
{
    FTheNoteReport Written = TheNoteReportTests::MakeReport();
    Written.bHasPlayer = false;
    FTheNoteReport Read;
    FString Error;
    TestTrue(TEXT("reads"), FTheNoteReport::FromJson(Written.ToJson(), Read, Error));
    TestTrue(TEXT("the camera's place"), Read.GetPlace().Equals(Written.CameraLocation, 0.001));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTheNoteReportBuildTest, "TheNotes.Report.TheBuildIsNamedByItsFile", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTheNoteReportBuildTest::RunTest(const FString& Parameters)
{
    const FString Directory = FPaths::ProjectIntermediateDir() / TEXT("TheNotesBuildTest") / FGuid::NewGuid().ToString();
    TestTrue(TEXT("without the file it says so"), UTheNotesReportSubsystem::DescribeBuild(Directory).StartsWith(TEXT("not named")));
    TestTrue(TEXT("the file is written"), FFileHelper::SaveStringToFile(TEXT("2026-12-22 18:30, develop 0e2a0fb8b\r\nmore\r\n"), *(Directory / TEXT("Build.txt"))));
    TestEqual(TEXT("its first line"), UTheNotesReportSubsystem::DescribeBuild(Directory), FString(TEXT("2026-12-22 18:30, develop 0e2a0fb8b")));
    IFileManager::Get().DeleteDirectory(*Directory, false, true);
    return true;
}

#endif
