#ifndef DOWNLOADER_TESTS_LIVE_CONNECTIONS_H
#define DOWNLOADER_TESTS_LIVE_CONNECTIONS_H

#include <string>

namespace test {

// Downloads `url` into `directory` changing the connection limit midway; prints the peak of each phase.
int runLiveConnections(const std::wstring& url, const std::wstring& directory);

} // namespace test

#endif // DOWNLOADER_TESTS_LIVE_CONNECTIONS_H
