#pragma once

#include <memory>

namespace syntra
{
class HorizontalScroll
{
public:
    HorizontalScroll();
    ~HorizontalScroll();

private:
    struct Listener;

    std::unique_ptr<Listener> listener;
};
} // namespace syntra
