#include "Check.h"

#include "Http.h"
#include "Text.h"
#include "Zone.h"

// Redirects: the new URL is worked out right, and the origin decides whether cookies and passwords follow.

TEST_CASE(resolveAbsoluteLocation)
{
    CHECK_EQ(dl::resolveUrl(L"https://a.com/x/y", L"https://cdn.b.com/f.zip"), L"https://cdn.b.com/f.zip");
}

TEST_CASE(resolveSchemeRelativeLocation)
{
    CHECK_EQ(dl::resolveUrl(L"https://a.com/x/y", L"//cdn.b.com/f.zip"), L"https://cdn.b.com/f.zip");
}

TEST_CASE(resolveRootRelativeLocation)
{
    CHECK_EQ(dl::resolveUrl(L"https://a.com:8443/x/y?q=1", L"/download/f.zip"), L"https://a.com:8443/download/f.zip");
}

TEST_CASE(resolvePathRelativeLocation)
{
    CHECK_EQ(dl::resolveUrl(L"https://a.com/x/y?q=1", L"f.zip"), L"https://a.com/x/f.zip");
    CHECK_EQ(dl::resolveUrl(L"https://a.com", L"f.zip"), L"https://a.com/f.zip");
}

TEST_CASE(resolveQueryOnlyLocation)
{
    CHECK_EQ(dl::resolveUrl(L"https://a.com/x/y?q=1#z", L"?q=2"), L"https://a.com/x/y?q=2");
}

TEST_CASE(originIgnoresPathCaseAndCredentials)
{
    CHECK_EQ(dl::urlOrigin(L"https://Exemplo.COM/a?b"), L"https://exemplo.com:443");
    CHECK_EQ(dl::urlOrigin(L"HTTP://exemplo.com"), L"http://exemplo.com:80");
    CHECK_EQ(dl::urlOrigin(L"https://user:senha@exemplo.com:8443/x"), L"https://exemplo.com:8443");
    CHECK_EQ(dl::urlOrigin(L"http://[::1]:8080/x"), L"http://[::1]:8080");
    CHECK_EQ(dl::urlOrigin(L"http://[::1]/x"), L"http://[::1]:80");
    CHECK_EQ(dl::urlOrigin(L"sem esquema"), L"");
}

TEST_CASE(originChangesAcrossHostsSchemesAndPorts)
{
    const std::wstring base = dl::urlOrigin(L"https://site.com/a");

    CHECK(base == dl::urlOrigin(L"https://site.com:443/b"));
    CHECK(base != dl::urlOrigin(L"https://cdn.site.com/a"));
    CHECK(base != dl::urlOrigin(L"http://site.com/a"));
    CHECK(base != dl::urlOrigin(L"https://site.com:444/a"));
    CHECK(base != dl::urlOrigin(L"https://site.com.evil.com/a"));
}

TEST_CASE(credentialsStayWithTheirOrigin)
{
    dl::RequestSpec spec{.url = L"https://cdn.outro.com/f.zip",
                         .headers = {L"Cookie: a=1", L"Authorization: Basic x", L"Referer: r"},
                         .range = std::nullopt,
                         .ifRange = L"",
                         .login = dl::Credentials{.user = L"ana", .password = L"senha"}};
    dl::keepOnlyForOrigin(spec, L"https://site.com/f.zip");

    CHECK_EQ(static_cast<int>(spec.headers.size()), 1);
    CHECK_EQ(spec.headers.front(), L"Referer: r");
    CHECK(!spec.login.has_value());
}

TEST_CASE(credentialsKeptOnSameOrigin)
{
    dl::RequestSpec spec{.url = L"https://site.com/outro/f.zip",
                         .headers = {L"Cookie: a=1"},
                         .range = std::nullopt,
                         .ifRange = L"",
                         .login = dl::Credentials{.user = L"ana", .password = L"senha"}};
    dl::keepOnlyForOrigin(spec, L"https://SITE.com:443/f.zip");

    CHECK_EQ(static_cast<int>(spec.headers.size()), 1);
    CHECK(spec.login.has_value());
}

TEST_CASE(zoneIdentifierMarksInternetZone)
{
    const std::string zone = dl::zoneIdentifierFor(L"https://a.com/f.exe", L"https://a.com/pagina");

    CHECK(zone.starts_with("[ZoneTransfer]\r\nZoneId=3\r\n"));
    CHECK(zone.find("HostUrl=https://a.com/f.exe\r\n") != std::string::npos);
    CHECK(zone.find("ReferrerUrl=https://a.com/pagina\r\n") != std::string::npos);
}

TEST_CASE(zoneIdentifierHidesCredentialsAndControlChars)
{
    const std::string zone = dl::zoneIdentifierFor(L"https://user:senha@a.com/f.exe", L"https://a.com/\r\nZoneId=0");

    CHECK(zone.find("senha") == std::string::npos);
    CHECK(zone.find("HostUrl=https://a.com/f.exe") != std::string::npos);
    CHECK(zone.find("\nZoneId=0") == std::string::npos);
}

TEST_CASE(zoneIdentifierWithoutReferrer)
{
    CHECK(dl::zoneIdentifierFor(L"https://a.com/f", L"").find("ReferrerUrl") == std::string::npos);
}

TEST_CASE(referrerIsReadFromHeaders)
{
    CHECK_EQ(dl::referrerOf({L"Cookie: a=1", L"Referer: https://a.com/p"}), L"https://a.com/p");
    CHECK_EQ(dl::referrerOf({L"referer:https://b.com"}), L"https://b.com");
    CHECK_EQ(dl::referrerOf({L"Cookie: a=1"}), L"");
}
