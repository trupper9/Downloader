#include "Check.h"

#include "DownloadManager.h"
#include "Pipe.h"
#include "Secrets.h"
#include "TestFiles.h"
#include "Zone.h"

#include <windows.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

// Secrets on disk, cookies in the download list, mark of the web and the local channel between processes.

TEST_CASE(secretsRoundTripAndAreNotPlainText)
{
    const std::wstring stored = dl::protectSecret(L"minha senha");

    CHECK(!stored.empty());
    CHECK(stored.find(L"minha senha") == std::wstring::npos);
    CHECK_EQ(dl::unprotectSecret(stored), L"minha senha");
}

TEST_CASE(tamperedSecretIsRejected)
{
    CHECK_EQ(dl::unprotectSecret(L"AAAAinvalido"), L"");
    CHECK_EQ(dl::unprotectSecret(L""), L"");
}

TEST_CASE(cookiesAreEncryptedInDownloadList)
{
    const TempFolder folder;
    {
        dl::DownloadManager manager(folder.path(), [](uint64_t, const dl::DownloadProgress&) {});
        manager.load();
        dl::NewDownload download;
        download.url = L"http://127.0.0.1:9/arquivo.zip";
        download.directory = folder.path();
        download.fileName = L"arquivo.zip";
        download.headers = {L"Cookie: sessao=segredo123", L"Referer: https://site.com/pagina"};
        download.startNow = false;
        manager.add(download);
    }

    const std::string list = folder.read(L"downloads.txt");

    CHECK(!list.empty());
    CHECK(list.find("segredo123") == std::string::npos);
    CHECK(list.find("https://site.com/pagina") != std::string::npos);

    dl::DownloadManager reopened(folder.path(), [](uint64_t, const dl::DownloadProgress&) {});
    reopened.load();
    const std::vector<dl::DownloadEntry> entries = reopened.entries();

    CHECK_EQ(static_cast<int>(entries.size()), 1);
    bool cookieBack = false;

    for (const std::wstring& header : entries.front().request.headers) {
        cookieBack = cookieBack || header == L"Cookie: sessao=segredo123";
    }

    CHECK(cookieBack);
}

TEST_CASE(markOfTheWebIsWritten)
{
    const TempFolder folder;
    folder.write(L"f.exe", "MZ");

    CHECK(dl::markFromInternet(folder.file(L"f.exe"), L"https://a.com/f.exe", L""));
    CHECK(folder.read(L"f.exe:Zone.Identifier").find("ZoneId=3") != std::string::npos);
    CHECK_EQ(folder.read(L"f.exe"), std::string("MZ"));
}

namespace {

// The channel only works with an app listening; if the real Downloader is open, the name
// already has an owner and the channel test does not apply.
bool appIsRunning()
{
    return WaitNamedPipeW(dl::appPipeName().c_str(), 1) != FALSE || GetLastError() == ERROR_SEM_TIMEOUT;
}

}  // namespace

TEST_CASE(pipeDeliversMessagesToTheServer)
{
    if (appIsRunning()) {
        return;
    }

    std::mutex mutex;
    std::condition_variable arrived;
    std::string received;
    dl::PipeServer server;
    server.start([&](const std::string& message) {
        const std::lock_guard lock(mutex);
        received = message;
        arrived.notify_all();
    });

    // The server creates the channel on its thread; while the name does not exist, sendToApp fails at once.
    bool sent = false;

    for (int attempt = 0; attempt < 40 && !sent; ++attempt) {
        sent = dl::sendToApp("{\"action\":\"show\"}", std::chrono::milliseconds(200));
        std::this_thread::sleep_for(std::chrono::milliseconds(50 * static_cast<int>(!sent)));
    }

    CHECK(sent);
    std::unique_lock lock(mutex);
    arrived.wait_for(lock, std::chrono::seconds(2), [&] { return !received.empty(); });
    CHECK_EQ(received, std::string("{\"action\":\"show\"}"));
    lock.unlock();
    server.stop();
}

TEST_CASE(secondServerCannotTakeThePipe)
{
    if (appIsRunning()) {
        return;
    }

    std::atomic<int> firstCount{0};
    std::atomic<int> secondCount{0};
    dl::PipeServer first;
    first.start([&](const std::string&) { ++firstCount; });
    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    // Whoever comes later cannot create the first instance: it never receives messages.
    dl::PipeServer second;
    second.start([&](const std::string&) { ++secondCount; });
    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    int sent = 0;

    for (int i = 0; i < 5; ++i) {
        sent += static_cast<int>(dl::sendToApp("{\"action\":\"show\"}", std::chrono::milliseconds(2000)));
    }

    // On a slow machine the server may still be handling the last message: wait for them to arrive.
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);

    while (firstCount.load() < sent && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }

    first.stop();
    second.stop();

    CHECK(sent > 0);
    CHECK_EQ(firstCount.load(), sent);
    CHECK_EQ(secondCount.load(), 0);
}

TEST_CASE(nothingIsSentWithoutServer)
{
    if (appIsRunning()) {
        return;
    }

    CHECK(!dl::sendToApp("{}", std::chrono::milliseconds(50)));
}
