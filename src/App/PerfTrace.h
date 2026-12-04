#ifndef DOWNLOADER_APP_PERF_TRACE_H
#define DOWNLOADER_APP_PERF_TRACE_H

#include <chrono>
#include <memory>
#include <string>

namespace Downloader {

// Cronômetro de abertura de janelas. Só grava (em %LOCALAPPDATA%\Downloader\perf.log) quando a
// variável de ambiente DOWNLOADER_PERF=1 está ligada; fora disso não custa nada.
class PerfTrace {
public:
    using Clock = std::chrono::steady_clock;

    PerfTrace(std::wstring name, Clock::time_point start);
    void mark(const wchar_t* stage);

    static std::shared_ptr<PerfTrace> start(const wchar_t* name);  // nullptr se desligado
    // Começa a contar do instante em que o processo foi criado (inclui a partida do runtime).
    static std::shared_ptr<PerfTrace> startAtProcessCreation(const wchar_t* name);

private:
    std::wstring m_name;
    Clock::time_point m_start;
    Clock::time_point m_last;
};

// Marca uma etapa se o cronômetro existir (atalho para não espalhar `if` pelo código).
void perfMark(const std::shared_ptr<PerfTrace>& trace, const wchar_t* stage);

}  // namespace Downloader

#endif  // DOWNLOADER_APP_PERF_TRACE_H
