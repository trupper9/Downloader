#include "Check.h"
#include "TestFiles.h"
#include "UpdateAttempt.h"

// The app notes the version it is about to install; finding the same version on offer after the restart
// means the swap failed, and the update window must not open by itself again.

TEST_CASE(updateAttemptSurvivesUntilForgotten)
{
    const TempFolder folder;
    const std::wstring path = folder.file(L"data\\update-attempt.txt");

    CHECK(dl::lastUpdateAttempt(path).empty());
    CHECK(dl::rememberUpdateAttempt(path, L"1.2.3"));
    CHECK_EQ(dl::lastUpdateAttempt(path), L"1.2.3");

    CHECK(dl::rememberUpdateAttempt(path, L"1.2.4"));
    CHECK_EQ(dl::lastUpdateAttempt(path), L"1.2.4");

    dl::forgetUpdateAttempt(path);
    CHECK(dl::lastUpdateAttempt(path).empty());

    // Forgetting twice is not an error.
    dl::forgetUpdateAttempt(path);
    CHECK(dl::lastUpdateAttempt(path).empty());
}

TEST_CASE(updateAttemptIgnoresFilesThatAreNotAVersion)
{
    const TempFolder folder;
    folder.write(L"spaces.txt", " 1.2.3\r\n");
    folder.write(L"empty.txt", "");
    folder.write(L"huge.txt", std::string(4096, '9'));

    CHECK_EQ(dl::lastUpdateAttempt(folder.file(L"spaces.txt")), L"1.2.3");
    CHECK(dl::lastUpdateAttempt(folder.file(L"empty.txt")).empty());
    CHECK(dl::lastUpdateAttempt(folder.file(L"huge.txt")).empty());
}

TEST_CASE(updateOfferRepeatsOnlyForTheAttemptedVersion)
{
    CHECK(dl::isRepeatedUpdateOffer(L"1.2.3", L"1.2.3"));
    CHECK(!dl::isRepeatedUpdateOffer(L"1.2.3", L"1.2.4"));
    CHECK(!dl::isRepeatedUpdateOffer(L"", L"1.2.3"));
    CHECK(!dl::isRepeatedUpdateOffer(L"", L""));
}
