#pragma once

#include <locale.h>
#ifdef _WIN32
#include <string>
#elif defined(__APPLE__)
#include <xlocale.h>
#endif

// projectM parses dot-decimal preset values with std::stof. Change only the
// calling thread's numeric locale during a synchronous load, never audio's.
class ProjectMNumericLocale {
#ifdef _WIN32
    int previousMode = -1;
    std::string previous;
    bool active = false;
#else
    locale_t local = nullptr;
    locale_t previous = nullptr;
#endif

  public:
    explicit ProjectMNumericLocale(const char *name = "C") {
#ifdef _WIN32
        // HippoPlayer and the MSYS2 projectM DLL both use the shared UCRT.
        const char *current = setlocale(LC_NUMERIC, nullptr);
        if (!current)
            return;
        previous = current;
        previousMode = _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
        if (previousMode != -1)
            active = setlocale(LC_NUMERIC, name) != nullptr;
#else
        auto base = duplocale(uselocale(nullptr));
        if (!base)
            return;
        local = newlocale(LC_NUMERIC_MASK, name, base);
        if (!local)
            freelocale(base);
        else
            previous = uselocale(local);
#endif
    }

    ProjectMNumericLocale(const ProjectMNumericLocale &) = delete;
    ProjectMNumericLocale &operator=(const ProjectMNumericLocale &) = delete;

    explicit operator bool() const {
#ifdef _WIN32
        return active;
#else
        return previous != nullptr;
#endif
    }

    ~ProjectMNumericLocale() {
#ifdef _WIN32
        if (active)
            setlocale(LC_NUMERIC, previous.c_str());
        if (previousMode != -1)
            _configthreadlocale(previousMode);
#else
        if (previous)
            uselocale(previous);
        if (local)
            freelocale(local);
#endif
    }
};
