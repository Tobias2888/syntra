#include "io/CrashCapture.h"

#include "io/AppLog.h"

#include <array>
#include <atomic>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <exception>
#include <utility>

#if JUCE_WINDOWS
    #define WIN32_LEAN_AND_MEAN
    #define NOMINMAX
    #include <windows.h>
#else
    #include <execinfo.h>
    #include <fcntl.h>
    #include <unistd.h>
#endif

namespace syntra::io
{
namespace
{
    constexpr int kMaximumFrames = 64;
    constexpr size_t kMaximumMessage = 300;

    std::atomic<bool> isWritten{false};
    juce::File captureFile;
    std::terminate_handler previousTerminate = nullptr;

#if JUCE_WINDOWS
    HANDLE output = INVALID_HANDLE_VALUE;

    void writeBytes (const char* text, size_t length) noexcept
    {
        DWORD written = 0;
        WriteFile (output, text, static_cast<DWORD> (length), &written, nullptr);
    }
#else
    constexpr unsigned int kHandlerSeconds = 10;
    constexpr size_t kStackSize = 65536;
    constexpr std::array<std::pair<int, const char*>, 6> kSignals{
        {{SIGFPE, "SIGFPE"}, {SIGILL, "SIGILL"}, {SIGSEGV, "SIGSEGV"}, {SIGBUS, "SIGBUS"}, {SIGABRT, "SIGABRT"}, {SIGSYS, "SIGSYS"}}};
    int output = -1;
    alignas (16) std::array<char, kStackSize> handlerStack{};

    void writeBytes (const char* text, size_t length) noexcept
    {
        const ssize_t written = ::write (output, text, length);
        juce::ignoreUnused (written);
    }
#endif

    void writeText (const char* text) noexcept { writeBytes (text, std::strlen (text)); }

    void writeNumber (unsigned long long number, unsigned int base) noexcept
    {
        std::array<char, 24> digits{};
        size_t position = digits.size();
        do
        {
            digits[--position] = "0123456789abcdef"[number % base];
            number /= base;
        } while (number > 0);
        writeBytes (digits.data() + position, digits.size() - position);
    }

    void writeStack() noexcept
    {
        std::array<void*, kMaximumFrames> frames{};
#if JUCE_WINDOWS
        const int count = CaptureStackBackTrace (0, kMaximumFrames, frames.data(), nullptr);
        for (int i = 0; i < count; ++i)
        {
            HMODULE module = nullptr;
            std::array<char, MAX_PATH> name{};
            const DWORD flags = GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT;
            const LPCSTR address = static_cast<LPCSTR> (frames[static_cast<size_t> (i)]);
            GetModuleHandleExA (flags, address, &module);
            GetModuleFileNameA (module, name.data(), MAX_PATH - 1);
            writeText (name.data());
            writeText ("(+0x");
            writeNumber (static_cast<unsigned long long> (address - reinterpret_cast<LPCSTR> (module)), 16);
            writeText (")\n");
        }
#else
        const int count = backtrace (frames.data(), kMaximumFrames);
        backtrace_symbols_fd (frames.data(), count, output);
#endif
    }

    void writeCrash (const char* reason, const char* message) noexcept
    {
        if (isWritten.exchange (true))
            return;

        writeText ("== crash ==\ntime=");
        writeNumber (static_cast<unsigned long long> (std::time (nullptr)), 10);
        writeText ("\nreason=");
        writeText (reason);
        writeText ("\nmessage=");
        writeBytes (message, strnlen (message, kMaximumMessage));
        writeText ("\nstack\n");
        writeStack();
    }

    void handleTerminate()
    {
        try
        {
            const std::exception_ptr current = std::current_exception();
            if (current != nullptr)
            {
                std::rethrow_exception (current);
            }
            writeCrash ("terminate", "");
        }
        catch (const std::exception& exception)
        {
            writeCrash ("exception", exception.what());
        }
        catch (...)
        {
            writeCrash ("exception", "unknown");
        }
        std::abort();
    }

#if JUCE_WINDOWS
    LPTOP_LEVEL_EXCEPTION_FILTER previousFilter = nullptr;

    LONG WINAPI handleException (LPEXCEPTION_POINTERS info)
    {
        std::array<char, 16> reason{};
        unsigned long code = info->ExceptionRecord->ExceptionCode;
        reason[0] = '0';
        reason[1] = 'x';
        for (size_t i = 0; i < 8; ++i)
        {
            reason[9 - i] = "0123456789abcdef"[code & 15];
            code >>= 4;
        }
        writeCrash (reason.data(), "");
        return previousFilter != nullptr ? previousFilter (info) : EXCEPTION_CONTINUE_SEARCH;
    }
#else
    void handleSignal (int number)
    {
        ::alarm (kHandlerSeconds);
        const char* name = "signal";
        for (const std::pair<int, const char*>& entry : kSignals)
        {
            name = entry.first == number ? entry.second : name;
        }
        writeCrash (name, "");
        ::signal (number, SIG_DFL);
        ::raise (number);
    }
#endif
} // namespace

bool startCrashCapture (const juce::File& file)
{
    stopCrashCapture();
    const juce::String header = "version=" SYNTRA_VERSION "\nsystem=" + AppLog::describeSystem() +
                                "\nstarted=" + juce::String (juce::Time::currentTimeMillis() / 1000) + "\n";
    if (file.getParentDirectory().createDirectory().failed() || !file.replaceWithText (header))
        return false;

#if JUCE_WINDOWS
    output = CreateFileW (file.getFullPathName().toWideCharPointer(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr,
                          OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (output == INVALID_HANDLE_VALUE)
        return false;

    previousFilter = SetUnhandledExceptionFilter (handleException);
#else
    output = ::open (file.getFullPathName().toRawUTF8(), O_WRONLY | O_APPEND | O_CLOEXEC);
    if (output < 0)
        return false;

    std::array<void*, 2> warmUp{};
    backtrace (warmUp.data(), static_cast<int> (warmUp.size()));
    stack_t stack{};
    stack.ss_sp = handlerStack.data();
    stack.ss_size = handlerStack.size();
    sigaltstack (&stack, nullptr);
    for (const std::pair<int, const char*>& entry : kSignals)
    {
        struct sigaction action{};
        action.sa_handler = handleSignal;
        action.sa_flags = SA_ONSTACK;
        sigemptyset (&action.sa_mask);
        sigaction (entry.first, &action, nullptr);
    }
#endif

    isWritten = false;
    captureFile = file;
    previousTerminate = std::set_terminate (handleTerminate);
    return true;
}

void stopCrashCapture()
{
    if (captureFile == juce::File())
        return;

    std::set_terminate (previousTerminate);
#if JUCE_WINDOWS
    SetUnhandledExceptionFilter (previousFilter);
    CloseHandle (std::exchange (output, INVALID_HANDLE_VALUE));
#else
    for (const std::pair<int, const char*>& entry : kSignals)
    {
        ::signal (entry.first, SIG_DFL);
    }
    ::close (std::exchange (output, -1));
#endif
    captureFile.deleteFile();
    captureFile = juce::File();
}
} // namespace syntra::io
